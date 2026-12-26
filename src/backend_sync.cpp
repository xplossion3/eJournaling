#include "backend_sync.h"
#include "telegram_bot_flow.h"
#include "spotify_client.h"
#include "config.h"

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_wifi.h>
#include <UniversalTelegramBot.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <algorithm>
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

#define WIFI_CREDENTIALS_FILE "/wifi_networks.json"

struct SavedWifiCred {
    String ssid;
    String pass;
};

static SemaphoreHandle_t          s_mutex             = nullptr;
static TaskHandle_t               s_backendTask       = nullptr;
static bool                       s_fsMounted         = false;

static JournalSnapshot            s_state;
static std::vector<SavedWifiCred> s_savedWifis;
static String                     s_preferredSsid     = "";

static String                     s_lastGoalDayKey    = "";
static bool                       s_uiDirty           = true;
static bool                       s_newLetterEvt      = false;
static bool                       s_savePending       = false;
static bool                       s_saveWifiPending   = false;
static bool                       s_forceWifiReconn   = false;
static bool                       s_wifiScanRequested = false;

static bool                       s_connectTargetReq  = false;
static String                     s_connectTargetSsid = "";
static String                     s_connectTargetPass = "";
static volatile bool              s_spotifyTabVis     = false;

static WiFiClientSecure           s_tlsClient;
static UniversalTelegramBot      *s_bot = nullptr;

// ----------------------------------------------------------------------------
// Calculo de duracion estimada segun formato y paginas de ese formato
// ----------------------------------------------------------------------------
uint16_t backend_calc_minutes_for_format_pages(uint16_t formatPages, BookFormat fmt) {
    if (formatPages == 0) formatPages = 1;
    float mins = 0.0f;
    switch (fmt) {
        case BookFormat::EBOOK:
            mins = formatPages * 1.02f; // ~255 ppm
            break;
        case BookFormat::PDF:
            mins = formatPages * 1.88f; // ~380 palabras/pag PDF a ~205 ppm
            break;
        case BookFormat::FISICO:
        default:
            mins = formatPages * 1.15f; // ~230 ppm en papel
            break;
    }
    int res = (int)(mins + 0.5f);
    if (res < 5) res = 5;
    if (res > 60000) res = 60000;
    return (uint16_t)res;
}

// ----------------------------------------------------------------------------
// Normalizacion UTF-8 -> ASCII limpio para LVGL
// ----------------------------------------------------------------------------
String backend_sanitize_text(const String &input) {
    String out;
    out.reserve(input.length());

    const uint8_t *bytes = (const uint8_t *)input.c_str();
    const size_t len = input.length();

    for (size_t i = 0; i < len; ++i) {
        uint8_t c = bytes[i];
        if (c < 0x80) {
            if (c == '\n' || c == '\r' || (c >= 0x20 && c <= 0x7E)) {
                if (c != '\r') out += (char)c;
            }
            continue;
        }

        if ((c == 0xC2 || c == 0xC3) && (i + 1 < len)) {
            uint8_t c2 = bytes[++i];
            uint16_t code = (c == 0xC2) ? c2 : (uint16_t)(c2 + 0x40);
            if (code == 0xAB || code == 0xBB) {
                out += '"';
            } else if (code == 0xA1 || code == 0xB0 || code == 0xB7 || code == 0xBF ||
                       (code >= 0xC0 && code <= 0xC5) || (code >= 0xC7 && code <= 0xCF) ||
                       (code >= 0xD1 && code <= 0xD6) || (code >= 0xD9 && code <= 0xDC) ||
                       (code >= 0xE0 && code <= 0xE5) || (code >= 0xE7 && code <= 0xEF) ||
                       (code >= 0xF1 && code <= 0xF6) || (code >= 0xF9 && code <= 0xFC)) {
                out += (char)c;
                out += (char)c2;
            }
            continue;
        }

        if (c == 0xE2 && (i + 2 < len) && bytes[i + 1] == 0x80) {
            uint8_t c3 = bytes[i + 2];
            i += 2;
            if (c3 == 0x93 || c3 == 0x94) out += '-';
            else if (c3 == 0x98 || c3 == 0x99) out += '\'';
            else if (c3 == 0x9C || c3 == 0x9D) out += '"';
            else if (c3 == 0xA2) out += "\xE2\x80\xA2";
            else if (c3 == 0xA6) out += "...";
            continue;
        }

        if ((c & 0xE0) == 0xC0) i += 1;
        else if ((c & 0xF0) == 0xE0) i += 2;
        else if ((c & 0xF8) == 0xF0) i += 3;
    }

    out.trim();
    return out;
}

String backend_now_timestamp(bool includeDate) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 10)) {
        char buf[32];
        if (includeDate) {
            strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M", &timeinfo);
        } else {
            strftime(buf, sizeof(buf), "%H:%M", &timeinfo);
        }
        return String(buf);
    }
    return includeDate ? String("Diario Local") : String("--:--");
}

static String currentDayKey() {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 5)) {
        char buf[16];
        strftime(buf, sizeof(buf), "%Y-%m-%d", &timeinfo);
        return String(buf);
    }
    return "";
}

static const char *langCodeStr(AppLang l) {
    switch (l) {
        case AppLang::IT: return "IT";
        case AppLang::EN: return "EN";
        case AppLang::ES:
        default:          return "ES";
    }
}

// ----------------------------------------------------------------------------
// Gestion de Multiples Redes WiFi en LittleFS (/wifi_networks.json)
// ----------------------------------------------------------------------------
static int findSavedWifiIdxUnlocked(const String &ssid) {
    for (size_t i = 0; i < s_savedWifis.size(); ++i) {
        if (s_savedWifis[i].ssid == ssid) return (int)i;
    }
    return -1;
}

static void upsertSavedWifiUnlocked(const String &ssid, const String &pass) {
    if (ssid.length() == 0) return;
    int idx = findSavedWifiIdxUnlocked(ssid);
    if (idx >= 0) {
        s_savedWifis[idx].pass = pass;
    } else {
        if (s_savedWifis.size() >= 10) {
            s_savedWifis.erase(s_savedWifis.begin());
        }
        SavedWifiCred c;
        c.ssid = ssid;
        c.pass = pass;
        s_savedWifis.push_back(c);
    }
    s_state.savedWifiCount = (uint8_t)s_savedWifis.size();
}

static void loadWifiNetworksFromFlash() {
    s_savedWifis.clear();

    if (s_fsMounted && LittleFS.exists(WIFI_CREDENTIALS_FILE)) {
        File f = LittleFS.open(WIFI_CREDENTIALS_FILE, "r");
        if (f) {
            DynamicJsonDocument doc(4096);
            if (!deserializeJson(doc, f)) {
                s_preferredSsid = String((const char *)(doc["preferredSsid"] | ""));
                JsonArray arr = doc["networks"].as<JsonArray>();
                for (JsonObject o : arr) {
                    String ssid = String((const char *)(o["ssid"] | ""));
                    String pass = String((const char *)(o["pass"] | ""));
                    if (ssid.length() > 0) {
                        upsertSavedWifiUnlocked(ssid, pass);
                    }
                }
            }
            f.close();
        }
    }

    String defSsid(WIFI_SSID);
    String defPass(WIFI_PASSWORD);
    if (defSsid.length() > 0 && defSsid != "TU_WIFI_SSID") {
        if (findSavedWifiIdxUnlocked(defSsid) < 0) {
            upsertSavedWifiUnlocked(defSsid, defPass);
            s_saveWifiPending = true;
        }
        if (s_preferredSsid.length() == 0) {
            s_preferredSsid = defSsid;
        }
    }

    s_state.savedWifiCount = (uint8_t)s_savedWifis.size();
    s_state.wifiSsid       = s_preferredSsid.length() > 0 ? s_preferredSsid : String("-");
    Serial.printf("[WiFiStore] %u redes WiFi guardadas (preferida: '%s')\n",
                  (unsigned)s_savedWifis.size(), s_preferredSsid.c_str());
}

static bool saveWifiNetworksToFlash() {
    if (!s_fsMounted) return false;

    DynamicJsonDocument doc(4096);
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(200)) != pdTRUE) {
        return false;
    }

    doc["preferredSsid"] = s_preferredSsid;
    JsonArray arr = doc.createNestedArray("networks");
    for (const auto &w : s_savedWifis) {
        JsonObject o = arr.createNestedObject();
        o["ssid"]    = w.ssid;
        o["pass"]    = w.pass;
    }
    s_saveWifiPending = false;
    xSemaphoreGive(s_mutex);

    File f = LittleFS.open(WIFI_CREDENTIALS_FILE, "w");
    if (!f) return false;
    serializeJson(doc, f);
    f.close();
    Serial.println("[WiFiStore] Redes WiFi guardadas en /wifi_networks.json");
    return true;
}

// ----------------------------------------------------------------------------
// Estado inicial limpio de primer arranque si no existe /journal_data.json
// ----------------------------------------------------------------------------
static void seedDefaultJournal() {
    s_state.books.clear();
    s_state.activeBookIndex = -1;
    s_state.quotes.clear();

    s_state.letter.message    = "Bienvenido a tu rincon de lectura.\nConecta el WiFi desde Ajustes y abre tu bot de Telegram (/start) para elegir idioma y anadir tus libros, citas o cartas.";
    s_state.letter.receivedAt = "Carta de bienvenida";
    s_state.letter.unread     = true;
    s_newLetterEvt            = true;

    s_state.language          = AppLang::ES;
    s_state.botLangChosen     = false;
    s_state.brightnessPct     = LCD_BRIGHTNESS_DAY_PCT;
    s_state.nightMode         = false;
    s_state.dailyGoalPages    = 20;
    s_state.pagesReadToday    = 0;
}

// ----------------------------------------------------------------------------
// Persistencia LittleFS (/journal_data.json)
// ----------------------------------------------------------------------------
static bool loadJournalFromFlash() {
    if (!s_fsMounted || !LittleFS.exists(JOURNAL_DATA_FILE)) {
        return false;
    }

    File f = LittleFS.open(JOURNAL_DATA_FILE, "r");
    if (!f) return false;

    DynamicJsonDocument doc(16384);
    DeserializationError err = deserializeJson(doc, f);
    f.close();

    if (err) {
        Serial.printf("[FS] Error al parsear %s: %s\n", JOURNAL_DATA_FILE, err.c_str());
        return false;
    }

    s_state.books.clear();
    JsonArray booksArr = doc["books"].as<JsonArray>();
    for (JsonObject b : booksArr) {
        BookEntry entry;
        entry.title  = backend_sanitize_text(b["title"] | "Sin titulo");
        entry.author = backend_sanitize_text(b["author"] | "");
        uint8_t fmtCode = (uint8_t)(b["format"] | 0);
        if (fmtCode > 2) fmtCode = 0;
        entry.format      = (BookFormat)fmtCode;
        entry.totalPages  = (uint16_t)(b["total"] | 100);
        if (entry.totalPages == 0) entry.totalPages = 1;
        entry.currentPage = (uint16_t)(b["current"] | 0);
        if (entry.currentPage > entry.totalPages) entry.currentPage = entry.totalPages;
        uint16_t defMins  = backend_calc_minutes_for_format_pages(entry.totalPages, entry.format);
        entry.estMinutes  = (uint16_t)(b["estMinutes"] | defMins);
        entry.completed   = b["completed"] | (entry.currentPage >= entry.totalPages);
        entry.publishYear = (uint16_t)(b["year"] | 0);
        entry.edition     = backend_sanitize_text(b["edition"] | "");
        entry.coverPath   = String((const char *)(b["cover"] | ""));
        s_state.books.push_back(entry);
    }

    s_state.activeBookIndex = doc["activeBookIndex"] | 0;
    if (s_state.books.empty()) {
        s_state.activeBookIndex = -1;
    } else if (s_state.activeBookIndex < 0 || s_state.activeBookIndex >= (int)s_state.books.size()) {
        s_state.activeBookIndex = 0;
    }

    s_state.quotes.clear();
    JsonArray quotesArr = doc["quotes"].as<JsonArray>();
    for (JsonObject q : quotesArr) {
        QuoteEntry qe;
        qe.text = backend_sanitize_text(q["text"] | "");
        qe.date = backend_sanitize_text(q["date"] | "Diario");
        if (qe.text.length() > 0) {
            s_state.quotes.push_back(qe);
        }
    }

    JsonObject letterObj      = doc["letter"].as<JsonObject>();
    s_state.letter.message    = backend_sanitize_text(letterObj["message"] | "");
    s_state.letter.receivedAt = backend_sanitize_text(letterObj["receivedAt"] | "");
    s_state.letter.unread     = letterObj["unread"] | false;
    s_newLetterEvt            = s_state.letter.unread;

    uint8_t langCode = (uint8_t)(doc["language"] | 0);
    if (langCode > 2) langCode = 0;
    s_state.language      = (AppLang)langCode;
    s_state.botLangChosen = doc["botLangChosen"] | false;

    s_state.nightMode = doc["nightMode"] | false;
    uint8_t defBri    = s_state.nightMode ? LCD_BRIGHTNESS_NIGHT_PCT : LCD_BRIGHTNESS_DAY_PCT;
    uint8_t savedBri  = (uint8_t)(doc["brightnessPct"] | defBri);
    if (savedBri < 5) savedBri = 5;
    if (savedBri > 100) savedBri = 100;
    s_state.brightnessPct = savedBri;
    s_state.nightMode     = (savedBri <= 20);

    uint16_t goal = (uint16_t)(doc["dailyGoalPages"] | 20);
    if (goal < 5) goal = 5;
    if (goal > 500) goal = 500;
    s_state.dailyGoalPages = goal;
    s_state.pagesReadToday = (uint16_t)(doc["pagesReadToday"] | 0);
    s_lastGoalDayKey       = String((const char *)(doc["goalDayKey"] | ""));

    Serial.printf("[FS] Cargados %u libros, %u citas, idioma=%s, brillo=%u%%\n",
                  (unsigned)s_state.books.size(),
                  (unsigned)s_state.quotes.size(),
                  langCodeStr(s_state.language),
                  (unsigned)s_state.brightnessPct);
    return true;
}

static bool saveJournalToFlash() {
    if (!s_fsMounted) return false;

    DynamicJsonDocument doc(16384);
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(200)) != pdTRUE) {
        return false;
    }

    doc["activeBookIndex"] = s_state.activeBookIndex;
    doc["language"]        = (uint8_t)s_state.language;
    doc["botLangChosen"]   = s_state.botLangChosen;
    doc["brightnessPct"]   = s_state.brightnessPct;
    doc["nightMode"]       = s_state.nightMode;
    doc["dailyGoalPages"]  = s_state.dailyGoalPages;
    doc["pagesReadToday"]  = s_state.pagesReadToday;
    doc["goalDayKey"]      = s_lastGoalDayKey;

    JsonArray booksArr = doc.createNestedArray("books");
    for (const auto &b : s_state.books) {
        JsonObject o    = booksArr.createNestedObject();
        o["title"]      = b.title;
        o["author"]     = b.author;
        o["format"]     = (uint8_t)b.format;
        o["total"]      = b.totalPages;
        o["current"]    = b.currentPage;
        o["estMinutes"] = b.estMinutes;
        o["completed"]  = b.completed;
        if (b.publishYear > 0) o["year"] = b.publishYear;
        if (b.edition.length() > 0) o["edition"] = b.edition;
        if (b.coverPath.length() > 0) o["cover"] = b.coverPath;
    }

    JsonArray quotesArr = doc.createNestedArray("quotes");
    for (const auto &q : s_state.quotes) {
        JsonObject o = quotesArr.createNestedObject();
        o["text"]    = q.text;
        o["date"]    = q.date;
    }

    JsonObject letterObj    = doc.createNestedObject("letter");
    letterObj["message"]    = s_state.letter.message;
    letterObj["receivedAt"] = s_state.letter.receivedAt;
    letterObj["unread"]     = s_state.letter.unread;

    s_savePending = false;
    xSemaphoreGive(s_mutex);

    File f = LittleFS.open(JOURNAL_DATA_FILE, "w");
    if (!f) return false;

    serializeJson(doc, f);
    f.close();
    Serial.println("[FS] Estado persistido en /journal_data.json");
    return true;
}

static bool hasValidBotConfig() {
    String token(TELEGRAM_BOT_TOKEN);
    return token.length() > 10 && token != "TU_BOT_TOKEN";
}

// ----------------------------------------------------------------------------
// Diagnostico y Dominio Regulatorio WiFi (Europa / Italia: canales 1-13)
// ----------------------------------------------------------------------------
static const char *wifiAuthModeToStr(wifi_auth_mode_t mode) {
    switch (mode) {
        case WIFI_AUTH_OPEN:            return "OPEN";
        case WIFI_AUTH_WEP:             return "WEP";
        case WIFI_AUTH_WPA_PSK:         return "WPA_PSK";
        case WIFI_AUTH_WPA2_PSK:        return "WPA2_PSK";
        case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA_WPA2_PSK";
        case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2_ENT";
#ifdef WIFI_AUTH_WPA3_PSK
        case WIFI_AUTH_WPA3_PSK:        return "WPA3_PSK";
#endif
#ifdef WIFI_AUTH_WPA2_WPA3_PSK
        case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2_WPA3_PSK";
#endif
        default:                        return "OTHER";
    }
}

static void logWifiDiagState(const char *tag) {
    wifi_country_t c = {};
    esp_err_t err = esp_wifi_get_country(&c);
    if (err == ESP_OK) {
        Serial.printf("[%s] Country: %.2s | Canales: %u..%u | MaxTX: %d dBm | Policy: %s\n",
                      tag,
                      c.cc,
                      (unsigned)c.schan,
                      (unsigned)(c.schan + c.nchan - 1),
                      (int)c.max_tx_power,
                      (c.policy == WIFI_COUNTRY_POLICY_MANUAL) ? "MANUAL" : "AUTO");
    } else {
        Serial.printf("[%s] esp_wifi_get_country fallo: %s\n", tag, esp_err_to_name(err));
    }

    Serial.printf("[%s] Mode: %d (STA=1) | Status: %d | TX Power: %d (0.25dBm units)\n",
                  tag,
                  (int)WiFi.getMode(),
                  (int)WiFi.status(),
                  (int)WiFi.getTxPower());
}

static void applyItalyRegulatoryDomain() {
    wifi_country_t country = {};
    country.cc[0]        = 'I';
    country.cc[1]        = 'T';
    country.cc[2]        = '\0';
    country.schan        = 1;
    country.nchan        = 13;
    country.max_tx_power = 20;
    country.policy       = WIFI_COUNTRY_POLICY_MANUAL;

    esp_err_t err = esp_wifi_set_country(&country);
    if (err != ESP_OK) {
        Serial.printf("[WiFi C0] ERROR esp_wifi_set_country(IT): %s\n", esp_err_to_name(err));
    } else {
        Serial.println("[WiFi C0] Dominio regulatorio fijado a Italia (IT, canales 1-13, MANUAL)");
    }
    logWifiDiagState("WiFi DIAG");
}

// ----------------------------------------------------------------------------
// Escaner y Auto-Selector Multi-WiFi en Core 0
// ----------------------------------------------------------------------------
static void performWifiScanOnCore0(bool alsoPickBestSavedIfDisconnected) {
    Serial.println("[WiFi DIAG] --- Iniciando escaneo activo (canales 1-13, redes ocultas incluidas) ---");
    logWifiDiagState("WiFi DIAG");

    if (WiFi.status() != WL_CONNECTED) {
        WiFi.disconnect(false, false);
        delay(80);
        Serial.println("[WiFi DIAG] Desconexion previa limpia ejecutada (STA inactiva).");
    }

    WiFi.scanDelete();
    int n = WiFi.scanNetworks(false, true, false, 300);
    Serial.printf("[WiFi DIAG] Resultado bruto WiFi.scanNetworks(): %d\n", n);

    if (n > 0) {
        for (int i = 0; i < n; ++i) {
            String rawSsid = WiFi.SSID(i);
            Serial.printf("  [%02d] SSID: %-28s | RSSI: %4d dBm | CH: %2d | Auth: %s\n",
                          i,
                          rawSsid.length() > 0 ? rawSsid.c_str() : "<OCULTA>",
                          (int)WiFi.RSSI(i),
                          (int)WiFi.channel(i),
                          wifiAuthModeToStr(WiFi.encryptionType(i)));
        }
    } else if (n == 0) {
        Serial.println("[WiFi DIAG] 0 redes detectadas en canales 1-13.");
    } else {
        Serial.printf("[WiFi DIAG] ERROR en escaneo (codigo %d).\n", n);
    }

    std::vector<ScannedWifiNet> found;
    String bestSavedSsid  = "";
    String bestSavedPass  = "";
    int32_t bestSavedRssi = -999;

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(300)) == pdTRUE) {
        if (n > 0) {
            for (int i = 0; i < n; ++i) {
                String ssid = WiFi.SSID(i);
                ssid.trim();
                if (ssid.length() == 0) continue;

                int32_t rssi = WiFi.RSSI(i);
                bool isOpen  = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
                int savedIdx = findSavedWifiIdxUnlocked(ssid);
                bool isSaved = (savedIdx >= 0);

                if (isSaved && rssi > bestSavedRssi) {
                    bestSavedRssi = rssi;
                    bestSavedSsid = ssid;
                    bestSavedPass = s_savedWifis[savedIdx].pass;
                }

                bool merged = false;
                for (auto &existing : found) {
                    if (existing.ssid == ssid) {
                        if (rssi > existing.rssi) existing.rssi = rssi;
                        merged = true;
                        break;
                    }
                }
                if (!merged) {
                    ScannedWifiNet item;
                    item.ssid    = backend_sanitize_text(ssid);
                    if (item.ssid.length() == 0) item.ssid = ssid;
                    item.rssi    = rssi;
                    item.isOpen  = isOpen;
                    item.isSaved = isSaved;
                    found.push_back(item);
                }
            }

            std::sort(found.begin(), found.end(), [](const ScannedWifiNet &a, const ScannedWifiNet &b) {
                return a.rssi > b.rssi;
            });
            if (found.size() > 14) {
                found.resize(14);
            }
        }

        s_state.scannedNetworks = found;
        s_state.wifiScanning    = false;
        s_uiDirty               = true;
        xSemaphoreGive(s_mutex);
    }

    WiFi.scanDelete();
    Serial.printf("[WiFi C0] Escaneo completado: %u redes unicas visibles.\n", (unsigned)found.size());

    if (alsoPickBestSavedIfDisconnected && WiFi.status() != WL_CONNECTED && bestSavedSsid.length() > 0) {
        Serial.printf("[WiFi C0] Auto-conectando a red guardada disponible '%s' (%d dBm)...\n",
                      bestSavedSsid.c_str(), (int)bestSavedRssi);
        WiFi.disconnect(false, false);
        delay(50);
        WiFi.begin(bestSavedSsid.c_str(), bestSavedPass.c_str());

        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_preferredSsid        = bestSavedSsid;
            s_state.wifiSsid       = bestSavedSsid;
            s_state.wifiConnecting = true;
            s_saveWifiPending      = true;
            s_uiDirty              = true;
            xSemaphoreGive(s_mutex);
        }
    }
}

// ----------------------------------------------------------------------------
// Tarea FreeRTOS anclada estrictamente al Core 0
// ----------------------------------------------------------------------------
static void backendSyncTask(void *param) {
    (void)param;

    const bool botConfigured = hasValidBotConfig();
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    applyItalyRegulatoryDomain();
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
    WiFi.setAutoReconnect(true);

    String initialSsid = "";
    String initialPass = "";

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_state.botConfigured = botConfigured;
        int idx = findSavedWifiIdxUnlocked(s_preferredSsid);
        if (idx < 0 && !s_savedWifis.empty()) idx = 0;
        if (idx >= 0) {
            initialSsid            = s_savedWifis[idx].ssid;
            initialPass            = s_savedWifis[idx].pass;
            s_state.wifiSsid       = initialSsid;
            s_state.wifiConnecting = true;
            s_uiDirty              = true;
        }
        xSemaphoreGive(s_mutex);
    }

    if (initialSsid.length() > 0) {
        WiFi.begin(initialSsid.c_str(), initialPass.c_str());
        Serial.printf("[Backend C0] Conectando a red preferida '%s'...\n", initialSsid.c_str());
    }

    if (botConfigured) {
        s_tlsClient.setInsecure();
        s_tlsClient.setTimeout(5);
        s_bot = new UniversalTelegramBot(TELEGRAM_BOT_TOKEN, s_tlsClient);
        s_bot->longPoll         = 0;
        s_bot->maxMessageLength = 3072; // Espacio holgado para teclados inline JSON
    }

    bool     ntpInitialized  = false;
    bool     cmdsRegistered  = false;
    uint32_t lastWifiRetryMs = millis();
    uint32_t lastPollMs      = 0;
    uint32_t lastClockMs     = 0;

    for (;;) {
        const uint32_t now = millis();

        // 1. Guardado diferido en LittleFS
        if (s_savePending) {
            saveJournalToFlash();
        }
        if (s_saveWifiPending) {
            saveWifiNetworksToFlash();
        }

        // 2. Solicitudes de red desde la UI tactil
        bool hasNewTarget = false;
        String targetSsid, targetPass;
        bool doScan       = false;
        bool doReconn     = false;

        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(30)) == pdTRUE) {
            if (s_connectTargetReq) {
                hasNewTarget       = true;
                targetSsid         = s_connectTargetSsid;
                targetPass         = s_connectTargetPass;
                s_connectTargetReq = false;
            }
            if (s_wifiScanRequested) {
                doScan              = true;
                s_wifiScanRequested = false;
            }
            if (s_forceWifiReconn) {
                doReconn          = true;
                s_forceWifiReconn = false;
            }
            xSemaphoreGive(s_mutex);
        }

        if (hasNewTarget && targetSsid.length() > 0) {
            Serial.printf("[WiFi C0] Conectando a red elegida en pantalla: '%s'...\n", targetSsid.c_str());
            WiFi.disconnect(false, false);
            delay(80);
            if (targetPass.length() > 0) {
                WiFi.begin(targetSsid.c_str(), targetPass.c_str());
            } else {
                WiFi.begin(targetSsid.c_str());
            }
            lastWifiRetryMs = now;
        } else if (doReconn) {
            Serial.println("[WiFi C0] Reconectando entre redes guardadas...");
            WiFi.disconnect(false, false);
            delay(60);
            performWifiScanOnCore0(true);
            lastWifiRetryMs = millis();
        }

        if (doScan) {
            performWifiScanOnCore0(false);
        }

        // 3. Supervision continua WiFi + NTP
        const bool isConn = (WiFi.status() == WL_CONNECTED);

        if (isConn && !ntpInitialized) {
            configTzTime(NTP_TZ_INFO, NTP_SERVER_1, NTP_SERVER_2);
            ntpInitialized = true;
            Serial.printf("[Backend C0] WiFi conectada a '%s' (%s). NTP iniciado.\n",
                          WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
        } else if (!isConn && (now - lastWifiRetryMs >= WIFI_RECONNECT_INTERVAL_MS)) {
            lastWifiRetryMs = now;
            if (!s_savedWifis.empty()) {
                performWifiScanOnCore0(true);
            }
        }

        if (isConn && botConfigured && s_bot && !cmdsRegistered) {
            cmdsRegistered = true;
            String cmdList = "["
                             "{\"command\":\"start\",\"description\":\"Elegir idioma y abrir menu\"},"
                             "{\"command\":\"menu\",\"description\":\"Menu principal interactivo\"},"
                             "{\"command\":\"spotify\",\"description\":\"Vincular o ver estado de Spotify\"},"
                             "{\"command\":\"libro\",\"description\":\"Anadir libro (Fisico, eBook, PDF)\"},"
                             "{\"command\":\"cita\",\"description\":\"Guardar una cita\"},"
                             "{\"command\":\"carta\",\"description\":\"Enviar carta secreta\"},"
                             "{\"command\":\"debug\",\"description\":\"Estado y memoria del dispositivo\"}"
                             "]";
            s_bot->setMyCommands(cmdList);
        }

        if (now - lastClockMs >= 2000UL) {
            lastClockMs    = now;
            String newTime = isConn ? backend_now_timestamp(false) : String("--:--");
            String newIp   = isConn ? WiFi.localIP().toString() : String("0.0.0.0");
            String curSsid = isConn ? WiFi.SSID() : s_preferredSsid;
            int32_t rssi   = isConn ? WiFi.RSSI() : -100;
            String dayKey  = isConn ? currentDayKey() : String("");

            if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                if (dayKey.length() > 0 && s_lastGoalDayKey.length() > 0 && dayKey != s_lastGoalDayKey) {
                    s_state.pagesReadToday = 0;
                    s_lastGoalDayKey       = dayKey;
                    s_savePending          = true;
                } else if (dayKey.length() > 0 && s_lastGoalDayKey.length() == 0) {
                    s_lastGoalDayKey = dayKey;
                }

                if (isConn) {
                    s_state.wifiConnecting = false;
                    if (curSsid.length() > 0 && s_preferredSsid != curSsid) {
                        s_preferredSsid   = curSsid;
                        s_saveWifiPending = true;
                    }
                }

                bool changed = (s_state.wifiConnected != isConn) ||
                               (s_state.timeStr != newTime) ||
                               (s_state.wifiIp != newIp) ||
                               (s_state.wifiSsid != curSsid) ||
                               (abs(s_state.wifiRssi - rssi) >= 3);

                s_state.wifiConnected = isConn;
                s_state.wifiSsid      = curSsid.length() > 0 ? curSsid : String("-");
                s_state.timeStr       = newTime;
                s_state.wifiIp        = newIp;
                s_state.wifiRssi      = rssi;
                if (changed) s_uiDirty = true;
                xSemaphoreGive(s_mutex);
            }
        }

        // 4. Polling asincrono a Telegram Bot (Mensajes + Botones Inline + Fotos) en Core 0
        if (isConn && botConfigured && s_bot && (now - lastPollMs >= TELEGRAM_POLL_INTERVAL_MS)) {
            lastPollMs = now;
            String allowed(TELEGRAM_ALLOWED_CHAT_ID);
            if (telegram_bot_is_waiting_photo()) {
                telegram_bot_poll_photo_or_update(*s_bot, allowed);
            } else {
                int numNew = s_bot->getUpdates(s_bot->last_message_received + 1);
                while (numNew > 0) {
                    for (int i = 0; i < numNew; ++i) {
                        const telegramMessage &m = s_bot->messages[i];
                        if (allowed.length() > 0 && m.chat_id != allowed) {
                            continue;
                        }

                        Serial.printf("[Telegram %s] Chat %s -> %s\n",
                                      m.type.c_str(), m.chat_id.c_str(), m.text.c_str());

                        spotify_client_set_last_telegram_chat(m.chat_id);

                        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                            s_state.telegramRxCount++;
                            s_state.lastTelegramCmd = backend_sanitize_text(m.text);
                            s_state.lastTelegramAt  = backend_now_timestamp(false);
                            s_uiDirty               = true;
                            xSemaphoreGive(s_mutex);
                        }

                        telegram_bot_handle_update(*s_bot, m);
                    }
                    numNew = s_bot->getUpdates(s_bot->last_message_received + 1);
                }
            }
        }

        // 5. Sincronizacion Spotify Connect & OAuth2 PKCE en Core 0
        if (isConn && botConfigured && s_bot && spotify_client_consume_tg_auth_prompt_req()) {
            String targetChat = spotify_client_get_last_telegram_chat();
            if (targetChat.length() == 0) {
                targetChat = String(TELEGRAM_ALLOWED_CHAT_ID);
            }
            if (targetChat.length() > 0) {
                telegram_bot_push_spotify_wizard(*s_bot, targetChat);
            }
        }

        spotify_client_tick_core0(isConn, s_spotifyTabVis);
        if (spotify_client_consume_dirty()) {
            if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(40)) == pdTRUE) {
                s_uiDirty = true;
                xSemaphoreGive(s_mutex);
            }
        }

        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(60));
    }
}

void backend_notify_core0() {
    if (s_backendTask != nullptr) {
        xTaskNotifyGive(s_backendTask);
    }
}

void backend_set_spotify_tab_visible(bool visible) {
    s_spotifyTabVis = visible;
    if (visible) {
        backend_notify_core0();
    }
}

// ----------------------------------------------------------------------------
// API publica Thread-Safe para Core 1 (UI) y Flujo Telegram (Core 0)
// ----------------------------------------------------------------------------
void backend_sync_init() {
    s_mutex = xSemaphoreCreateMutex();

    s_fsMounted = LittleFS.begin(true);
    if (!s_fsMounted) {
        Serial.println("[FS] ERROR: No se pudo montar LittleFS");
        seedDefaultJournal();
    } else {
        if (!loadJournalFromFlash()) {
            Serial.println("[FS] Creando journal_data.json inicial...");
            seedDefaultJournal();
            saveJournalToFlash();
        }
        loadWifiNetworksFromFlash();
        if (s_saveWifiPending) {
            saveWifiNetworksToFlash();
        }
        spotify_client_init();
    }

    s_uiDirty = true;
}

void backend_sync_start_task() {
    if (s_backendTask != nullptr) return;
    xTaskCreatePinnedToCore(
        backendSyncTask,
        "BackendSyncC0",
        24576, // 24 KB stack para mbedTLS Telegram + Spotify Connect + OpenLibrary
        nullptr,
        1,
        &s_backendTask,
        0
    );
}

bool backend_get_snapshot(JournalSnapshot &outSnapshot) {
    if (!s_mutex) return false;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    outSnapshot = s_state;
    xSemaphoreGive(s_mutex);
    spotify_client_get_snapshot(outSnapshot.spotify);
    return true;
}

bool backend_consume_ui_dirty(bool &outNewLetter) {
    outNewLetter = false;
    if (!s_mutex) return false;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(20)) != pdTRUE) {
        return false;
    }
    bool dirty     = s_uiDirty;
    outNewLetter   = s_newLetterEvt;
    s_uiDirty      = false;
    s_newLetterEvt = false;
    xSemaphoreGive(s_mutex);
    return dirty;
}

int backend_add_book(const BookEntry &newBook, bool makeActive) {
    int addedIdx = -1;
    if (!s_mutex) return -1;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(300)) == pdTRUE) {
        if (s_state.books.size() >= 24) {
            String oldCover = s_state.books[0].coverPath;
            if (oldCover.length() > 0 && s_fsMounted && LittleFS.exists(oldCover)) {
                LittleFS.remove(oldCover);
            }
            s_state.books.erase(s_state.books.begin());
            if (s_state.activeBookIndex > 0) s_state.activeBookIndex--;
        }
        s_state.books.push_back(newBook);
        addedIdx = (int)s_state.books.size() - 1;
        if (makeActive || s_state.activeBookIndex < 0) {
            s_state.activeBookIndex = addedIdx;
        }
        s_uiDirty     = true;
        s_savePending = true;
        xSemaphoreGive(s_mutex);
    }
    return addedIdx;
}

bool backend_set_book_cover(int bookIndex, const String &coverPath) {
    if (!s_mutex) return false;
    bool ok = false;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(300)) == pdTRUE) {
        if (bookIndex >= 0 && bookIndex < (int)s_state.books.size()) {
            String oldCover = s_state.books[bookIndex].coverPath;
            if (oldCover.length() > 0 && oldCover != coverPath && s_fsMounted && LittleFS.exists(oldCover)) {
                LittleFS.remove(oldCover);
            }
            s_state.books[bookIndex].coverPath = coverPath;
            s_uiDirty     = true;
            s_savePending = true;
            ok            = true;
        }
        xSemaphoreGive(s_mutex);
    }
    return ok;
}

void backend_add_quote(const String &quoteText) {
    if (!s_mutex || quoteText.length() == 0) return;
    String formatted = quoteText;
    if (formatted[0] != '"') {
        formatted = "\"" + formatted + "\"";
    }
    String stamp = backend_now_timestamp(true);

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(300)) == pdTRUE) {
        if (s_state.quotes.size() >= 30) {
            s_state.quotes.erase(s_state.quotes.begin());
        }
        s_state.quotes.insert(s_state.quotes.begin(), {formatted, stamp});
        s_uiDirty     = true;
        s_savePending = true;
        xSemaphoreGive(s_mutex);
    }
}

void backend_deliver_secret_letter(const String &secretMessage) {
    if (!s_mutex || secretMessage.length() == 0) return;
    String stamp = backend_now_timestamp(true);

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(300)) == pdTRUE) {
        s_state.letter.message    = secretMessage;
        s_state.letter.receivedAt = stamp;
        s_state.letter.unread     = true;
        s_newLetterEvt            = true;
        s_uiDirty                 = true;
        s_savePending             = true;
        xSemaphoreGive(s_mutex);
    }
}

void backend_update_active_book_page(uint16_t newPage) {
    if (!s_mutex) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_state.activeBookIndex >= 0 && s_state.activeBookIndex < (int)s_state.books.size()) {
            BookEntry &b = s_state.books[s_state.activeBookIndex];
            if (newPage > b.totalPages) newPage = b.totalPages;
            if (newPage > b.currentPage) {
                uint16_t diff = newPage - b.currentPage;
                uint32_t sum  = (uint32_t)s_state.pagesReadToday + diff;
                s_state.pagesReadToday = (sum > 9999U) ? 9999U : (uint16_t)sum;
            }
            b.currentPage = newPage;
            b.completed   = (b.currentPage >= b.totalPages);
            s_savePending = true;
        }
        xSemaphoreGive(s_mutex);
    }
}

void backend_cycle_active_book_format() {
    if (!s_mutex) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_state.activeBookIndex >= 0 && s_state.activeBookIndex < (int)s_state.books.size()) {
            BookEntry &b = s_state.books[s_state.activeBookIndex];
            switch (b.format) {
                case BookFormat::FISICO: b.format = BookFormat::EBOOK;  break;
                case BookFormat::EBOOK:  b.format = BookFormat::PDF;    break;
                case BookFormat::PDF:
                default:                 b.format = BookFormat::FISICO; break;
            }
            b.estMinutes  = backend_calc_minutes_for_format_pages(b.totalPages, b.format);
            s_uiDirty     = true;
            s_savePending = true;
        }
        xSemaphoreGive(s_mutex);
    }
}

void backend_set_active_book(int bookIndex) {
    if (!s_mutex) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (bookIndex >= 0 && bookIndex < (int)s_state.books.size()) {
            s_state.activeBookIndex = bookIndex;
            s_uiDirty               = true;
            s_savePending           = true;
        }
        xSemaphoreGive(s_mutex);
    }
}

void backend_mark_letter_read() {
    if (!s_mutex) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_state.letter.unread) {
            s_state.letter.unread = false;
            s_savePending         = true;
        }
        xSemaphoreGive(s_mutex);
    }
}

void backend_set_night_mode_pref(bool nightMode) {
    backend_set_brightness_pref(nightMode ? LCD_BRIGHTNESS_NIGHT_PCT : LCD_BRIGHTNESS_DAY_PCT);
}

void backend_set_brightness_pref(uint8_t brightnessPct) {
    if (brightnessPct < 5) brightnessPct = 5;
    if (brightnessPct > 100) brightnessPct = 100;
    if (!s_mutex) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_state.brightnessPct != brightnessPct) {
            s_state.brightnessPct = brightnessPct;
            s_state.nightMode     = (brightnessPct <= 20);
            s_uiDirty             = true;
            s_savePending         = true;
        }
        xSemaphoreGive(s_mutex);
    }
}

void backend_set_language(AppLang lang) {
    if (!s_mutex) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_state.language != lang) {
            s_state.language = lang;
            s_uiDirty        = true;
            s_savePending    = true;
        }
        xSemaphoreGive(s_mutex);
    }
}

void backend_set_bot_lang_chosen(bool chosen) {
    if (!s_mutex) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_state.botLangChosen != chosen) {
            s_state.botLangChosen = chosen;
            s_savePending         = true;
        }
        xSemaphoreGive(s_mutex);
    }
}

bool backend_is_bot_lang_chosen() {
    if (!s_mutex) return false;
    bool chosen = false;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        chosen = s_state.botLangChosen;
        xSemaphoreGive(s_mutex);
    }
    return chosen;
}

AppLang backend_get_language() {
    if (!s_mutex) return AppLang::ES;
    AppLang l = AppLang::ES;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        l = s_state.language;
        xSemaphoreGive(s_mutex);
    }
    return l;
}

void backend_set_daily_goal(uint16_t goalPages) {
    if (goalPages < 5) goalPages = 5;
    if (goalPages > 500) goalPages = 500;
    if (!s_mutex) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_state.dailyGoalPages != goalPages) {
            s_state.dailyGoalPages = goalPages;
            s_uiDirty              = true;
            s_savePending          = true;
        }
        xSemaphoreGive(s_mutex);
    }
}

void backend_request_wifi_reconnect() {
    if (!s_mutex) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_forceWifiReconn      = true;
        s_state.wifiConnecting = true;
        s_uiDirty              = true;
        xSemaphoreGive(s_mutex);
    }
}

void backend_request_wifi_scan() {
    if (!s_mutex) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_wifiScanRequested  = true;
        s_state.wifiScanning = true;
        s_uiDirty            = true;
        xSemaphoreGive(s_mutex);
    }
}

void backend_connect_wifi(const String &ssid, const String &password, bool useSavedIfEmpty) {
    if (ssid.length() == 0 || !s_mutex) return;

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        String finalPass = password;
        int idx = findSavedWifiIdxUnlocked(ssid);
        if (useSavedIfEmpty && finalPass.length() == 0 && idx >= 0) {
            finalPass = s_savedWifis[idx].pass;
        }

        upsertSavedWifiUnlocked(ssid, finalPass);
        s_preferredSsid      = ssid;
        s_saveWifiPending    = true;

        s_connectTargetSsid  = ssid;
        s_connectTargetPass  = finalPass;
        s_connectTargetReq   = true;

        s_state.wifiSsid       = ssid;
        s_state.wifiConnecting = true;
        s_uiDirty              = true;
        xSemaphoreGive(s_mutex);
    }
}
