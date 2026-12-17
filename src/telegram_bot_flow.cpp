#include "telegram_bot_flow.h"
#include "backend_sync.h"
#include "spotify_client.h"
#include "config.h"

#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <esp_heap_caps.h>

// ============================================================================
// Maquina de Estados Conversacional del Bot de Telegram (Core 0)
// ============================================================================
enum class BotConvStep : uint8_t {
    IDLE = 0,
    WAIT_BOOK_TITLE,
    WAIT_BOOK_FORMAT,
    WAIT_BOOK_CONFIRM,
    WAIT_BOOK_CUSTOM_PAGES,
    WAIT_QUOTE_TEXT,
    WAIT_LETTER_TEXT,
    WAIT_SPOTIFY_CLIENT_ID,
    WAIT_SPOTIFY_AUTH_CODE
};

struct PendingBookDraft {
    String     queryTitle;
    String     resolvedTitle;
    String     author;
    BookFormat format        = BookFormat::FISICO;
    uint16_t   basePrintPgs  = 0;
    uint16_t   formatPages   = 0;
    uint16_t   estMinutes    = 0;
    bool       makeActive    = true;
    bool       foundOnline   = false;
};

static BotConvStep      s_step = BotConvStep::IDLE;
static PendingBookDraft s_draft;

// ============================================================================
// Utilidades HTML-Safe, Formato, Duracion y URL Encoding
// ============================================================================
static String htmlEsc(const String &s) {
    String out;
    out.reserve(s.length() + 8);
    for (size_t i = 0; i < s.length(); ++i) {
        char c = s[i];
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += c;
    }
    return out;
}

static String urlEncode(const String &str) {
    String encoded;
    encoded.reserve(str.length() * 2);
    const char *hex = "0123456789ABCDEF";
    for (size_t i = 0; i < str.length(); ++i) {
        uint8_t c = (uint8_t)str[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            encoded += (char)c;
        } else if (c == ' ') {
            encoded += '+';
        } else {
            encoded += '%';
            encoded += hex[(c >> 4) & 0x0F];
            encoded += hex[c & 0x0F];
        }
    }
    return encoded;
}

static const char *formatNameLocalized(BookFormat fmt, AppLang lang) {
    if (lang == AppLang::IT) {
        switch (fmt) {
            case BookFormat::EBOOK:  return "eBook";
            case BookFormat::PDF:    return "PDF";
            case BookFormat::FISICO:
            default:                 return "Cartaceo";
        }
    }
    if (lang == AppLang::EN) {
        switch (fmt) {
            case BookFormat::EBOOK:  return "eBook";
            case BookFormat::PDF:    return "PDF";
            case BookFormat::FISICO:
            default:                 return "Print (Physical)";
        }
    }
    switch (fmt) {
        case BookFormat::EBOOK:  return "eBook";
        case BookFormat::PDF:    return "PDF";
        case BookFormat::FISICO:
        default:                 return "Fisico (Papel)";
    }
}

static String formatDurationLocalized(uint16_t totalMinutes, AppLang lang) {
    uint16_t h = totalMinutes / 60U;
    uint16_t m = totalMinutes % 60U;
    if (h == 0) {
        return String(m) + " min";
    }
    if (lang == AppLang::EN) {
        return String(h) + "h " + String(m) + "m";
    }
    return String(h) + " h " + String(m) + " min";
}

static void computeFormatMetricsFromPrintPages(uint16_t printPages,
                                               BookFormat fmt,
                                               uint16_t &outFormatPages,
                                               uint16_t &outEstMinutes) {
    if (printPages == 0) printPages = 250;
    switch (fmt) {
        case BookFormat::EBOOK:
            outFormatPages = printPages;
            outEstMinutes  = (uint16_t)max(15, (int)(printPages * 1.02f + 0.5f));
            break;
        case BookFormat::PDF:
            outFormatPages = (uint16_t)max(10, (int)(printPages * 0.68f + 0.5f));
            outEstMinutes  = (uint16_t)max(15, (int)(printPages * 1.28f + 0.5f));
            break;
        case BookFormat::FISICO:
        default:
            outFormatPages = printPages;
            outEstMinutes  = (uint16_t)max(15, (int)(printPages * 1.15f + 0.5f));
            break;
    }
}

// ============================================================================
// Consulta en Vivo al Repositorio Publico Open Library (HTTPS sin API Key)
// ============================================================================
static bool lookupBookOnOpenLibrary(const String &query,
                                    String &outTitle,
                                    String &outAuthor,
                                    uint16_t &outMedianPages) {
    outTitle       = query;
    outAuthor      = "";
    outMedianPages = 0;

    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(6);

    HTTPClient http;
    String url = "https://openlibrary.org/search.json?q=" + urlEncode(query) +
                 "&fields=title,author_name,number_of_pages_median&limit=6";

    Serial.printf("[OpenLibrary] GET %s\n", url.c_str());
    http.setConnectTimeout(5000);
    http.setTimeout(6000);
    http.setUserAgent("eJournal-JC4827W543/1.0");

    if (!http.begin(client, url)) {
        Serial.println("[OpenLibrary] Fallo al iniciar HTTPClient");
        return false;
    }

    int code = http.GET();
    if (code != 200) {
        Serial.printf("[OpenLibrary] HTTP code: %d\n", code);
        http.end();
        return false;
    }

    String payload = http.getString();
    http.end();

    DynamicJsonDocument doc(6144);
    DeserializationError err = deserializeJson(doc, payload);
    if (err) {
        Serial.printf("[OpenLibrary] JSON error: %s\n", err.c_str());
        return false;
    }

    JsonArray docs = doc["docs"].as<JsonArray>();
    if (docs.isNull() || docs.size() == 0) {
        return false;
    }

    JsonObject chosen;
    for (JsonObject d : docs) {
        int pgs = d["number_of_pages_median"] | 0;
        if (pgs >= 15 && pgs <= 1800) {
            chosen = d;
            outMedianPages = (uint16_t)pgs;
            break;
        }
    }
    if (outMedianPages == 0) {
        for (JsonObject d : docs) {
            int pgs = d["number_of_pages_median"] | 0;
            if (pgs > 0 && pgs <= 10000) {
                chosen = d;
                outMedianPages = (uint16_t)pgs;
                break;
            }
        }
    }

    if (outMedianPages == 0) {
        JsonObject first = docs[0];
        String t = backend_sanitize_text(String((const char *)(first["title"] | "")));
        if (t.length() > 0) outTitle = t;
        JsonArray auths = first["author_name"].as<JsonArray>();
        if (!auths.isNull() && auths.size() > 0) {
            outAuthor = backend_sanitize_text(String((const char *)(auths[0] | "")));
        }
        return false;
    }

    String cleanT = backend_sanitize_text(String((const char *)(chosen["title"] | "")));
    if (cleanT.length() > 0) outTitle = cleanT;

    JsonArray auths = chosen["author_name"].as<JsonArray>();
    if (!auths.isNull() && auths.size() > 0) {
        outAuthor = backend_sanitize_text(String((const char *)(auths[0] | "")));
    }

    Serial.printf("[OpenLibrary] Encontrado: '%s' (%s) -> %u pags base\n",
                  outTitle.c_str(), outAuthor.c_str(), (unsigned)outMedianPages);
    return true;
}

// ============================================================================
// Teclados Inline y Pantallas del Bot en ES / IT / EN (Modo HTML seguro)
// ============================================================================
static void sendLanguageSelector(UniversalTelegramBot &bot, const String &chatId) {
    String msg = "✨ <b>eJournal Bullet Bot</b>\n\n"
                 "🇪🇸 Elige tu idioma para empezar:\n"
                 "🇮🇹 Scegli la tua lingua per iniziare:\n"
                 "🇬🇧 Choose your language to begin:";

    String kb = "["
                "[{\"text\":\"🇪🇸 Espanol\",\"callback_data\":\"lang:es\"},"
                "{\"text\":\"🇮🇹 Italiano\",\"callback_data\":\"lang:it\"},"
                "{\"text\":\"🇬🇧 English\",\"callback_data\":\"lang:en\"}]"
                "]";

    bot.sendMessageWithInlineKeyboard(chatId, msg, "HTML", kb);
}

static void sendMainMenu(UniversalTelegramBot &bot, const String &chatId, AppLang lang, const String &prefixHtml = "") {
    String header;
    String kb;

    if (lang == AppLang::IT) {
        header = (prefixHtml.length() > 0 ? prefixHtml + "\n\n" : "") +
                 "📖 <b>Diario di Lettura eJournal</b>\nCosa desideri fare?";
        kb = "["
             "[{\"text\":\"📚 Leggi nuovo libro\",\"callback_data\":\"menu:book_now\"},"
             "{\"text\":\"📌 Aggiungi a TBR\",\"callback_data\":\"menu:book_tbr\"}],"
             "[{\"text\":\"✨ Salva citazione\",\"callback_data\":\"menu:quote\"},"
             "{\"text\":\"💌 Lettera segreta\",\"callback_data\":\"menu:letter\"}],"
             "[{\"text\":\"🎵 Spotify Connect\",\"callback_data\":\"menu:spotify\"},"
             "{\"text\":\"📊 Stato diario\",\"callback_data\":\"menu:status\"}],"
             "[{\"text\":\"🌐 Lingua\",\"callback_data\":\"menu:lang\"}]"
             "]";
    } else if (lang == AppLang::EN) {
        header = (prefixHtml.length() > 0 ? prefixHtml + "\n\n" : "") +
                 "📖 <b>eJournal Reading Companion</b>\nWhat would you like to do?";
        kb = "["
             "[{\"text\":\"📚 Read new book\",\"callback_data\":\"menu:book_now\"},"
             "{\"text\":\"📌 Add to TBR\",\"callback_data\":\"menu:book_tbr\"}],"
             "[{\"text\":\"✨ Save a quote\",\"callback_data\":\"menu:quote\"},"
             "{\"text\":\"💌 Secret letter\",\"callback_data\":\"menu:letter\"}],"
             "[{\"text\":\"🎵 Spotify Connect\",\"callback_data\":\"menu:spotify\"},"
             "{\"text\":\"📊 Journal status\",\"callback_data\":\"menu:status\"}],"
             "[{\"text\":\"🌐 Language\",\"callback_data\":\"menu:lang\"}]"
             "]";
    } else {
        header = (prefixHtml.length() > 0 ? prefixHtml + "\n\n" : "") +
                 "📖 <b>Tu Diario de Lectura eJournal</b>\n¿Qué te apetece hacer?";
        kb = "["
             "[{\"text\":\"📚 Leer nuevo libro\",\"callback_data\":\"menu:book_now\"},"
             "{\"text\":\"📌 Guardar en TBR\",\"callback_data\":\"menu:book_tbr\"}],"
             "[{\"text\":\"✨ Guardar cita\",\"callback_data\":\"menu:quote\"},"
             "{\"text\":\"💌 Carta secreta\",\"callback_data\":\"menu:letter\"}],"
             "[{\"text\":\"🎵 Spotify Connect\",\"callback_data\":\"menu:spotify\"},"
             "{\"text\":\"📊 Estado\",\"callback_data\":\"menu:status\"}],"
             "[{\"text\":\"🌐 Idioma\",\"callback_data\":\"menu:lang\"}]"
             "]";
    }

    bot.sendMessageWithInlineKeyboard(chatId, header, "HTML", kb);
}

static String cancelKeyboardJson(AppLang lang) {
    const char *lbl = (lang == AppLang::IT) ? "❌ Annulla"
                    : (lang == AppLang::EN) ? "❌ Cancel"
                                            : "❌ Cancelar";
    return String("[[{\"text\":\"") + lbl + "\",\"callback_data\":\"flow:cancel\"}]]";
}

static void sendFormatPicker(UniversalTelegramBot &bot, const String &chatId, AppLang lang) {
    String safeT = htmlEsc(s_draft.queryTitle);
    String msg;
    String kb;

    if (lang == AppLang::IT) {
        msg = "📚 <b>" + safeT + "</b>\nIn quale formato leggerai questo libro?";
        kb  = "["
              "[{\"text\":\"📖 Cartaceo\",\"callback_data\":\"fmt:fisico\"},"
              "{\"text\":\"📱 eBook\",\"callback_data\":\"fmt:ebook\"},"
              "{\"text\":\"📄 PDF\",\"callback_data\":\"fmt:pdf\"}],"
              "[{\"text\":\"❌ Annulla\",\"callback_data\":\"flow:cancel\"}]"
              "]";
    } else if (lang == AppLang::EN) {
        msg = "📚 <b>" + safeT + "</b>\nWhich format are you reading it in?";
        kb  = "["
              "[{\"text\":\"📖 Physical\",\"callback_data\":\"fmt:fisico\"},"
              "{\"text\":\"📱 eBook\",\"callback_data\":\"fmt:ebook\"},"
              "{\"text\":\"📄 PDF\",\"callback_data\":\"fmt:pdf\"}],"
              "[{\"text\":\"❌ Cancel\",\"callback_data\":\"flow:cancel\"}]"
              "]";
    } else {
        msg = "📚 <b>" + safeT + "</b>\n¿En qué formato lo vas a leer?";
        kb  = "["
              "[{\"text\":\"📖 Físico\",\"callback_data\":\"fmt:fisico\"},"
              "{\"text\":\"📱 eBook\",\"callback_data\":\"fmt:ebook\"},"
              "{\"text\":\"📄 PDF\",\"callback_data\":\"fmt:pdf\"}],"
              "[{\"text\":\"❌ Cancelar\",\"callback_data\":\"flow:cancel\"}]"
              "]";
    }

    bot.sendMessageWithInlineKeyboard(chatId, msg, "HTML", kb);
}

static void sendBookLookupProposal(UniversalTelegramBot &bot, const String &chatId, AppLang lang) {
    String durStr = formatDurationLocalized(s_draft.estMinutes, lang);
    String fmtStr = formatNameLocalized(s_draft.format, lang);
    String safeTitle  = htmlEsc(s_draft.resolvedTitle);
    String authorLine = s_draft.author.length() > 0 ? ("✍️ <i>" + htmlEsc(s_draft.author) + "</i>\n") : String("");

    String msg;
    String kb;

    if (lang == AppLang::IT) {
        msg = "🔎 <b>Trovato su Open Library:</b>\n\n"
              "📖 <b>" + safeTitle + "</b>\n" +
              authorLine +
              "📦 Formato: <b>" + fmtStr + "</b>\n"
              "📄 Lunghezza stimata: <b>" + String(s_draft.formatPages) + " pag.</b>\n"
              "⏱️ Durata stimata (" + fmtStr + "): <b>~" + durStr + "</b>";
        kb  = "["
              "[{\"text\":\"✅ Conferma e salva\",\"callback_data\":\"book:confirm\"}],"
              "[{\"text\":\"✏️ Inserisci pagine esatte\",\"callback_data\":\"book:custom\"},"
              "{\"text\":\"❌ Annulla\",\"callback_data\":\"flow:cancel\"}]"
              "]";
    } else if (lang == AppLang::EN) {
        msg = "🔎 <b>Found on Open Library:</b>\n\n"
              "📖 <b>" + safeTitle + "</b>\n" +
              authorLine +
              "📦 Format: <b>" + fmtStr + "</b>\n"
              "📄 Estimated length: <b>" + String(s_draft.formatPages) + " pages</b>\n"
              "⏱️ Reading time (" + fmtStr + "): <b>~" + durStr + "</b>";
        kb  = "["
              "[{\"text\":\"✅ Confirm & save\",\"callback_data\":\"book:confirm\"}],"
              "[{\"text\":\"✏️ Enter my page count\",\"callback_data\":\"book:custom\"},"
              "{\"text\":\"❌ Cancel\",\"callback_data\":\"flow:cancel\"}]"
              "]";
    } else {
        msg = "🔎 <b>Encontrado en Open Library:</b>\n\n"
              "📖 <b>" + safeTitle + "</b>\n" +
              authorLine +
              "📦 Formato: <b>" + fmtStr + "</b>\n"
              "📄 Extensión estimada: <b>" + String(s_draft.formatPages) + " págs.</b>\n"
              "⏱️ Tiempo estimado (" + fmtStr + "): <b>~" + durStr + "</b>";
        kb  = "["
              "[{\"text\":\"✅ Confirmar y guardar\",\"callback_data\":\"book:confirm\"}],"
              "[{\"text\":\"✏️ Poner mis páginas\",\"callback_data\":\"book:custom\"},"
              "{\"text\":\"❌ Cancelar\",\"callback_data\":\"flow:cancel\"}]"
              "]";
    }

    bot.sendMessageWithInlineKeyboard(chatId, msg, "HTML", kb);
}

static void commitPendingBook(UniversalTelegramBot &bot, const String &chatId, AppLang lang) {
    BookEntry b;
    b.title       = s_draft.resolvedTitle.length() > 0 ? s_draft.resolvedTitle : s_draft.queryTitle;
    b.author      = s_draft.author;
    b.format      = s_draft.format;
    b.totalPages  = s_draft.formatPages > 0 ? s_draft.formatPages : 200;
    b.currentPage = 0;
    b.estMinutes  = s_draft.estMinutes > 0 ? s_draft.estMinutes
                                           : backend_calc_minutes_for_format_pages(b.totalPages, b.format);
    b.completed   = false;

    backend_add_book(b, s_draft.makeActive);
    s_step = BotConvStep::IDLE;

    String durStr    = formatDurationLocalized(b.estMinutes, lang);
    String fmtStr    = formatNameLocalized(b.format, lang);
    String safeTitle = htmlEsc(b.title);
    String okMsg;

    if (lang == AppLang::IT) {
        okMsg = "✅ Salvato: <b>" + safeTitle + "</b> (" + fmtStr + ", " +
                String(b.totalPages) + " pag. · ~" + durStr + ")";
    } else if (lang == AppLang::EN) {
        okMsg = "✅ Saved: <b>" + safeTitle + "</b> (" + fmtStr + ", " +
                String(b.totalPages) + " pages · ~" + durStr + ")";
    } else {
        okMsg = "✅ Guardado: <b>" + safeTitle + "</b> (" + fmtStr + ", " +
                String(b.totalPages) + " págs. · ~" + durStr + ")";
    }

    sendMainMenu(bot, chatId, lang, okMsg);
}

static void sendStatusReport(UniversalTelegramBot &bot, const String &chatId, AppLang lang) {
    JournalSnapshot snap;
    backend_get_snapshot(snap);

    String activeInfo = (lang == AppLang::IT) ? "Nessuno" : (lang == AppLang::EN ? "None" : "Ninguno");
    if (snap.activeBookIndex >= 0 && snap.activeBookIndex < (int)snap.books.size()) {
        const BookEntry &ab = snap.books[snap.activeBookIndex];
        activeInfo = "<b>" + htmlEsc(ab.title) + "</b> [" + String(formatNameLocalized(ab.format, lang)) + "] (" +
                     String(ab.currentPage) + "/" + String(ab.totalPages) + " · ~" +
                     formatDurationLocalized(ab.estMinutes, lang) + ")";
    }

    uint32_t sramKb  = (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024U);
    uint32_t psramKb = (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024U);

    String spLine = snap.spotify.linked
        ? ("Vinculado (" + htmlEsc(snap.spotify.accountName.length() > 0 ? snap.spotify.accountName : String("OK")) + ")")
        : String("Sin vincular (/spotify)");

    String msg = "📊 <b>eJournal Status</b>\n"
                 "• WiFi: <code>" + htmlEsc(snap.wifiSsid) + "</code> (" + snap.wifiIp + ", " + String(snap.wifiRssi) + " dBm)\n"
                 "• Hora NTP: " + snap.timeStr + " | Brillo: " + String(snap.brightnessPct) + "%\n"
                 "• Lectura activa: " + activeInfo + "\n"
                 "• Spotify Connect: " + spLine + "\n"
                 "• Total libros: " + String(snap.books.size()) + " | Citas: " + String(snap.quotes.size()) + "\n"
                 "• Memoria libre: SRAM " + String(sramKb) + " KB | PSRAM " + String(psramKb) + " KB";

    sendMainMenu(bot, chatId, lang, msg);
}

static void sendSpotifyAuthLinkStep(UniversalTelegramBot &bot, const String &chatId, AppLang lang) {
    String authUrl = spotify_client_begin_pkce_auth_url();
    if (authUrl.length() == 0) {
        s_step = BotConvStep::WAIT_SPOTIFY_CLIENT_ID;
        String ask = (lang == AppLang::IT)
            ? ("🎵 <b>Configurazione Spotify (Passo 1/2)</b>\n\n"
               "1. Apri <code>developer.spotify.com/dashboard</code> (serve Spotify Premium) e crea un'App.\n"
               "2. In <b>Redirect URIs</b> inserisci esattamente:\n<code>" + String(SPOTIFY_REDIRECT_URI) + "</code>\n"
               "3. Incolla qui sotto il tuo <b>Client ID</b> (32 caratteri):")
            : (lang == AppLang::EN)
            ? ("🎵 <b>Spotify Setup (Step 1/2)</b>\n\n"
               "1. Open <code>developer.spotify.com/dashboard</code> (Spotify Premium required) and create an App.\n"
               "2. Add this exact <b>Redirect URI</b>:\n<code>" + String(SPOTIFY_REDIRECT_URI) + "</code>\n"
               "3. Paste your 32-character <b>Client ID</b> right here:")
            : ("🎵 <b>Configurar Spotify (Paso 1/2)</b>\n\n"
               "1. Abre <code>developer.spotify.com/dashboard</code> (requiere Spotify Premium) y crea una App.\n"
               "2. En <b>Redirect URIs</b> añade exactamente:\n<code>" + String(SPOTIFY_REDIRECT_URI) + "</code>\n"
               "3. Pega aquí en el chat el <b>Client ID</b> (32 caracteres):");
        bot.sendMessageWithInlineKeyboard(chatId, ask, "HTML", cancelKeyboardJson(lang));
        return;
    }

    s_step = BotConvStep::WAIT_SPOTIFY_AUTH_CODE;
    String msg;
    String kb;

    if (lang == AppLang::IT) {
        msg = "🟢 <b>Collega Spotify al tuo eJournal (OAuth2 PKCE)</b>\n\n"
              "1. Tocca il pulsante qui sotto e accetta i permessi sul telefono.\n"
              "2. Il browser tenterà di aprire <code>127.0.0.1:8888/callback?code=...</code> (è normale che mostri pagina non raggiungibile).\n"
              "3. <b>Copia l'intero indirizzo URL</b> dalla barra del browser e <b>incollalo qui in chat</b>!\n\n"
              "<i>🎧 L'audio continuerà a suonare sul tuo telefono con le tue cuffie.</i>";
        kb = "[[{\"text\":\"🟢 Autorizza Spotify\",\"url\":\"" + authUrl + "\"}],"
             "[{\"text\":\"🔑 Cambia Client ID\",\"callback_data\":\"sp:setid\"},"
             "{\"text\":\"❌ Annulla\",\"callback_data\":\"flow:cancel\"}]]";
    } else if (lang == AppLang::EN) {
        msg = "🟢 <b>Link Spotify to your eJournal (OAuth2 PKCE)</b>\n\n"
              "1. Tap the button below and approve access on your phone.\n"
              "2. Your browser will redirect to <code>127.0.0.1:8888/callback?code=...</code> (a 'site can't be reached' page is normal).\n"
              "3. <b>Copy that full URL</b> from the address bar and <b>paste it right here</b>!\n\n"
              "<i>🎧 Music keeps playing on your phone & headphones (zero speaker output on the display).</i>";
        kb = "[[{\"text\":\"🟢 Authorize Spotify\",\"url\":\"" + authUrl + "\"}],"
             "[{\"text\":\"🔑 Change Client ID\",\"callback_data\":\"sp:setid\"},"
             "{\"text\":\"❌ Cancel\",\"callback_data\":\"flow:cancel\"}]]";
    } else {
        msg = "🟢 <b>Vincular Spotify con eJournal (OAuth2 PKCE)</b>\n\n"
              "1. Pulsa el botón de abajo y acepta permisos en tu móvil.\n"
              "2. El navegador redirigirá a <code>127.0.0.1:8888/callback?code=...</code> (es normal que diga que no puede abrir esa página local).\n"
              "3. <b>Copia esa URL completa</b> de la barra de direcciones y <b>pégala aquí en el chat</b>.\n\n"
              "<i>🎧 La música seguirá sonando en tu móvil con tus cascos (sin altavoces en la pantalla).</i>";
        kb = "[[{\"text\":\"🟢 Autorizar en Spotify\",\"url\":\"" + authUrl + "\"}],"
             "[{\"text\":\"🔑 Cambiar Client ID\",\"callback_data\":\"sp:setid\"},"
             "{\"text\":\"❌ Cancelar\",\"callback_data\":\"flow:cancel\"}]]";
    }

    bot.sendMessageWithInlineKeyboard(chatId, msg, "HTML", kb);
}

static void sendSpotifyMenuOrWizard(UniversalTelegramBot &bot, const String &chatId, AppLang lang) {
    if (!spotify_client_is_linked()) {
        sendSpotifyAuthLinkStep(bot, chatId, lang);
        return;
    }

    SpotifySnapshot sp;
    spotify_client_get_snapshot(sp);

    String acc  = sp.accountName.length() > 0 ? htmlEsc(sp.accountName) : String("Spotify");
    String devL = sp.activeDeviceName.length() > 0 ? sp.activeDeviceName
                : (sp.phoneDeviceName.length() > 0 ? sp.phoneDeviceName : String("Movil"));
    String nowP = (sp.hasActiveTrack && sp.trackTitle.length() > 0)
        ? (htmlEsc(sp.trackTitle) + " — <i>" + htmlEsc(sp.trackArtist) + "</i> (" + htmlEsc(devL) + ")")
        : ((lang == AppLang::IT) ? "In pausa / Apri Spotify sul telefono"
         : (lang == AppLang::EN) ? "Paused / Open Spotify on your phone"
                                 : "En pausa / Abre Spotify en tu móvil");
    String topS = (sp.hasTopSong && sp.topSongWeek.title.length() > 0)
        ? (htmlEsc(sp.topSongWeek.title) + " — <i>" + htmlEsc(sp.topSongWeek.artist) + "</i>")
        : String("-");
    String sty  = sp.musicalMoodTag.length() > 0 ? htmlEsc(sp.musicalMoodTag) : String("-");

    String msg;
    String kb;
    if (lang == AppLang::IT) {
        msg = "🎵 <b>Spotify Connect Attivo</b>\n"
              "• Profilo: <b>" + acc + "</b>\n"
              "• Sul telefono: " + nowP + "\n"
              "• Stile musicale: <b>" + sty + "</b>\n"
              "• Brano #1: " + topS;
        kb = "[[{\"text\":\"🔄 Aggiorna Dashboard\",\"callback_data\":\"sp:refresh\"}],"
             "[{\"text\":\"🔑 Ricollega\",\"callback_data\":\"sp:relink\"},"
             "{\"text\":\"🔌 Scollega\",\"callback_data\":\"sp:unlink\"}],"
             "[{\"text\":\"⬅️ Menu\",\"callback_data\":\"flow:cancel\"}]]";
    } else if (lang == AppLang::EN) {
        msg = "🎵 <b>Spotify Connect Linked</b>\n"
              "• Account: <b>" + acc + "</b>\n"
              "• On phone: " + nowP + "\n"
              "• Top style: <b>" + sty + "</b>\n"
              "• #1 Track: " + topS;
        kb = "[[{\"text\":\"🔄 Refresh Dashboard\",\"callback_data\":\"sp:refresh\"}],"
             "[{\"text\":\"🔑 Relink\",\"callback_data\":\"sp:relink\"},"
             "{\"text\":\"🔌 Unlink\",\"callback_data\":\"sp:unlink\"}],"
             "[{\"text\":\"⬅️ Menu\",\"callback_data\":\"flow:cancel\"}]]";
    } else {
        msg = "🎵 <b>Spotify Connect Vinculado</b>\n"
              "• Cuenta: <b>" + acc + "</b>\n"
              "• En tu móvil: " + nowP + "\n"
              "• Estilo musical: <b>" + sty + "</b>\n"
              "• Canción #1: " + topS;
        kb = "[[{\"text\":\"🔄 Actualizar Dashboard\",\"callback_data\":\"sp:refresh\"}],"
             "[{\"text\":\"🔑 Re-vincular\",\"callback_data\":\"sp:relink\"},"
             "{\"text\":\"🔌 Desvincular\",\"callback_data\":\"sp:unlink\"}],"
             "[{\"text\":\"⬅️ Menú\",\"callback_data\":\"flow:cancel\"}]]";
    }
    bot.sendMessageWithInlineKeyboard(chatId, msg, "HTML", kb);
}

void telegram_bot_push_spotify_wizard(UniversalTelegramBot &bot, const String &chatId) {
    if (chatId.length() == 0) return;
    AppLang lang = backend_get_language();
    sendSpotifyMenuOrWizard(bot, chatId, lang);
}

// ============================================================================
// Entrada Principal de Actualizaciones (Mensajes + Botones Inline)
// ============================================================================
void telegram_bot_handle_update(UniversalTelegramBot &bot, const telegramMessage &msg) {
    const String &chatId = msg.chat_id;
    String text          = msg.text;
    text.trim();

    AppLang lang = backend_get_language();

    // ------------------------------------------------------------------------
    // 1. Pulsaciones de Botones Inline (callback_query)
    // ------------------------------------------------------------------------
    if (msg.type == "callback_query") {
        if (text.startsWith("lang:")) {
            String code     = text.substring(5);
            AppLang newLang = AppLang::ES;
            String toast    = "Idioma: Espanol";
            if (code == "it") {
                newLang = AppLang::IT;
                toast   = "Lingua: Italiano";
            } else if (code == "en") {
                newLang = AppLang::EN;
                toast   = "Language: English";
            }

            backend_set_language(newLang);
            backend_set_bot_lang_chosen(true);
            s_step = BotConvStep::IDLE;
            bot.answerCallbackQuery(msg.query_id, toast);

            String conf = (newLang == AppLang::IT) ? "🇮🇹 Lingua impostata su <b>Italiano</b> (sincronizzata con lo schermo)."
                        : (newLang == AppLang::EN) ? "🇬🇧 Language set to <b>English</b> (synced with the display)."
                                                   : "🇪🇸 Idioma configurado en <b>Español</b> (sincronizado con la pantalla).";
            sendMainMenu(bot, chatId, newLang, conf);
            return;
        }

        if (text == "flow:cancel") {
            s_step = BotConvStep::IDLE;
            bot.answerCallbackQuery(msg.query_id);
            String cMsg = (lang == AppLang::IT) ? "Operazione annullata."
                        : (lang == AppLang::EN) ? "Action cancelled."
                                                : "Operación cancelada.";
            sendMainMenu(bot, chatId, lang, cMsg);
            return;
        }

        if (text == "menu:lang") {
            s_step = BotConvStep::IDLE;
            bot.answerCallbackQuery(msg.query_id);
            sendLanguageSelector(bot, chatId);
            return;
        }

        if (text == "menu:status") {
            s_step = BotConvStep::IDLE;
            bot.answerCallbackQuery(msg.query_id);
            sendStatusReport(bot, chatId, lang);
            return;
        }

        if (text == "menu:spotify") {
            bot.answerCallbackQuery(msg.query_id);
            sendSpotifyMenuOrWizard(bot, chatId, lang);
            return;
        }

        if (text == "sp:relink") {
            bot.answerCallbackQuery(msg.query_id);
            sendSpotifyAuthLinkStep(bot, chatId, lang);
            return;
        }

        if (text == "sp:setid") {
            s_step = BotConvStep::WAIT_SPOTIFY_CLIENT_ID;
            bot.answerCallbackQuery(msg.query_id);
            String ask = (lang == AppLang::IT)
                ? "🔑 Incolla il nuovo <b>Spotify Client ID</b> (32 caratteri):"
                : (lang == AppLang::EN)
                ? "🔑 Paste your 32-character <b>Spotify Client ID</b>:"
                : "🔑 Pega aquí el nuevo <b>Spotify Client ID</b> (32 caracteres):";
            bot.sendMessageWithInlineKeyboard(chatId, ask, "HTML", cancelKeyboardJson(lang));
            return;
        }

        if (text == "sp:refresh") {
            spotify_client_enqueue_cmd(SpotifyCmdType::FORCE_REFRESH_STATS);
            bot.answerCallbackQuery(msg.query_id, "Spotify sync!");
            sendSpotifyMenuOrWizard(bot, chatId, lang);
            return;
        }

        if (text == "sp:unlink") {
            spotify_client_unlink();
            s_step = BotConvStep::IDLE;
            bot.answerCallbackQuery(msg.query_id, "Spotify unlinked");
            String uMsg = (lang == AppLang::IT) ? "🔌 Account Spotify scollegato."
                        : (lang == AppLang::EN) ? "🔌 Spotify account unlinked."
                                                : "🔌 Cuenta de Spotify desvinculada.";
            sendMainMenu(bot, chatId, lang, uMsg);
            return;
        }

        if (text == "menu:book_now" || text == "menu:book_tbr") {
            s_draft            = PendingBookDraft();
            s_draft.makeActive = (text == "menu:book_now");
            s_step             = BotConvStep::WAIT_BOOK_TITLE;
            bot.answerCallbackQuery(msg.query_id);

            String ask = (lang == AppLang::IT)
                       ? "📚 Scrivi il <b>titolo</b> del libro (es. <i>Il nome della rosa</i>):"
                       : (lang == AppLang::EN)
                       ? "📚 Type the <b>title</b> of the book (e.g. <i>Pride and Prejudice</i>):"
                       : "📚 Escribe el <b>título</b> del libro (ej. <i>La sombra del viento</i>):";
            bot.sendMessageWithInlineKeyboard(chatId, ask, "HTML", cancelKeyboardJson(lang));
            return;
        }

        if (text == "menu:quote") {
            s_step = BotConvStep::WAIT_QUOTE_TEXT;
            bot.answerCallbackQuery(msg.query_id);
            String ask = (lang == AppLang::IT)
                       ? "✨ Scrivi la frase o citazione che vuoi custodire nel diario:"
                       : (lang == AppLang::EN)
                       ? "✨ Type the literary quote you want to save in your journal:"
                       : "✨ Escribe la frase o cita que quieres guardar en tu diario:";
            bot.sendMessageWithInlineKeyboard(chatId, ask, "HTML", cancelKeyboardJson(lang));
            return;
        }

        if (text == "menu:letter") {
            s_step = BotConvStep::WAIT_LETTER_TEXT;
            bot.answerCallbackQuery(msg.query_id);
            String ask = (lang == AppLang::IT)
                       ? "💌 Scrivi il messaggio segreto da inviare nella busta sigillata:"
                       : (lang == AppLang::EN)
                       ? "💌 Type the secret message to seal and send to the screen:"
                       : "💌 Escribe el mensaje secreto para enviarlo en el sobre lacrado:";
            bot.sendMessageWithInlineKeyboard(chatId, ask, "HTML", cancelKeyboardJson(lang));
            return;
        }

        if (text.startsWith("fmt:")) {
            String fCode = text.substring(4);
            if (fCode == "ebook") s_draft.format = BookFormat::EBOOK;
            else if (fCode == "pdf") s_draft.format = BookFormat::PDF;
            else s_draft.format = BookFormat::FISICO;

            String waitToast = (lang == AppLang::IT) ? "Ricerca su Open Library..."
                             : (lang == AppLang::EN) ? "Searching Open Library..."
                                                     : "Buscando en Open Library...";
            bot.answerCallbackQuery(msg.query_id, waitToast);

            String foundTitle, foundAuthor;
            uint16_t basePgs = 0;
            bool ok = lookupBookOnOpenLibrary(s_draft.queryTitle, foundTitle, foundAuthor, basePgs);
            s_draft.resolvedTitle = foundTitle;
            s_draft.author        = foundAuthor;
            s_draft.foundOnline   = ok;
            s_draft.basePrintPgs  = basePgs;

            if (ok && basePgs > 0) {
                computeFormatMetricsFromPrintPages(
                    basePgs, s_draft.format, s_draft.formatPages, s_draft.estMinutes
                );
                s_step = BotConvStep::WAIT_BOOK_CONFIRM;
                sendBookLookupProposal(bot, chatId, lang);
            } else {
                s_step        = BotConvStep::WAIT_BOOK_CUSTOM_PAGES;
                String fmtStr = formatNameLocalized(s_draft.format, lang);
                String safeT  = htmlEsc(s_draft.resolvedTitle);
                String askPgs = (lang == AppLang::IT)
                    ? ("📄 Non ho trovato il numero di pagine online per <b>" + safeT +
                       "</b>.\nQuante pagine ha la tua edizione in <b>" + fmtStr + "</b>? (scrivi solo il numero, es. <code>320</code>)")
                    : (lang == AppLang::EN)
                    ? ("📄 Couldn't find the exact page count online for <b>" + safeT +
                       "</b>.\nHow many pages does your <b>" + fmtStr + "</b> copy have? (type just a number, e.g. <code>320</code>)")
                    : ("📄 No encontré las páginas exactas en el catálogo para <b>" + safeT +
                       "</b>.\n¿Cuántas páginas tiene tu ejemplar en <b>" + fmtStr + "</b>? (escribe solo el número, ej. <code>320</code>)");
                bot.sendMessageWithInlineKeyboard(chatId, askPgs, "HTML", cancelKeyboardJson(lang));
            }
            return;
        }

        if (text == "book:confirm") {
            bot.answerCallbackQuery(msg.query_id, "OK!");
            commitPendingBook(bot, chatId, lang);
            return;
        }

        if (text == "book:custom") {
            s_step = BotConvStep::WAIT_BOOK_CUSTOM_PAGES;
            bot.answerCallbackQuery(msg.query_id);
            String fmtStr = formatNameLocalized(s_draft.format, lang);
            String ask = (lang == AppLang::IT)
                ? ("✏️ Quante pagine ha la tua versione <b>" + fmtStr + "</b>? (scrivi il numero, es. <code>380</code>):")
                : (lang == AppLang::EN)
                ? ("✏️ How many pages does your <b>" + fmtStr + "</b> edition have? (type the number, e.g. <code>380</code>):")
                : ("✏️ ¿Cuántas páginas tiene exactamente tu versión en <b>" + fmtStr + "</b>? (escribe el número, ej. <code>380</code>):");
            bot.sendMessageWithInlineKeyboard(chatId, ask, "HTML", cancelKeyboardJson(lang));
            return;
        }

        bot.answerCallbackQuery(msg.query_id);
        return;
    }

    // ------------------------------------------------------------------------
    // 2. Mensajes de Texto Normales y Comandos Rapidos
    // ------------------------------------------------------------------------
    if (text.length() == 0) return;

    // Primer paso obligatorio: elegir idioma primero (o comando /start / /idioma)
    if (text == "/start" || text == "/idioma" || text == "/lang" || !backend_is_bot_lang_chosen()) {
        s_step = BotConvStep::IDLE;
        sendLanguageSelector(bot, chatId);
        return;
    }

    if (text == "/menu" || text == "/ayuda" || text == "/help") {
        s_step = BotConvStep::IDLE;
        sendMainMenu(bot, chatId, lang);
        return;
    }

    if (text == "/debug" || text == "/estado" || text == "/status" || text == "/ping") {
        s_step = BotConvStep::IDLE;
        sendStatusReport(bot, chatId, lang);
        return;
    }

    if (text == "/spotify") {
        sendSpotifyMenuOrWizard(bot, chatId, lang);
        return;
    }

    if (text.startsWith("/spotify_id ")) {
        String cid = text.substring(12);
        cid.trim();
        if (cid.length() >= 16) {
            spotify_client_set_client_id(cid);
            sendSpotifyAuthLinkStep(bot, chatId, lang);
        } else {
            bot.sendMessage(chatId, "⚠️ Client ID invalido (debe tener ~32 caracteres).", "");
        }
        return;
    }

    // Deteccion automatica de URL de retorno OAuth2 pegada en cualquier momento
    if (text.indexOf("127.0.0.1") >= 0 && text.indexOf("code=") >= 0) {
        String errMsg;
        if (spotify_client_exchange_pkce_code(text, errMsg)) {
            s_step = BotConvStep::IDLE;
            String ok = (lang == AppLang::IT) ? "🎉 <b>Spotify collegato con successo!</b> Apri la scheda Musica sullo schermo."
                      : (lang == AppLang::EN) ? "🎉 <b>Spotify linked!</b> Open the Music tab on your eJournal display."
                                              : "🎉 <b>¡Spotify vinculado con éxito!</b> Ya puedes usar el Dashboard Musical en la pantalla.";
            sendMainMenu(bot, chatId, lang, ok);
        } else {
            bot.sendMessage(chatId, "⚠️ " + errMsg, "");
        }
        return;
    }

    if (text.startsWith("/cita ")) {
        String q = backend_sanitize_text(text.substring(6));
        if (q.length() > 0) {
            backend_add_quote(q);
            s_step = BotConvStep::IDLE;
            String ok = (lang == AppLang::IT) ? "✨ Citazione salvata!"
                      : (lang == AppLang::EN) ? "✨ Quote saved!"
                                              : "✨ ¡Cita guardada en tu diario!";
            sendMainMenu(bot, chatId, lang, ok);
            return;
        }
    }

    if (text.startsWith("/carta ")) {
        String c = backend_sanitize_text(text.substring(7));
        if (c.length() > 0) {
            backend_deliver_secret_letter(c);
            s_step = BotConvStep::IDLE;
            String ok = (lang == AppLang::IT) ? "💌 Lettera sigillata inviata allo schermo!"
                      : (lang == AppLang::EN) ? "💌 Sealed secret letter sent to the screen!"
                                              : "💌 ¡Carta lacrada enviada a la pantalla!";
            sendMainMenu(bot, chatId, lang, ok);
            return;
        }
    }

    if (text == "/libro" || text == "/tbr") {
        s_draft            = PendingBookDraft();
        s_draft.makeActive = (text == "/libro");
        s_step             = BotConvStep::WAIT_BOOK_TITLE;
        String ask = (lang == AppLang::IT) ? "📚 Scrivi il <b>titolo</b> del libro:"
                   : (lang == AppLang::EN) ? "📚 Type the <b>title</b> of the book:"
                                           : "📚 Escribe el <b>título</b> del libro:";
        bot.sendMessageWithInlineKeyboard(chatId, ask, "HTML", cancelKeyboardJson(lang));
        return;
    }

    if (text.startsWith("/libro ") || text.startsWith("/tbr ")) {
        bool makeAct    = text.startsWith("/libro ");
        String argTitle = backend_sanitize_text(text.substring(makeAct ? 7 : 5));
        if (argTitle.length() > 0) {
            s_draft               = PendingBookDraft();
            s_draft.makeActive    = makeAct;
            s_draft.queryTitle    = argTitle;
            s_draft.resolvedTitle = argTitle;
            s_step                = BotConvStep::WAIT_BOOK_FORMAT;
            sendFormatPicker(bot, chatId, lang);
            return;
        }
    }

    if (text.startsWith("/brillo ")) {
        int val = text.substring(8).toInt();
        if (val >= 5 && val <= 100) {
            backend_set_brightness_pref((uint8_t)val);
            sendMainMenu(bot, chatId, lang, "💡 Brillo: " + String(val) + "%");
            return;
        }
    }

    // ------------------------------------------------------------------------
    // 3. Respuestas dentro del Flujo Conversacional Activo
    // ------------------------------------------------------------------------
    switch (s_step) {
        case BotConvStep::WAIT_BOOK_TITLE: {
            String cleanTitle = backend_sanitize_text(text);
            if (cleanTitle.length() == 0) {
                bot.sendMessage(chatId, "⚠️ Titulo vacio.", "");
                return;
            }
            s_draft.queryTitle    = cleanTitle;
            s_draft.resolvedTitle = cleanTitle;
            s_step                = BotConvStep::WAIT_BOOK_FORMAT;
            sendFormatPicker(bot, chatId, lang);
            return;
        }

        case BotConvStep::WAIT_BOOK_CUSTOM_PAGES: {
            int pages = text.toInt();
            if (pages <= 0 || pages > 20000) {
                String err = (lang == AppLang::IT) ? "⚠️ Inserisci un numero valido (1..20000)."
                           : (lang == AppLang::EN) ? "⚠️ Please type a valid page number (1..20000)."
                                                   : "⚠️ Introduce un número válido de páginas (1..20000).";
                bot.sendMessage(chatId, err, "");
                return;
            }
            s_draft.formatPages = (uint16_t)pages;
            s_draft.estMinutes  = backend_calc_minutes_for_format_pages((uint16_t)pages, s_draft.format);
            commitPendingBook(bot, chatId, lang);
            return;
        }

        case BotConvStep::WAIT_QUOTE_TEXT: {
            String cleanQuote = backend_sanitize_text(text);
            if (cleanQuote.length() > 0) {
                backend_add_quote(cleanQuote);
                s_step = BotConvStep::IDLE;
                String ok = (lang == AppLang::IT) ? "✨ Citazione custodita nel tuo Bullet Journal!"
                          : (lang == AppLang::EN) ? "✨ Quote saved in your Bullet Journal!"
                                                  : "✨ ¡Cita guardada en tu Bullet Journal!";
                sendMainMenu(bot, chatId, lang, ok);
            }
            return;
        }

        case BotConvStep::WAIT_LETTER_TEXT: {
            String secretMsg = backend_sanitize_text(text);
            if (secretMsg.length() > 0) {
                backend_deliver_secret_letter(secretMsg);
                s_step = BotConvStep::IDLE;
                String ok = (lang == AppLang::IT) ? "💌 Lettera segreta sigillata inviata allo schermo!"
                          : (lang == AppLang::EN) ? "💌 Sealed secret letter delivered to the screen!"
                                                  : "💌 ¡Carta lacrada enviada a la pantalla!";
                sendMainMenu(bot, chatId, lang, ok);
            }
            return;
        }

        case BotConvStep::WAIT_SPOTIFY_CLIENT_ID: {
            String cid = text;
            cid.trim();
            if (cid.length() < 16 || cid.indexOf(' ') >= 0) {
                String err = (lang == AppLang::IT) ? "⚠️ Incolla un Client ID valido (32 caratteri senza spazi)."
                           : (lang == AppLang::EN) ? "⚠️ Please paste a valid 32-char Client ID without spaces."
                                                   : "⚠️ Pega un Client ID válido (32 caracteres sin espacios).";
                bot.sendMessageWithInlineKeyboard(chatId, err, "HTML", cancelKeyboardJson(lang));
                return;
            }
            spotify_client_set_client_id(cid);
            sendSpotifyAuthLinkStep(bot, chatId, lang);
            return;
        }

        case BotConvStep::WAIT_SPOTIFY_AUTH_CODE: {
            String errMsg;
            if (spotify_client_exchange_pkce_code(text, errMsg)) {
                s_step = BotConvStep::IDLE;
                String ok = (lang == AppLang::IT) ? "🎉 <b>Spotify collegato!</b> Il Dashboard Musicale è attivo sullo schermo."
                          : (lang == AppLang::EN) ? "🎉 <b>Spotify linked!</b> Your Music Dashboard is now live on the screen."
                                                  : "🎉 <b>¡Spotify vinculado!</b> El Dashboard Musical ya está activo en tu pantalla.";
                sendMainMenu(bot, chatId, lang, ok);
            } else {
                bot.sendMessageWithInlineKeyboard(
                    chatId, "⚠️ " + htmlEsc(errMsg), "HTML", cancelKeyboardJson(lang));
            }
            return;
        }

        case BotConvStep::IDLE:
        default:
            sendMainMenu(bot, chatId, lang);
            return;
    }
}
