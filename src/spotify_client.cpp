#include "spotify_client.h"
#include "backend_sync.h"
#include "config.h"

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <mbedtls/md.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <algorithm>
#include <time.h>

// ============================================================================
// Asignador JSON en OPI PSRAM (8 MB) para no fragmentar SRAM interna de WiFi/TLS
// ============================================================================
namespace {

struct PsramJsonAllocator {
    void *allocate(size_t size) {
        void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        return p ? p : malloc(size);
    }
    void deallocate(void *pointer) {
        heap_caps_free(pointer);
    }
    void *reallocate(void *ptr, size_t new_size) {
        void *p = heap_caps_realloc(ptr, new_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        return p ? p : realloc(ptr, new_size);
    }
};

using PsramJsonDoc = BasicJsonDocument<PsramJsonAllocator>;

struct PendingSpotifyCmd {
    SpotifyCmdType type = SpotifyCmdType::NONE;
    int32_t        iArg = 0;
    String         sArg = "";
};

} // namespace

static SemaphoreHandle_t              s_spMutex          = nullptr;
static bool                           s_fsReady          = false;
static SpotifySnapshot                s_snap;
static bool                           s_dirty            = true;
static bool                           s_tgPairReq        = false;

// Credenciales OAuth 2.0 PKCE persistidas en /spotify_auth.json
static String                         s_refreshToken     = "";
static String                         s_accessToken      = "";
static uint32_t                       s_tokenExpiresAtMs = 0;
static String                         s_pendingVerifier  = "";
static String                         s_lastTgChatId     = "";

// Cola circular ligera de comandos interactivos (Core 1 -> Core 0)
static constexpr size_t               CMD_QUEUE_CAP      = 8;
static PendingSpotifyCmd              s_cmdQueue[CMD_QUEUE_CAP];
static size_t                         s_cmdHead          = 0;
static size_t                         s_cmdTail          = 0;

// Registro Semanal Persistente (/spotify_weekly.json)
static String                         s_weekKey          = "";
static String                         s_lastRecentIsoTs  = "";
static uint32_t                       s_weeklyPlayedMs   = 0;
static std::vector<SpotifyTrackStat>  s_ledgerTracks;
static std::vector<SpotifyArtistStat> s_ledgerArtists;
static std::vector<SpotifyTrackStat>  s_shortTermTracks;
static std::vector<SpotifyArtistStat> s_shortTermArtists;
static bool                           s_saveAuthPending  = false;
static bool                           s_saveWeekPending  = false;

// Seguimiento de cancion en vivo para sumar reproducciones reales de la semana
static String                         s_liveCountedId    = "";
static String                         s_watchingTrackId  = "";
static uint32_t                       s_watchStartMs     = 0;

// Temporizadores de polling inteligente en Core 0
static uint32_t                       s_lastPlayerPollMs = 0;
static uint32_t                       s_lastDevicePollMs = 0;
static uint32_t                       s_lastStatsPollMs  = 0;
static bool                           s_initialSyncDone  = false;

// ============================================================================
// Utilidades PKCE (SHA-256 + Base64URL) y URL Encoding
// ============================================================================
static String base64UrlEncode(const uint8_t *data, size_t len) {
    static const char kTbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    String out;
    out.reserve(((len + 2) / 3) * 4);

    for (size_t i = 0; i < len; i += 3) {
        uint32_t n = ((uint32_t)data[i]) << 16;
        if (i + 1 < len) n |= ((uint32_t)data[i + 1]) << 8;
        if (i + 2 < len) n |= (uint32_t)data[i + 2];

        out += kTbl[(n >> 18) & 0x3F];
        out += kTbl[(n >> 12) & 0x3F];
        if (i + 1 < len) out += kTbl[(n >> 6) & 0x3F];
        if (i + 2 < len) out += kTbl[n & 0x3F];
    }
    return out;
}

static String generatePkceVerifier() {
    static const char kCharset[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";
    constexpr size_t kCharsetLen = sizeof(kCharset) - 1;
    String v;
    v.reserve(64);
    for (int i = 0; i < 56; ++i) {
        uint32_t r = esp_random();
        v += kCharset[r % kCharsetLen];
    }
    return v;
}

static String computePkceChallenge(const String &verifier) {
    uint8_t hash[32] = {0};
    const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (info) {
        mbedtls_md(info, (const unsigned char *)verifier.c_str(), verifier.length(), hash);
    }
    return base64UrlEncode(hash, sizeof(hash));
}

static String spUrlEncode(const String &s) {
    String out;
    out.reserve(s.length() * 2);
    const char *hex = "0123456789ABCDEF";
    for (size_t i = 0; i < s.length(); ++i) {
        uint8_t c = (uint8_t)s[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[(c >> 4) & 0x0F];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

static String buildAuthorizeUrl(const String &clientId, const String &verifier) {
    if (clientId.length() < 10 || verifier.length() < 32) return "";
    String challenge = computePkceChallenge(verifier);
    // Scopes minimos completos para Control Remoto Movil + Top Semanal + Generos + Favoritos
    const char *scopes =
        "user-read-playback-state user-modify-playback-state "
        "user-read-currently-playing user-top-read "
        "user-read-recently-played user-library-read user-library-modify";

    String url = "https://accounts.spotify.com/authorize?client_id=" + spUrlEncode(clientId) +
                 "&response_type=code"
                 "&redirect_uri=" + spUrlEncode(String(SPOTIFY_REDIRECT_URI)) +
                 "&code_challenge_method=S256"
                 "&code_challenge=" + challenge +
                 "&scope=" + spUrlEncode(String(scopes));
    return url;
}

static String extractCodeFromInput(String raw) {
    raw.trim();
    if (raw.length() == 0) return "";

    int codeIdx = raw.indexOf("code=");
    if (codeIdx >= 0) {
        String sub = raw.substring(codeIdx + 5);
        int amp = sub.indexOf('&');
        if (amp >= 0) sub = sub.substring(0, amp);
        int sp = sub.indexOf(' ');
        if (sp >= 0) sub = sub.substring(0, sp);
        int frag = sub.indexOf('#');
        if (frag >= 0) sub = sub.substring(0, frag);
        sub.trim();
        return sub;
    }

    // Si pegaron directamente el codigo largo sin URL (sin espacios ni /)
    if (raw.length() >= 30 && raw.indexOf(' ') < 0 && raw.indexOf('/') < 0) {
        return raw;
    }
    return "";
}

static String currentIsoWeekKey(String &outHumanLabel) {
    struct tm ti;
    if (getLocalTime(&ti, 5)) {
        char keyBuf[20];
        strftime(keyBuf, sizeof(keyBuf), "%G-W%V", &ti);
        char lblBuf[24];
        strftime(lblBuf, sizeof(lblBuf), "Sem. %V (%d/%m)", &ti);
        outHumanLabel = String(lblBuf);
        return String(keyBuf);
    }
    outHumanLabel = "Semana actual";
    return "";
}

static String prettifyGenreName(const String &rawGenre) {
    String clean = backend_sanitize_text(rawGenre);
    clean.trim();
    if (clean.length() == 0) return "";
    bool capNext = true;
    for (size_t i = 0; i < clean.length(); ++i) {
        char c = clean[i];
        if (c == '-' || c == '_') {
            clean.setCharAt(i, ' ');
            capNext = true;
        } else if (c == ' ') {
            capNext = true;
        } else if (capNext && c >= 'a' && c <= 'z') {
            clean.setCharAt(i, (char)(c - 'a' + 'A'));
            capNext = false;
        } else {
            capNext = false;
        }
    }
    if (clean.length() > 18) {
        clean = clean.substring(0, 18);
        clean.trim();
    }
    return clean;
}

static String inferMusicalMoodTag(const std::vector<SpotifyGenreStat> &genres) {
    if (genres.empty()) return "Eclectico & Personal";
    String joined;
    for (const auto &g : genres) {
        String low = g.name;
        low.toLowerCase();
        joined += low + " ";
    }
    if (joined.indexOf("lo fi") >= 0 || joined.indexOf("chill") >= 0 || joined.indexOf("ambient") >= 0) {
        return "Lectura Chill & Lo-Fi";
    }
    if (joined.indexOf("indie") >= 0 || joined.indexOf("folk") >= 0 || joined.indexOf("acoustic") >= 0 ||
        joined.indexOf("cantautor") >= 0) {
        return "Indie & Calidez Acustica";
    }
    if (joined.indexOf("rock") >= 0 || joined.indexOf("metal") >= 0 || joined.indexOf("punk") >= 0 ||
        joined.indexOf("grunge") >= 0) {
        return "Energia Rock & Alternativo";
    }
    if (joined.indexOf("latin") >= 0 || joined.indexOf("reggaeton") >= 0 || joined.indexOf("urbano") >= 0 ||
        joined.indexOf("flamenco") >= 0) {
        return "Ritmo Latino & Urbano";
    }
    if (joined.indexOf("jazz") >= 0 || joined.indexOf("soul") >= 0 || joined.indexOf("r&b") >= 0 ||
        joined.indexOf("classical") >= 0 || joined.indexOf("piano") >= 0) {
        return "Soul, Jazz & Serenidad";
    }
    if (joined.indexOf("pop") >= 0 || joined.indexOf("dance") >= 0) {
        return "Pop Luminoso & Melodico";
    }
    return genres[0].name;
}

// ============================================================================
// Persistencia en LittleFS (/spotify_auth.json y /spotify_weekly.json)
// ============================================================================
static void saveAuthToFlash() {
    if (!s_fsReady) return;
    PsramJsonDoc doc(2048);
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        doc["client_id"]        = s_snap.clientId;
        doc["refresh_token"]    = s_refreshToken;
        doc["account_name"]     = s_snap.accountName;
        doc["phone_id"]         = s_snap.phoneDeviceId;
        doc["phone_name"]       = s_snap.phoneDeviceName;
        doc["pending_verifier"] = s_pendingVerifier;
        doc["last_tg_chat"]     = s_lastTgChatId;
        s_saveAuthPending       = false;
        xSemaphoreGive(s_spMutex);
    } else {
        return;
    }

    File f = LittleFS.open(SPOTIFY_AUTH_FILE, "w");
    if (f) {
        serializeJson(doc, f);
        f.close();
    }
}

static void loadAuthFromFlash() {
    String cfgId = String(SPOTIFY_CLIENT_ID);
    cfgId.trim();

    if (s_fsReady && LittleFS.exists(SPOTIFY_AUTH_FILE)) {
        File f = LittleFS.open(SPOTIFY_AUTH_FILE, "r");
        if (f) {
            PsramJsonDoc doc(2048);
            if (!deserializeJson(doc, f)) {
                s_snap.clientId        = String((const char *)(doc["client_id"] | ""));
                s_refreshToken         = String((const char *)(doc["refresh_token"] | ""));
                s_snap.accountName     = String((const char *)(doc["account_name"] | ""));
                s_snap.phoneDeviceId   = String((const char *)(doc["phone_id"] | ""));
                s_snap.phoneDeviceName = String((const char *)(doc["phone_name"] | ""));
                s_pendingVerifier      = String((const char *)(doc["pending_verifier"] | ""));
                s_lastTgChatId         = String((const char *)(doc["last_tg_chat"] | ""));
            }
            f.close();
        }
    }

    if (s_snap.clientId.length() < 10 && cfgId.length() >= 10) {
        s_snap.clientId = cfgId;
    }
    s_snap.hasClientId = (s_snap.clientId.length() >= 10);
    s_snap.linked      = (s_snap.hasClientId && s_refreshToken.length() >= 16);

    if (s_snap.hasClientId && !s_snap.linked) {
        if (s_pendingVerifier.length() < 32) {
            s_pendingVerifier = generatePkceVerifier();
            s_saveAuthPending = true;
        }
        s_snap.authUrl = buildAuthorizeUrl(s_snap.clientId, s_pendingVerifier);
    }
}

static void saveWeeklyToFlash() {
    if (!s_fsReady) return;
    PsramJsonDoc doc(8192);
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        doc["week_key"]       = s_weekKey;
        doc["last_recent_ts"] = s_lastRecentIsoTs;
        doc["played_ms"]      = s_weeklyPlayedMs;

        JsonArray tArr = doc.createNestedArray("tracks");
        for (size_t i = 0; i < s_ledgerTracks.size() && i < 20; ++i) {
            JsonObject o = tArr.createNestedObject();
            o["id"]     = s_ledgerTracks[i].id;
            o["uri"]    = s_ledgerTracks[i].uri;
            o["title"]  = s_ledgerTracks[i].title;
            o["artist"] = s_ledgerTracks[i].artist;
            o["plays"]  = s_ledgerTracks[i].weeklyPlays;
            o["dur"]    = s_ledgerTracks[i].durationMs;
        }

        JsonArray aArr = doc.createNestedArray("artists");
        for (size_t i = 0; i < s_ledgerArtists.size() && i < 14; ++i) {
            JsonObject o = aArr.createNestedObject();
            o["name"]  = s_ledgerArtists[i].name;
            o["plays"] = s_ledgerArtists[i].weeklyPlays;
        }
        s_saveWeekPending = false;
        xSemaphoreGive(s_spMutex);
    } else {
        return;
    }

    File f = LittleFS.open(SPOTIFY_WEEKLY_FILE, "w");
    if (f) {
        serializeJson(doc, f);
        f.close();
    }
}

static void rebuildMergedWeeklySnapshotUnlocked() {
    // 1. Ordenar ledger semanal real por reproducciones
    std::sort(s_ledgerTracks.begin(), s_ledgerTracks.end(),
              [](const SpotifyTrackStat &a, const SpotifyTrackStat &b) {
                  return a.weeklyPlays > b.weeklyPlays;
              });
    std::sort(s_ledgerArtists.begin(), s_ledgerArtists.end(),
              [](const SpotifyArtistStat &a, const SpotifyArtistStat &b) {
                  return a.weeklyPlays > b.weeklyPlays;
              });

    uint16_t totalPlays = 0;
    for (const auto &t : s_ledgerTracks) totalPlays += t.weeklyPlays;
    s_snap.weeklyTotalPlays = totalPlays;
    s_snap.weeklyMinutes    = (uint16_t)(s_weeklyPlayedMs / 60000UL);

    // 2. Construir Top Canciones de la Semana (combinando ledger de 7 dias + short_term de Spotify)
    std::vector<SpotifyTrackStat> mergedTracks;
    for (const auto &t : s_ledgerTracks) {
        if (mergedTracks.size() >= 6) break;
        if (t.title.length() > 0) mergedTracks.push_back(t);
    }
    for (const auto &st : s_shortTermTracks) {
        if (mergedTracks.size() >= 6) break;
        bool exists = false;
        for (const auto &m : mergedTracks) {
            if ((st.id.length() > 0 && m.id == st.id) || m.title == st.title) {
                exists = true;
                break;
            }
        }
        if (!exists && st.title.length() > 0) {
            mergedTracks.push_back(st);
        }
    }
    s_snap.weeklyTracks = mergedTracks;

    // 3. Cancion #1 Mas Reproducida de la Semana
    if (!mergedTracks.empty()) {
        s_snap.topSongWeek = mergedTracks[0];
        s_snap.hasTopSong  = true;
    } else {
        s_snap.hasTopSong = false;
    }

    // 4. Construir Top Artistas de la Semana
    std::vector<SpotifyArtistStat> mergedArtists;
    for (const auto &a : s_ledgerArtists) {
        if (mergedArtists.size() >= 4) break;
        if (a.name.length() > 0) mergedArtists.push_back(a);
    }
    for (const auto &sa : s_shortTermArtists) {
        if (mergedArtists.size() >= 4) break;
        bool exists = false;
        for (const auto &m : mergedArtists) {
            if (m.name == sa.name) {
                exists = true;
                break;
            }
        }
        if (!exists && sa.name.length() > 0) mergedArtists.push_back(sa);
    }
    s_snap.weeklyArtists = mergedArtists;
}

static void loadWeeklyFromFlash() {
    if (!s_fsReady || !LittleFS.exists(SPOTIFY_WEEKLY_FILE)) return;
    File f = LittleFS.open(SPOTIFY_WEEKLY_FILE, "r");
    if (!f) return;

    PsramJsonDoc doc(8192);
    if (!deserializeJson(doc, f)) {
        s_weekKey         = String((const char *)(doc["week_key"] | ""));
        s_lastRecentIsoTs = String((const char *)(doc["last_recent_ts"] | ""));
        s_weeklyPlayedMs  = (uint32_t)(doc["played_ms"] | 0);

        s_ledgerTracks.clear();
        JsonArray tArr = doc["tracks"].as<JsonArray>();
        for (JsonObject o : tArr) {
            SpotifyTrackStat t;
            t.id          = String((const char *)(o["id"] | ""));
            t.uri         = String((const char *)(o["uri"] | ""));
            t.title       = String((const char *)(o["title"] | ""));
            t.artist      = String((const char *)(o["artist"] | ""));
            t.weeklyPlays = (uint16_t)(o["plays"] | 1);
            t.durationMs  = (uint32_t)(o["dur"] | 180000);
            if (t.title.length() > 0) s_ledgerTracks.push_back(t);
        }

        s_ledgerArtists.clear();
        JsonArray aArr = doc["artists"].as<JsonArray>();
        for (JsonObject o : aArr) {
            SpotifyArtistStat a;
            a.name        = String((const char *)(o["name"] | ""));
            a.weeklyPlays = (uint16_t)(o["plays"] | 1);
            if (a.name.length() > 0) s_ledgerArtists.push_back(a);
        }
        rebuildMergedWeeklySnapshotUnlocked();
    }
    f.close();
}

static void recordWeeklyPlayUnlocked(const String &id,
                                     const String &uri,
                                     const String &title,
                                     const String &artist,
                                     uint32_t durationMs) {
    if (title.length() == 0) return;

    // Verificar rotacion automatica de semana ISO (cada Lunes se estrena semana nueva)
    String humanLbl;
    String curWeek = currentIsoWeekKey(humanLbl);
    if (curWeek.length() > 0) {
        s_snap.weekLabel = humanLbl;
        if (s_weekKey.length() > 0 && s_weekKey != curWeek) {
            s_ledgerTracks.clear();
            s_ledgerArtists.clear();
            s_weeklyPlayedMs = 0;
        }
        s_weekKey = curWeek;
    }

    bool foundTrack = false;
    for (auto &t : s_ledgerTracks) {
        if ((id.length() > 0 && t.id == id) || (t.title == title && t.artist == artist)) {
            t.weeklyPlays++;
            if (uri.length() > 0) t.uri = uri;
            if (durationMs > 0) t.durationMs = durationMs;
            foundTrack = true;
            break;
        }
    }
    if (!foundTrack) {
        if (s_ledgerTracks.size() >= 24) {
            s_ledgerTracks.pop_back();
        }
        SpotifyTrackStat nt;
        nt.id          = id;
        nt.uri         = uri;
        nt.title       = title;
        nt.artist      = artist;
        nt.weeklyPlays = 1;
        nt.durationMs  = durationMs > 0 ? durationMs : 195000UL;
        s_ledgerTracks.push_back(nt);
    }

    if (artist.length() > 0) {
        bool foundArt = false;
        for (auto &a : s_ledgerArtists) {
            if (a.name == artist) {
                a.weeklyPlays++;
                foundArt = true;
                break;
            }
        }
        if (!foundArt) {
            if (s_ledgerArtists.size() >= 18) {
                s_ledgerArtists.pop_back();
            }
            SpotifyArtistStat na;
            na.name        = artist;
            na.weeklyPlays = 1;
            s_ledgerArtists.push_back(na);
        }
    }

    s_weeklyPlayedMs += (durationMs > 0 ? durationMs : 190000UL);
    s_saveWeekPending = true;
    rebuildMergedWeeklySnapshotUnlocked();
}

// ============================================================================
// Cliente HTTPS OAuth 2.0 + Spotify Web API (Solo Core 0)
// ============================================================================
static bool refreshAccessTokenCore0() {
    String clientId, refreshTok;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        clientId   = s_snap.clientId;
        refreshTok = s_refreshToken;
        xSemaphoreGive(s_spMutex);
    }
    if (clientId.length() < 10 || refreshTok.length() < 12) return false;

    WiFiClientSecure tls;
    tls.setInsecure();
    tls.setTimeout(6);

    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(5000);
    http.setTimeout(6000);

    if (!http.begin(tls, "https://accounts.spotify.com/api/token")) {
        return false;
    }
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");

    String body = "grant_type=refresh_token&refresh_token=" + spUrlEncode(refreshTok) +
                  "&client_id=" + spUrlEncode(clientId);

    int code = http.POST(body);
    if (code != 200) {
        Serial.printf("[Spotify] Error refresh token HTTP %d\n", code);
        http.end();
        return false;
    }

    PsramJsonDoc doc(2048);
    DeserializationError err = deserializeJson(doc, http.getStream());
    http.end();
    if (err) return false;

    String newAccess  = String((const char *)(doc["access_token"] | ""));
    String newRefresh = String((const char *)(doc["refresh_token"] | ""));
    int expiresIn     = doc["expires_in"] | 3600;
    if (newAccess.length() < 16) return false;

    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_accessToken      = newAccess;
        s_tokenExpiresAtMs = millis() + (uint32_t)max(300, expiresIn - 180) * 1000UL;
        if (newRefresh.length() >= 16 && newRefresh != s_refreshToken) {
            s_refreshToken    = newRefresh;
            s_saveAuthPending = true;
        }
        s_snap.linked = true;
        xSemaphoreGive(s_spMutex);
    }
    if (s_saveAuthPending) saveAuthToFlash();
    return true;
}

static bool ensureValidTokenCore0() {
    if (s_accessToken.length() >= 16 && (int32_t)(s_tokenExpiresAtMs - millis()) > 0) {
        return true;
    }
    return refreshAccessTokenCore0();
}

static int spotifyApiRequestCore0(const char *method,
                                  const String &endpoint,
                                  const String &jsonBody,
                                  PsramJsonDoc *outDoc,
                                  const JsonDocument *filterDoc = nullptr) {
    if (!ensureValidTokenCore0()) return -1;

    WiFiClientSecure tls;
    tls.setInsecure();
    tls.setTimeout(6);

    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(4500);
    http.setTimeout(5500);

    String url = endpoint.startsWith("https://")
                     ? endpoint
                     : (String("https://api.spotify.com/v1") + endpoint);

    if (!http.begin(tls, url)) return -2;
    http.addHeader("Authorization", "Bearer " + s_accessToken);

    int code = 0;
    if (strcmp(method, "GET") == 0) {
        code = http.GET();
    } else {
        if (jsonBody.length() > 0) {
            http.addHeader("Content-Type", "application/json");
            code = http.sendRequest(method, jsonBody);
        } else {
            // Evita HTTP 411 Length Required en proxies Envoy de Spotify
            http.addHeader("Content-Length", "0");
            code = http.sendRequest(method, "");
        }
    }

    if (code == 401) {
        http.end();
        s_accessToken = "";
        if (!refreshAccessTokenCore0()) return 401;
        return spotifyApiRequestCore0(method, endpoint, jsonBody, outDoc, filterDoc);
    }

    if (code >= 200 && code < 300 && code != 204 && outDoc != nullptr) {
        if (filterDoc != nullptr) {
            deserializeJson(*outDoc, http.getStream(), DeserializationOption::Filter(*filterDoc));
        } else {
            deserializeJson(*outDoc, http.getStream());
        }
    }

    http.end();
    return code;
}

// ----------------------------------------------------------------------------
// Descubrimiento de Telefono Movil (Spotify Connect Smartphone + Auriculares)
// ----------------------------------------------------------------------------
static void syncDevicesCore0() {
    StaticJsonDocument<256> filter;
    JsonObject fd = filter["devices"].createNestedObject();
    fd["id"]                = true;
    fd["name"]              = true;
    fd["type"]              = true;
    fd["is_active"]         = true;
    fd["volume_percent"]    = true;

    PsramJsonDoc doc(4096);
    int code = spotifyApiRequestCore0("GET", "/me/player/devices", "", &doc, &filter);
    if (code != 200) return;

    JsonArray devs = doc["devices"].as<JsonArray>();
    String foundPhoneId, foundPhoneName;
    String activeId, activeName, activeType;
    bool phoneVisible = false;

    for (JsonObject d : devs) {
        String id   = String((const char *)(d["id"] | ""));
        String name = backend_sanitize_text(String((const char *)(d["name"] | "")));
        String type = String((const char *)(d["type"] | ""));
        bool active = d["is_active"] | false;

        String lowType = type;
        lowType.toLowerCase();
        if (lowType == "smartphone" && id.length() > 0) {
            foundPhoneId   = id;
            foundPhoneName = name.length() > 0 ? name : String("Movil");
            phoneVisible   = true;
        }
        if (active) {
            activeId   = id;
            activeName = name;
            activeType = type;
        }
    }

    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
        s_snap.phoneAvailable = phoneVisible;
        if (foundPhoneId.length() > 0) {
            if (s_snap.phoneDeviceId != foundPhoneId || s_snap.phoneDeviceName != foundPhoneName) {
                s_snap.phoneDeviceId   = foundPhoneId;
                s_snap.phoneDeviceName = foundPhoneName;
                s_saveAuthPending      = true;
            }
        }
        if (activeId.length() > 0) {
            s_snap.activeDeviceId   = activeId;
            s_snap.activeDeviceName = activeName;
            s_snap.activeDeviceType = activeType;
            String lt = activeType;
            lt.toLowerCase();
            s_snap.playingOnPhone = (lt == "smartphone");
        }
        s_dirty = true;
        xSemaphoreGive(s_spMutex);
    }
}

// ----------------------------------------------------------------------------
// Polling del Reproductor Activo (/v1/me/player)
// ----------------------------------------------------------------------------
static void syncPlayerStateCore0() {
    StaticJsonDocument<512> filter;
    filter["is_playing"]               = true;
    filter["shuffle_state"]            = true;
    filter["repeat_state"]             = true;
    filter["progress_ms"]              = true;
    filter["device"]["id"]             = true;
    filter["device"]["name"]           = true;
    filter["device"]["type"]           = true;
    filter["device"]["volume_percent"] = true;
    filter["item"]["id"]               = true;
    filter["item"]["uri"]              = true;
    filter["item"]["name"]             = true;
    filter["item"]["duration_ms"]      = true;
    filter["item"]["album"]["name"]    = true;
    filter["item"]["artists"][0]["name"] = true;

    PsramJsonDoc doc(6144);
    int code = spotifyApiRequestCore0("GET", "/me/player", "", &doc, &filter);

    if (code == 204) {
        // Ningun reproductor activo en este instante
        if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
            if (s_snap.isPlaying) {
                s_snap.isPlaying = false;
                s_dirty          = true;
            }
            xSemaphoreGive(s_spMutex);
        }
        return;
    }
    if (code != 200) return;

    bool isPlaying     = doc["is_playing"] | false;
    bool shuffleOn     = doc["shuffle_state"] | false;
    String repStr      = String((const char *)(doc["repeat_state"] | "off"));
    uint8_t repMode    = (repStr == "track") ? 2 : ((repStr == "context") ? 1 : 0);
    uint32_t progMs    = (uint32_t)(doc["progress_ms"] | 0);

    String devId       = String((const char *)(doc["device"]["id"] | ""));
    String devName     = backend_sanitize_text(String((const char *)(doc["device"]["name"] | "")));
    String devType     = String((const char *)(doc["device"]["type"] | ""));
    int volPct         = doc["device"]["volume_percent"] | 70;

    String trkId       = String((const char *)(doc["item"]["id"] | ""));
    String trkUri      = String((const char *)(doc["item"]["uri"] | ""));
    String trkTitle    = backend_sanitize_text(String((const char *)(doc["item"]["name"] | "")));
    String trkAlbum    = backend_sanitize_text(String((const char *)(doc["item"]["album"]["name"] | "")));
    String trkArtist   = backend_sanitize_text(String((const char *)(doc["item"]["artists"][0]["name"] | "")));
    uint32_t durMs     = (uint32_t)(doc["item"]["duration_ms"] | 0);

    bool trackChanged  = false;
    String checkLikeId = "";

    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        trackChanged             = (trkId.length() > 0 && trkId != s_snap.trackId);
        s_snap.hasActiveTrack    = (trkTitle.length() > 0);
        s_snap.isPlaying         = isPlaying;
        s_snap.shuffleOn         = shuffleOn;
        s_snap.repeatMode        = repMode;
        s_snap.volumePct         = (uint8_t)constrain(volPct, 0, 100);
        s_snap.progressMs        = progMs;
        s_snap.durationMs        = durMs;
        s_snap.progressSyncedMs  = millis();

        if (trkTitle.length() > 0) {
            s_snap.trackId     = trkId;
            s_snap.trackUri    = trkUri;
            s_snap.trackTitle  = trkTitle;
            s_snap.trackArtist = trkArtist;
            s_snap.trackAlbum  = trkAlbum;
        }

        s_snap.activeDeviceId   = devId;
        s_snap.activeDeviceName = devName;
        s_snap.activeDeviceType = devType;

        String lowType = devType;
        lowType.toLowerCase();
        s_snap.playingOnPhone = (lowType == "smartphone");
        if (s_snap.playingOnPhone && devId.length() > 0) {
            s_snap.phoneAvailable = true;
            if (s_snap.phoneDeviceId != devId || s_snap.phoneDeviceName != devName) {
                s_snap.phoneDeviceId   = devId;
                s_snap.phoneDeviceName = devName;
                s_saveAuthPending      = true;
            }
        }

        // Contabilizar escucha real en el registro semanal tras >= 20 s de reproduccion
        if (isPlaying && trkId.length() > 0) {
            if (s_watchingTrackId != trkId) {
                s_watchingTrackId = trkId;
                s_watchStartMs    = millis();
            } else if (s_liveCountedId != trkId && (millis() - s_watchStartMs >= 20000UL)) {
                s_liveCountedId = trkId;
                recordWeeklyPlayUnlocked(trkId, trkUri, trkTitle, trkArtist, durMs);
            }
        }

        if (trackChanged) checkLikeId = trkId;
        s_dirty = true;
        xSemaphoreGive(s_spMutex);
    }

    if (checkLikeId.length() > 0) {
        PsramJsonDoc likeDoc(256);
        int lCode = spotifyApiRequestCore0("GET", "/me/tracks/contains?ids=" + checkLikeId, "", &likeDoc);
        if (lCode == 200 && likeDoc.is<JsonArray>() && likeDoc.size() > 0) {
            bool liked = likeDoc[0] | false;
            if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                s_snap.isLiked = liked;
                s_dirty        = true;
                xSemaphoreGive(s_spMutex);
            }
        }
    }
}

// ----------------------------------------------------------------------------
// Sincronizacion de Perfil, Top Semanal, Historial 7 Dias y Estilo Musical
// ----------------------------------------------------------------------------
static void syncWeeklyDashboardCore0() {
    // 1. Perfil de usuario (/v1/me) si aun no tenemos nombre
    if (s_snap.accountName.length() == 0) {
        StaticJsonDocument<128> meFilter;
        meFilter["display_name"] = true;
        PsramJsonDoc meDoc(1024);
        if (spotifyApiRequestCore0("GET", "/me", "", &meDoc, &meFilter) == 200) {
            String disp = backend_sanitize_text(String((const char *)(meDoc["display_name"] | "")));
            if (disp.length() > 0 && xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(60)) == pdTRUE) {
                s_snap.accountName = disp;
                s_saveAuthPending  = true;
                xSemaphoreGive(s_spMutex);
            }
        }
    }

    // 2. Historial reciente (/v1/me/player/recently-played?limit=40) para sembrar la semana actual
    {
        // Calcular umbral ISO-8601 de hace 7 dias ("YYYY-MM-DD")
        String minIsoDate = "";
        time_t nowEpoch = time(nullptr);
        if (nowEpoch > 1700000000L) {
            time_t weekAgo = nowEpoch - 7L * 86400L;
            struct tm wTm;
            gmtime_r(&weekAgo, &wTm);
            char dBuf[24];
            strftime(dBuf, sizeof(dBuf), "%Y-%m-%dT%H:%M:%S", &wTm);
            minIsoDate = String(dBuf);
        }

        StaticJsonDocument<384> recFilter;
        JsonObject ri = recFilter["items"].createNestedObject();
        ri["played_at"]                      = true;
        ri["track"]["id"]                    = true;
        ri["track"]["uri"]                   = true;
        ri["track"]["name"]                  = true;
        ri["track"]["duration_ms"]           = true;
        ri["track"]["artists"][0]["name"]    = true;

        PsramJsonDoc recDoc(16384);
        if (spotifyApiRequestCore0("GET", "/me/player/recently-played?limit=40", "", &recDoc, &recFilter) == 200) {
            JsonArray items = recDoc["items"].as<JsonArray>();
            String prevNewestTs;
            if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
                prevNewestTs = s_lastRecentIsoTs;
                xSemaphoreGive(s_spMutex);
            }

            String maxSeenTs = prevNewestTs;
            // Recorrer de mas antiguo a mas reciente para mantener orden cronologico
            for (int idx = (int)items.size() - 1; idx >= 0; --idx) {
                JsonObject it = items[idx];
                String playedAt = String((const char *)(it["played_at"] | ""));
                if (playedAt.length() == 0) continue;
                if (minIsoDate.length() > 0 && playedAt < minIsoDate) continue;
                if (prevNewestTs.length() > 0 && playedAt <= prevNewestTs) continue;

                String id    = String((const char *)(it["track"]["id"] | ""));
                String uri   = String((const char *)(it["track"]["uri"] | ""));
                String title = backend_sanitize_text(String((const char *)(it["track"]["name"] | "")));
                String art   = backend_sanitize_text(String((const char *)(it["track"]["artists"][0]["name"] | "")));
                uint32_t dur = (uint32_t)(it["track"]["duration_ms"] | 190000);

                if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
                    recordWeeklyPlayUnlocked(id, uri, title, art, dur);
                    if (playedAt > maxSeenTs) maxSeenTs = playedAt;
                    s_lastRecentIsoTs = maxSeenTs;
                    xSemaphoreGive(s_spMutex);
                }
            }
        }
    }

    // 3. Top Canciones Recientes (/v1/me/top/tracks?time_range=short_term&limit=6)
    {
        StaticJsonDocument<320> topFilter;
        JsonObject ti = topFilter["items"].createNestedObject();
        ti["id"]                 = true;
        ti["uri"]                = true;
        ti["name"]               = true;
        ti["duration_ms"]        = true;
        ti["artists"][0]["name"] = true;

        PsramJsonDoc topDoc(8192);
        if (spotifyApiRequestCore0("GET", "/me/top/tracks?time_range=short_term&limit=6", "", &topDoc, &topFilter) == 200) {
            std::vector<SpotifyTrackStat> stList;
            JsonArray arr = topDoc["items"].as<JsonArray>();
            for (JsonObject o : arr) {
                SpotifyTrackStat t;
                t.id          = String((const char *)(o["id"] | ""));
                t.uri         = String((const char *)(o["uri"] | ""));
                t.title       = backend_sanitize_text(String((const char *)(o["name"] | "")));
                t.artist      = backend_sanitize_text(String((const char *)(o["artists"][0]["name"] | "")));
                t.durationMs  = (uint32_t)(o["duration_ms"] | 195000);
                t.weeklyPlays = 0; // 0 indica ranking short_term cuando no hay conteo exacto aun
                if (t.title.length() > 0) stList.push_back(t);
            }
            if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
                s_shortTermTracks = stList;
                rebuildMergedWeeklySnapshotUnlocked();
                xSemaphoreGive(s_spMutex);
            }
        }
    }

    // 4. Top Artistas + ADN de Estilo Musical (/v1/me/top/artists?time_range=short_term&limit=12)
    {
        struct GenreScore {
            String name;
            int    weight;
        };
        std::vector<GenreScore> genreTallies;
        std::vector<SpotifyArtistStat> stArtists;

        auto fetchArtistsRange = [&](const char *range, bool collectArtists) {
            StaticJsonDocument<256> artFilter;
            JsonObject ai = artFilter["items"].createNestedObject();
            ai["name"]   = true;
            ai["genres"] = true;

            PsramJsonDoc artDoc(12288);
            String ep = String("/me/top/artists?time_range=") + range + "&limit=12";
            if (spotifyApiRequestCore0("GET", ep, "", &artDoc, &artFilter) != 200) return;

            JsonArray arr = artDoc["items"].as<JsonArray>();
            int rankIdx = 0;
            for (JsonObject o : arr) {
                String aName = backend_sanitize_text(String((const char *)(o["name"] | "")));
                if (collectArtists && aName.length() > 0 && stArtists.size() < 5) {
                    SpotifyArtistStat as;
                    as.name        = aName;
                    as.weeklyPlays = 0;
                    stArtists.push_back(as);
                }

                int weight = max(2, 14 - rankIdx);
                JsonArray gens = o["genres"].as<JsonArray>();
                for (JsonVariant gv : gens) {
                    String pretty = prettifyGenreName(String((const char *)(gv | "")));
                    if (pretty.length() == 0) continue;
                    bool merged = false;
                    for (auto &gs : genreTallies) {
                        if (gs.name.equalsIgnoreCase(pretty)) {
                            gs.weight += weight;
                            merged = true;
                            break;
                        }
                    }
                    if (!merged) {
                        genreTallies.push_back({pretty, weight});
                    }
                }
                rankIdx++;
            }
        };

        fetchArtistsRange("short_term", true);
        if (genreTallies.size() < 3) {
            fetchArtistsRange("medium_term", stArtists.empty());
        }

        std::sort(genreTallies.begin(), genreTallies.end(),
                  [](const GenreScore &a, const GenreScore &b) { return a.weight > b.weight; });

        std::vector<SpotifyGenreStat> topFour;
        int sumTop = 0;
        for (size_t i = 0; i < genreTallies.size() && i < 4; ++i) {
            sumTop += genreTallies[i].weight;
        }
        if (sumTop > 0) {
            for (size_t i = 0; i < genreTallies.size() && i < 4; ++i) {
                SpotifyGenreStat gs;
                gs.name     = genreTallies[i].name;
                gs.sharePct = (uint8_t)max(5, (genreTallies[i].weight * 100 + sumTop / 2) / sumTop);
                topFour.push_back(gs);
            }
        }

        String humanWeek;
        currentIsoWeekKey(humanWeek);
        String syncStamp = backend_now_timestamp(false);

        if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_shortTermArtists    = stArtists;
            s_snap.topGenres      = topFour;
            s_snap.musicalMoodTag = inferMusicalMoodTag(topFour);
            s_snap.weekLabel      = humanWeek;
            s_snap.lastSyncTime   = syncStamp;
            rebuildMergedWeeklySnapshotUnlocked();
            s_dirty = true;
            xSemaphoreGive(s_spMutex);
        }
    }

    if (s_saveAuthPending) saveAuthToFlash();
    if (s_saveWeekPending) saveWeeklyToFlash();
}

// ----------------------------------------------------------------------------
// Ejecucion de Comandos Interactivos en Core 0 (Destino: Smartphone + Cascos)
// ----------------------------------------------------------------------------
static void executeCommandCore0(const PendingSpotifyCmd &cmd) {
    switch (cmd.type) {
        case SpotifyCmdType::START_PKCE_PAIRING: {
            spotify_client_begin_pkce_auth_url();
            spotify_client_request_tg_auth_prompt();
            break;
        }

        case SpotifyCmdType::UNLINK_ACCOUNT: {
            spotify_client_unlink();
            break;
        }

        case SpotifyCmdType::FORCE_REFRESH_STATS: {
            syncDevicesCore0();
            syncPlayerStateCore0();
            syncWeeklyDashboardCore0();
            break;
        }

        case SpotifyCmdType::TRANSFER_TO_PHONE: {
            syncDevicesCore0();
            String phoneId;
            if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                phoneId = s_snap.phoneDeviceId;
                xSemaphoreGive(s_spMutex);
            }
            if (phoneId.length() > 0) {
                String body = "{\"device_ids\":[\"" + phoneId + "\"],\"play\":true}";
                int code = spotifyApiRequestCore0("PUT", "/me/player", body, nullptr);
                if (code >= 200 && code < 300) {
                    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                        s_snap.playingOnPhone = true;
                        s_snap.isPlaying      = true;
                        s_snap.statusMsg      = "";
                        s_dirty               = true;
                        xSemaphoreGive(s_spMutex);
                    }
                }
            } else {
                if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                    s_snap.statusMsg = "OPEN_PHONE_APP";
                    s_dirty          = true;
                    xSemaphoreGive(s_spMutex);
                }
            }
            s_lastPlayerPollMs = 0;
            break;
        }

        case SpotifyCmdType::PLAY_PAUSE: {
            bool currentlyPlaying = false;
            String activeDev, phoneId;
            if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                currentlyPlaying = s_snap.isPlaying;
                activeDev        = s_snap.activeDeviceId;
                phoneId          = s_snap.phoneDeviceId;
                xSemaphoreGive(s_spMutex);
            }

            if (currentlyPlaying) {
                spotifyApiRequestCore0("PUT", "/me/player/pause", "", nullptr);
                if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                    s_snap.isPlaying = false;
                    s_dirty          = true;
                    xSemaphoreGive(s_spMutex);
                }
            } else {
                if (activeDev.length() == 0) {
                    syncDevicesCore0();
                    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                        phoneId = s_snap.phoneDeviceId;
                        xSemaphoreGive(s_spMutex);
                    }
                }
                String ep = "/me/player/play";
                if (activeDev.length() == 0 && phoneId.length() > 0) {
                    ep += "?device_id=" + spUrlEncode(phoneId);
                }
                int code = spotifyApiRequestCore0("PUT", ep, "", nullptr);
                if (code == 404) {
                    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                        s_snap.statusMsg = "OPEN_PHONE_APP";
                        s_dirty          = true;
                        xSemaphoreGive(s_spMutex);
                    }
                } else if (code >= 200 && code < 300) {
                    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                        s_snap.isPlaying = true;
                        s_snap.statusMsg = "";
                        s_dirty          = true;
                        xSemaphoreGive(s_spMutex);
                    }
                }
            }
            s_lastPlayerPollMs = millis() - 2800UL; // Refrescar pista en ~700 ms
            break;
        }

        case SpotifyCmdType::NEXT_TRACK: {
            spotifyApiRequestCore0("POST", "/me/player/next", "", nullptr);
            s_lastPlayerPollMs = millis() - 2900UL;
            break;
        }

        case SpotifyCmdType::PREV_TRACK: {
            spotifyApiRequestCore0("POST", "/me/player/previous", "", nullptr);
            s_lastPlayerPollMs = millis() - 2900UL;
            break;
        }

        case SpotifyCmdType::TOGGLE_SHUFFLE: {
            bool nextShuf = true;
            if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                nextShuf         = !s_snap.shuffleOn;
                s_snap.shuffleOn = nextShuf;
                s_dirty          = true;
                xSemaphoreGive(s_spMutex);
            }
            spotifyApiRequestCore0("PUT",
                                   String("/me/player/shuffle?state=") + (nextShuf ? "true" : "false"),
                                   "", nullptr);
            break;
        }

        case SpotifyCmdType::CYCLE_REPEAT: {
            uint8_t nextRep = 0;
            if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                nextRep           = (s_snap.repeatMode + 1) % 3;
                s_snap.repeatMode = nextRep;
                s_dirty           = true;
                xSemaphoreGive(s_spMutex);
            }
            const char *rState = (nextRep == 2) ? "track" : ((nextRep == 1) ? "context" : "off");
            spotifyApiRequestCore0("PUT", String("/me/player/repeat?state=") + rState, "", nullptr);
            break;
        }

        case SpotifyCmdType::TOGGLE_LIKE: {
            String tid;
            bool wasLiked = false;
            if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                tid      = s_snap.trackId;
                wasLiked = s_snap.isLiked;
                if (tid.length() > 0) {
                    s_snap.isLiked = !wasLiked;
                    s_dirty        = true;
                }
                xSemaphoreGive(s_spMutex);
            }
            if (tid.length() > 0) {
                spotifyApiRequestCore0(wasLiked ? "DELETE" : "PUT",
                                       "/me/tracks?ids=" + spUrlEncode(tid),
                                       "", nullptr);
            }
            break;
        }

        case SpotifyCmdType::SET_VOLUME: {
            int vol = constrain((int)cmd.iArg, 0, 100);
            if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                s_snap.volumePct = (uint8_t)vol;
                s_dirty          = true;
                xSemaphoreGive(s_spMutex);
            }
            spotifyApiRequestCore0("PUT",
                                   "/me/player/volume?volume_percent=" + String(vol),
                                   "", nullptr);
            break;
        }

        case SpotifyCmdType::SEEK_POSITION_MS: {
            uint32_t pos = (uint32_t)max((int32_t)0, cmd.iArg);
            spotifyApiRequestCore0("PUT",
                                   "/me/player/seek?position_ms=" + String(pos),
                                   "", nullptr);
            s_lastPlayerPollMs = millis() - 2800UL;
            break;
        }

        case SpotifyCmdType::PLAY_TRACK_URI: {
            if (cmd.sArg.length() < 10) break;
            String activeDev, phoneId;
            if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                activeDev = s_snap.activeDeviceId;
                phoneId   = s_snap.phoneDeviceId;
                xSemaphoreGive(s_spMutex);
            }
            if (activeDev.length() == 0) {
                syncDevicesCore0();
                if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                    phoneId = s_snap.phoneDeviceId;
                    xSemaphoreGive(s_spMutex);
                }
            }
            String ep = "/me/player/play";
            // Priorizar siempre el telefono movil si esta disponible
            if (phoneId.length() > 0) {
                ep += "?device_id=" + spUrlEncode(phoneId);
            }
            String body = "{\"uris\":[\"" + cmd.sArg + "\"]}";
            int code = spotifyApiRequestCore0("PUT", ep, body, nullptr);
            if (code == 404) {
                if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                    s_snap.statusMsg = "OPEN_PHONE_APP";
                    s_dirty          = true;
                    xSemaphoreGive(s_spMutex);
                }
            } else if (code >= 200 && code < 300) {
                if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                    s_snap.isPlaying = true;
                    s_snap.statusMsg = "";
                    s_dirty          = true;
                    xSemaphoreGive(s_spMutex);
                }
            }
            s_lastPlayerPollMs = millis() - 2900UL;
            break;
        }

        default:
            break;
    }
}

// ============================================================================
// API Publica (Thread-Safe entre Core 0 y Core 1)
// ============================================================================
void spotify_client_init(bool fsMounted) {
    s_spMutex = xSemaphoreCreateMutex();
    s_fsReady = fsMounted;

    loadAuthFromFlash();
    loadWeeklyFromFlash();
    if (s_saveAuthPending) saveAuthToFlash();
    s_dirty = true;
}

void spotify_client_tick_core0(bool wifiConnected, bool spotifyTabVisible) {
    if (!s_spMutex) return;

    if (s_saveAuthPending) saveAuthToFlash();
    if (s_saveWeekPending) saveWeeklyToFlash();

    if (!wifiConnected) return;

    // 1. Drenar todos los comandos interactivos pendientes inmediatamente
    for (;;) {
        PendingSpotifyCmd nextCmd;
        bool hasCmd = false;
        if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
            if (s_cmdHead != s_cmdTail) {
                nextCmd   = s_cmdQueue[s_cmdTail];
                s_cmdTail = (s_cmdTail + 1) % CMD_QUEUE_CAP;
                hasCmd    = true;
            }
            xSemaphoreGive(s_spMutex);
        }
        if (!hasCmd) break;
        executeCommandCore0(nextCmd);
    }

    bool linked    = false;
    bool isPlaying = false;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        linked    = s_snap.linked;
        isPlaying = s_snap.isPlaying;
        xSemaphoreGive(s_spMutex);
    }
    if (!linked) return;

    const uint32_t now = millis();

    // 2. Sincronizacion inicial completa tras conectar WiFi o vincular cuenta
    if (!s_initialSyncDone) {
        s_initialSyncDone  = true;
        s_lastDevicePollMs = now;
        s_lastPlayerPollMs = now;
        s_lastStatsPollMs  = now;
        syncDevicesCore0();
        syncPlayerStateCore0();
        syncWeeklyDashboardCore0();
        return;
    }

    // 3. Polling adaptativo del reproductor (3.5s en pestana Spotify o reproduciendo; 10s en reposo)
    const uint32_t playerPeriod = (spotifyTabVisible || isPlaying) ? 3500UL : 10000UL;
    if (now - s_lastPlayerPollMs >= playerPeriod) {
        s_lastPlayerPollMs = now;
        syncPlayerStateCore0();
    }

    // 4. Polling de dispositivos Spotify Connect (detectar movil disponible) cada 25 s
    if (spotifyTabVisible && (now - s_lastDevicePollMs >= 25000UL)) {
        s_lastDevicePollMs = now;
        syncDevicesCore0();
    }

    // 5. Actualizacion de estadisticas semanales y generos cada 15 min
    if (now - s_lastStatsPollMs >= 900000UL) {
        s_lastStatsPollMs = now;
        syncWeeklyDashboardCore0();
    }
}

void spotify_client_get_snapshot(SpotifySnapshot &outSnap) {
    if (!s_spMutex) return;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
        outSnap = s_snap;
        xSemaphoreGive(s_spMutex);
    }
}

bool spotify_client_consume_dirty() {
    if (!s_spMutex) return false;
    bool d = false;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        d       = s_dirty;
        s_dirty = false;
        xSemaphoreGive(s_spMutex);
    }
    return d;
}

bool spotify_client_is_linked() {
    if (!s_spMutex) return false;
    bool lnk = false;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(40)) == pdTRUE) {
        lnk = s_snap.linked;
        xSemaphoreGive(s_spMutex);
    }
    return lnk;
}

bool spotify_client_set_client_id(const String &clientId) {
    String clean = clientId;
    clean.trim();
    if (clean.length() < 16 || clean.length() > 64) return false;

    String verifier = generatePkceVerifier();
    String url      = buildAuthorizeUrl(clean, verifier);

    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_snap.clientId      = clean;
        s_snap.hasClientId   = true;
        s_pendingVerifier    = verifier;
        s_snap.authUrl       = url;
        s_snap.authInProgress= true;
        s_saveAuthPending    = true;
        s_dirty              = true;
        xSemaphoreGive(s_spMutex);
    }
    saveAuthToFlash();
    return true;
}

String spotify_client_begin_pkce_auth_url() {
    String cid;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
        cid = s_snap.clientId;
        xSemaphoreGive(s_spMutex);
    }
    if (cid.length() < 10) return "";

    String verifier = generatePkceVerifier();
    String url      = buildAuthorizeUrl(cid, verifier);

    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
        s_pendingVerifier     = verifier;
        s_snap.authUrl        = url;
        s_snap.authInProgress = true;
        s_saveAuthPending     = true;
        s_dirty               = true;
        xSemaphoreGive(s_spMutex);
    }
    saveAuthToFlash();
    return url;
}

bool spotify_client_exchange_pkce_code(const String &urlOrCode, String &outMessage) {
    String code = extractCodeFromInput(urlOrCode);
    if (code.length() < 16) {
        outMessage = "No se encontro un codigo 'code=' valido en el enlace.";
        return false;
    }

    String cid, verifier;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
        cid      = s_snap.clientId;
        verifier = s_pendingVerifier;
        xSemaphoreGive(s_spMutex);
    }
    if (cid.length() < 10 || verifier.length() < 32) {
        outMessage = "Falta Client ID o sesion PKCE activa. Pulsa Vincular Spotify primero.";
        return false;
    }

    WiFiClientSecure tls;
    tls.setInsecure();
    tls.setTimeout(7);

    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(5000);
    http.setTimeout(7000);

    if (!http.begin(tls, "https://accounts.spotify.com/api/token")) {
        outMessage = "Error de red al conectar con accounts.spotify.com.";
        return false;
    }
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");

    String body = "client_id=" + spUrlEncode(cid) +
                  "&grant_type=authorization_code" +
                  "&code=" + spUrlEncode(code) +
                  "&redirect_uri=" + spUrlEncode(String(SPOTIFY_REDIRECT_URI)) +
                  "&code_verifier=" + spUrlEncode(verifier);

    int httpCode = http.POST(body);
    PsramJsonDoc doc(2048);
    deserializeJson(doc, http.getStream());
    http.end();

    if (httpCode != 200) {
        String errDesc = String((const char *)(doc["error_description"] | doc["error"] | "HTTP error"));
        outMessage = "Spotify rechazo el codigo (" + String(httpCode) + "): " + errDesc;
        return false;
    }

    String accTok = String((const char *)(doc["access_token"] | ""));
    String refTok = String((const char *)(doc["refresh_token"] | ""));
    int expIn     = doc["expires_in"] | 3600;

    if (accTok.length() < 16 || refTok.length() < 16) {
        outMessage = "Respuesta incompleta de Spotify OAuth.";
        return false;
    }

    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_accessToken         = accTok;
        s_refreshToken        = refTok;
        s_tokenExpiresAtMs    = millis() + (uint32_t)max(300, expIn - 180) * 1000UL;
        s_snap.linked         = true;
        s_snap.authInProgress = false;
        s_snap.statusMsg      = "";
        s_initialSyncDone     = false; // Dispara carga inmediata del dashboard semanal
        s_saveAuthPending     = true;
        s_dirty               = true;
        xSemaphoreGive(s_spMutex);
    }

    saveAuthToFlash();
    syncDevicesCore0();
    syncPlayerStateCore0();
    syncWeeklyDashboardCore0();

    outMessage = s_snap.accountName.length() > 0 ? s_snap.accountName : String("Spotify");
    return true;
}

void spotify_client_unlink() {
    if (!s_spMutex) return;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_accessToken         = "";
        s_refreshToken        = "";
        s_snap.linked         = false;
        s_snap.hasActiveTrack = false;
        s_snap.isPlaying      = false;
        s_snap.accountName    = "";
        s_pendingVerifier     = generatePkceVerifier();
        s_snap.authUrl        = buildAuthorizeUrl(s_snap.clientId, s_pendingVerifier);
        s_initialSyncDone     = false;
        s_saveAuthPending     = true;
        s_dirty               = true;
        xSemaphoreGive(s_spMutex);
    }
    saveAuthToFlash();
}

void spotify_client_enqueue_cmd(SpotifyCmdType type, int32_t intArg, const String &strArg) {
    if (!s_spMutex || type == SpotifyCmdType::NONE) return;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(40)) == pdTRUE) {
        size_t nextHead = (s_cmdHead + 1) % CMD_QUEUE_CAP;
        if (nextHead == s_cmdTail) {
            s_cmdTail = (s_cmdTail + 1) % CMD_QUEUE_CAP;
        }
        s_cmdQueue[s_cmdHead].type = type;
        s_cmdQueue[s_cmdHead].iArg = intArg;
        s_cmdQueue[s_cmdHead].sArg = strArg;
        s_cmdHead                  = nextHead;
        xSemaphoreGive(s_spMutex);
    }
    backend_notify_core0();
}

void spotify_client_set_last_telegram_chat(const String &chatId) {
    if (!s_spMutex || chatId.length() == 0) return;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(30)) == pdTRUE) {
        if (s_lastTgChatId != chatId) {
            s_lastTgChatId    = chatId;
            s_saveAuthPending = true;
        }
        xSemaphoreGive(s_spMutex);
    }
}

String spotify_client_get_last_telegram_chat() {
    if (!s_spMutex) return "";
    String out;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(30)) == pdTRUE) {
        out = s_lastTgChatId;
        xSemaphoreGive(s_spMutex);
    }
    return out;
}

bool spotify_client_consume_tg_auth_prompt_req() {
    if (!s_spMutex) return false;
    bool req = false;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        req         = s_tgPairReq;
        s_tgPairReq = false;
        xSemaphoreGive(s_spMutex);
    }
    return req;
}

void spotify_client_request_tg_auth_prompt() {
    if (!s_spMutex) return;
    if (xSemaphoreTake(s_spMutex, pdMS_TO_TICKS(30)) == pdTRUE) {
        s_tgPairReq = true;
        xSemaphoreGive(s_spMutex);
    }
    backend_notify_core0();
}
