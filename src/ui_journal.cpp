#include "ui_journal.h"
#include "ui_spotify.h"
#include "ui_fonts.h"
#include "backend_sync.h"
#include "hal_display.h"
#include "cover_manager.h"
#include "lv_font_latin_ext.h"
#include "config.h"
#include "i18n.h"

#include <esp_system.h>
#include <esp_heap_caps.h>

// ============================================================================
// Paleta cromatica Bullet Journal Acogedor
// ============================================================================
static constexpr uint32_t HEX_PARCHMENT   = 0xF4F1EA; // Fondo pergamino
static constexpr uint32_t HEX_CARD_CREAM  = 0xFAF8F3; // Papel de ficha
static constexpr uint32_t HEX_PAPER_RULE  = 0xDED7C8; // Linea de cuaderno
static constexpr uint32_t HEX_INK         = 0x2C2C2C; // Tinta principal
static constexpr uint32_t HEX_INK_MUTED   = 0x6E6559; // Tinta secundaria
static constexpr uint32_t HEX_WOOD        = 0x8B5A2B; // Madera calida
static constexpr uint32_t HEX_WOOD_DARK   = 0x5C3A1B; // Sombra de madera
static constexpr uint32_t HEX_SAGE        = 0x608038; // Verde salvia
static constexpr uint32_t HEX_GOLD        = 0xD4AF37; // Acento dorado
static constexpr uint32_t HEX_WAX_RED     = 0x9E2B25; // Lacre carmesi
static constexpr uint32_t HEX_SPINE_TERRA    = 0xA45A3F; // Lomo terracota
static constexpr uint32_t HEX_SPINE_SLATE    = 0x4A5D6E; // Lomo azul tinta
static constexpr uint32_t HEX_SPOTIFY_MATCHA = 0x2E7D4F; // Verde musical acogedor

// ============================================================================
// Estado de Widgets LVGL (exclusivo de Core 1)
// ============================================================================
static JournalSnapshot s_snap;
static uint8_t         s_activeTab = 0; // 0: Home, 1: Shelf, 2: Quotes, 3: Music, 4: Settings Wheel

static inline const UiStrings &tr() {
    return i18n_get(s_snap.language);
}

// Barra superior
static lv_obj_t *s_lblClockWifi  = nullptr;
static lv_obj_t *s_tabBtns[4]    = {nullptr, nullptr, nullptr, nullptr};
static lv_obj_t *s_tabLbls[4]    = {nullptr, nullptr, nullptr, nullptr};
static lv_obj_t *s_btnEnvelope   = nullptr;
static lv_obj_t *s_badgeDot      = nullptr;
static lv_obj_t *s_btnNight      = nullptr;
static lv_obj_t *s_lblNight      = nullptr;
static lv_obj_t *s_btnSettings   = nullptr;
static bool      s_envAnimating  = false;

// Contenedores de las 5 vistas (4 pestanas + Ruleta de Ajustes)
static lv_obj_t *s_views[5]      = {nullptr, nullptr, nullptr, nullptr, nullptr};

// Pantalla 1: Home
static lv_obj_t *s_lblHomeHdr    = nullptr;
static lv_obj_t *s_lblBookFormat = nullptr;
static lv_obj_t *s_lblBookStatus = nullptr;
static lv_obj_t *s_lblBookTitle  = nullptr;
static lv_obj_t *s_lblBookAuthor = nullptr;
static lv_obj_t *s_lblBookPages  = nullptr;
static lv_obj_t *s_lblBookPct    = nullptr;
static lv_obj_t *s_sliderBook    = nullptr;
static lv_obj_t *s_lblSummary    = nullptr;
static bool      s_sliderDragging = false;

// Pantalla 2: Estanteria & Oraculo TBR
static lv_obj_t *s_lblShelfS1    = nullptr;
static lv_obj_t *s_lblShelfS2    = nullptr;
static lv_obj_t *s_shelfPending  = nullptr;
static lv_obj_t *s_shelfRead     = nullptr;
static lv_obj_t *s_lblOracleHdr  = nullptr;
static lv_obj_t *s_lblOraclePick = nullptr;
static lv_obj_t *s_lblOracleSub  = nullptr;
static lv_obj_t *s_btnOracle     = nullptr;
static lv_obj_t *s_lblOracleBtn  = nullptr;

struct SpineWidget {
    lv_obj_t *btn;
    int       bookIndex;
};
static std::vector<SpineWidget> s_pendingSpines;
static lv_timer_t              *s_oracleTimer     = nullptr;
static int                      s_oracleStep      = 0;
static int                      s_oracleTargetPos = 0;
static int                      s_chosenBookIndex = -1;

// Pantalla 3: Citas
static lv_obj_t *s_quotesCarousel = nullptr;
static lv_obj_t *s_lblQuotesHint  = nullptr;

// Pantalla 5: Ruleta de Opciones (lv_roller + 6 subpaneles)
static lv_obj_t *s_optRoller         = nullptr;
static lv_obj_t *s_optPanels[6]      = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
static uint16_t  s_activeOptIdx      = 0;

// Subpanel 0: Brillo
static lv_obj_t *s_lblOptBriTitle    = nullptr;
static lv_obj_t *s_lblOptBriSub      = nullptr;
static lv_obj_t *s_lblOptBriVal      = nullptr;
static lv_obj_t *s_sliderOptBri      = nullptr;
static lv_obj_t *s_lblPresetBtns[3]  = {nullptr, nullptr, nullptr};

// Subpanel 1: Idioma
static lv_obj_t *s_lblOptLangTitle   = nullptr;
static lv_obj_t *s_lblOptLangSub     = nullptr;
static lv_obj_t *s_btnLangs[3]       = {nullptr, nullptr, nullptr};

// Subpanel 2: WiFi
static lv_obj_t *s_lblOptWifiTitle   = nullptr;
static lv_obj_t *s_lblWifiSsid       = nullptr;
static lv_obj_t *s_lblWifiState      = nullptr;
static lv_obj_t *s_lblWifiIpRssi     = nullptr;
static lv_obj_t *s_barWifiRssi       = nullptr;
static lv_obj_t *s_lblWifiScanBtn    = nullptr;
static lv_obj_t *s_lblWifiReconnBtn  = nullptr;

// Subpanel 3: Temporizador de Lectura
static lv_obj_t *s_lblOptTimerTitle  = nullptr;
static lv_obj_t *s_lblTimerClock     = nullptr;
static lv_obj_t *s_lblTimerState     = nullptr;
static lv_obj_t *s_lblTimerToggleBtn = nullptr;
static lv_obj_t *s_lblTimerResetBtn  = nullptr;
static lv_obj_t *s_btnTimerPresets[3]= {nullptr, nullptr, nullptr};
static lv_timer_t *s_focusTimer      = nullptr;
static uint32_t  s_timerPresetSec    = 25 * 60;
static uint32_t  s_timerRemainSec    = 25 * 60;
static bool      s_timerRunning      = false;

// Subpanel 4: Meta Diaria
static lv_obj_t *s_lblOptGoalTitle   = nullptr;
static lv_obj_t *s_lblGoalProgress   = nullptr;
static lv_obj_t *s_barGoal           = nullptr;
static lv_obj_t *s_lblGoalTarget     = nullptr;

// Subpanel 5: Telegram Bot & Sistema
static lv_obj_t *s_lblOptBotTitle    = nullptr;
static lv_obj_t *s_lblBotStatus      = nullptr;
static lv_obj_t *s_lblBotStats       = nullptr;
static lv_obj_t *s_lblBotLast        = nullptr;
static lv_obj_t *s_lblSysMem         = nullptr;
static lv_obj_t *s_btnFpsHud         = nullptr;
static lv_obj_t *s_lblFpsHud         = nullptr;
static bool      s_fpsHudVisible     = true;

// Modales (Carta Secreta y Revelacion de Oraculo)
static lv_obj_t *s_letterOverlay     = nullptr;
static lv_obj_t *s_lblLetterBadge    = nullptr;
static lv_obj_t *s_lblLetterMeta     = nullptr;
static lv_obj_t *s_lblLetterBody     = nullptr;
static lv_obj_t *s_lblLetterSave     = nullptr;

static lv_obj_t *s_oracleOverlay     = nullptr;
static lv_obj_t *s_lblOracleModalHdr = nullptr;
static lv_obj_t *s_lblModalBook      = nullptr;
static lv_obj_t *s_lblModalPages     = nullptr;
static lv_obj_t *s_lblModalStart     = nullptr;
static lv_obj_t *s_lblModalLater     = nullptr;

// Modal 3 & 4: Selector de Redes WiFi + Teclado Tactil de Contrasena
static lv_obj_t *s_wifiPickerOverlay = nullptr;
static lv_obj_t *s_lblWifiPickerHdr  = nullptr;
static lv_obj_t *s_wifiListCont      = nullptr;

static lv_obj_t *s_wifiPassOverlay   = nullptr;
static lv_obj_t *s_lblWifiPassSsid   = nullptr;
static lv_obj_t *s_taWifiPass        = nullptr;
static lv_obj_t *s_lblPassEye        = nullptr;
static lv_obj_t *s_lblWifiConnBtn    = nullptr;
static lv_obj_t *s_lblWifiCancelBtn  = nullptr;
static lv_obj_t *s_kbWifi            = nullptr;
static String    s_pendingWifiSsid   = "";
static bool      s_pendingWifiSaved  = false;
static bool      s_passMaskEnabled   = false;

// Modal 5: Ficha Detallada de Libro + Portada (con animacion ligera)
static lv_obj_t     *s_bookDetailOverlay   = nullptr;
static lv_obj_t     *s_bookDetailCard      = nullptr;
static lv_obj_t     *s_imgDetailCover      = nullptr;
static lv_obj_t     *s_detailCoverFallback = nullptr;
static lv_obj_t     *s_lblDetailCoverTitle = nullptr;
static lv_obj_t     *s_lblDetailTitle      = nullptr;
static lv_obj_t     *s_lblDetailAuthor     = nullptr;
static lv_obj_t     *s_lblDetailMeta       = nullptr;
static lv_obj_t     *s_lblDetailReadBtn    = nullptr;
static lv_obj_t     *s_lblDetailCloseBtn   = nullptr;
static int           s_detailBookIdx       = -1;
static uint8_t      *s_detailCoverBuf      = nullptr;
static lv_img_dsc_t  s_detailCoverDsc      = {};

struct ShelfCoverThumb {
    uint8_t      *buf = nullptr;
    lv_img_dsc_t  dsc = {};
};
static std::vector<ShelfCoverThumb> s_shelfThumbs;

// Forward declarations
static void applyLanguageStrings();
static void refreshAllViews();
static void refreshHomeView();
static void rebuildBookshelfView();
static void rebuildQuotesView();
static void refreshSpotifyView();
static void updateSpotifyLiveProgress1Hz();
static void refreshSettingsView();
static void rebuildWifiPickerList();
static void updateHeaderStatus();
static void setEnvelopeAnimation(bool enable);
static void openLetterModal();
static void openOracleResultModal(int bookIdx);
static void switchTab(uint8_t tabIdx);
static void selectWheelPanel(uint16_t idx);

// ============================================================================
// Animacion del Sobre Lacrado
// ============================================================================
static void env_anim_y_cb(void *var, int32_t v) {
    lv_obj_set_style_translate_y((lv_obj_t *)var, (lv_coord_t)v, 0);
}

static void setEnvelopeAnimation(bool enable) {
    if (!s_btnEnvelope) return;

    if (enable && !s_envAnimating) {
        s_envAnimating = true;
        if (s_badgeDot) lv_obj_clear_flag(s_badgeDot, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_border_width(s_btnEnvelope, 2, 0);
        lv_obj_set_style_border_color(s_btnEnvelope, lv_color_hex(HEX_GOLD), 0);

        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_btnEnvelope);
        lv_anim_set_values(&a, -3, 3);
        lv_anim_set_time(&a, 480);
        lv_anim_set_playback_time(&a, 480);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
        lv_anim_set_exec_cb(&a, env_anim_y_cb);
        lv_anim_start(&a);
    } else if (!enable && s_envAnimating) {
        s_envAnimating = false;
        lv_anim_del(s_btnEnvelope, env_anim_y_cb);
        lv_obj_set_style_translate_y(s_btnEnvelope, 0, 0);
        lv_obj_set_style_border_width(s_btnEnvelope, 1, 0);
        if (s_badgeDot) lv_obj_add_flag(s_badgeDot, LV_OBJ_FLAG_HIDDEN);
    } else if (!enable && s_badgeDot) {
        lv_obj_add_flag(s_badgeDot, LV_OBJ_FLAG_HIDDEN);
    }
}

// ============================================================================
// Temporizador de Sesion de Lectura (1 Hz ligero en Core 1)
// ============================================================================
static void refreshTimerLabels() {
    if (!s_lblTimerClock) return;
    uint32_t mm = s_timerRemainSec / 60U;
    uint32_t ss = s_timerRemainSec % 60U;
    char buf[16];
    snprintf(buf, sizeof(buf), "%02u:%02u", (unsigned)mm, (unsigned)ss);
    lv_label_set_text(s_lblTimerClock, buf);

    if (s_timerRemainSec == 0) {
        lv_label_set_text(s_lblTimerState, tr().timerDone);
        lv_obj_set_style_text_color(s_lblTimerState, lv_color_hex(HEX_GOLD), 0);
    } else if (s_timerRunning) {
        lv_label_set_text(s_lblTimerState, tr().timerRunning);
        lv_obj_set_style_text_color(s_lblTimerState, lv_color_hex(HEX_SAGE), 0);
    } else {
        lv_label_set_text(s_lblTimerState, tr().timerReady);
        lv_obj_set_style_text_color(s_lblTimerState, lv_color_hex(HEX_INK_MUTED), 0);
    }

    if (s_lblTimerToggleBtn) {
        char bBuf[32];
        snprintf(bBuf, sizeof(bBuf), "%s %s",
                 s_timerRunning ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY,
                 s_timerRunning ? tr().timerPauseBtn : tr().timerStartBtn);
        lv_label_set_text(s_lblTimerToggleBtn, bBuf);
    }
}

static void focusTimerTickCb(lv_timer_t *t) {
    (void)t;
    ui_spotify_tick_1hz();

    if (!s_timerRunning) return;

    if (s_timerRemainSec > 0) {
        s_timerRemainSec--;
    }
    if (s_timerRemainSec == 0) {
        s_timerRunning = false;
    }
    refreshTimerLabels();
    updateHeaderStatus();
}

// ============================================================================
// Callbacks Generales y de la Ruleta de Opciones
// ============================================================================
static void onTabClicked(lv_event_t *e) {
    uint8_t idx = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    switchTab(idx);
}

static void onSettingsBtnClicked(lv_event_t *e) {
    (void)e;
    if (s_activeTab == 4) {
        switchTab(0);
    } else {
        refreshSettingsView();
        switchTab(4);
    }
}

static void applyBrightnessChange(uint8_t pct, bool persistNow) {
    if (pct < 5) pct = 5;
    if (pct > 100) pct = 100;
    hal_display_set_brightness_pct(pct);
    s_snap.brightnessPct = pct;
    s_snap.nightMode     = (pct <= 20);
    if (persistNow) {
        backend_set_brightness_pref(pct);
    }
    updateHeaderStatus();
    if (s_lblOptBriVal) {
        char bBuf[12];
        snprintf(bBuf, sizeof(bBuf), "%u%%", (unsigned)pct);
        lv_label_set_text(s_lblOptBriVal, bBuf);
    }
    if (s_sliderOptBri && lv_slider_get_value(s_sliderOptBri) != (int32_t)pct) {
        lv_slider_set_value(s_sliderOptBri, pct, LV_ANIM_ON);
    }
}

static void onNightModeClicked(lv_event_t *e) {
    (void)e;
    bool nextNight = !hal_display_is_night_mode();
    uint8_t pct    = nextNight ? LCD_BRIGHTNESS_NIGHT_PCT : LCD_BRIGHTNESS_DAY_PCT;
    applyBrightnessChange(pct, true);
}

static void onOptRollerChanged(lv_event_t *e) {
    (void)e;
    if (!s_optRoller) return;
    uint16_t sel = lv_roller_get_selected(s_optRoller);
    selectWheelPanel(sel);
}

static void onOptBrightnessSlider(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    int32_t val = lv_slider_get_value(s_sliderOptBri);
    if (code == LV_EVENT_PRESSING || code == LV_EVENT_VALUE_CHANGED) {
        applyBrightnessChange((uint8_t)val, false);
    } else if (code == LV_EVENT_RELEASED) {
        applyBrightnessChange((uint8_t)val, true);
    }
}

static void onBrightnessPresetClicked(lv_event_t *e) {
    uint8_t pct = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    applyBrightnessChange(pct, true);
}

static void onLanguageSelected(lv_event_t *e) {
    AppLang lang = (AppLang)(uintptr_t)lv_event_get_user_data(e);
    if (s_snap.language == lang) return;
    s_snap.language = lang;
    backend_set_language(lang);
    applyLanguageStrings();
    refreshAllViews();
}

static void onWifiReconnectClicked(lv_event_t *e) {
    (void)e;
    backend_request_wifi_reconnect();
    if (s_lblWifiState) {
        lv_label_set_text(s_lblWifiState, tr().wifiConnecting);
    }
}

static void onOpenWifiPickerClicked(lv_event_t *e) {
    (void)e;
    if (!s_wifiPickerOverlay) return;
    s_snap.wifiScanning = true;
    backend_request_wifi_scan();
    rebuildWifiPickerList();
    lv_obj_clear_flag(s_wifiPickerOverlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_wifiPickerOverlay);
}

static void onRefreshWifiScanClicked(lv_event_t *e) {
    (void)e;
    s_snap.wifiScanning = true;
    backend_request_wifi_scan();
    rebuildWifiPickerList();
}

static void onCloseWifiPickerClicked(lv_event_t *e) {
    (void)e;
    if (s_wifiPickerOverlay) {
        lv_obj_add_flag(s_wifiPickerOverlay, LV_OBJ_FLAG_HIDDEN);
    }
}

static void openWifiPasswordModal(const ScannedWifiNet &net) {
    if (!s_wifiPassOverlay || !s_taWifiPass) return;

    s_pendingWifiSsid  = net.ssid;
    s_pendingWifiSaved = net.isSaved;
    s_passMaskEnabled  = false; // Mostrar caracteres por defecto para evitar errores al teclear

    String hdr = String(LV_SYMBOL_WIFI " ") + net.ssid;
    if (net.isSaved) {
        hdr += "  ";
        hdr += tr().wifiSavedTag;
    }
    lv_label_set_text(s_lblWifiPassSsid, hdr.c_str());

    lv_textarea_set_text(s_taWifiPass, "");
    lv_textarea_set_password_mode(s_taWifiPass, false);
    lv_textarea_set_placeholder_text(s_taWifiPass, tr().wifiPassPlaceholder);
    if (s_lblPassEye) {
        lv_label_set_text(s_lblPassEye, LV_SYMBOL_EYE_OPEN);
    }
    if (s_kbWifi) {
        lv_keyboard_set_textarea(s_kbWifi, s_taWifiPass);
        lv_keyboard_set_mode(s_kbWifi, LV_KEYBOARD_MODE_TEXT_LOWER);
    }

    lv_obj_clear_flag(s_wifiPassOverlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_wifiPassOverlay);
}

static void onWifiNetItemClicked(lv_event_t *e) {
    size_t idx = (size_t)(uintptr_t)lv_event_get_user_data(e);
    if (idx >= s_snap.scannedNetworks.size()) return;

    const ScannedWifiNet &net = s_snap.scannedNetworks[idx];
    if (net.isOpen) {
        backend_connect_wifi(net.ssid, "", false);
        if (s_wifiPickerOverlay) lv_obj_add_flag(s_wifiPickerOverlay, LV_OBJ_FLAG_HIDDEN);
        refreshSettingsView();
        return;
    }

    openWifiPasswordModal(net);
}

static void onTogglePassEyeClicked(lv_event_t *e) {
    (void)e;
    if (!s_taWifiPass) return;
    s_passMaskEnabled = !s_passMaskEnabled;
    lv_textarea_set_password_mode(s_taWifiPass, s_passMaskEnabled);
    if (s_lblPassEye) {
        lv_label_set_text(s_lblPassEye, s_passMaskEnabled ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
    }
}

static void submitWifiPasswordAndConnect() {
    if (!s_taWifiPass || s_pendingWifiSsid.length() == 0) return;
    String typedPass(lv_textarea_get_text(s_taWifiPass));

    // Si la red ya estaba guardada y se deja el campo vacio, reutiliza la clave guardada
    backend_connect_wifi(s_pendingWifiSsid, typedPass, s_pendingWifiSaved);

    if (s_wifiPassOverlay) lv_obj_add_flag(s_wifiPassOverlay, LV_OBJ_FLAG_HIDDEN);
    if (s_wifiPickerOverlay) lv_obj_add_flag(s_wifiPickerOverlay, LV_OBJ_FLAG_HIDDEN);
    s_snap.wifiConnecting = true;
    s_snap.wifiSsid       = s_pendingWifiSsid;
    refreshSettingsView();
}

static void onSubmitWifiPassClicked(lv_event_t *e) {
    (void)e;
    submitWifiPasswordAndConnect();
}

static void onCancelWifiPassClicked(lv_event_t *e) {
    (void)e;
    if (s_wifiPassOverlay) {
        lv_obj_add_flag(s_wifiPassOverlay, LV_OBJ_FLAG_HIDDEN);
    }
}

static void onWifiKeyboardEvent(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) {
        submitWifiPasswordAndConnect();
    } else if (code == LV_EVENT_CANCEL) {
        if (s_wifiPassOverlay) {
            lv_obj_add_flag(s_wifiPassOverlay, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void onTimerPresetClicked(lv_event_t *e) {
    uint32_t mins = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    s_timerRunning   = false;
    s_timerPresetSec = mins * 60U;
    s_timerRemainSec = s_timerPresetSec;

    static const uint32_t kMins[3] = {15, 25, 45};
    for (int i = 0; i < 3; ++i) {
        if (s_btnTimerPresets[i]) {
            bool sel = (kMins[i] == mins);
            lv_obj_set_style_bg_color(s_btnTimerPresets[i],
                                      lv_color_hex(sel ? HEX_GOLD : HEX_PARCHMENT), 0);
        }
    }
    refreshTimerLabels();
    updateHeaderStatus();
}

static void onTimerToggleClicked(lv_event_t *e) {
    (void)e;
    if (s_timerRemainSec == 0) {
        s_timerRemainSec = s_timerPresetSec;
    }
    s_timerRunning = !s_timerRunning;
    refreshTimerLabels();
    updateHeaderStatus();
}

static void onTimerResetClicked(lv_event_t *e) {
    (void)e;
    s_timerRunning   = false;
    s_timerRemainSec = s_timerPresetSec;
    refreshTimerLabels();
    updateHeaderStatus();
}

static void onGoalDeltaClicked(lv_event_t *e) {
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    int nextGoal = (int)s_snap.dailyGoalPages + delta;
    if (nextGoal < 5) nextGoal = 5;
    if (nextGoal > 200) nextGoal = 200;
    s_snap.dailyGoalPages = (uint16_t)nextGoal;
    backend_set_daily_goal(s_snap.dailyGoalPages);
    refreshSettingsView();
    refreshHomeView();
}

static void onToggleFpsHudClicked(lv_event_t *e) {
    (void)e;
    s_fpsHudVisible = !s_fpsHudVisible;
    lv_obj_t *sysLayer = lv_layer_sys();
    if (sysLayer) {
        if (s_fpsHudVisible) lv_obj_clear_flag(sysLayer, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(sysLayer, LV_OBJ_FLAG_HIDDEN);
    }
    refreshSettingsView();
}

static void onEnvelopeClicked(lv_event_t *e) {
    (void)e;
    openLetterModal();
}

static void onCloseLetterClicked(lv_event_t *e) {
    (void)e;
    if (s_letterOverlay) {
        lv_obj_add_flag(s_letterOverlay, LV_OBJ_FLAG_HIDDEN);
    }
    s_snap.letter.unread = false;
    setEnvelopeAnimation(false);
    backend_mark_letter_read();
}

static const char *uiFormatBadgeStr(BookFormat fmt) {
    switch (fmt) {
        case BookFormat::EBOOK:  return tr().fmtEbook;
        case BookFormat::PDF:    return tr().fmtPdf;
        case BookFormat::FISICO:
        default:                 return tr().fmtPhysical;
    }
}

static uint32_t uiFormatBadgeHex(BookFormat fmt) {
    switch (fmt) {
        case BookFormat::EBOOK:  return HEX_SPINE_SLATE;
        case BookFormat::PDF:    return HEX_SPINE_TERRA;
        case BookFormat::FISICO:
        default:                 return HEX_WOOD;
    }
}

static void onBookFormatBadgeClicked(lv_event_t *e) {
    (void)e;
    if (s_snap.activeBookIndex < 0 || s_snap.activeBookIndex >= (int)s_snap.books.size()) return;
    backend_cycle_active_book_format();
}

static void updateBookLabelsForPage(uint16_t page, uint16_t total, uint16_t totalEstMinutes) {
    if (total == 0) total = 1;
    if (page > total) page = total;
    uint32_t pct = ((uint32_t)page * 100U) / (uint32_t)total;

    uint32_t remPages = (uint32_t)(total - page);
    uint32_t remMins  = ((uint32_t)totalEstMinutes * remPages + (total / 2U)) / (uint32_t)total;
    uint32_t remH     = remMins / 60U;
    uint32_t remM     = remMins % 60U;

    char bufOnlyPages[40];
    snprintf(bufOnlyPages, sizeof(bufOnlyPages), tr().pageFmt, (unsigned)page, (unsigned)total);

    char bufTime[36];
    snprintf(bufTime, sizeof(bufTime), tr().timeLeftFmt, (unsigned)remH, (unsigned)remM);

    char bufCombined[88];
    if (page >= total) {
        snprintf(bufCombined, sizeof(bufCombined), "%s", bufOnlyPages);
    } else {
        snprintf(bufCombined, sizeof(bufCombined), "%s  \xE2\x80\xA2  %s", bufOnlyPages, bufTime);
    }
    lv_label_set_text(s_lblBookPages, bufCombined);

    char bufPct[16];
    snprintf(bufPct, sizeof(bufPct), "%u%%", (unsigned)pct);
    lv_label_set_text(s_lblBookPct, bufPct);

    char stBuf[40];
    if (page >= total) {
        snprintf(stBuf, sizeof(stBuf), "%s %s", LV_SYMBOL_OK, tr().statusDone);
        lv_label_set_text(s_lblBookStatus, stBuf);
        lv_obj_set_style_bg_color(s_lblBookStatus, lv_color_hex(HEX_GOLD), 0);
        lv_obj_set_style_text_color(s_lblBookStatus, lv_color_hex(HEX_INK), 0);
    } else {
        snprintf(stBuf, sizeof(stBuf), "%s %s", LV_SYMBOL_EDIT, tr().statusReading);
        lv_label_set_text(s_lblBookStatus, stBuf);
        lv_obj_set_style_bg_color(s_lblBookStatus, lv_color_hex(HEX_SAGE), 0);
        lv_obj_set_style_text_color(s_lblBookStatus, lv_color_hex(HEX_CARD_CREAM), 0);
    }
}

static void onSliderEvent(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (s_snap.activeBookIndex < 0 || s_snap.activeBookIndex >= (int)s_snap.books.size()) {
        return;
    }

    BookEntry &b = s_snap.books[s_snap.activeBookIndex];
    int32_t val  = lv_slider_get_value(s_sliderBook);
    if (val < 0) val = 0;
    if (val > b.totalPages) val = b.totalPages;

    if (code == LV_EVENT_PRESSING || code == LV_EVENT_VALUE_CHANGED) {
        s_sliderDragging = true;
        updateBookLabelsForPage((uint16_t)val, b.totalPages, b.estMinutes);
    } else if (code == LV_EVENT_RELEASED) {
        s_sliderDragging = false;
        bool wasDone = b.completed;
        if ((uint16_t)val > b.currentPage) {
            s_snap.pagesReadToday += ((uint16_t)val - b.currentPage);
        }
        b.currentPage = (uint16_t)val;
        b.completed   = (b.currentPage >= b.totalPages);
        updateBookLabelsForPage(b.currentPage, b.totalPages, b.estMinutes);
        backend_update_active_book_page(b.currentPage);

        refreshHomeView();
        if (wasDone != b.completed) {
            rebuildBookshelfView();
        }
    }
}

static void onStepPageClicked(lv_event_t *e) {
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_snap.activeBookIndex < 0 || s_snap.activeBookIndex >= (int)s_snap.books.size()) {
        return;
    }
    BookEntry &b = s_snap.books[s_snap.activeBookIndex];
    int nextPage = (int)b.currentPage + delta;
    if (nextPage < 0) nextPage = 0;
    if (nextPage > (int)b.totalPages) nextPage = b.totalPages;

    bool wasDone = b.completed;
    if (nextPage > (int)b.currentPage) {
        s_snap.pagesReadToday += (uint16_t)(nextPage - (int)b.currentPage);
    }
    b.currentPage = (uint16_t)nextPage;
    b.completed   = (b.currentPage >= b.totalPages);

    lv_slider_set_value(s_sliderBook, b.currentPage, LV_ANIM_ON);
    updateBookLabelsForPage(b.currentPage, b.totalPages, b.estMinutes);
    backend_update_active_book_page(b.currentPage);

    refreshHomeView();
    if (wasDone != b.completed) {
        rebuildBookshelfView();
    }
}

static void openBookDetailModal(int bookIdx);

static void onBookSpineClicked(lv_event_t *e) {
    int bookIdx = (int)(intptr_t)lv_event_get_user_data(e);
    if (bookIdx < 0 || bookIdx >= (int)s_snap.books.size()) return;
    openBookDetailModal(bookIdx);
}

// ============================================================================
// Oraculo TBR Animado (Pantalla 2)
// ============================================================================
static void highlightPendingSpine(int posInPending) {
    for (size_t i = 0; i < s_pendingSpines.size(); ++i) {
        lv_obj_t *btn = s_pendingSpines[i].btn;
        if ((int)i == posInPending) {
            lv_obj_set_style_border_width(btn, 3, 0);
            lv_obj_set_style_border_color(btn, lv_color_hex(HEX_GOLD), 0);
            lv_obj_set_style_translate_y(btn, -4, 0);
            lv_obj_scroll_to_view(btn, LV_ANIM_ON);
        } else {
            bool isActive = (s_pendingSpines[i].bookIndex == s_snap.activeBookIndex);
            lv_obj_set_style_border_width(btn, isActive ? 2 : 1, 0);
            lv_obj_set_style_border_color(btn, lv_color_hex(isActive ? HEX_GOLD : HEX_WOOD_DARK), 0);
            lv_obj_set_style_translate_y(btn, 0, 0);
        }
    }
}

static void oracleTimerCb(lv_timer_t *t) {
    (void)t;
    if (s_pendingSpines.empty()) {
        lv_timer_del(s_oracleTimer);
        s_oracleTimer = nullptr;
        return;
    }

    const int count      = (int)s_pendingSpines.size();
    const int totalSteps = 12 + s_oracleTargetPos;
    int curPos           = s_oracleStep % count;

    highlightPendingSpine(curPos);
    int bIdx = s_pendingSpines[curPos].bookIndex;
    if (bIdx >= 0 && bIdx < (int)s_snap.books.size()) {
        lv_label_set_text(s_lblOraclePick, s_snap.books[bIdx].title.c_str());
    }

    if (s_oracleStep >= totalSteps && curPos == s_oracleTargetPos) {
        lv_timer_del(s_oracleTimer);
        s_oracleTimer     = nullptr;
        s_chosenBookIndex = bIdx;
        lv_label_set_text(s_lblOracleSub, tr().oracleChosenSub);
        openOracleResultModal(bIdx);
        return;
    }

    s_oracleStep++;
    uint32_t nextPeriod = 70U + (uint32_t)(s_oracleStep * 14);
    lv_timer_set_period(s_oracleTimer, nextPeriod);
}

static void onOracleBtnClicked(lv_event_t *e) {
    (void)e;
    if (s_oracleTimer) return;

    if (s_pendingSpines.empty()) {
        lv_label_set_text(s_lblOraclePick, tr().oracleNoneTitle);
        lv_label_set_text(s_lblOracleSub, tr().oracleNoneSub);
        return;
    }

    s_oracleStep      = 0;
    s_oracleTargetPos = (int)(esp_random() % s_pendingSpines.size());
    lv_label_set_text(s_lblOracleSub, tr().oracleSpinning);

    if (s_pendingSpines.size() == 1) {
        highlightPendingSpine(0);
        s_chosenBookIndex = s_pendingSpines[0].bookIndex;
        lv_label_set_text(s_lblOraclePick, s_snap.books[s_chosenBookIndex].title.c_str());
        lv_label_set_text(s_lblOracleSub, tr().oracleSingleSub);
        openOracleResultModal(s_chosenBookIndex);
        return;
    }

    s_oracleTimer = lv_timer_create(oracleTimerCb, 70, nullptr);
}

static void onAcceptOracleBook(lv_event_t *e) {
    (void)e;
    if (s_oracleOverlay) {
        lv_obj_add_flag(s_oracleOverlay, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_chosenBookIndex >= 0 && s_chosenBookIndex < (int)s_snap.books.size()) {
        s_snap.activeBookIndex = s_chosenBookIndex;
        backend_set_active_book(s_chosenBookIndex);
        refreshHomeView();
        rebuildBookshelfView();
        switchTab(0);
    }
}

static void onCloseOracleModal(lv_event_t *e) {
    (void)e;
    if (s_oracleOverlay) {
        lv_obj_add_flag(s_oracleOverlay, LV_OBJ_FLAG_HIDDEN);
    }
}

static void onQuoteNavClicked(lv_event_t *e) {
    int dir = (int)(intptr_t)lv_event_get_user_data(e);
    if (!s_quotesCarousel) return;
    lv_coord_t step = 366 * dir;
    lv_obj_scroll_by_bounded(s_quotesCarousel, -step, 0, LV_ANIM_ON);
}

// ============================================================================
// ============================================================================
// Delegacion limpia al modulo interactivo ui_spotify (Core 1)
// ============================================================================
static void refreshSpotifyView() {
    ui_spotify_refresh(s_snap);
}

// ============================================================================
// Internacionalizacion Dinamica (ES / IT / EN) y Refresco
// ============================================================================
static void applyLanguageStrings() {
    const UiStrings &t = tr();

    if (s_tabLbls[0]) lv_label_set_text(s_tabLbls[0], t.tabHome);
    if (s_tabLbls[1]) lv_label_set_text(s_tabLbls[1], t.tabShelf);
    if (s_tabLbls[2]) lv_label_set_text(s_tabLbls[2], t.tabQuotes);
    if (s_tabLbls[3]) {
        char mTab[32];
        snprintf(mTab, sizeof(mTab), "%s %s", LV_SYMBOL_AUDIO, t.tabMusic);
        lv_label_set_text(s_tabLbls[3], mTab);
    }

    ui_spotify_apply_language(s_snap.language);

    if (s_lblHomeHdr) lv_label_set_text(s_lblHomeHdr, t.homeHeader);
    if (s_lblShelfS1) lv_label_set_text(s_lblShelfS1, t.shelfPendingHdr);
    if (s_lblShelfS2) lv_label_set_text(s_lblShelfS2, t.shelfReadHdr);
    if (s_lblOracleHdr) lv_label_set_text(s_lblOracleHdr, t.oracleHeader);
    if (s_lblOraclePick && s_chosenBookIndex < 0) {
        lv_label_set_text(s_lblOraclePick, t.oracleIdle);
    }
    if (s_lblOracleBtn) {
        char oBtn[40];
        snprintf(oBtn, sizeof(oBtn), "%s %s", LV_SYMBOL_SHUFFLE, t.oracleBtn);
        lv_label_set_text(s_lblOracleBtn, oBtn);
    }

    // Modales
    if (s_lblLetterBadge) {
        char wBuf[40];
        snprintf(wBuf, sizeof(wBuf), "%s %s", LV_SYMBOL_ENVELOPE, t.letterBadge);
        lv_label_set_text(s_lblLetterBadge, wBuf);
    }
    if (s_lblLetterSave) {
        char sBuf[48];
        snprintf(sBuf, sizeof(sBuf), "%s %s", LV_SYMBOL_OK, t.letterSaveBtn);
        lv_label_set_text(s_lblLetterSave, sBuf);
    }
    if (s_lblOracleModalHdr) lv_label_set_text(s_lblOracleModalHdr, t.oracleModalHdr);
    if (s_lblModalStart) {
        char stB[40];
        snprintf(stB, sizeof(stB), "%s %s", LV_SYMBOL_OK, t.oracleStartBtn);
        lv_label_set_text(s_lblModalStart, stB);
    }
    if (s_lblModalLater) lv_label_set_text(s_lblModalLater, t.oracleLaterBtn);

    // Ruleta de Opciones (preservando el indice seleccionado)
    if (s_optRoller) {
        uint16_t curSel = lv_roller_get_selected(s_optRoller);
        lv_roller_set_options(s_optRoller, t.rollerOptions, LV_ROLLER_MODE_INFINITE);
        lv_roller_set_selected(s_optRoller, curSel, LV_ANIM_OFF);
    }

    if (s_lblOptBriTitle) lv_label_set_text(s_lblOptBriTitle, t.optBrightnessTitle);
    if (s_lblOptBriSub)   lv_label_set_text(s_lblOptBriSub, t.optBrightnessSub);
    if (s_lblPresetBtns[0]) lv_label_set_text(s_lblPresetBtns[0], t.presetNight);
    if (s_lblPresetBtns[1]) lv_label_set_text(s_lblPresetBtns[1], t.presetWarm);
    if (s_lblPresetBtns[2]) lv_label_set_text(s_lblPresetBtns[2], t.presetDay);

    if (s_lblOptLangTitle) lv_label_set_text(s_lblOptLangTitle, t.optLangTitle);
    if (s_lblOptLangSub)   lv_label_set_text(s_lblOptLangSub, t.optLangSub);

    if (s_lblOptWifiTitle) lv_label_set_text(s_lblOptWifiTitle, t.optWifiTitle);
    if (s_lblWifiScanBtn) {
        char scBuf[48];
        snprintf(scBuf, sizeof(scBuf), "%s %s", LV_SYMBOL_WIFI, t.wifiScanBtn);
        lv_label_set_text(s_lblWifiScanBtn, scBuf);
    }
    if (s_lblWifiReconnBtn) {
        lv_label_set_text(s_lblWifiReconnBtn, LV_SYMBOL_REFRESH);
    }
    if (s_lblWifiPickerHdr) lv_label_set_text(s_lblWifiPickerHdr, t.wifiPickerHdr);
    if (s_lblWifiConnBtn) {
        char cBuf[32];
        snprintf(cBuf, sizeof(cBuf), "%s %s", LV_SYMBOL_OK, t.wifiConnectBtn);
        lv_label_set_text(s_lblWifiConnBtn, cBuf);
    }
    if (s_lblWifiCancelBtn) lv_label_set_text(s_lblWifiCancelBtn, t.wifiCancelBtn);

    if (s_lblOptTimerTitle) lv_label_set_text(s_lblOptTimerTitle, t.optTimerTitle);
    if (s_lblTimerResetBtn) lv_label_set_text(s_lblTimerResetBtn, t.timerResetBtn);
    refreshTimerLabels();

    if (s_lblOptGoalTitle) lv_label_set_text(s_lblOptGoalTitle, t.optGoalTitle);
    if (s_lblOptBotTitle)  lv_label_set_text(s_lblOptBotTitle, t.optBotTitle);
}

static void switchTab(uint8_t tabIdx) {
    if (tabIdx > 4) tabIdx = 0;
    s_activeTab = tabIdx;
    backend_set_spotify_tab_visible(tabIdx == 3);

    for (uint8_t i = 0; i < 5; ++i) {
        if (s_views[i]) {
            if (i == tabIdx) lv_obj_clear_flag(s_views[i], LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(s_views[i], LV_OBJ_FLAG_HIDDEN);
        }
    }

    for (uint8_t i = 0; i < 4; ++i) {
        if (s_tabBtns[i]) {
            if (i == tabIdx) {
                lv_obj_set_style_bg_color(s_tabBtns[i], lv_color_hex(HEX_PARCHMENT), 0);
                lv_obj_set_style_text_color(s_tabBtns[i], lv_color_hex(HEX_INK), 0);
                lv_obj_set_style_border_width(s_tabBtns[i], 2, 0);
                lv_obj_set_style_border_color(s_tabBtns[i], lv_color_hex(HEX_GOLD), 0);
            } else {
                lv_obj_set_style_bg_color(s_tabBtns[i], lv_color_hex(HEX_WOOD_DARK), 0);
                lv_obj_set_style_text_color(s_tabBtns[i], lv_color_hex(HEX_PARCHMENT), 0);
                lv_obj_set_style_border_width(s_tabBtns[i], 0, 0);
            }
        }
    }

    if (s_btnSettings) {
        if (tabIdx == 4) {
            lv_obj_set_style_bg_color(s_btnSettings, lv_color_hex(HEX_GOLD), 0);
            lv_obj_set_style_text_color(s_btnSettings, lv_color_hex(HEX_INK), 0);
        } else {
            lv_obj_set_style_bg_color(s_btnSettings, lv_color_hex(HEX_WOOD_DARK), 0);
            lv_obj_set_style_text_color(s_btnSettings, lv_color_hex(HEX_GOLD), 0);
        }
    }
}

static void selectWheelPanel(uint16_t idx) {
    if (idx > 5) idx = 0;
    s_activeOptIdx = idx;
    for (uint16_t i = 0; i < 6; ++i) {
        if (s_optPanels[i]) {
            if (i == idx) lv_obj_clear_flag(s_optPanels[i], LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(s_optPanels[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    refreshSettingsView();
}

static void updateHeaderStatus() {
    if (s_lblClockWifi) {
        char buf[36];
        if (s_timerRunning) {
            snprintf(buf, sizeof(buf), "%s %02u:%02u",
                     LV_SYMBOL_BELL,
                     (unsigned)(s_timerRemainSec / 60U),
                     (unsigned)(s_timerRemainSec % 60U));
            lv_label_set_text(s_lblClockWifi, buf);
            lv_obj_set_style_text_color(s_lblClockWifi, lv_color_hex(HEX_GOLD), 0);
        } else {
            snprintf(buf, sizeof(buf), "%s %s",
                     s_snap.wifiConnected ? LV_SYMBOL_WIFI : "o",
                     s_snap.timeStr.c_str());
            lv_label_set_text(s_lblClockWifi, buf);
            lv_obj_set_style_text_color(
                s_lblClockWifi,
                lv_color_hex(s_snap.wifiConnected ? HEX_GOLD : HEX_PAPER_RULE),
                0
            );
        }
    }

    if (s_btnNight && s_lblNight) {
        char nBuf[24];
        if (s_snap.nightMode) {
            snprintf(nBuf, sizeof(nBuf), "%s %u%%", LV_SYMBOL_EYE_CLOSE, (unsigned)s_snap.brightnessPct);
            lv_label_set_text(s_lblNight, nBuf);
            lv_obj_set_style_bg_color(s_btnNight, lv_color_hex(HEX_INK), 0);
            lv_obj_set_style_text_color(s_lblNight, lv_color_hex(HEX_GOLD), 0);
        } else if (s_snap.brightnessPct < 95) {
            snprintf(nBuf, sizeof(nBuf), "%s %u%%", LV_SYMBOL_EYE_OPEN, (unsigned)s_snap.brightnessPct);
            lv_label_set_text(s_lblNight, nBuf);
            lv_obj_set_style_bg_color(s_btnNight, lv_color_hex(HEX_SAGE), 0);
            lv_obj_set_style_text_color(s_lblNight, lv_color_hex(HEX_CARD_CREAM), 0);
        } else {
            snprintf(nBuf, sizeof(nBuf), "%s %s", LV_SYMBOL_EYE_OPEN, tr().btnDay);
            lv_label_set_text(s_lblNight, nBuf);
            lv_obj_set_style_bg_color(s_btnNight, lv_color_hex(HEX_SAGE), 0);
            lv_obj_set_style_text_color(s_lblNight, lv_color_hex(HEX_CARD_CREAM), 0);
        }
    }

    setEnvelopeAnimation(s_snap.letter.unread);
}

static void refreshHomeView() {
    if (!s_lblBookTitle) return;

    uint16_t readCount    = 0;
    uint16_t pendingCount = 0;
    for (const auto &b : s_snap.books) {
        if (b.completed) readCount++;
        else pendingCount++;
    }

    char sumBuf[96];
    snprintf(sumBuf, sizeof(sumBuf),
             tr().summaryFmt,
             (unsigned)readCount,
             (unsigned)pendingCount,
             (unsigned)s_snap.pagesReadToday,
             (unsigned)s_snap.dailyGoalPages);
    lv_label_set_text(s_lblSummary, sumBuf);

    if (s_snap.activeBookIndex < 0 || s_snap.activeBookIndex >= (int)s_snap.books.size()) {
        lv_label_set_text(s_lblBookTitle, tr().emptyBookHint);
        if (s_lblBookAuthor) lv_label_set_text(s_lblBookAuthor, "");
        if (s_lblBookFormat) lv_obj_add_flag(s_lblBookFormat, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_lblBookPages, tr().noActiveBook);
        lv_label_set_text(s_lblBookPct, "0%");
        lv_slider_set_range(s_sliderBook, 0, 100);
        lv_slider_set_value(s_sliderBook, 0, LV_ANIM_OFF);
        return;
    }

    const BookEntry &b = s_snap.books[s_snap.activeBookIndex];
    lv_label_set_text(s_lblBookTitle, b.title.c_str());
    if (s_lblBookAuthor) {
        lv_label_set_text(s_lblBookAuthor, b.author.c_str());
    }
    if (s_lblBookFormat) {
        lv_obj_clear_flag(s_lblBookFormat, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_lblBookFormat, uiFormatBadgeStr(b.format));
        lv_obj_set_style_bg_color(s_lblBookFormat, lv_color_hex(uiFormatBadgeHex(b.format)), 0);
    }

    if (!s_sliderDragging) {
        lv_slider_set_range(s_sliderBook, 0, (int32_t)b.totalPages);
        lv_slider_set_value(s_sliderBook, (int32_t)b.currentPage, LV_ANIM_OFF);
        updateBookLabelsForPage(b.currentPage, b.totalPages, b.estMinutes);
    }
}

static lv_obj_t *createBookSpine(lv_obj_t *parent, const BookEntry &book, int bookIdx, uint32_t spineHex) {
    bool isActive = (bookIdx == s_snap.activeBookIndex);

    // Si el libro tiene portada guardada, mostrar miniatura 46x66 directamente en la estanteria
    if (book.coverPath.length() > 0) {
        uint8_t *tBuf = (uint8_t *)heap_caps_malloc(COVER_THUMB_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (tBuf && cover_load_thumb_rgb565_from_fs(book.coverPath, tBuf, COVER_THUMB_BYTES)) {
            ShelfCoverThumb item;
            item.buf = tBuf;
            item.dsc.header.always_zero = 0;
            item.dsc.header.w           = COVER_THUMB_WIDTH;
            item.dsc.header.h           = COVER_THUMB_HEIGHT;
            item.dsc.header.cf          = LV_IMG_CF_TRUE_COLOR;
            item.dsc.data_size          = COVER_THUMB_BYTES;
            item.dsc.data               = tBuf;
            s_shelfThumbs.push_back(item);
            const lv_img_dsc_t *dscPtr = &s_shelfThumbs.back().dsc;

            lv_obj_t *btn = lv_btn_create(parent);
            lv_obj_set_size(btn, COVER_THUMB_WIDTH + 4, COVER_THUMB_HEIGHT + 4);
            lv_obj_set_style_radius(btn, 4, 0);
            lv_obj_set_style_bg_color(btn, lv_color_hex(HEX_WOOD_DARK), 0);
            lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
            lv_obj_set_style_pad_all(btn, 0, 0);
            lv_obj_set_style_shadow_width(btn, 0, 0);
            lv_obj_set_style_border_width(btn, isActive ? 2 : 1, 0);
            lv_obj_set_style_border_color(btn, lv_color_hex(isActive ? HEX_GOLD : HEX_WOOD_DARK), 0);

            lv_obj_t *img = lv_img_create(btn);
            lv_img_set_src(img, dscPtr);
            lv_obj_center(img);

            if (book.completed) {
                lv_obj_t *doneBadge = lv_label_create(btn);
                lv_label_set_text(doneBadge, LV_SYMBOL_OK);
                lv_obj_set_style_text_font(doneBadge, &ui_font_12, 0);
                lv_obj_set_style_text_color(doneBadge, lv_color_hex(HEX_CARD_CREAM), 0);
                lv_obj_set_style_bg_color(doneBadge, lv_color_hex(HEX_SAGE), 0);
                lv_obj_set_style_bg_opa(doneBadge, LV_OPA_COVER, 0);
                lv_obj_set_style_radius(doneBadge, 3, 0);
                lv_obj_set_style_pad_hor(doneBadge, 2, 0);
                lv_obj_align(doneBadge, LV_ALIGN_TOP_RIGHT, -1, 1);
            }

            lv_obj_add_event_cb(btn, onBookSpineClicked, LV_EVENT_CLICKED, (void *)(intptr_t)bookIdx);
            return btn;
        }
        if (tBuf) heap_caps_free(tBuf);
    }

    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_size(btn, 66, 70);
    lv_obj_set_style_radius(btn, 4, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(spineHex), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(btn, 4, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);

    lv_obj_set_style_border_width(btn, isActive ? 2 : 1, 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(isActive ? HEX_GOLD : HEX_WOOD_DARK), 0);

    lv_obj_t *band = lv_obj_create(btn);
    lv_obj_set_size(band, lv_pct(100), 3);
    lv_obj_align(band, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(band, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(band, 0, 0);
    lv_obj_set_style_radius(band, 1, 0);
    lv_obj_clear_flag(band, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_obj_set_width(lbl, 58);
    lv_obj_align(lbl, LV_ALIGN_TOP_MID, 0, 6);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_height(lbl, 42);
    lv_obj_set_style_text_font(lbl, &ui_font_12, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(lbl, book.title.c_str());

    lv_obj_t *lblMeta = lv_label_create(btn);
    lv_obj_align(lblMeta, LV_ALIGN_BOTTOM_MID, 0, 1);
    lv_obj_set_style_text_font(lblMeta, &ui_font_12, 0);
    lv_obj_set_style_text_color(lblMeta, lv_color_hex(HEX_GOLD), 0);
    char metaBuf[24];
    char fmtCh = (book.format == BookFormat::EBOOK) ? 'E'
               : (book.format == BookFormat::PDF)   ? 'P' : 'F';
    if (book.completed) {
        snprintf(metaBuf, sizeof(metaBuf), LV_SYMBOL_OK " %c %u", fmtCh, (unsigned)book.totalPages);
    } else {
        snprintf(metaBuf, sizeof(metaBuf), "%c %up", fmtCh, (unsigned)book.totalPages);
    }
    lv_label_set_text(lblMeta, metaBuf);

    lv_obj_add_event_cb(btn, onBookSpineClicked, LV_EVENT_CLICKED, (void *)(intptr_t)bookIdx);
    return btn;
}

static void rebuildBookshelfView() {
    if (!s_shelfPending || !s_shelfRead) return;

    if (s_oracleTimer) {
        lv_timer_del(s_oracleTimer);
        s_oracleTimer = nullptr;
    }
    s_pendingSpines.clear();

    lv_obj_clean(s_shelfPending);
    lv_obj_clean(s_shelfRead);
    for (auto &t : s_shelfThumbs) {
        if (t.buf) heap_caps_free(t.buf);
    }
    s_shelfThumbs.clear();
    s_shelfThumbs.reserve(s_snap.books.size());

    static const uint32_t kPendingPalette[] = {
        HEX_WOOD, HEX_SPINE_TERRA, HEX_SPINE_SLATE, 0x7A6248
    };

    size_t pColorIdx = 0;
    size_t readAdded = 0;

    for (size_t i = 0; i < s_snap.books.size(); ++i) {
        const BookEntry &b = s_snap.books[i];
        if (!b.completed) {
            uint32_t col = kPendingPalette[pColorIdx % 4];
            pColorIdx++;
            lv_obj_t *sp = createBookSpine(s_shelfPending, b, (int)i, col);
            s_pendingSpines.push_back({sp, (int)i});
        } else {
            createBookSpine(s_shelfRead, b, (int)i, HEX_SAGE);
            readAdded++;
        }
    }

    if (s_pendingSpines.empty()) {
        lv_obj_t *emptyLbl = lv_label_create(s_shelfPending);
        lv_label_set_text(emptyLbl, tr().shelfEmptyTbr);
        lv_obj_set_style_text_color(emptyLbl, lv_color_hex(HEX_INK_MUTED), 0);
        lv_obj_set_style_text_font(emptyLbl, &ui_font_12, 0);
    }

    if (readAdded == 0) {
        lv_obj_t *emptyRead = lv_label_create(s_shelfRead);
        lv_label_set_text(emptyRead, tr().shelfEmptyRead);
        lv_obj_set_style_text_color(emptyRead, lv_color_hex(HEX_INK_MUTED), 0);
        lv_obj_set_style_text_font(emptyRead, &ui_font_12, 0);
    }

    if (s_lblOracleSub) {
        char buf[48];
        snprintf(buf, sizeof(buf), tr().oraclePendingFmt, (unsigned)s_pendingSpines.size());
        lv_label_set_text(s_lblOracleSub, buf);
    }
}

static void rebuildQuotesView() {
    if (!s_quotesCarousel) return;
    lv_obj_clean(s_quotesCarousel);

    if (s_snap.quotes.empty()) {
        lv_obj_t *card = lv_obj_create(s_quotesCarousel);
        lv_obj_set_size(card, 366, 178);
        lv_obj_set_style_bg_color(card, lv_color_hex(HEX_CARD_CREAM), 0);
        lv_obj_set_style_border_color(card, lv_color_hex(HEX_GOLD), 0);
        lv_obj_set_style_border_width(card, 2, 0);

        lv_obj_t *lbl = lv_label_create(card);
        lv_label_set_text(lbl, tr().quotesEmpty);
        lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(lbl);
        return;
    }

    const size_t total = s_snap.quotes.size();
    for (size_t i = 0; i < total; ++i) {
        const QuoteEntry &q = s_snap.quotes[i];

        lv_obj_t *card = lv_obj_create(s_quotesCarousel);
        lv_obj_set_size(card, 366, 178);
        lv_obj_set_style_radius(card, 10, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(HEX_CARD_CREAM), 0);
        lv_obj_set_style_border_color(card, lv_color_hex(HEX_WOOD), 0);
        lv_obj_set_style_border_width(card, 2, 0);
        lv_obj_set_style_pad_all(card, 12, 0);
        lv_obj_set_scrollbar_mode(card, LV_SCROLLBAR_MODE_AUTO);

        lv_obj_t *quoteMark = lv_label_create(card);
        lv_label_set_text(quoteMark, tr().quoteHeader);
        lv_obj_set_style_text_font(quoteMark, &ui_font_12, 0);
        lv_obj_set_style_text_color(quoteMark, lv_color_hex(HEX_GOLD), 0);
        lv_obj_align(quoteMark, LV_ALIGN_TOP_LEFT, 2, 0);

        char idxBuf[24];
        snprintf(idxBuf, sizeof(idxBuf), "%u / %u", (unsigned)(i + 1), (unsigned)total);
        lv_obj_t *lblIdx = lv_label_create(card);
        lv_label_set_text(lblIdx, idxBuf);
        lv_obj_set_style_text_font(lblIdx, &ui_font_12, 0);
        lv_obj_set_style_text_color(lblIdx, lv_color_hex(HEX_SAGE), 0);
        lv_obj_align(lblIdx, LV_ALIGN_TOP_RIGHT, -2, 0);

        lv_obj_t *lblText = lv_label_create(card);
        lv_obj_set_width(lblText, 334);
        lv_label_set_long_mode(lblText, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(lblText, &ui_font_16, 0);
        lv_obj_set_style_text_color(lblText, lv_color_hex(HEX_INK), 0);
        lv_obj_set_style_text_align(lblText, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(lblText, q.text.c_str());
        lv_obj_align(lblText, LV_ALIGN_CENTER, 0, 2);

        lv_obj_t *lblFooter = lv_label_create(card);
        lv_obj_set_width(lblFooter, 334);
        lv_label_set_long_mode(lblFooter, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(lblFooter, &ui_font_12, 0);
        lv_obj_set_style_text_color(lblFooter, lv_color_hex(HEX_WOOD), 0);
        lv_obj_set_style_text_align(lblFooter, LV_TEXT_ALIGN_RIGHT, 0);
        String foot = "- " + q.date;
        lv_label_set_text(lblFooter, foot.c_str());
        lv_obj_align(lblFooter, LV_ALIGN_BOTTOM_RIGHT, -2, 0);
    }

    if (s_lblQuotesHint) {
        char hBuf[72];
        snprintf(hBuf, sizeof(hBuf), tr().quotesHintFmt, (unsigned)total);
        lv_label_set_text(s_lblQuotesHint, hBuf);
    }
}

static void rebuildWifiPickerList() {
    if (!s_wifiListCont) return;
    lv_obj_clean(s_wifiListCont);

    if (s_snap.wifiScanning) {
        lv_obj_t *lbl = lv_label_create(s_wifiListCont);
        lv_label_set_text(lbl, tr().wifiScanningMsg);
        lv_obj_set_style_text_font(lbl, &ui_font_14, 0);
        lv_obj_set_style_text_color(lbl, lv_color_hex(HEX_WOOD), 0);
        return;
    }

    if (s_snap.scannedNetworks.empty()) {
        lv_obj_t *lbl = lv_label_create(s_wifiListCont);
        lv_label_set_text(lbl, tr().wifiNoNetsMsg);
        lv_obj_set_style_text_font(lbl, &ui_font_12, 0);
        lv_obj_set_style_text_color(lbl, lv_color_hex(HEX_INK_MUTED), 0);
        return;
    }

    for (size_t i = 0; i < s_snap.scannedNetworks.size(); ++i) {
        const ScannedWifiNet &net = s_snap.scannedNetworks[i];
        bool isCurrent = (s_snap.wifiConnected && net.ssid == s_snap.wifiSsid);

        lv_obj_t *row = lv_btn_create(s_wifiListCont);
        lv_obj_set_size(row, 404, 36);
        lv_obj_set_style_radius(row, 6, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(isCurrent ? HEX_SAGE : HEX_CARD_CREAM), 0);
        lv_obj_set_style_border_width(row, isCurrent ? 2 : 1, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(net.isSaved ? HEX_GOLD : HEX_WOOD), 0);
        lv_obj_set_style_shadow_width(row, 0, 0);
        lv_obj_set_style_pad_hor(row, 8, 0);
        lv_obj_set_style_pad_ver(row, 0, 0);
        lv_obj_add_event_cb(row, onWifiNetItemClicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        lv_obj_t *lblName = lv_label_create(row);
        lv_obj_set_width(lblName, 290);
        lv_label_set_long_mode(lblName, LV_LABEL_LONG_DOT);
        String line = String(LV_SYMBOL_WIFI " ") + net.ssid;
        if (net.isSaved) {
            line += " ";
            line += tr().wifiSavedTag;
        }
        lv_label_set_text(lblName, line.c_str());
        lv_obj_set_style_text_font(lblName, &ui_font_14, 0);
        lv_obj_set_style_text_color(lblName, lv_color_hex(isCurrent ? HEX_CARD_CREAM : HEX_INK), 0);
        lv_obj_align(lblName, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t *lblRssi = lv_label_create(row);
        char rBuf[24];
        snprintf(rBuf, sizeof(rBuf), "%d dBm", (int)net.rssi);
        lv_label_set_text(lblRssi, rBuf);
        lv_obj_set_style_text_font(lblRssi, &ui_font_12, 0);
        lv_obj_set_style_text_color(lblRssi, lv_color_hex(isCurrent ? HEX_GOLD : HEX_WOOD), 0);
        lv_obj_align(lblRssi, LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

static void refreshSettingsView() {
    // 0: Brillo
    if (s_lblOptBriVal) {
        char bBuf[12];
        snprintf(bBuf, sizeof(bBuf), "%u%%", (unsigned)s_snap.brightnessPct);
        lv_label_set_text(s_lblOptBriVal, bBuf);
    }
    if (s_sliderOptBri) {
        lv_slider_set_value(s_sliderOptBri, s_snap.brightnessPct, LV_ANIM_OFF);
    }

    // 1: Idioma (resaltar idioma activo)
    for (uint8_t i = 0; i < 3; ++i) {
        if (s_btnLangs[i]) {
            bool sel = ((uint8_t)s_snap.language == i);
            lv_obj_set_style_bg_color(s_btnLangs[i], lv_color_hex(sel ? HEX_SAGE : HEX_PARCHMENT), 0);
            lv_obj_set_style_text_color(s_btnLangs[i], lv_color_hex(sel ? HEX_CARD_CREAM : HEX_INK), 0);
            lv_obj_set_style_border_width(s_btnLangs[i], sel ? 2 : 1, 0);
            lv_obj_set_style_border_color(s_btnLangs[i], lv_color_hex(sel ? HEX_GOLD : HEX_WOOD), 0);
        }
    }

    // 2: WiFi y Red
    if (s_lblWifiSsid) {
        char sBuf[72];
        snprintf(sBuf, sizeof(sBuf), "Red: %s  [%u]",
                 s_snap.wifiSsid.c_str(), (unsigned)s_snap.savedWifiCount);
        lv_label_set_text(s_lblWifiSsid, sBuf);
    }
    if (s_lblWifiState) {
        if (s_snap.wifiConnected) {
            char st[48];
            snprintf(st, sizeof(st), "%s %s (%s)",
                     LV_SYMBOL_WIFI, tr().wifiConnected, s_snap.timeStr.c_str());
            lv_label_set_text(s_lblWifiState, st);
            lv_obj_set_style_text_color(s_lblWifiState, lv_color_hex(HEX_SAGE), 0);
        } else if (s_snap.wifiConnecting) {
            lv_label_set_text(s_lblWifiState, tr().wifiConnecting);
            lv_obj_set_style_text_color(s_lblWifiState, lv_color_hex(HEX_GOLD), 0);
        } else {
            lv_label_set_text(s_lblWifiState, tr().wifiDisconnected);
            lv_obj_set_style_text_color(s_lblWifiState, lv_color_hex(HEX_WAX_RED), 0);
        }
    }
    if (s_wifiPickerOverlay && !lv_obj_has_flag(s_wifiPickerOverlay, LV_OBJ_FLAG_HIDDEN)) {
        rebuildWifiPickerList();
    }
    if (s_lblWifiIpRssi && s_barWifiRssi) {
        char ipBuf[64];
        snprintf(ipBuf, sizeof(ipBuf), "IP: %s  |  RSSI: %d dBm",
                 s_snap.wifiIp.c_str(), (int)s_snap.wifiRssi);
        lv_label_set_text(s_lblWifiIpRssi, ipBuf);

        int32_t qual = 0;
        if (s_snap.wifiConnected) {
            qual = (s_snap.wifiRssi + 95) * 2;
            if (qual < 5) qual = 5;
            if (qual > 100) qual = 100;
        }
        lv_bar_set_value(s_barWifiRssi, qual, LV_ANIM_ON);
    }

    // 3: Temporizador
    refreshTimerLabels();

    // 4: Meta Diaria
    if (s_lblGoalProgress && s_barGoal && s_lblGoalTarget) {
        char gBuf[64];
        snprintf(gBuf, sizeof(gBuf), tr().goalProgressFmt,
                 (unsigned)s_snap.pagesReadToday, (unsigned)s_snap.dailyGoalPages);
        lv_label_set_text(s_lblGoalProgress, gBuf);

        uint32_t pct = (s_snap.dailyGoalPages > 0)
                           ? ((uint32_t)s_snap.pagesReadToday * 100U) / s_snap.dailyGoalPages
                           : 0;
        if (pct > 100) pct = 100;
        lv_bar_set_value(s_barGoal, (int32_t)pct, LV_ANIM_ON);

        char tBuf[32];
        if (s_snap.pagesReadToday >= s_snap.dailyGoalPages) {
            lv_label_set_text(s_lblGoalTarget, tr().goalDoneMsg);
            lv_obj_set_style_text_color(s_lblGoalTarget, lv_color_hex(HEX_SAGE), 0);
        } else {
            snprintf(tBuf, sizeof(tBuf), "%u pags / dia", (unsigned)s_snap.dailyGoalPages);
            lv_label_set_text(s_lblGoalTarget, tBuf);
            lv_obj_set_style_text_color(s_lblGoalTarget, lv_color_hex(HEX_WOOD), 0);
        }
    }

    // 5: Bot Telegram & Sistema
    if (s_lblBotStatus && s_lblBotStats && s_lblBotLast && s_lblSysMem) {
        lv_label_set_text(s_lblBotStatus, s_snap.botConfigured ? tr().botActive : tr().botNoToken);
        lv_obj_set_style_text_color(s_lblBotStatus,
                                    lv_color_hex(s_snap.botConfigured ? HEX_SAGE : HEX_WAX_RED), 0);

        char stBuf[64];
        snprintf(stBuf, sizeof(stBuf), "Mensajes RX: %u  |  Hora: %s",
                 (unsigned)s_snap.telegramRxCount, s_snap.lastTelegramAt.c_str());
        lv_label_set_text(s_lblBotStats, stBuf);

        char lastBuf[64];
        snprintf(lastBuf, sizeof(lastBuf), tr().botLastCmdFmt, s_snap.lastTelegramCmd.c_str());
        lv_label_set_text(s_lblBotLast, lastBuf);

        char memBuf[64];
        uint32_t sramKb  = (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024U);
        uint32_t psramKb = (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024U);
        snprintf(memBuf, sizeof(memBuf), "SRAM: %u KB  |  PSRAM: %u KB",
                 (unsigned)sramKb, (unsigned)psramKb);
        lv_label_set_text(s_lblSysMem, memBuf);
    }
    if (s_btnFpsHud && s_lblFpsHud) {
        lv_label_set_text(s_lblFpsHud, s_fpsHudVisible ? "FPS HUD: ON" : "FPS HUD: OFF");
        lv_obj_set_style_bg_color(s_btnFpsHud,
                                  lv_color_hex(s_fpsHudVisible ? HEX_SAGE : HEX_WOOD), 0);
    }
}

static void openLetterModal() {
    if (!s_letterOverlay) return;

    String meta = s_snap.letter.receivedAt.length() > 0
                      ? s_snap.letter.receivedAt
                      : String(tr().letterBadge);
    lv_label_set_text(s_lblLetterMeta, meta.c_str());

    if (s_snap.letter.message.length() > 0) {
        lv_label_set_text(s_lblLetterBody, s_snap.letter.message.c_str());
    } else {
        lv_label_set_text(s_lblLetterBody, tr().letterEmpty);
    }

    lv_obj_clear_flag(s_letterOverlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_letterOverlay);
}

static void onDetailCloseClicked(lv_event_t *e) {
    (void)e;
    if (s_bookDetailOverlay) {
        lv_obj_add_flag(s_bookDetailOverlay, LV_OBJ_FLAG_HIDDEN);
    }
}

static void onDetailReadClicked(lv_event_t *e) {
    (void)e;
    if (s_detailBookIdx >= 0 && s_detailBookIdx < (int)s_snap.books.size()) {
        s_snap.activeBookIndex = s_detailBookIdx;
        backend_set_active_book(s_detailBookIdx);
        refreshHomeView();
        rebuildBookshelfView();
        if (s_lblOraclePick) {
            lv_label_set_text(s_lblOraclePick, s_snap.books[s_detailBookIdx].title.c_str());
        }
        if (s_lblOracleSub) {
            lv_label_set_text(s_lblOracleSub, tr().oracleSelectedHome);
        }
    }
    if (s_bookDetailOverlay) {
        lv_obj_add_flag(s_bookDetailOverlay, LV_OBJ_FLAG_HIDDEN);
    }
    selectWheelPanel(0);
}

static void animDetailCardY(void *obj, int32_t v) {
    lv_obj_align((lv_obj_t *)obj, LV_ALIGN_CENTER, 0, v);
}

static void animDetailCardOpa(void *obj, int32_t v) {
    lv_obj_set_style_opa((lv_obj_t *)obj, (lv_opa_t)v, 0);
}

static void openBookDetailModal(int bookIdx) {
    if (!s_bookDetailOverlay || !s_bookDetailCard || bookIdx < 0 || bookIdx >= (int)s_snap.books.size()) return;
    s_detailBookIdx = bookIdx;
    const BookEntry &b = s_snap.books[bookIdx];

    if (!s_detailCoverBuf) {
        s_detailCoverBuf = (uint8_t *)heap_caps_malloc(COVER_IMG_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }

    bool hasCover = false;
    if (s_detailCoverBuf && b.coverPath.length() > 0) {
        hasCover = cover_load_rgb565_from_fs(b.coverPath, s_detailCoverBuf, COVER_IMG_BYTES);
    }

    if (hasCover) {
        s_detailCoverDsc.header.always_zero = 0;
        s_detailCoverDsc.header.w           = COVER_IMG_WIDTH;
        s_detailCoverDsc.header.h           = COVER_IMG_HEIGHT;
        s_detailCoverDsc.header.cf          = LV_IMG_CF_TRUE_COLOR;
        s_detailCoverDsc.data_size          = COVER_IMG_BYTES;
        s_detailCoverDsc.data               = s_detailCoverBuf;
        lv_img_set_src(s_imgDetailCover, &s_detailCoverDsc);
        lv_obj_clear_flag(s_imgDetailCover, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_detailCoverFallback, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_imgDetailCover, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_detailCoverFallback, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_lblDetailCoverTitle, b.title.c_str());
    }

    lv_label_set_text(s_lblDetailTitle, b.title.c_str());
    lv_label_set_text(s_lblDetailAuthor,
                      b.author.length() > 0 ? b.author.c_str() : "-");

    uint32_t eh = b.estMinutes / 60U;
    uint32_t em = b.estMinutes % 60U;
    uint32_t pct = (b.totalPages > 0) ? ((uint32_t)b.currentPage * 100U / (uint32_t)b.totalPages) : 0U;
    char yearStr[16];
    if (b.publishYear > 0) snprintf(yearStr, sizeof(yearStr), "%u", (unsigned)b.publishYear);
    else snprintf(yearStr, sizeof(yearStr), "-");

    char metaBuf[220];
    snprintf(metaBuf, sizeof(metaBuf),
             tr().detailMetaFmt,
             yearStr,
             b.edition.length() > 0 ? b.edition.c_str() : "-",
             uiFormatBadgeStr(b.format),
             (unsigned)b.currentPage,
             (unsigned)b.totalPages,
             (unsigned)pct,
             (unsigned)eh,
             (unsigned)em);
    lv_label_set_text(s_lblDetailMeta, metaBuf);
    if (s_lblDetailReadBtn) {
        String rTxt = String(LV_SYMBOL_PLAY " ") + tr().detailReadBtn;
        lv_label_set_text(s_lblDetailReadBtn, rTxt.c_str());
    }
    if (s_lblDetailCloseBtn) lv_label_set_text(s_lblDetailCloseBtn, tr().detailCloseBtn);

    lv_obj_clear_flag(s_bookDetailOverlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_bookDetailOverlay);

    lv_anim_del(s_bookDetailCard, animDetailCardY);
    lv_anim_del(s_bookDetailCard, animDetailCardOpa);

    lv_anim_t aY;
    lv_anim_init(&aY);
    lv_anim_set_var(&aY, s_bookDetailCard);
    lv_anim_set_values(&aY, 18, 0);
    lv_anim_set_time(&aY, 150);
    lv_anim_set_path_cb(&aY, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&aY, animDetailCardY);
    lv_anim_start(&aY);

    lv_anim_t aOpa;
    lv_anim_init(&aOpa);
    lv_anim_set_var(&aOpa, s_bookDetailCard);
    lv_anim_set_values(&aOpa, 80, 255);
    lv_anim_set_time(&aOpa, 150);
    lv_anim_set_path_cb(&aOpa, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&aOpa, animDetailCardOpa);
    lv_anim_start(&aOpa);
}

static void openOracleResultModal(int bookIdx) {
    if (!s_oracleOverlay || bookIdx < 0 || bookIdx >= (int)s_snap.books.size()) return;
    const BookEntry &b = s_snap.books[bookIdx];

    lv_label_set_text(s_lblModalBook, b.title.c_str());
    char pBuf[80];
    uint32_t eh = b.estMinutes / 60U;
    uint32_t em = b.estMinutes % 60U;
    snprintf(pBuf, sizeof(pBuf), "%s  \xE2\x80\xA2  %u p. (~%uh %02um)",
             uiFormatBadgeStr(b.format), (unsigned)b.totalPages, (unsigned)eh, (unsigned)em);
    lv_label_set_text(s_lblModalPages, pBuf);

    lv_obj_clear_flag(s_oracleOverlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_oracleOverlay);
}

static void refreshAllViews() {
    updateHeaderStatus();
    refreshHomeView();
    rebuildBookshelfView();
    rebuildQuotesView();
    refreshSpotifyView();
    refreshSettingsView();
}

// ============================================================================
// Construccion de Pantallas LVGL 8.3 (480x272)
// ============================================================================
static void buildTopBar(lv_obj_t *scr) {
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_set_size(bar, LCD_WIDTH, 38);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_radius(bar, 0, 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(bar, 2, 0);
    lv_obj_set_style_border_color(bar, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lblBrand = lv_label_create(bar);
    lv_label_set_text(lblBrand, "eJournal");
    lv_obj_set_style_text_font(lblBrand, &ui_font_14, 0);
    lv_obj_set_style_text_color(lblBrand, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_align(lblBrand, LV_ALIGN_LEFT_MID, 6, -7);

    s_lblClockWifi = lv_label_create(bar);
    lv_label_set_text(s_lblClockWifi, "o --:--");
    lv_obj_set_style_text_font(s_lblClockWifi, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblClockWifi, lv_color_hex(HEX_PAPER_RULE), 0);
    lv_obj_align(s_lblClockWifi, LV_ALIGN_LEFT_MID, 6, 8);

    // 4 Pestanas centrales (Inicio, Libros, Citas, Musica) ajustadas para ES/IT/EN en 480px
    const lv_coord_t tabWidths[4] = {52, 64, 56, 72};
    lv_coord_t curX = 76;

    for (uint8_t i = 0; i < 4; ++i) {
        lv_obj_t *btn = lv_btn_create(bar);
        lv_obj_set_size(btn, tabWidths[i], 28);
        lv_obj_set_pos(btn, curX, 5);
        lv_obj_set_style_radius(btn, 6, 0);
        lv_obj_set_style_shadow_width(btn, 0, 0);
        lv_obj_set_style_pad_all(btn, 0, 0);

        lv_obj_t *lbl = lv_label_create(btn);
        lv_obj_set_style_text_font(lbl, &ui_font_12, 0);
        lv_obj_center(lbl);

        lv_obj_add_event_cb(btn, onTabClicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        s_tabBtns[i] = btn;
        s_tabLbls[i] = lbl;
        curX += tabWidths[i] + 3;
    }

    // Sobre Lacrado Animado (/carta)
    s_btnEnvelope = lv_btn_create(bar);
    lv_obj_set_size(s_btnEnvelope, 36, 28);
    lv_obj_set_pos(s_btnEnvelope, 332, 5);
    lv_obj_set_style_radius(s_btnEnvelope, 14, 0);
    lv_obj_set_style_bg_color(s_btnEnvelope, lv_color_hex(HEX_WAX_RED), 0);
    lv_obj_set_style_border_color(s_btnEnvelope, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(s_btnEnvelope, 1, 0);
    lv_obj_set_style_shadow_width(s_btnEnvelope, 0, 0);
    lv_obj_add_event_cb(s_btnEnvelope, onEnvelopeClicked, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *lblEnv = lv_label_create(s_btnEnvelope);
    lv_label_set_text(lblEnv, LV_SYMBOL_ENVELOPE);
    lv_obj_set_style_text_font(lblEnv, &ui_font_14, 0);
    lv_obj_set_style_text_color(lblEnv, lv_color_hex(HEX_GOLD), 0);
    lv_obj_center(lblEnv);

    s_badgeDot = lv_obj_create(s_btnEnvelope);
    lv_obj_set_size(s_badgeDot, 8, 8);
    lv_obj_align(s_badgeDot, LV_ALIGN_TOP_RIGHT, 2, -2);
    lv_obj_set_style_radius(s_badgeDot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_badgeDot, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(s_badgeDot, 1, 0);
    lv_obj_set_style_border_color(s_badgeDot, lv_color_hex(HEX_INK), 0);
    lv_obj_clear_flag(s_badgeDot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    // Conmutador rapido Dia / Noche (PWM)
    s_btnNight = lv_btn_create(bar);
    lv_obj_set_size(s_btnNight, 62, 28);
    lv_obj_set_pos(s_btnNight, 372, 5);
    lv_obj_set_style_radius(s_btnNight, 6, 0);
    lv_obj_set_style_bg_color(s_btnNight, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_border_width(s_btnNight, 1, 0);
    lv_obj_set_style_border_color(s_btnNight, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_shadow_width(s_btnNight, 0, 0);
    lv_obj_set_style_pad_all(s_btnNight, 0, 0);
    lv_obj_add_event_cb(s_btnNight, onNightModeClicked, LV_EVENT_CLICKED, nullptr);

    s_lblNight = lv_label_create(s_btnNight);
    lv_obj_set_style_text_font(s_lblNight, &ui_font_12, 0);
    lv_obj_center(s_lblNight);

    // Boton Ruleta de Opciones (Settings Wheel)
    s_btnSettings = lv_btn_create(bar);
    lv_obj_set_size(s_btnSettings, 36, 28);
    lv_obj_set_pos(s_btnSettings, 438, 5);
    lv_obj_set_style_radius(s_btnSettings, 6, 0);
    lv_obj_set_style_bg_color(s_btnSettings, lv_color_hex(HEX_WOOD_DARK), 0);
    lv_obj_set_style_border_width(s_btnSettings, 1, 0);
    lv_obj_set_style_border_color(s_btnSettings, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_shadow_width(s_btnSettings, 0, 0);
    lv_obj_set_style_pad_all(s_btnSettings, 0, 0);
    lv_obj_add_event_cb(s_btnSettings, onSettingsBtnClicked, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *lblGear = lv_label_create(s_btnSettings);
    lv_label_set_text(lblGear, LV_SYMBOL_SETTINGS);
    lv_obj_set_style_text_font(lblGear, &ui_font_16, 0);
    lv_obj_center(lblGear);
}

static void buildHomeScreen(lv_obj_t *scr) {
    lv_obj_t *view = lv_obj_create(scr);
    lv_obj_set_size(view, LCD_WIDTH, LCD_HEIGHT - 38);
    lv_obj_set_pos(view, 0, 38);
    lv_obj_set_style_bg_opa(view, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(view, 0, 0);
    lv_obj_set_style_pad_all(view, 0, 0);
    lv_obj_clear_flag(view, LV_OBJ_FLAG_SCROLLABLE);
    s_views[0] = view;

    lv_obj_t *card = lv_obj_create(view);
    lv_obj_set_size(card, 456, 188);
    lv_obj_set_pos(card, 12, 10);
    lv_obj_set_style_radius(card, 10, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_set_style_border_color(card, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *spine = lv_obj_create(card);
    lv_obj_set_size(spine, 12, lv_pct(100));
    lv_obj_align(spine, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_radius(spine, 0, 0);
    lv_obj_set_style_bg_color(spine, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_border_side(spine, LV_BORDER_SIDE_RIGHT, 0);
    lv_obj_set_style_border_width(spine, 2, 0);
    lv_obj_set_style_border_color(spine, lv_color_hex(HEX_GOLD), 0);
    lv_obj_clear_flag(spine, LV_OBJ_FLAG_SCROLLABLE);

    s_lblHomeHdr = lv_label_create(card);
    lv_obj_set_style_text_font(s_lblHomeHdr, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblHomeHdr, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_pos(s_lblHomeHdr, 26, 12);

    s_lblBookStatus = lv_label_create(card);
    lv_obj_set_style_text_font(s_lblBookStatus, &ui_font_12, 0);
    lv_obj_set_style_bg_color(s_lblBookStatus, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_bg_opa(s_lblBookStatus, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(s_lblBookStatus, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_set_style_radius(s_lblBookStatus, 4, 0);
    lv_obj_set_style_pad_hor(s_lblBookStatus, 8, 0);
    lv_obj_set_style_pad_ver(s_lblBookStatus, 3, 0);
    lv_obj_align(s_lblBookStatus, LV_ALIGN_TOP_RIGHT, -14, 9);

    s_lblBookFormat = lv_label_create(card);
    lv_obj_set_style_text_font(s_lblBookFormat, &ui_font_12, 0);
    lv_obj_set_style_bg_color(s_lblBookFormat, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_bg_opa(s_lblBookFormat, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(s_lblBookFormat, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_radius(s_lblBookFormat, 4, 0);
    lv_obj_set_style_pad_hor(s_lblBookFormat, 7, 0);
    lv_obj_set_style_pad_ver(s_lblBookFormat, 3, 0);
    lv_obj_align(s_lblBookFormat, LV_ALIGN_TOP_RIGHT, -138, 9);
    lv_obj_add_flag(s_lblBookFormat, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(s_lblBookFormat, 8);
    lv_obj_add_event_cb(s_lblBookFormat, onBookFormatBadgeClicked, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *rule = lv_obj_create(card);
    lv_obj_set_size(rule, 414, 1);
    lv_obj_set_pos(rule, 26, 34);
    lv_obj_set_style_bg_color(rule, lv_color_hex(HEX_PAPER_RULE), 0);
    lv_obj_set_style_border_width(rule, 0, 0);

    s_lblBookTitle = lv_label_create(card);
    lv_obj_set_width(s_lblBookTitle, 414);
    lv_label_set_long_mode(s_lblBookTitle, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblBookTitle, &ui_font_20, 0);
    lv_obj_set_style_text_color(s_lblBookTitle, lv_color_hex(HEX_INK), 0);
    lv_obj_set_pos(s_lblBookTitle, 26, 40);

    s_lblBookAuthor = lv_label_create(card);
    lv_obj_set_width(s_lblBookAuthor, 340);
    lv_label_set_long_mode(s_lblBookAuthor, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblBookAuthor, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblBookAuthor, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_pos(s_lblBookAuthor, 26, 68);

    s_lblBookPages = lv_label_create(card);
    lv_obj_set_style_text_font(s_lblBookPages, &ui_font_14, 0);
    lv_obj_set_style_text_color(s_lblBookPages, lv_color_hex(HEX_INK_MUTED), 0);
    lv_obj_set_pos(s_lblBookPages, 26, 92);

    s_lblBookPct = lv_label_create(card);
    lv_obj_set_style_text_font(s_lblBookPct, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(s_lblBookPct, lv_color_hex(HEX_SAGE), 0);
    lv_obj_align(s_lblBookPct, LV_ALIGN_TOP_RIGHT, -16, 80);

    lv_obj_t *btnMinus = lv_btn_create(card);
    lv_obj_set_size(btnMinus, 38, 36);
    lv_obj_set_pos(btnMinus, 26, 128);
    lv_obj_set_style_radius(btnMinus, 8, 0);
    lv_obj_set_style_bg_color(btnMinus, lv_color_hex(HEX_PARCHMENT), 0);
    lv_obj_set_style_border_width(btnMinus, 1, 0);
    lv_obj_set_style_border_color(btnMinus, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_shadow_width(btnMinus, 0, 0);
    lv_obj_add_event_cb(btnMinus, onStepPageClicked, LV_EVENT_CLICKED, (void *)(intptr_t)-1);

    lv_obj_t *lblM = lv_label_create(btnMinus);
    lv_label_set_text(lblM, LV_SYMBOL_MINUS);
    lv_obj_set_style_text_color(lblM, lv_color_hex(HEX_INK), 0);
    lv_obj_center(lblM);

    s_sliderBook = lv_slider_create(card);
    lv_obj_set_size(s_sliderBook, 310, 16);
    lv_obj_set_pos(s_sliderBook, 78, 138);
    lv_obj_set_style_bg_color(s_sliderBook, lv_color_hex(HEX_PAPER_RULE), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_sliderBook, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_sliderBook, 8, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_sliderBook, lv_color_hex(HEX_SAGE), LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_sliderBook, 8, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_sliderBook, lv_color_hex(HEX_GOLD), LV_PART_KNOB);
    lv_obj_set_style_border_color(s_sliderBook, lv_color_hex(HEX_WOOD), LV_PART_KNOB);
    lv_obj_set_style_border_width(s_sliderBook, 2, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s_sliderBook, 6, LV_PART_KNOB);
    lv_obj_add_event_cb(s_sliderBook, onSliderEvent, LV_EVENT_ALL, nullptr);

    lv_obj_t *btnPlus = lv_btn_create(card);
    lv_obj_set_size(btnPlus, 38, 36);
    lv_obj_set_pos(btnPlus, 402, 128);
    lv_obj_set_style_radius(btnPlus, 8, 0);
    lv_obj_set_style_bg_color(btnPlus, lv_color_hex(HEX_PARCHMENT), 0);
    lv_obj_set_style_border_width(btnPlus, 1, 0);
    lv_obj_set_style_border_color(btnPlus, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_shadow_width(btnPlus, 0, 0);
    lv_obj_add_event_cb(btnPlus, onStepPageClicked, LV_EVENT_CLICKED, (void *)(intptr_t)1);

    lv_obj_t *lblP = lv_label_create(btnPlus);
    lv_label_set_text(lblP, LV_SYMBOL_PLUS);
    lv_obj_set_style_text_color(lblP, lv_color_hex(HEX_INK), 0);
    lv_obj_center(lblP);

    s_lblSummary = lv_label_create(view);
    lv_obj_set_pos(s_lblSummary, 14, 206);
    lv_obj_set_style_text_font(s_lblSummary, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblSummary, lv_color_hex(HEX_INK_MUTED), 0);
}

static void buildBookshelfScreen(lv_obj_t *scr) {
    lv_obj_t *view = lv_obj_create(scr);
    lv_obj_set_size(view, LCD_WIDTH, LCD_HEIGHT - 38);
    lv_obj_set_pos(view, 0, 38);
    lv_obj_set_style_bg_opa(view, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(view, 0, 0);
    lv_obj_set_style_pad_all(view, 0, 0);
    lv_obj_clear_flag(view, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(view, LV_OBJ_FLAG_HIDDEN);
    s_views[1] = view;

    lv_obj_t *bookcase = lv_obj_create(view);
    lv_obj_set_size(bookcase, 316, 214);
    lv_obj_set_pos(bookcase, 10, 8);
    lv_obj_set_style_radius(bookcase, 8, 0);
    lv_obj_set_style_bg_color(bookcase, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_set_style_border_width(bookcase, 3, 0);
    lv_obj_set_style_border_color(bookcase, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_pad_all(bookcase, 0, 0);
    lv_obj_clear_flag(bookcase, LV_OBJ_FLAG_SCROLLABLE);

    s_lblShelfS1 = lv_label_create(bookcase);
    lv_obj_set_style_text_font(s_lblShelfS1, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblShelfS1, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_pos(s_lblShelfS1, 8, 4);

    s_shelfPending = lv_obj_create(bookcase);
    lv_obj_set_size(s_shelfPending, 298, 76);
    lv_obj_set_pos(s_shelfPending, 6, 20);
    lv_obj_set_style_bg_opa(s_shelfPending, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_shelfPending, 0, 0);
    lv_obj_set_style_pad_all(s_shelfPending, 2, 0);
    lv_obj_set_style_pad_column(s_shelfPending, 6, 0);
    lv_obj_set_flex_flow(s_shelfPending, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_shelfPending, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_scroll_dir(s_shelfPending, LV_DIR_HOR);
    lv_obj_set_scrollbar_mode(s_shelfPending, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *plank1 = lv_obj_create(bookcase);
    lv_obj_set_size(plank1, 310, 9);
    lv_obj_set_pos(plank1, 0, 96);
    lv_obj_set_style_radius(plank1, 0, 0);
    lv_obj_set_style_bg_color(plank1, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_border_side(plank1, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(plank1, 2, 0);
    lv_obj_set_style_border_color(plank1, lv_color_hex(HEX_GOLD), 0);

    s_lblShelfS2 = lv_label_create(bookcase);
    lv_obj_set_style_text_font(s_lblShelfS2, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblShelfS2, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_pos(s_lblShelfS2, 8, 108);

    s_shelfRead = lv_obj_create(bookcase);
    lv_obj_set_size(s_shelfRead, 298, 74);
    lv_obj_set_pos(s_shelfRead, 6, 124);
    lv_obj_set_style_bg_opa(s_shelfRead, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_shelfRead, 0, 0);
    lv_obj_set_style_pad_all(s_shelfRead, 2, 0);
    lv_obj_set_style_pad_column(s_shelfRead, 6, 0);
    lv_obj_set_flex_flow(s_shelfRead, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_shelfRead, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_scroll_dir(s_shelfRead, LV_DIR_HOR);
    lv_obj_set_scrollbar_mode(s_shelfRead, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *plank2 = lv_obj_create(bookcase);
    lv_obj_set_size(plank2, 310, 10);
    lv_obj_set_pos(plank2, 0, 198);
    lv_obj_set_style_radius(plank2, 0, 0);
    lv_obj_set_style_bg_color(plank2, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_border_side(plank2, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(plank2, 2, 0);
    lv_obj_set_style_border_color(plank2, lv_color_hex(HEX_GOLD), 0);

    lv_obj_t *oracleCard = lv_obj_create(view);
    lv_obj_set_size(oracleCard, 136, 198);
    lv_obj_set_pos(oracleCard, 334, 8);
    lv_obj_set_style_radius(oracleCard, 10, 0);
    lv_obj_set_style_bg_color(oracleCard, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_set_style_border_width(oracleCard, 2, 0);
    lv_obj_set_style_border_color(oracleCard, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_pad_all(oracleCard, 8, 0);
    lv_obj_clear_flag(oracleCard, LV_OBJ_FLAG_SCROLLABLE);

    s_lblOracleHdr = lv_label_create(oracleCard);
    lv_obj_set_style_text_font(s_lblOracleHdr, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblOracleHdr, lv_color_hex(HEX_WOOD), 0);
    lv_obj_align(s_lblOracleHdr, LV_ALIGN_TOP_MID, 0, 2);

    s_lblOraclePick = lv_label_create(oracleCard);
    lv_obj_set_width(s_lblOraclePick, 118);
    lv_label_set_long_mode(s_lblOraclePick, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_lblOraclePick, &ui_font_14, 0);
    lv_obj_set_style_text_color(s_lblOraclePick, lv_color_hex(HEX_INK), 0);
    lv_obj_set_style_text_align(s_lblOraclePick, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_lblOraclePick, LV_ALIGN_CENTER, 0, -14);

    s_lblOracleSub = lv_label_create(oracleCard);
    lv_obj_set_width(s_lblOracleSub, 118);
    lv_label_set_long_mode(s_lblOracleSub, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_lblOracleSub, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblOracleSub, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_text_align(s_lblOracleSub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_lblOracleSub, LV_ALIGN_BOTTOM_MID, 0, -48);

    s_btnOracle = lv_btn_create(oracleCard);
    lv_obj_set_size(s_btnOracle, 118, 40);
    lv_obj_align(s_btnOracle, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_radius(s_btnOracle, 8, 0);
    lv_obj_set_style_bg_color(s_btnOracle, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_color(s_btnOracle, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_border_width(s_btnOracle, 2, 0);
    lv_obj_set_style_shadow_width(s_btnOracle, 0, 0);
    lv_obj_add_event_cb(s_btnOracle, onOracleBtnClicked, LV_EVENT_CLICKED, nullptr);

    s_lblOracleBtn = lv_label_create(s_btnOracle);
    lv_obj_set_style_text_font(s_lblOracleBtn, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblOracleBtn, lv_color_hex(HEX_INK), 0);
    lv_obj_center(s_lblOracleBtn);
}

static void buildQuotesScreen(lv_obj_t *scr) {
    lv_obj_t *view = lv_obj_create(scr);
    lv_obj_set_size(view, LCD_WIDTH, LCD_HEIGHT - 38);
    lv_obj_set_pos(view, 0, 38);
    lv_obj_set_style_bg_opa(view, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(view, 0, 0);
    lv_obj_set_style_pad_all(view, 0, 0);
    lv_obj_clear_flag(view, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(view, LV_OBJ_FLAG_HIDDEN);
    s_views[2] = view;

    lv_obj_t *btnPrev = lv_btn_create(view);
    lv_obj_set_size(btnPrev, 34, 64);
    lv_obj_align(btnPrev, LV_ALIGN_LEFT_MID, 6, -12);
    lv_obj_set_style_radius(btnPrev, 8, 0);
    lv_obj_set_style_bg_color(btnPrev, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_border_color(btnPrev, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(btnPrev, 1, 0);
    lv_obj_set_style_shadow_width(btnPrev, 0, 0);
    lv_obj_add_event_cb(btnPrev, onQuoteNavClicked, LV_EVENT_CLICKED, (void *)(intptr_t)-1);

    lv_obj_t *lblPrev = lv_label_create(btnPrev);
    lv_label_set_text(lblPrev, LV_SYMBOL_LEFT);
    lv_obj_set_style_text_color(lblPrev, lv_color_hex(HEX_GOLD), 0);
    lv_obj_center(lblPrev);

    lv_obj_t *btnNext = lv_btn_create(view);
    lv_obj_set_size(btnNext, 34, 64);
    lv_obj_align(btnNext, LV_ALIGN_RIGHT_MID, -6, -12);
    lv_obj_set_style_radius(btnNext, 8, 0);
    lv_obj_set_style_bg_color(btnNext, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_border_color(btnNext, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(btnNext, 1, 0);
    lv_obj_set_style_shadow_width(btnNext, 0, 0);
    lv_obj_add_event_cb(btnNext, onQuoteNavClicked, LV_EVENT_CLICKED, (void *)(intptr_t)1);

    lv_obj_t *lblNext = lv_label_create(btnNext);
    lv_label_set_text(lblNext, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_color(lblNext, lv_color_hex(HEX_GOLD), 0);
    lv_obj_center(lblNext);

    s_quotesCarousel = lv_obj_create(view);
    lv_obj_set_size(s_quotesCarousel, 384, 192);
    lv_obj_set_pos(s_quotesCarousel, 48, 8);
    lv_obj_set_style_bg_opa(s_quotesCarousel, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_quotesCarousel, 0, 0);
    lv_obj_set_style_pad_all(s_quotesCarousel, 6, 0);
    lv_obj_set_style_pad_column(s_quotesCarousel, 14, 0);
    lv_obj_set_flex_flow(s_quotesCarousel, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_quotesCarousel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(s_quotesCarousel, LV_DIR_HOR);
    lv_obj_set_scroll_snap_x(s_quotesCarousel, LV_SCROLL_SNAP_CENTER);
    lv_obj_set_scrollbar_mode(s_quotesCarousel, LV_SCROLLBAR_MODE_OFF);

    s_lblQuotesHint = lv_label_create(view);
    lv_obj_set_pos(s_lblQuotesHint, 48, 206);
    lv_obj_set_style_text_font(s_lblQuotesHint, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblQuotesHint, lv_color_hex(HEX_INK_MUTED), 0);
}

// ============================================================================
// Pantalla 4: Ruleta Interactiva de Opciones (Settings Wheel)
// ============================================================================
static lv_obj_t *createWheelSubPanel(lv_obj_t *parent, lv_obj_t **outTitleLbl) {
    lv_obj_t *panel = lv_obj_create(parent);
    lv_obj_set_size(panel, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(panel, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(panel, 0, 0);
    lv_obj_set_style_pad_all(panel, 0, 0);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *hdr = lv_label_create(panel);
    lv_obj_set_style_text_font(hdr, &ui_font_12, 0);
    lv_obj_set_style_text_color(hdr, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_pos(hdr, 0, 0);
    *outTitleLbl = hdr;

    lv_obj_t *line = lv_obj_create(panel);
    lv_obj_set_size(line, 254, 1);
    lv_obj_set_pos(line, 0, 20);
    lv_obj_set_style_bg_color(line, lv_color_hex(HEX_PAPER_RULE), 0);
    lv_obj_set_style_border_width(line, 0, 0);

    return panel;
}

static void buildSpotifyScreen(lv_obj_t *scr) {
    s_views[3] = ui_spotify_build(scr);
    if (s_views[3]) {
        lv_obj_add_flag(s_views[3], LV_OBJ_FLAG_HIDDEN);
    }
}

static void buildSettingsWheelScreen(lv_obj_t *scr) {
    lv_obj_t *view = lv_obj_create(scr);
    lv_obj_set_size(view, LCD_WIDTH, LCD_HEIGHT - 38);
    lv_obj_set_pos(view, 0, 38);
    lv_obj_set_style_bg_opa(view, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(view, 0, 0);
    lv_obj_set_style_pad_all(view, 0, 0);
    lv_obj_clear_flag(view, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(view, LV_OBJ_FLAG_HIDDEN);
    s_views[4] = view;

    // --- Izquierda: Ruleta Cilindrica Giratoria (lv_roller infinito) ---
    s_optRoller = lv_roller_create(view);
    lv_roller_set_options(s_optRoller, kStringsES.rollerOptions, LV_ROLLER_MODE_INFINITE);
    lv_roller_set_visible_row_count(s_optRoller, 5);
    lv_obj_set_width(s_optRoller, 168);
    lv_obj_set_pos(s_optRoller, 10, 12);

    lv_obj_set_style_radius(s_optRoller, 10, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_optRoller, lv_color_hex(HEX_CARD_CREAM), LV_PART_MAIN);
    lv_obj_set_style_border_color(s_optRoller, lv_color_hex(HEX_WOOD), LV_PART_MAIN);
    lv_obj_set_style_border_width(s_optRoller, 2, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_optRoller, &ui_font_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_optRoller, lv_color_hex(HEX_INK_MUTED), LV_PART_MAIN);
    lv_obj_set_style_text_line_space(s_optRoller, 12, LV_PART_MAIN);

    lv_obj_set_style_bg_color(s_optRoller, lv_color_hex(HEX_WOOD), LV_PART_SELECTED);
    lv_obj_set_style_border_color(s_optRoller, lv_color_hex(HEX_GOLD), LV_PART_SELECTED);
    lv_obj_set_style_border_width(s_optRoller, 2, LV_PART_SELECTED);
    lv_obj_set_style_text_font(s_optRoller, &ui_font_14, LV_PART_SELECTED);
    lv_obj_set_style_text_color(s_optRoller, lv_color_hex(HEX_GOLD), LV_PART_SELECTED);
    lv_obj_add_event_cb(s_optRoller, onOptRollerChanged, LV_EVENT_VALUE_CHANGED, nullptr);

    // --- Derecha: Tarjeta Contenedora de Controles Contextuales ---
    lv_obj_t *detailCard = lv_obj_create(view);
    lv_obj_set_size(detailCard, 282, 206);
    lv_obj_set_pos(detailCard, 188, 12);
    lv_obj_set_style_radius(detailCard, 10, 0);
    lv_obj_set_style_bg_color(detailCard, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_set_style_border_color(detailCard, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(detailCard, 2, 0);
    lv_obj_set_style_pad_all(detailCard, 12, 0);
    lv_obj_clear_flag(detailCard, LV_OBJ_FLAG_SCROLLABLE);

    // Subpanel 0: Brillo PWM
    lv_obj_t *p0 = createWheelSubPanel(detailCard, &s_lblOptBriTitle);
    s_optPanels[0] = p0;

    s_lblOptBriSub = lv_label_create(p0);
    lv_obj_set_width(s_lblOptBriSub, 254);
    lv_label_set_long_mode(s_lblOptBriSub, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblOptBriSub, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblOptBriSub, lv_color_hex(HEX_INK_MUTED), 0);
    lv_obj_set_pos(s_lblOptBriSub, 0, 28);

    s_lblOptBriVal = lv_label_create(p0);
    lv_obj_set_style_text_font(s_lblOptBriVal, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(s_lblOptBriVal, lv_color_hex(HEX_SAGE), 0);
    lv_obj_align(s_lblOptBriVal, LV_ALIGN_TOP_MID, 0, 52);

    s_sliderOptBri = lv_slider_create(p0);
    lv_obj_set_size(s_sliderOptBri, 236, 16);
    lv_slider_set_range(s_sliderOptBri, 5, 100);
    lv_obj_set_pos(s_sliderOptBri, 8, 94);
    lv_obj_set_style_bg_color(s_sliderOptBri, lv_color_hex(HEX_PAPER_RULE), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_sliderOptBri, lv_color_hex(HEX_GOLD), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_sliderOptBri, lv_color_hex(HEX_WOOD), LV_PART_KNOB);
    lv_obj_set_style_border_color(s_sliderOptBri, lv_color_hex(HEX_GOLD), LV_PART_KNOB);
    lv_obj_set_style_border_width(s_sliderOptBri, 2, LV_PART_KNOB);
    lv_obj_add_event_cb(s_sliderOptBri, onOptBrightnessSlider, LV_EVENT_ALL, nullptr);

    static const uint8_t kBriPresets[3] = {15, 55, 100};
    for (int i = 0; i < 3; ++i) {
        lv_obj_t *b = lv_btn_create(p0);
        lv_obj_set_size(b, 78, 36);
        lv_obj_set_pos(b, i * 86, 136);
        lv_obj_set_style_radius(b, 6, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(i == 0 ? HEX_INK : (i == 1 ? HEX_WOOD : HEX_SAGE)), 0);
        lv_obj_set_style_border_color(b, lv_color_hex(HEX_GOLD), 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_add_event_cb(b, onBrightnessPresetClicked, LV_EVENT_CLICKED, (void *)(uintptr_t)kBriPresets[i]);

        lv_obj_t *l = lv_label_create(b);
        lv_obj_set_style_text_font(l, &ui_font_12, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(i == 0 ? HEX_GOLD : HEX_CARD_CREAM), 0);
        lv_obj_center(l);
        s_lblPresetBtns[i] = l;
    }

    // Subpanel 1: Selector de Idioma (ES / IT / EN)
    lv_obj_t *p1 = createWheelSubPanel(detailCard, &s_lblOptLangTitle);
    s_optPanels[1] = p1;

    s_lblOptLangSub = lv_label_create(p1);
    lv_obj_set_width(s_lblOptLangSub, 254);
    lv_obj_set_style_text_font(s_lblOptLangSub, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblOptLangSub, lv_color_hex(HEX_INK_MUTED), 0);
    lv_obj_set_pos(s_lblOptLangSub, 0, 26);

    static const char *kLangNames[3] = {
        "Espanol  (ES)",
        "Italiano  (IT)",
        "English  (EN)"
    };
    for (uint8_t i = 0; i < 3; ++i) {
        lv_obj_t *btn = lv_btn_create(p1);
        lv_obj_set_size(btn, 254, 36);
        lv_obj_set_pos(btn, 0, 50 + i * 42);
        lv_obj_set_style_radius(btn, 8, 0);
        lv_obj_set_style_shadow_width(btn, 0, 0);
        lv_obj_add_event_cb(btn, onLanguageSelected, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        lv_obj_t *lbl = lv_label_create(btn);
        lv_label_set_text(lbl, kLangNames[i]);
        lv_obj_set_style_text_font(lbl, &ui_font_14, 0);
        lv_obj_center(lbl);
        s_btnLangs[i] = btn;
    }

    // Subpanel 2: Conexion WiFi y Red
    lv_obj_t *p2 = createWheelSubPanel(detailCard, &s_lblOptWifiTitle);
    s_optPanels[2] = p2;

    s_lblWifiSsid = lv_label_create(p2);
    lv_obj_set_width(s_lblWifiSsid, 254);
    lv_label_set_long_mode(s_lblWifiSsid, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblWifiSsid, &ui_font_14, 0);
    lv_obj_set_style_text_color(s_lblWifiSsid, lv_color_hex(HEX_INK), 0);
    lv_obj_set_pos(s_lblWifiSsid, 0, 28);

    s_lblWifiState = lv_label_create(p2);
    lv_obj_set_style_text_font(s_lblWifiState, &ui_font_14, 0);
    lv_obj_set_pos(s_lblWifiState, 0, 52);

    s_lblWifiIpRssi = lv_label_create(p2);
    lv_obj_set_style_text_font(s_lblWifiIpRssi, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblWifiIpRssi, lv_color_hex(HEX_INK_MUTED), 0);
    lv_obj_set_pos(s_lblWifiIpRssi, 0, 78);

    s_barWifiRssi = lv_bar_create(p2);
    lv_obj_set_size(s_barWifiRssi, 254, 12);
    lv_obj_set_pos(s_barWifiRssi, 0, 102);
    lv_bar_set_range(s_barWifiRssi, 0, 100);
    lv_obj_set_style_bg_color(s_barWifiRssi, lv_color_hex(HEX_PAPER_RULE), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_barWifiRssi, lv_color_hex(HEX_SAGE), LV_PART_INDICATOR);

    lv_obj_t *btnScanWifi = lv_btn_create(p2);
    lv_obj_set_size(btnScanWifi, 200, 38);
    lv_obj_set_pos(btnScanWifi, 0, 134);
    lv_obj_set_style_radius(btnScanWifi, 8, 0);
    lv_obj_set_style_bg_color(btnScanWifi, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_border_color(btnScanWifi, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(btnScanWifi, 2, 0);
    lv_obj_set_style_shadow_width(btnScanWifi, 0, 0);
    lv_obj_add_event_cb(btnScanWifi, onOpenWifiPickerClicked, LV_EVENT_CLICKED, nullptr);

    s_lblWifiScanBtn = lv_label_create(btnScanWifi);
    lv_obj_set_style_text_font(s_lblWifiScanBtn, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblWifiScanBtn, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblWifiScanBtn);

    lv_obj_t *btnReconn = lv_btn_create(p2);
    lv_obj_set_size(btnReconn, 46, 38);
    lv_obj_set_pos(btnReconn, 208, 134);
    lv_obj_set_style_radius(btnReconn, 8, 0);
    lv_obj_set_style_bg_color(btnReconn, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_border_color(btnReconn, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(btnReconn, 1, 0);
    lv_obj_set_style_shadow_width(btnReconn, 0, 0);
    lv_obj_add_event_cb(btnReconn, onWifiReconnectClicked, LV_EVENT_CLICKED, nullptr);

    s_lblWifiReconnBtn = lv_label_create(btnReconn);
    lv_obj_set_style_text_font(s_lblWifiReconnBtn, &ui_font_14, 0);
    lv_obj_set_style_text_color(s_lblWifiReconnBtn, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblWifiReconnBtn);

    // Subpanel 3: Temporizador de Lectura (Focus Pomodoro)
    lv_obj_t *p3 = createWheelSubPanel(detailCard, &s_lblOptTimerTitle);
    s_optPanels[3] = p3;

    s_lblTimerClock = lv_label_create(p3);
    lv_obj_set_style_text_font(s_lblTimerClock, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(s_lblTimerClock, lv_color_hex(HEX_INK), 0);
    lv_obj_align(s_lblTimerClock, LV_ALIGN_TOP_MID, 0, 26);

    s_lblTimerState = lv_label_create(p3);
    lv_obj_set_width(s_lblTimerState, 254);
    lv_obj_set_style_text_align(s_lblTimerState, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_lblTimerState, &ui_font_12, 0);
    lv_obj_set_pos(s_lblTimerState, 0, 60);

    static const uint32_t kTimerMins[3] = {15, 25, 45};
    for (int i = 0; i < 3; ++i) {
        lv_obj_t *b = lv_btn_create(p3);
        lv_obj_set_size(b, 78, 30);
        lv_obj_set_pos(b, i * 86, 86);
        lv_obj_set_style_radius(b, 6, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(i == 1 ? HEX_GOLD : HEX_PARCHMENT), 0);
        lv_obj_set_style_border_color(b, lv_color_hex(HEX_WOOD), 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_add_event_cb(b, onTimerPresetClicked, LV_EVENT_CLICKED, (void *)(uintptr_t)kTimerMins[i]);

        char mTxt[12];
        snprintf(mTxt, sizeof(mTxt), "%u min", (unsigned)kTimerMins[i]);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, mTxt);
        lv_obj_set_style_text_font(l, &ui_font_12, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(HEX_INK), 0);
        lv_obj_center(l);
        s_btnTimerPresets[i] = b;
    }

    lv_obj_t *btnTPlay = lv_btn_create(p3);
    lv_obj_set_size(btnTPlay, 148, 38);
    lv_obj_set_pos(btnTPlay, 0, 132);
    lv_obj_set_style_radius(btnTPlay, 8, 0);
    lv_obj_set_style_bg_color(btnTPlay, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_shadow_width(btnTPlay, 0, 0);
    lv_obj_add_event_cb(btnTPlay, onTimerToggleClicked, LV_EVENT_CLICKED, nullptr);

    s_lblTimerToggleBtn = lv_label_create(btnTPlay);
    lv_obj_set_style_text_font(s_lblTimerToggleBtn, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblTimerToggleBtn, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblTimerToggleBtn);

    lv_obj_t *btnTRst = lv_btn_create(p3);
    lv_obj_set_size(btnTRst, 96, 38);
    lv_obj_set_pos(btnTRst, 158, 132);
    lv_obj_set_style_radius(btnTRst, 8, 0);
    lv_obj_set_style_bg_color(btnTRst, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_shadow_width(btnTRst, 0, 0);
    lv_obj_add_event_cb(btnTRst, onTimerResetClicked, LV_EVENT_CLICKED, nullptr);

    s_lblTimerResetBtn = lv_label_create(btnTRst);
    lv_obj_set_style_text_font(s_lblTimerResetBtn, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblTimerResetBtn, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblTimerResetBtn);

    // Subpanel 4: Meta Diaria de Paginas
    lv_obj_t *p4 = createWheelSubPanel(detailCard, &s_lblOptGoalTitle);
    s_optPanels[4] = p4;

    s_lblGoalProgress = lv_label_create(p4);
    lv_obj_set_style_text_font(s_lblGoalProgress, &ui_font_14, 0);
    lv_obj_set_style_text_color(s_lblGoalProgress, lv_color_hex(HEX_INK), 0);
    lv_obj_set_pos(s_lblGoalProgress, 0, 32);

    s_barGoal = lv_bar_create(p4);
    lv_obj_set_size(s_barGoal, 254, 16);
    lv_obj_set_pos(s_barGoal, 0, 62);
    lv_bar_set_range(s_barGoal, 0, 100);
    lv_obj_set_style_radius(s_barGoal, 8, LV_PART_MAIN);
    lv_obj_set_style_radius(s_barGoal, 8, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_barGoal, lv_color_hex(HEX_PAPER_RULE), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_barGoal, lv_color_hex(HEX_SAGE), LV_PART_INDICATOR);

    s_lblGoalTarget = lv_label_create(p4);
    lv_obj_set_width(s_lblGoalTarget, 254);
    lv_obj_set_style_text_align(s_lblGoalTarget, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_lblGoalTarget, &ui_font_14, 0);
    lv_obj_set_pos(s_lblGoalTarget, 0, 92);

    lv_obj_t *btnGoalDown = lv_btn_create(p4);
    lv_obj_set_size(btnGoalDown, 118, 38);
    lv_obj_set_pos(btnGoalDown, 0, 130);
    lv_obj_set_style_radius(btnGoalDown, 8, 0);
    lv_obj_set_style_bg_color(btnGoalDown, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_shadow_width(btnGoalDown, 0, 0);
    lv_obj_add_event_cb(btnGoalDown, onGoalDeltaClicked, LV_EVENT_CLICKED, (void *)(intptr_t)-5);

    lv_obj_t *lGD = lv_label_create(btnGoalDown);
    lv_label_set_text(lGD, LV_SYMBOL_MINUS " 5 pags");
    lv_obj_set_style_text_color(lGD, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(lGD);

    lv_obj_t *btnGoalUp = lv_btn_create(p4);
    lv_obj_set_size(btnGoalUp, 118, 38);
    lv_obj_set_pos(btnGoalUp, 136, 130);
    lv_obj_set_style_radius(btnGoalUp, 8, 0);
    lv_obj_set_style_bg_color(btnGoalUp, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_shadow_width(btnGoalUp, 0, 0);
    lv_obj_add_event_cb(btnGoalUp, onGoalDeltaClicked, LV_EVENT_CLICKED, (void *)(intptr_t)5);

    lv_obj_t *lGU = lv_label_create(btnGoalUp);
    lv_label_set_text(lGU, LV_SYMBOL_PLUS " 5 pags");
    lv_obj_set_style_text_color(lGU, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(lGU);

    // Subpanel 5: Estado Bot Telegram & Memoria / HUD FPS
    lv_obj_t *p5 = createWheelSubPanel(detailCard, &s_lblOptBotTitle);
    s_optPanels[5] = p5;

    s_lblBotStatus = lv_label_create(p5);
    lv_obj_set_style_text_font(s_lblBotStatus, &ui_font_14, 0);
    lv_obj_set_pos(s_lblBotStatus, 0, 28);

    s_lblBotStats = lv_label_create(p5);
    lv_obj_set_style_text_font(s_lblBotStats, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblBotStats, lv_color_hex(HEX_INK), 0);
    lv_obj_set_pos(s_lblBotStats, 0, 54);

    s_lblBotLast = lv_label_create(p5);
    lv_obj_set_width(s_lblBotLast, 254);
    lv_label_set_long_mode(s_lblBotLast, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblBotLast, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblBotLast, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_pos(s_lblBotLast, 0, 76);

    s_lblSysMem = lv_label_create(p5);
    lv_obj_set_style_text_font(s_lblSysMem, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblSysMem, lv_color_hex(HEX_INK_MUTED), 0);
    lv_obj_set_pos(s_lblSysMem, 0, 100);

    s_btnFpsHud = lv_btn_create(p5);
    lv_obj_set_size(s_btnFpsHud, 254, 36);
    lv_obj_set_pos(s_btnFpsHud, 0, 134);
    lv_obj_set_style_radius(s_btnFpsHud, 8, 0);
    lv_obj_set_style_bg_color(s_btnFpsHud, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_border_color(s_btnFpsHud, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(s_btnFpsHud, 1, 0);
    lv_obj_set_style_shadow_width(s_btnFpsHud, 0, 0);
    lv_obj_add_event_cb(s_btnFpsHud, onToggleFpsHudClicked, LV_EVENT_CLICKED, nullptr);

    s_lblFpsHud = lv_label_create(s_btnFpsHud);
    lv_obj_set_style_text_font(s_lblFpsHud, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblFpsHud, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblFpsHud);

    selectWheelPanel(0);
}

static void buildModals(lv_obj_t *scr) {
    // --- Modal 1: Carta Secreta Lacrada (/carta) ---
    s_letterOverlay = lv_obj_create(scr);
    lv_obj_set_size(s_letterOverlay, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(s_letterOverlay);
    lv_obj_set_style_radius(s_letterOverlay, 0, 0);
    lv_obj_set_style_bg_color(s_letterOverlay, lv_color_hex(0x1E1812), 0);
    lv_obj_set_style_bg_opa(s_letterOverlay, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_letterOverlay, 0, 0);
    lv_obj_clear_flag(s_letterOverlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_letterOverlay, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *letterBox = lv_obj_create(s_letterOverlay);
    lv_obj_set_size(letterBox, 404, 224);
    lv_obj_center(letterBox);
    lv_obj_set_style_radius(letterBox, 12, 0);
    lv_obj_set_style_bg_color(letterBox, lv_color_hex(HEX_PARCHMENT), 0);
    lv_obj_set_style_border_width(letterBox, 3, 0);
    lv_obj_set_style_border_color(letterBox, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_pad_all(letterBox, 14, 0);
    lv_obj_clear_flag(letterBox, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *waxBadge = lv_obj_create(letterBox);
    lv_obj_set_size(waxBadge, 186, 26);
    lv_obj_align(waxBadge, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_radius(waxBadge, 13, 0);
    lv_obj_set_style_bg_color(waxBadge, lv_color_hex(HEX_WAX_RED), 0);
    lv_obj_set_style_border_width(waxBadge, 1, 0);
    lv_obj_set_style_border_color(waxBadge, lv_color_hex(HEX_GOLD), 0);
    lv_obj_clear_flag(waxBadge, LV_OBJ_FLAG_SCROLLABLE);

    s_lblLetterBadge = lv_label_create(waxBadge);
    lv_obj_set_style_text_font(s_lblLetterBadge, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblLetterBadge, lv_color_hex(HEX_GOLD), 0);
    lv_obj_center(s_lblLetterBadge);

    s_lblLetterMeta = lv_label_create(letterBox);
    lv_obj_set_style_text_font(s_lblLetterMeta, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblLetterMeta, lv_color_hex(HEX_WOOD), 0);
    lv_obj_align(s_lblLetterMeta, LV_ALIGN_TOP_RIGHT, 0, 5);

    lv_obj_t *bodyScroll = lv_obj_create(letterBox);
    lv_obj_set_size(bodyScroll, 372, 118);
    lv_obj_align(bodyScroll, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_set_style_bg_color(bodyScroll, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_set_style_border_width(bodyScroll, 1, 0);
    lv_obj_set_style_border_color(bodyScroll, lv_color_hex(HEX_PAPER_RULE), 0);
    lv_obj_set_style_radius(bodyScroll, 6, 0);
    lv_obj_set_style_pad_all(bodyScroll, 10, 0);

    s_lblLetterBody = lv_label_create(bodyScroll);
    lv_obj_set_width(s_lblLetterBody, 344);
    lv_label_set_long_mode(s_lblLetterBody, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_lblLetterBody, &ui_font_16, 0);
    lv_obj_set_style_text_color(s_lblLetterBody, lv_color_hex(HEX_INK), 0);

    lv_obj_t *btnCloseL = lv_btn_create(letterBox);
    lv_obj_set_size(btnCloseL, 210, 34);
    lv_obj_align(btnCloseL, LV_ALIGN_BOTTOM_MID, 0, 2);
    lv_obj_set_style_radius(btnCloseL, 8, 0);
    lv_obj_set_style_bg_color(btnCloseL, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_border_width(btnCloseL, 1, 0);
    lv_obj_set_style_border_color(btnCloseL, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_shadow_width(btnCloseL, 0, 0);
    lv_obj_add_event_cb(btnCloseL, onCloseLetterClicked, LV_EVENT_CLICKED, nullptr);

    s_lblLetterSave = lv_label_create(btnCloseL);
    lv_obj_set_style_text_font(s_lblLetterSave, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblLetterSave, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblLetterSave);

    // --- Modal 2: Revelacion del Oraculo TBR ---
    s_oracleOverlay = lv_obj_create(scr);
    lv_obj_set_size(s_oracleOverlay, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(s_oracleOverlay);
    lv_obj_set_style_radius(s_oracleOverlay, 0, 0);
    lv_obj_set_style_bg_color(s_oracleOverlay, lv_color_hex(0x1E1812), 0);
    lv_obj_set_style_bg_opa(s_oracleOverlay, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_oracleOverlay, 0, 0);
    lv_obj_clear_flag(s_oracleOverlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_oracleOverlay, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *oBox = lv_obj_create(s_oracleOverlay);
    lv_obj_set_size(oBox, 368, 196);
    lv_obj_center(oBox);
    lv_obj_set_style_radius(oBox, 12, 0);
    lv_obj_set_style_bg_color(oBox, lv_color_hex(HEX_PARCHMENT), 0);
    lv_obj_set_style_border_width(oBox, 3, 0);
    lv_obj_set_style_border_color(oBox, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_pad_all(oBox, 14, 0);
    lv_obj_clear_flag(oBox, LV_OBJ_FLAG_SCROLLABLE);

    s_lblOracleModalHdr = lv_label_create(oBox);
    lv_obj_set_style_text_font(s_lblOracleModalHdr, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblOracleModalHdr, lv_color_hex(HEX_WOOD), 0);
    lv_obj_align(s_lblOracleModalHdr, LV_ALIGN_TOP_MID, 0, 2);

    s_lblModalBook = lv_label_create(oBox);
    lv_obj_set_width(s_lblModalBook, 330);
    lv_label_set_long_mode(s_lblModalBook, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_lblModalBook, &ui_font_20, 0);
    lv_obj_set_style_text_color(s_lblModalBook, lv_color_hex(HEX_INK), 0);
    lv_obj_set_style_text_align(s_lblModalBook, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_lblModalBook, LV_ALIGN_CENTER, 0, -14);

    s_lblModalPages = lv_label_create(oBox);
    lv_obj_set_style_text_font(s_lblModalPages, &ui_font_14, 0);
    lv_obj_set_style_text_color(s_lblModalPages, lv_color_hex(HEX_SAGE), 0);
    lv_obj_align(s_lblModalPages, LV_ALIGN_CENTER, 0, 24);

    lv_obj_t *btnStartRead = lv_btn_create(oBox);
    lv_obj_set_size(btnStartRead, 174, 34);
    lv_obj_align(btnStartRead, LV_ALIGN_BOTTOM_LEFT, 4, 0);
    lv_obj_set_style_radius(btnStartRead, 8, 0);
    lv_obj_set_style_bg_color(btnStartRead, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_shadow_width(btnStartRead, 0, 0);
    lv_obj_add_event_cb(btnStartRead, onAcceptOracleBook, LV_EVENT_CLICKED, nullptr);

    s_lblModalStart = lv_label_create(btnStartRead);
    lv_obj_set_style_text_font(s_lblModalStart, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblModalStart, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblModalStart);

    lv_obj_t *btnLater = lv_btn_create(oBox);
    lv_obj_set_size(btnLater, 144, 34);
    lv_obj_align(btnLater, LV_ALIGN_BOTTOM_RIGHT, -4, 0);
    lv_obj_set_style_radius(btnLater, 8, 0);
    lv_obj_set_style_bg_color(btnLater, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_shadow_width(btnLater, 0, 0);
    lv_obj_add_event_cb(btnLater, onCloseOracleModal, LV_EVENT_CLICKED, nullptr);

    s_lblModalLater = lv_label_create(btnLater);
    lv_obj_set_style_text_font(s_lblModalLater, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblModalLater, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblModalLater);

    // --- Modal 3: Buscador de Redes WiFi Cercanas ---
    s_wifiPickerOverlay = lv_obj_create(scr);
    lv_obj_set_size(s_wifiPickerOverlay, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(s_wifiPickerOverlay);
    lv_obj_set_style_radius(s_wifiPickerOverlay, 0, 0);
    lv_obj_set_style_bg_color(s_wifiPickerOverlay, lv_color_hex(0x1E1812), 0);
    lv_obj_set_style_bg_opa(s_wifiPickerOverlay, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_wifiPickerOverlay, 0, 0);
    lv_obj_clear_flag(s_wifiPickerOverlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_wifiPickerOverlay, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *pickerBox = lv_obj_create(s_wifiPickerOverlay);
    lv_obj_set_size(pickerBox, 452, 248);
    lv_obj_center(pickerBox);
    lv_obj_set_style_radius(pickerBox, 12, 0);
    lv_obj_set_style_bg_color(pickerBox, lv_color_hex(HEX_PARCHMENT), 0);
    lv_obj_set_style_border_width(pickerBox, 3, 0);
    lv_obj_set_style_border_color(pickerBox, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_pad_all(pickerBox, 10, 0);
    lv_obj_clear_flag(pickerBox, LV_OBJ_FLAG_SCROLLABLE);

    s_lblWifiPickerHdr = lv_label_create(pickerBox);
    lv_obj_set_style_text_font(s_lblWifiPickerHdr, &ui_font_14, 0);
    lv_obj_set_style_text_color(s_lblWifiPickerHdr, lv_color_hex(HEX_WOOD), 0);
    lv_obj_align(s_lblWifiPickerHdr, LV_ALIGN_TOP_LEFT, 4, 4);

    lv_obj_t *btnRefScan = lv_btn_create(pickerBox);
    lv_obj_set_size(btnRefScan, 38, 28);
    lv_obj_align(btnRefScan, LV_ALIGN_TOP_RIGHT, -46, 0);
    lv_obj_set_style_radius(btnRefScan, 6, 0);
    lv_obj_set_style_bg_color(btnRefScan, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_shadow_width(btnRefScan, 0, 0);
    lv_obj_add_event_cb(btnRefScan, onRefreshWifiScanClicked, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *lRef = lv_label_create(btnRefScan);
    lv_label_set_text(lRef, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_color(lRef, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(lRef);

    lv_obj_t *btnClsPicker = lv_btn_create(pickerBox);
    lv_obj_set_size(btnClsPicker, 38, 28);
    lv_obj_align(btnClsPicker, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_style_radius(btnClsPicker, 6, 0);
    lv_obj_set_style_bg_color(btnClsPicker, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_shadow_width(btnClsPicker, 0, 0);
    lv_obj_add_event_cb(btnClsPicker, onCloseWifiPickerClicked, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *lClsP = lv_label_create(btnClsPicker);
    lv_label_set_text(lClsP, LV_SYMBOL_CLOSE);
    lv_obj_set_style_text_color(lClsP, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(lClsP);

    s_wifiListCont = lv_obj_create(pickerBox);
    lv_obj_set_size(s_wifiListCont, 424, 190);
    lv_obj_align(s_wifiListCont, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(s_wifiListCont, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_set_style_border_width(s_wifiListCont, 1, 0);
    lv_obj_set_style_border_color(s_wifiListCont, lv_color_hex(HEX_PAPER_RULE), 0);
    lv_obj_set_style_radius(s_wifiListCont, 8, 0);
    lv_obj_set_style_pad_all(s_wifiListCont, 6, 0);
    lv_obj_set_style_pad_row(s_wifiListCont, 6, 0);
    lv_obj_set_flex_flow(s_wifiListCont, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s_wifiListCont, LV_DIR_VER);

    // --- Modal 4: Pantalla Completa de Teclado Tactil WiFi (480x272) ---
    s_wifiPassOverlay = lv_obj_create(scr);
    lv_obj_set_size(s_wifiPassOverlay, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(s_wifiPassOverlay);
    lv_obj_set_style_radius(s_wifiPassOverlay, 0, 0);
    lv_obj_set_style_bg_color(s_wifiPassOverlay, lv_color_hex(HEX_PARCHMENT), 0);
    lv_obj_set_style_bg_opa(s_wifiPassOverlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_wifiPassOverlay, 0, 0);
    lv_obj_set_style_pad_all(s_wifiPassOverlay, 0, 0);
    lv_obj_clear_flag(s_wifiPassOverlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_wifiPassOverlay, LV_OBJ_FLAG_HIDDEN);

    s_lblWifiPassSsid = lv_label_create(s_wifiPassOverlay);
    lv_obj_set_width(s_lblWifiPassSsid, 368);
    lv_label_set_long_mode(s_lblWifiPassSsid, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblWifiPassSsid, &ui_font_14, 0);
    lv_obj_set_style_text_color(s_lblWifiPassSsid, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_pos(s_lblWifiPassSsid, 10, 7);

    lv_obj_t *btnCancelPass = lv_btn_create(s_wifiPassOverlay);
    lv_obj_set_size(btnCancelPass, 86, 26);
    lv_obj_set_pos(btnCancelPass, 386, 4);
    lv_obj_set_style_radius(btnCancelPass, 6, 0);
    lv_obj_set_style_bg_color(btnCancelPass, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_shadow_width(btnCancelPass, 0, 0);
    lv_obj_add_event_cb(btnCancelPass, onCancelWifiPassClicked, LV_EVENT_CLICKED, nullptr);

    s_lblWifiCancelBtn = lv_label_create(btnCancelPass);
    lv_obj_set_style_text_font(s_lblWifiCancelBtn, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblWifiCancelBtn, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblWifiCancelBtn);

    s_taWifiPass = lv_textarea_create(s_wifiPassOverlay);
    lv_obj_set_size(s_taWifiPass, 310, 38);
    lv_obj_set_pos(s_taWifiPass, 8, 34);
    lv_textarea_set_one_line(s_taWifiPass, true);
    lv_textarea_set_max_length(s_taWifiPass, 63);
    lv_obj_set_style_bg_color(s_taWifiPass, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_set_style_border_color(s_taWifiPass, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(s_taWifiPass, 2, 0);
    lv_obj_set_style_text_font(s_taWifiPass, &ui_font_16, 0);
    lv_obj_set_style_text_color(s_taWifiPass, lv_color_hex(HEX_INK), 0);

    lv_obj_t *btnEye = lv_btn_create(s_wifiPassOverlay);
    lv_obj_set_size(btnEye, 42, 38);
    lv_obj_set_pos(btnEye, 324, 34);
    lv_obj_set_style_radius(btnEye, 6, 0);
    lv_obj_set_style_bg_color(btnEye, lv_color_hex(HEX_WOOD_DARK), 0);
    lv_obj_set_style_shadow_width(btnEye, 0, 0);
    lv_obj_add_event_cb(btnEye, onTogglePassEyeClicked, LV_EVENT_CLICKED, nullptr);

    s_lblPassEye = lv_label_create(btnEye);
    lv_label_set_text(s_lblPassEye, LV_SYMBOL_EYE_OPEN);
    lv_obj_set_style_text_color(s_lblPassEye, lv_color_hex(HEX_GOLD), 0);
    lv_obj_center(s_lblPassEye);

    lv_obj_t *btnConn = lv_btn_create(s_wifiPassOverlay);
    lv_obj_set_size(btnConn, 100, 38);
    lv_obj_set_pos(btnConn, 372, 34);
    lv_obj_set_style_radius(btnConn, 6, 0);
    lv_obj_set_style_bg_color(btnConn, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_border_color(btnConn, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(btnConn, 2, 0);
    lv_obj_set_style_shadow_width(btnConn, 0, 0);
    lv_obj_add_event_cb(btnConn, onSubmitWifiPassClicked, LV_EVENT_CLICKED, nullptr);

    s_lblWifiConnBtn = lv_label_create(btnConn);
    lv_obj_set_style_text_font(s_lblWifiConnBtn, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblWifiConnBtn, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblWifiConnBtn);

    s_kbWifi = lv_keyboard_create(s_wifiPassOverlay);
    lv_obj_set_size(s_kbWifi, LCD_WIDTH, 194);
    lv_obj_align(s_kbWifi, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_pad_all(s_kbWifi, 4, LV_PART_MAIN);
    lv_obj_set_style_pad_row(s_kbWifi, 4, LV_PART_MAIN);
    lv_obj_set_style_pad_column(s_kbWifi, 4, LV_PART_MAIN);
    lv_keyboard_set_textarea(s_kbWifi, s_taWifiPass);
    lv_obj_set_style_bg_color(s_kbWifi, lv_color_hex(HEX_WOOD), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_kbWifi, lv_color_hex(HEX_CARD_CREAM), LV_PART_ITEMS);
    lv_obj_set_style_text_color(s_kbWifi, lv_color_hex(HEX_INK), LV_PART_ITEMS);
    lv_obj_set_style_border_color(s_kbWifi, lv_color_hex(HEX_WOOD_DARK), LV_PART_ITEMS);
    lv_obj_set_style_border_width(s_kbWifi, 1, LV_PART_ITEMS);
    lv_obj_set_style_text_font(s_kbWifi, &ui_font_16, LV_PART_ITEMS);
    lv_obj_add_event_cb(s_kbWifi, onWifiKeyboardEvent, LV_EVENT_ALL, nullptr);

    // --- Modal 5: Ficha Detallada de Libro + Portada ---
    s_bookDetailOverlay = lv_obj_create(scr);
    lv_obj_set_size(s_bookDetailOverlay, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(s_bookDetailOverlay);
    lv_obj_set_style_radius(s_bookDetailOverlay, 0, 0);
    lv_obj_set_style_bg_color(s_bookDetailOverlay, lv_color_hex(0x1E1812), 0);
    lv_obj_set_style_bg_opa(s_bookDetailOverlay, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_bookDetailOverlay, 0, 0);
    lv_obj_clear_flag(s_bookDetailOverlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_bookDetailOverlay, LV_OBJ_FLAG_HIDDEN);

    s_bookDetailCard = lv_obj_create(s_bookDetailOverlay);
    lv_obj_set_size(s_bookDetailCard, 430, 232);
    lv_obj_center(s_bookDetailCard);
    lv_obj_set_style_radius(s_bookDetailCard, 12, 0);
    lv_obj_set_style_bg_color(s_bookDetailCard, lv_color_hex(HEX_PARCHMENT), 0);
    lv_obj_set_style_border_width(s_bookDetailCard, 3, 0);
    lv_obj_set_style_border_color(s_bookDetailCard, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_pad_all(s_bookDetailCard, 12, 0);
    lv_obj_clear_flag(s_bookDetailCard, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *coverFrame = lv_obj_create(s_bookDetailCard);
    lv_obj_set_size(coverFrame, COVER_IMG_WIDTH + 6, COVER_IMG_HEIGHT + 6);
    lv_obj_align(coverFrame, LV_ALIGN_TOP_LEFT, 0, 4);
    lv_obj_set_style_radius(coverFrame, 6, 0);
    lv_obj_set_style_bg_color(coverFrame, lv_color_hex(HEX_WOOD_DARK), 0);
    lv_obj_set_style_border_color(coverFrame, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(coverFrame, 2, 0);
    lv_obj_set_style_pad_all(coverFrame, 1, 0);
    lv_obj_clear_flag(coverFrame, LV_OBJ_FLAG_SCROLLABLE);

    s_imgDetailCover = lv_img_create(coverFrame);
    lv_obj_set_size(s_imgDetailCover, COVER_IMG_WIDTH, COVER_IMG_HEIGHT);
    lv_obj_center(s_imgDetailCover);
    lv_obj_add_flag(s_imgDetailCover, LV_OBJ_FLAG_HIDDEN);

    s_detailCoverFallback = lv_obj_create(coverFrame);
    lv_obj_set_size(s_detailCoverFallback, COVER_IMG_WIDTH, COVER_IMG_HEIGHT);
    lv_obj_center(s_detailCoverFallback);
    lv_obj_set_style_radius(s_detailCoverFallback, 4, 0);
    lv_obj_set_style_bg_color(s_detailCoverFallback, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_border_width(s_detailCoverFallback, 0, 0);
    lv_obj_set_style_pad_all(s_detailCoverFallback, 6, 0);
    lv_obj_clear_flag(s_detailCoverFallback, LV_OBJ_FLAG_SCROLLABLE);

    s_lblDetailCoverTitle = lv_label_create(s_detailCoverFallback);
    lv_obj_set_width(s_lblDetailCoverTitle, COVER_IMG_WIDTH - 12);
    lv_label_set_long_mode(s_lblDetailCoverTitle, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_lblDetailCoverTitle, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblDetailCoverTitle, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_text_align(s_lblDetailCoverTitle, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(s_lblDetailCoverTitle);

    s_lblDetailTitle = lv_label_create(s_bookDetailCard);
    lv_obj_set_width(s_lblDetailTitle, 294);
    lv_label_set_long_mode(s_lblDetailTitle, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblDetailTitle, &ui_font_16, 0);
    lv_obj_set_style_text_color(s_lblDetailTitle, lv_color_hex(HEX_INK), 0);
    lv_obj_set_pos(s_lblDetailTitle, 108, 4);

    s_lblDetailAuthor = lv_label_create(s_bookDetailCard);
    lv_obj_set_width(s_lblDetailAuthor, 294);
    lv_label_set_long_mode(s_lblDetailAuthor, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblDetailAuthor, &ui_font_14, 0);
    lv_obj_set_style_text_color(s_lblDetailAuthor, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_pos(s_lblDetailAuthor, 108, 26);

    s_lblDetailMeta = lv_label_create(s_bookDetailCard);
    lv_obj_set_width(s_lblDetailMeta, 294);
    lv_label_set_long_mode(s_lblDetailMeta, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_lblDetailMeta, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblDetailMeta, lv_color_hex(HEX_INK_MUTED), 0);
    lv_obj_set_style_text_line_space(s_lblDetailMeta, 3, 0);
    lv_obj_set_pos(s_lblDetailMeta, 108, 52);

    lv_obj_t *btnDetailRead = lv_btn_create(s_bookDetailCard);
    lv_obj_set_size(btnDetailRead, 152, 34);
    lv_obj_align(btnDetailRead, LV_ALIGN_BOTTOM_LEFT, 108, -2);
    lv_obj_set_style_radius(btnDetailRead, 8, 0);
    lv_obj_set_style_bg_color(btnDetailRead, lv_color_hex(HEX_SAGE), 0);
    lv_obj_set_style_border_color(btnDetailRead, lv_color_hex(HEX_GOLD), 0);
    lv_obj_set_style_border_width(btnDetailRead, 2, 0);
    lv_obj_set_style_shadow_width(btnDetailRead, 0, 0);
    lv_obj_add_event_cb(btnDetailRead, onDetailReadClicked, LV_EVENT_CLICKED, nullptr);

    s_lblDetailReadBtn = lv_label_create(btnDetailRead);
    lv_label_set_text(s_lblDetailReadBtn, tr().detailReadBtn);
    lv_obj_set_style_text_font(s_lblDetailReadBtn, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblDetailReadBtn, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblDetailReadBtn);

    lv_obj_t *btnDetailClose = lv_btn_create(s_bookDetailCard);
    lv_obj_set_size(btnDetailClose, 126, 34);
    lv_obj_align(btnDetailClose, LV_ALIGN_BOTTOM_RIGHT, -2, -2);
    lv_obj_set_style_radius(btnDetailClose, 8, 0);
    lv_obj_set_style_bg_color(btnDetailClose, lv_color_hex(HEX_WOOD), 0);
    lv_obj_set_style_shadow_width(btnDetailClose, 0, 0);
    lv_obj_add_event_cb(btnDetailClose, onDetailCloseClicked, LV_EVENT_CLICKED, nullptr);

    s_lblDetailCloseBtn = lv_label_create(btnDetailClose);
    lv_label_set_text(s_lblDetailCloseBtn, tr().detailCloseBtn);
    lv_obj_set_style_text_font(s_lblDetailCloseBtn, &ui_font_12, 0);
    lv_obj_set_style_text_color(s_lblDetailCloseBtn, lv_color_hex(HEX_CARD_CREAM), 0);
    lv_obj_center(s_lblDetailCloseBtn);
}

void ui_journal_init() {
    ui_fonts_init();
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(HEX_PARCHMENT), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    buildTopBar(scr);
    buildHomeScreen(scr);
    buildBookshelfScreen(scr);
    buildQuotesScreen(scr);
    buildSpotifyScreen(scr);
    buildSettingsWheelScreen(scr);
    buildModals(scr);

    s_focusTimer = lv_timer_create(focusTimerTickCb, 1000, nullptr);

    if (backend_get_snapshot(s_snap)) {
        hal_display_set_brightness_pct(s_snap.brightnessPct);
    }

    bool dummyNewLetter = false;
    backend_consume_ui_dirty(dummyNewLetter);

    applyLanguageStrings();
    switchTab(0);
    refreshAllViews();
}

void ui_journal_tick() {
    bool newLetterArrived = false;
    if (!backend_consume_ui_dirty(newLetterArrived)) {
        return;
    }

    AppLang prevLang = s_snap.language;
    uint8_t prevBri  = s_snap.brightnessPct;

    if (backend_get_snapshot(s_snap)) {
        if (s_snap.brightnessPct != prevBri) {
            hal_display_set_brightness_pct(s_snap.brightnessPct);
        }
        if (s_snap.language != prevLang) {
            applyLanguageStrings();
        }

        updateHeaderStatus();
        if (!s_sliderDragging) {
            refreshHomeView();
        }
        rebuildBookshelfView();
        rebuildQuotesView();
        refreshSpotifyView();
        refreshSettingsView();

        if (newLetterArrived) {
            switchTab(0);
            setEnvelopeAnimation(true);
        }
    }
}
