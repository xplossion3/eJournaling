#pragma once

#include <Arduino.h>
#include <vector>
#include "i18n.h"
#include "spotify_client.h"

enum class BookFormat : uint8_t {
    FISICO = 0, // Libro impreso
    EBOOK  = 1, // Lector electronico / EPUB / Kindle
    PDF    = 2  // Documento PDF
};

struct BookEntry {
    String     title;
    String     author;
    BookFormat format      = BookFormat::FISICO;
    uint16_t   totalPages  = 100;
    uint16_t   currentPage = 0;
    uint16_t   estMinutes  = 115;
    bool       completed   = false;
    uint16_t   publishYear = 0;
    String     edition;
    String     coverPath;
};

struct QuoteEntry {
    String text;
    String date;
};

struct SecretLetter {
    String message;
    String receivedAt;
    bool   unread = false;
};

struct ScannedWifiNet {
    String  ssid;
    int32_t rssi    = -100;
    bool    isOpen  = false;
    bool    isSaved = false;
};

struct JournalSnapshot {
    std::vector<BookEntry>      books;
    int                         activeBookIndex = -1;
    std::vector<QuoteEntry>     quotes;
    SecretLetter                letter;

    // Preferencias persistentes
    AppLang                     language       = AppLang::ES;
    bool                        botLangChosen  = false;
    uint8_t                     brightnessPct  = 100;
    bool                        nightMode      = false;
    uint16_t                    dailyGoalPages = 20;
    uint16_t                    pagesReadToday = 0;

    // Telemetria y Gestor Multi-WiFi (Core 0)
    bool                        wifiConnected   = false;
    bool                        wifiConnecting  = false;
    bool                        wifiScanning    = false;
    uint8_t                     savedWifiCount  = 0;
    String                      wifiSsid        = "";
    String                      wifiIp          = "0.0.0.0";
    int32_t                     wifiRssi        = -100;
    String                      timeStr         = "--:--";
    std::vector<ScannedWifiNet> scannedNetworks;

    // Telemetria Bot Telegram (Core 0)
    bool                        botConfigured   = false;
    uint32_t                    telegramRxCount = 0;
    String                      lastTelegramCmd = "-";
    String                      lastTelegramAt  = "--:--";

    // Dashboard e Integracion Remota Spotify Connect (Core 0)
    SpotifySnapshot             spotify;
};

/**
 * @brief Calcula la duracion estimada (en minutos) a partir del numero de paginas
 *        reales de ese formato (Fisico, eBook o PDF).
 */
uint16_t backend_calc_minutes_for_format_pages(uint16_t formatPages, BookFormat fmt);

String backend_sanitize_text(const String &input);
String backend_now_timestamp(bool includeDate);

void backend_sync_init();
void backend_sync_start_task();
void backend_notify_core0();
void backend_set_spotify_tab_visible(bool visible);

bool backend_get_snapshot(JournalSnapshot &outSnapshot);
bool backend_consume_ui_dirty(bool &outNewLetter);

int  backend_add_book(const BookEntry &newBook, bool makeActive);
bool backend_set_book_cover(int bookIndex, const String &coverPath);
void backend_add_quote(const String &quoteText);
void backend_deliver_secret_letter(const String &secretMessage);

void backend_update_active_book_page(uint16_t newPage);
void backend_cycle_active_book_format();
void backend_set_active_book(int bookIndex);
void backend_mark_letter_read();

void backend_set_night_mode_pref(bool nightMode);
void backend_set_brightness_pref(uint8_t brightnessPct);
void backend_set_language(AppLang lang);
void backend_set_bot_lang_chosen(bool chosen);
bool backend_is_bot_lang_chosen();
AppLang backend_get_language();
void backend_set_daily_goal(uint16_t goalPages);

void backend_request_wifi_reconnect();
void backend_request_wifi_scan();
void backend_connect_wifi(const String &ssid, const String &password, bool useSavedIfEmpty);
