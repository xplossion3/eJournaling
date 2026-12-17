#include "ui_spotify.h"
#include "spotify_client.h"
#include "config.h"
#include "i18n.h"

// ============================================================================
// Paleta Bullet Journal Acogedor + Acento Botanico Vinilo
// ============================================================================
static constexpr uint32_t SP_PARCHMENT   = 0xF4F1EA;
static constexpr uint32_t SP_CARD_CREAM  = 0xFAF8F3;
static constexpr uint32_t SP_PAPER_RULE  = 0xDED7C8;
static constexpr uint32_t SP_INK         = 0x2C2C2C;
static constexpr uint32_t SP_INK_MUTED   = 0x6E6559;
static constexpr uint32_t SP_WOOD        = 0x8B5A2B;
static constexpr uint32_t SP_WOOD_DARK   = 0x5C3A1B;
static constexpr uint32_t SP_SAGE        = 0x608038;
static constexpr uint32_t SP_EMERALD     = 0x2E7D47;
static constexpr uint32_t SP_GOLD        = 0xD4AF37;
static constexpr uint32_t SP_WAX_RED     = 0x9E2B25;
static constexpr uint32_t SP_TERRA       = 0xA45A3F;
static constexpr uint32_t SP_SLATE       = 0x4A5D6E;

// ============================================================================
// Estado Local de Widgets LVGL (Exclusivo Core 1)
// ============================================================================
static AppLang         s_lang             = AppLang::ES;
static SpotifySnapshot s_sp;
static uint8_t         s_subTab           = 0;     // 0: #1 Cancion, 1: Semana, 2: Estilo
static bool            s_forceShowPair    = false; // Permite abrir vista QR aunque este vinculado
static bool            s_seekDragging     = false;
static uint16_t        s_vinylAngleDeg    = 0;
static String          s_lastQrData       = "";
static String          s_trackUris[6];

static lv_obj_t       *s_rootView         = nullptr;

// --- Vista A: Tarjeta de Emparejamiento QR + Telegram ---
static lv_obj_t       *s_pairCard         = nullptr;
static lv_obj_t       *s_qrWidget         = nullptr;
static lv_obj_t       *s_lblQrHint        = nullptr;
static lv_obj_t       *s_lblPairTitle     = nullptr;
static lv_obj_t       *s_lblPairBody      = nullptr;
static lv_obj_t       *s_btnPairTg        = nullptr;
static lv_obj_t       *s_lblPairTg        = nullptr;
static lv_obj_t       *s_btnPairBackOrNew = nullptr;
static lv_obj_t       *s_lblPairBackOrNew = nullptr;

// --- Vista B: Dashboard Dividido (Izq: Control Movil | Der: Semana & Estilo) ---
static lv_obj_t       *s_dashCont         = nullptr;

// Tarjeta Izquierda: Control Remoto -> Telefono Movil + Cascos
static lv_obj_t       *s_btnPhoneOut      = nullptr;
static lv_obj_t       *s_lblPhoneOut      = nullptr;
static lv_obj_t       *s_vinylArc         = nullptr;
static lv_obj_t       *s_lblNowTitle      = nullptr;
static lv_obj_t       *s_lblNowArtist     = nullptr;
static lv_obj_t       *s_lblNowHint       = nullptr;
static lv_obj_t       *s_btnLike          = nullptr;
static lv_obj_t       *s_lblLike          = nullptr;
static lv_obj_t       *s_sliderSeek       = nullptr;
static lv_obj_t       *s_lblTimeCur       = nullptr;
static lv_obj_t       *s_lblTimeTot       = nullptr;

static lv_obj_t       *s_btnShuffle       = nullptr;
static lv_obj_t       *s_btnPlayPause     = nullptr;
static lv_obj_t       *s_lblPlayPause     = nullptr;
static lv_obj_t       *s_btnRepeat        = nullptr;
static lv_obj_t       *s_lblRepeat        = nullptr;

static lv_obj_t       *s_barVolume        = nullptr;
static lv_obj_t       *s_lblVolume        = nullptr;

// Tarjeta Derecha: 3 Subpaneles Interactivos (#1, Semana, Estilo)
static lv_obj_t       *s_subBtns[3]       = {nullptr, nullptr, nullptr};
static lv_obj_t       *s_subLbls[3]       = {nullptr, nullptr, nullptr};
static lv_obj_t       *s_subPanels[3]     = {nullptr, nullptr, nullptr};

// Subpanel 0: #1 Cancion Mas Reproducida
static lv_obj_t       *s_lblTopHdr        = nullptr;
static lv_obj_t       *s_lblTopPlaysBadge = nullptr;
static lv_obj_t       *s_lblTopTitle      = nullptr;
static lv_obj_t       *s_lblTopArtist     = nullptr;
static lv_obj_t       *s_lblTopMeta       = nullptr;
static lv_obj_t       *s_btnPlayTop1      = nullptr;
static lv_obj_t       *s_lblPlayTop1      = nullptr;

// Subpanel 1: Musica Mas Escuchada Cada Semana (Lista Tactil)
static lv_obj_t       *s_lblWeekHdr       = nullptr;
static lv_obj_t       *s_weekList         = nullptr;

// Subpanel 2: Estilo Musical / ADN Sonoro
static lv_obj_t       *s_lblMoodPill      = nullptr;
static lv_obj_t       *s_lblGenreNames[4] = {nullptr, nullptr, nullptr, nullptr};
static lv_obj_t       *s_lblGenrePcts[4]  = {nullptr, nullptr, nullptr, nullptr};
static lv_obj_t       *s_barGenres[4]     = {nullptr, nullptr, nullptr, nullptr};
static lv_obj_t       *s_lblWeekSummary   = nullptr;

static inline const UiStrings &spTr() {
    return i18n_get(s_lang);
}

static void formatMsToMmSs(uint32_t ms, char *buf, size_t bufLen) {
    uint32_t totalSec = ms / 1000UL;
    uint32_t mm       = totalSec / 60UL;
    uint32_t ss       = totalSec % 60UL;
    if (mm > 99UL) mm = 99UL;
    snprintf(buf, bufLen, "%02u:%02u", (unsigned)mm, (unsigned)ss);
}

// Forward declarations internas
static void selectSpotifySubTab(uint8_t idx);
static void rebuildWeeklyTrackList();
static void renderSpotifyState();

// ============================================================================
// Callbacks Tactiles (Cero Bloqueos en Core 1 -> Cola Asincrona a Core 0)
// ============================================================================
static void onSendTgLinkClicked(lv_event_t *e) {
    (void)e;
    spotify_client_request_tg_auth_prompt();
    if (s_lblPairTg) {
        String txt = String(LV_SYMBOL_OK " ") + spTr().spLinkSent;
        lv_label_set_text(s_lblPairTg, txt.c_str());
    }
    if (s_btnPairTg) {
        lv_obj_set_style_bg_color(s_btnPairTg, lv_color_hex(SP_GOLD), 0);
        lv_obj_set_style_text_color(s_btnPairTg, lv_color_hex(SP_INK), 0);
    }
}

static void onPairSecondaryClicked(lv_event_t *e) {
    (void)e;
    if (s_sp.linked && s_forceShowPair) {
        s_forceShowPair = false;
        renderSpotifyState();
    } else {
        spotify_client_enqueue_cmd(SpotifyCmdType::START_PKCE_PAIRING);
    }
}

static void onOpenPairViewClicked(lv_event_t *e) {
    (void)e;
    s_forceShowPair = true;
    renderSpotifyState();
}

static void onRefreshStatsClicked(lv_event_t *e) {
    (void)e;
    spotify_client_enqueue_cmd(SpotifyCmdType::FORCE_REFRESH_STATS);
}

static void onTransferPhoneClicked(lv_event_t *e) {
    (void)e;
    spotify_client_enqueue_cmd(SpotifyCmdType::TRANSFER_TO_PHONE);
}

static void onPlayPauseClicked(lv_event_t *e) {
    (void)e;
    s_sp.isPlaying        = !s_sp.isPlaying;
    s_sp.progressSyncedMs = millis();
    renderSpotifyState();
    spotify_client_enqueue_cmd(SpotifyCmdType::PLAY_PAUSE);
}

static void onPrevClicked(lv_event_t *e) {
    (void)e;
    spotify_client_enqueue_cmd(SpotifyCmdType::PREV_TRACK);
}

static void onNextClicked(lv_event_t *e) {
    (void)e;
    spotify_client_enqueue_cmd(SpotifyCmdType::NEXT_TRACK);
}

static void onShuffleClicked(lv_event_t *e) {
    (void)e;
    s_sp.shuffleOn = !s_sp.shuffleOn;
    renderSpotifyState();
    spotify_client_enqueue_cmd(SpotifyCmdType::TOGGLE_SHUFFLE);
}

static void onRepeatClicked(lv_event_t *e) {
    (void)e;
    s_sp.repeatMode = (s_sp.repeatMode + 1) % 3;
    renderSpotifyState();
    spotify_client_enqueue_cmd(SpotifyCmdType::CYCLE_REPEAT);
}

static void onLikeClicked(lv_event_t *e) {
    (void)e;
    if (s_sp.trackId.length() == 0) return;
    s_sp.isLiked = !s_sp.isLiked;
    renderSpotifyState();
    spotify_client_enqueue_cmd(SpotifyCmdType::TOGGLE_LIKE);
}

static void onVolumeStepClicked(lv_event_t *e) {
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    int nextV = constrain((int)s_sp.volumePct + delta, 0, 100);
    s_sp.volumePct = (uint8_t)nextV;
    if (s_barVolume) lv_bar_set_value(s_barVolume, nextV, LV_ANIM_ON);
    if (s_lblVolume) {
        char vBuf[16];
        snprintf(vBuf, sizeof(vBuf), "%s %d%%", LV_SYMBOL_VOLUME_MAX, nextV);
        lv_label_set_text(s_lblVolume, vBuf);
    }
    spotify_client_enqueue_cmd(SpotifyCmdType::SET_VOLUME, nextV);
}

static void onSeekSliderEvent(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        s_seekDragging = true;
        if (s_sp.durationMs > 0 && s_lblTimeCur) {
            int32_t permille = lv_slider_get_value(s_sliderSeek);
            uint32_t preview = (uint32_t)(((uint64_t)s_sp.durationMs * (uint32_t)permille) / 1000ULL);
            char cBuf[12];
            formatMsToMmSs(preview, cBuf, sizeof(cBuf));
            lv_label_set_text(s_lblTimeCur, cBuf);
        }
    } else if (code == LV_EVENT_RELEASED) {
        s_seekDragging = false;
        if (s_sp.durationMs > 0) {
            int32_t permille = lv_slider_get_value(s_sliderSeek);
            uint32_t target  = (uint32_t)(((uint64_t)s_sp.durationMs * (uint32_t)permille) / 1000ULL);
            s_sp.progressMs       = target;
            s_sp.progressSyncedMs = millis();
            spotify_client_enqueue_cmd(SpotifyCmdType::SEEK_POSITION_MS, (int32_t)target);
        }
    }
}

static void onSubTabClicked(lv_event_t *e) {
    uint8_t idx = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    selectSpotifySubTab(idx);
}

static void onPlayTop1Clicked(lv_event_t *e) {
    (void)e;
    if (s_sp.hasTopSong && s_sp.topSongWeek.uri.length() > 10) {
        spotify_client_enqueue_cmd(SpotifyCmdType::PLAY_TRACK_URI, 0, s_sp.topSongWeek.uri);
    }
}

static void onWeeklyRowClicked(lv_event_t *e) {
    size_t idx = (size_t)(uintptr_t)lv_event_get_user_data(e);
    if (idx < 6 && s_trackUris[idx].length() > 10) {
        spotify_client_enqueue_cmd(SpotifyCmdType::PLAY_TRACK_URI, 0, s_trackUris[idx]);
    }
}

// ============================================================================
// Renderizado Dinamico de Sub-Vistas y Estado
// ============================================================================
static void selectSpotifySubTab(uint8_t idx) {
    if (idx > 2) idx = 0;
    s_subTab = idx;

    for (uint8_t i = 0; i < 3; ++i) {
        if (s_subPanels[i]) {
            if (i == idx) lv_obj_clear_flag(s_subPanels[i], LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(s_subPanels[i], LV_OBJ_FLAG_HIDDEN);
        }
        if (s_subBtns[i]) {
            bool active = (i == idx);
            lv_obj_set_style_bg_color(s_subBtns[i], lv_color_hex(active ? SP_SAGE : SP_PARCHMENT), 0);
            lv_obj_set_style_text_color(s_subBtns[i], lv_color_hex(active ? SP_CARD_CREAM : SP_INK), 0);
            lv_obj_set_style_border_color(s_subBtns[i], lv_color_hex(active ? SP_GOLD : SP_WOOD), 0);
            lv_obj_set_style_border_width(s_subBtns[i], active ? 2 : 1, 0);
        }
    }
}

static void rebuildWeeklyTrackList() {
    if (!s_weekList) return;
    lv_obj_clean(s_weekList);

    for (size_t i = 0; i < 6; ++i) s_trackUris[i] = "";

    if (s_sp.weeklyTracks.empty()) {
        lv_obj_t *empty = lv_label_create(s_weekList);
        lv_obj_set_width(empty, 204);
        lv_label_set_long_mode(empty, LV_LABEL_LONG_WRAP);
        const char *msg = (s_lang == AppLang::IT)
            ? "Ascolta musica sul telefono per popolare la tua settimana."
            : (s_lang == AppLang::EN)
            ? "Play music on your phone to populate your weekly chart."
            : "Escucha musica en tu movil para llenar tu ranking semanal.";
        lv_label_set_text(empty, msg);
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(empty, lv_color_hex(SP_INK_MUTED), 0);
        return;
    }

    for (size_t i = 0; i < s_sp.weeklyTracks.size() && i < 6; ++i) {
        const SpotifyTrackStat &t = s_sp.weeklyTracks[i];
        s_trackUris[i] = t.uri;

        lv_obj_t *row = lv_btn_create(s_weekList);
        lv_obj_set_size(row, 210, 32);
        lv_obj_set_style_radius(row, 6, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(i == 0 ? 0xF3ECD8 : SP_PARCHMENT), 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(i == 0 ? SP_GOLD : SP_PAPER_RULE), 0);
        lv_obj_set_style_shadow_width(row, 0, 0);
        lv_obj_set_style_pad_hor(row, 5, 0);
        lv_obj_set_style_pad_ver(row, 2, 0);
        lv_obj_add_event_cb(row, onWeeklyRowClicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        lv_obj_t *lblMain = lv_label_create(row);
        lv_obj_set_width(lblMain, 152);
        lv_label_set_long_mode(lblMain, LV_LABEL_LONG_DOT);
        char line[96];
        snprintf(line, sizeof(line), "#%u %s - %s",
                 (unsigned)(i + 1), t.title.c_str(), t.artist.c_str());
        lv_label_set_text(lblMain, line);
        lv_obj_set_style_text_font(lblMain, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lblMain, lv_color_hex(SP_INK), 0);
        lv_obj_align(lblMain, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t *lblCnt = lv_label_create(row);
        char cBuf[20];
        if (t.weeklyPlays > 0) {
            snprintf(cBuf, sizeof(cBuf), "%ux", (unsigned)t.weeklyPlays);
        } else {
            snprintf(cBuf, sizeof(cBuf), "%s", LV_SYMBOL_PLAY);
        }
        lv_label_set_text(lblCnt, cBuf);
        lv_obj_set_style_text_font(lblCnt, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lblCnt, lv_color_hex(i == 0 ? SP_WOOD : SP_SAGE), 0);
        lv_obj_align(lblCnt, LV_ALIGN_RIGHT_MID, 0, 0);
    }

    // Bloque compacto de Artistas Mas Escuchados de la Semana al final del scroll
    if (!s_sp.weeklyArtists.empty()) {
        String arts = (s_lang == AppLang::IT) ? "Artisti: "
                    : (s_lang == AppLang::EN) ? "Artists: "
                                              : "Artistas: ";
        for (size_t i = 0; i < s_sp.weeklyArtists.size() && i < 3; ++i) {
            if (i > 0) arts += " | ";
            arts += s_sp.weeklyArtists[i].name;
        }
        lv_obj_t *lblArts = lv_label_create(s_weekList);
        lv_obj_set_width(lblArts, 208);
        lv_label_set_long_mode(lblArts, LV_LABEL_LONG_WRAP);
        lv_label_set_text(lblArts, arts.c_str());
        lv_obj_set_style_text_font(lblArts, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lblArts, lv_color_hex(SP_WOOD), 0);
    }
}

static void renderSpotifyState() {
    if (!s_rootView) return;
    const UiStrings &t = spTr();

    const bool showPair = (!s_sp.linked) || s_forceShowPair;
    if (s_pairCard && s_dashCont) {
        if (showPair) {
            lv_obj_clear_flag(s_pairCard, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_dashCont, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_pairCard, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(s_dashCont, LV_OBJ_FLAG_HIDDEN);
        }
    }

    if (showPair) {
        String qrTarget = (s_sp.hasClientId && s_sp.authUrl.length() > 16)
                              ? s_sp.authUrl
                              : String("https://t.me/eJournalManu_bot");
        if (s_qrWidget && qrTarget != s_lastQrData) {
            s_lastQrData = qrTarget;
            lv_qrcode_update(s_qrWidget, qrTarget.c_str(), qrTarget.length());
        }
        if (s_lblQrHint) {
            const char *qh = s_sp.hasClientId
                ? ((s_lang == AppLang::IT) ? "QR Login Spotify"
                 : (s_lang == AppLang::EN) ? "Spotify Login QR"
                                           : "QR Login Spotify")
                : "@eJournalManu_bot";
            lv_label_set_text(s_lblQrHint, qh);
        }
        if (s_lblPairBackOrNew) {
            if (s_sp.linked) {
                const char *backTxt = (s_lang == AppLang::IT) ? "Indietro"
                                    : (s_lang == AppLang::EN) ? "Back"
                                                              : "Volver";
                lv_label_set_text(s_lblPairBackOrNew, backTxt);
            } else {
                lv_label_set_text(s_lblPairBackOrNew, LV_SYMBOL_REFRESH " QR");
            }
        }
        return;
    }

    // --- 1. Estado del Dispositivo Movil / Cascos (Cero Audio Local) ---
    if (s_btnPhoneOut && s_lblPhoneOut) {
        String devLabel;
        if (s_sp.playingOnPhone) {
            String pName = s_sp.activeDeviceName.length() > 0 ? s_sp.activeDeviceName : String("Movil");
            devLabel = String(LV_SYMBOL_AUDIO " ") + pName;
            lv_obj_set_style_bg_color(s_btnPhoneOut, lv_color_hex(SP_EMERALD), 0);
            lv_obj_set_style_text_color(s_btnPhoneOut, lv_color_hex(SP_CARD_CREAM), 0);
        } else if (s_sp.activeDeviceName.length() > 0) {
            const char *toPh = (s_lang == AppLang::IT) ? "Passa al telefono"
                             : (s_lang == AppLang::EN) ? "Send to Phone"
                                                       : "Pasar a mi movil";
            devLabel = String(LV_SYMBOL_REFRESH " ") + toPh;
            lv_obj_set_style_bg_color(s_btnPhoneOut, lv_color_hex(SP_WOOD), 0);
            lv_obj_set_style_text_color(s_btnPhoneOut, lv_color_hex(SP_GOLD), 0);
        } else {
            devLabel = String(LV_SYMBOL_AUDIO " ") + t.spRemoteHdr;
            lv_obj_set_style_bg_color(s_btnPhoneOut, lv_color_hex(SP_WOOD_DARK), 0);
            lv_obj_set_style_text_color(s_btnPhoneOut, lv_color_hex(SP_GOLD), 0);
        }
        lv_label_set_text(s_lblPhoneOut, devLabel.c_str());
    }

    // --- 2. Pista Actual & Controles ---
    if (s_lblNowTitle && s_lblNowArtist && s_lblNowHint) {
        if (s_sp.hasActiveTrack && s_sp.trackTitle.length() > 0) {
            lv_label_set_text(s_lblNowTitle, s_sp.trackTitle.c_str());
            String sub = s_sp.trackArtist;
            if (s_sp.trackAlbum.length() > 0) {
                sub += "  •  " + s_sp.trackAlbum;
            }
            lv_label_set_text(s_lblNowArtist, sub.c_str());
        } else {
            lv_label_set_text(s_lblNowTitle, t.spIdleTrack);
            lv_label_set_text(s_lblNowArtist, t.spNoDevice);
        }

        if (s_sp.statusMsg == "OPEN_PHONE_APP") {
            lv_label_set_text(s_lblNowHint, t.spNoDevice);
            lv_obj_set_style_text_color(s_lblNowHint, lv_color_hex(SP_WAX_RED), 0);
        } else {
            lv_label_set_text(s_lblNowHint, t.spPhoneHint);
            lv_obj_set_style_text_color(s_lblNowHint, lv_color_hex(SP_INK_MUTED), 0);
        }
    }

    if (s_btnLike && s_lblLike) {
        lv_obj_set_style_bg_color(s_btnLike, lv_color_hex(s_sp.isLiked ? SP_WAX_RED : SP_PARCHMENT), 0);
        lv_obj_set_style_text_color(s_lblLike, lv_color_hex(s_sp.isLiked ? SP_GOLD : SP_INK_MUTED), 0);
    }

    if (s_lblPlayPause && s_btnPlayPause) {
        lv_label_set_text(s_lblPlayPause, s_sp.isPlaying ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
        lv_obj_set_style_bg_color(s_btnPlayPause,
                                  lv_color_hex(s_sp.isPlaying ? SP_EMERALD : SP_SAGE), 0);
    }

    if (s_btnShuffle) {
        lv_obj_set_style_bg_color(s_btnShuffle,
                                  lv_color_hex(s_sp.shuffleOn ? SP_GOLD : SP_PARCHMENT), 0);
    }

    if (s_btnRepeat && s_lblRepeat) {
        lv_obj_set_style_bg_color(s_btnRepeat,
                                  lv_color_hex(s_sp.repeatMode > 0 ? SP_GOLD : SP_PARCHMENT), 0);
        lv_label_set_text(s_lblRepeat,
                          s_sp.repeatMode == 2 ? (LV_SYMBOL_LOOP "1") : LV_SYMBOL_LOOP);
    }

    if (!s_seekDragging && s_sliderSeek && s_lblTimeCur && s_lblTimeTot) {
        char cBuf[12], tBuf[12];
        formatMsToMmSs(s_sp.progressMs, cBuf, sizeof(cBuf));
        formatMsToMmSs(s_sp.durationMs, tBuf, sizeof(tBuf));
        lv_label_set_text(s_lblTimeCur, cBuf);
        lv_label_set_text(s_lblTimeTot, tBuf);

        int32_t permille = (s_sp.durationMs > 0)
            ? (int32_t)(((uint64_t)s_sp.progressMs * 1000ULL) / s_sp.durationMs)
            : 0;
        lv_slider_set_value(s_sliderSeek, constrain(permille, 0, 1000), LV_ANIM_OFF);
    }

    if (s_barVolume && s_lblVolume) {
        lv_bar_set_value(s_barVolume, s_sp.volumePct, LV_ANIM_OFF);
        char vBuf[16];
        snprintf(vBuf, sizeof(vBuf), "%s %u%%", LV_SYMBOL_VOLUME_MAX, (unsigned)s_sp.volumePct);
        lv_label_set_text(s_lblVolume, vBuf);
    }

    // --- 3. Subpanel 0: #1 Cancion Mas Reproducida ---
    if (s_lblTopTitle && s_lblTopArtist && s_lblTopPlaysBadge && s_lblTopMeta) {
        if (s_sp.hasTopSong && s_sp.topSongWeek.title.length() > 0) {
            lv_label_set_text(s_lblTopTitle, s_sp.topSongWeek.title.c_str());
            lv_label_set_text(s_lblTopArtist, s_sp.topSongWeek.artist.c_str());

            char pBadge[32];
            if (s_sp.topSongWeek.weeklyPlays > 0) {
                snprintf(pBadge, sizeof(pBadge), t.spPlaysWeekFmt,
                         (unsigned)s_sp.topSongWeek.weeklyPlays);
            } else {
                snprintf(pBadge, sizeof(pBadge), "TOP #1");
            }
            lv_label_set_text(s_lblTopPlaysBadge, pBadge);
        } else {
            lv_label_set_text(s_lblTopTitle, "-");
            lv_label_set_text(s_lblTopArtist, "");
            lv_label_set_text(s_lblTopPlaysBadge, "#1");
        }

        String topGenre  = !s_sp.topGenres.empty() ? s_sp.topGenres[0].name : s_sp.musicalMoodTag;
        String topArtist = !s_sp.weeklyArtists.empty() ? s_sp.weeklyArtists[0].name : String("-");
        char line1[64], line2[64], combined[136];
        snprintf(line1, sizeof(line1), t.spStyleFmt, topGenre.length() > 0 ? topGenre.c_str() : "-");
        snprintf(line2, sizeof(line2), t.spArtistFmt, topArtist.c_str());
        snprintf(combined, sizeof(combined), "%s\n%s", line1, line2);
        lv_label_set_text(s_lblTopMeta, combined);
    }

    // --- 4. Subpanel 1: Top Musica de Cada Semana ---
    rebuildWeeklyTrackList();

    // --- 5. Subpanel 2: Estilo Musical / ADN Sonoro ---
    if (s_lblMoodPill) {
        String mood = s_sp.musicalMoodTag.length() > 0 ? s_sp.musicalMoodTag : String("Spotify Mix");
        lv_label_set_text(s_lblMoodPill, mood.c_str());
    }

    for (int i = 0; i < 4; ++i) {
        if (!s_lblGenreNames[i] || !s_lblGenrePcts[i] || !s_barGenres[i]) continue;
        if (i < (int)s_sp.topGenres.size()) {
            lv_label_set_text(s_lblGenreNames[i], s_sp.topGenres[i].name.c_str());
            char pctB[12];
            snprintf(pctB, sizeof(pctB), "%u%%", (unsigned)s_sp.topGenres[i].sharePct);
            lv_label_set_text(s_lblGenrePcts[i], pctB);
            lv_bar_set_value(s_barGenres[i], s_sp.topGenres[i].sharePct, LV_ANIM_ON);
        } else {
            lv_label_set_text(s_lblGenreNames[i], "-");
            lv_label_set_text(s_lblGenrePcts[i], "0%");
            lv_bar_set_value(s_barGenres[i], 0, LV_ANIM_OFF);
        }
    }

    if (s_lblWeekSummary) {
        char wSum[72];
        const char *wkPfx = s_sp.weekLabel.length() > 0 ? s_sp.weekLabel.c_str() : "7d";
        snprintf(wSum, sizeof(wSum), "%s  •  %u plays  •  %u min",
                 wkPfx, (unsigned)s_sp.weeklyTotalPlays, (unsigned)s_sp.weeklyMinutes);
        lv_label_set_text(s_lblWeekSummary, wSum);
    }
}

// ============================================================================
// Construccion de Widgets LVGL 8.3 (480x234)
// ============================================================================
lv_obj_t *ui_spotify_build(lv_obj_t *scr) {
    s_rootView = lv_obj_create(scr);
    lv_obj_set_size(s_rootView, LCD_WIDTH, LCD_HEIGHT - 38);
    lv_obj_set_pos(s_rootView, 0, 38);
    lv_obj_set_style_bg_opa(s_rootView, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_rootView, 0, 0);
    lv_obj_set_style_pad_all(s_rootView, 0, 0);
    lv_obj_clear_flag(s_rootView, LV_OBJ_FLAG_SCROLLABLE);

    // ========================================================================
    // VISTA A: Tarjeta de Emparejamiento QR + Bot de Telegram
    // ========================================================================
    s_pairCard = lv_obj_create(s_rootView);
    lv_obj_set_size(s_pairCard, 464, 218);
    lv_obj_set_pos(s_pairCard, 8, 8);
    lv_obj_set_style_radius(s_pairCard, 10, 0);
    lv_obj_set_style_bg_color(s_pairCard, lv_color_hex(SP_CARD_CREAM), 0);
    lv_obj_set_style_border_color(s_pairCard, lv_color_hex(SP_WOOD), 0);
    lv_obj_set_style_border_width(s_pairCard, 2, 0);
    lv_obj_set_style_pad_all(s_pairCard, 10, 0);
    lv_obj_clear_flag(s_pairCard, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *qrBox = lv_obj_create(s_pairCard);
    lv_obj_set_size(qrBox, 134, 194);
    lv_obj_set_pos(qrBox, 0, 0);
    lv_obj_set_style_radius(qrBox, 8, 0);
    lv_obj_set_style_bg_color(qrBox, lv_color_hex(SP_PARCHMENT), 0);
    lv_obj_set_style_border_color(qrBox, lv_color_hex(SP_GOLD), 0);
    lv_obj_set_style_border_width(qrBox, 2, 0);
    lv_obj_set_style_pad_all(qrBox, 4, 0);
    lv_obj_clear_flag(qrBox, LV_OBJ_FLAG_SCROLLABLE);

    s_qrWidget = lv_qrcode_create(qrBox, 114, lv_color_hex(SP_INK), lv_color_hex(SP_CARD_CREAM));
    lv_obj_align(s_qrWidget, LV_ALIGN_TOP_MID, 0, 4);
    const char *initUrl = "https://t.me/eJournalManu_bot";
    lv_qrcode_update(s_qrWidget, initUrl, strlen(initUrl));
    s_lastQrData = initUrl;

    s_lblQrHint = lv_label_create(qrBox);
    lv_label_set_text(s_lblQrHint, "QR Login Spotify");
    lv_obj_set_style_text_font(s_lblQrHint, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblQrHint, lv_color_hex(SP_WOOD), 0);
    lv_obj_align(s_lblQrHint, LV_ALIGN_BOTTOM_MID, 0, -4);

    s_lblPairTitle = lv_label_create(s_pairCard);
    lv_obj_set_pos(s_lblPairTitle, 144, 2);
    lv_obj_set_style_text_font(s_lblPairTitle, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_lblPairTitle, lv_color_hex(SP_EMERALD), 0);

    s_lblPairBody = lv_label_create(s_pairCard);
    lv_obj_set_width(s_lblPairBody, 296);
    lv_obj_set_pos(s_lblPairBody, 144, 24);
    lv_label_set_long_mode(s_lblPairBody, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_lblPairBody, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblPairBody, lv_color_hex(SP_INK), 0);

    s_btnPairTg = lv_btn_create(s_pairCard);
    lv_obj_set_size(s_btnPairTg, 212, 34);
    lv_obj_set_pos(s_btnPairTg, 144, 160);
    lv_obj_set_style_radius(s_btnPairTg, 8, 0);
    lv_obj_set_style_bg_color(s_btnPairTg, lv_color_hex(SP_EMERALD), 0);
    lv_obj_set_style_border_color(s_btnPairTg, lv_color_hex(SP_GOLD), 0);
    lv_obj_set_style_border_width(s_btnPairTg, 2, 0);
    lv_obj_set_style_shadow_width(s_btnPairTg, 0, 0);
    lv_obj_add_event_cb(s_btnPairTg, onSendTgLinkClicked, LV_EVENT_CLICKED, nullptr);

    s_lblPairTg = lv_label_create(s_btnPairTg);
    lv_obj_set_style_text_font(s_lblPairTg, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblPairTg, lv_color_hex(SP_CARD_CREAM), 0);
    lv_obj_center(s_lblPairTg);

    s_btnPairBackOrNew = lv_btn_create(s_pairCard);
    lv_obj_set_size(s_btnPairBackOrNew, 78, 34);
    lv_obj_set_pos(s_btnPairBackOrNew, 362, 160);
    lv_obj_set_style_radius(s_btnPairBackOrNew, 8, 0);
    lv_obj_set_style_bg_color(s_btnPairBackOrNew, lv_color_hex(SP_WOOD), 0);
    lv_obj_set_style_shadow_width(s_btnPairBackOrNew, 0, 0);
    lv_obj_add_event_cb(s_btnPairBackOrNew, onPairSecondaryClicked, LV_EVENT_CLICKED, nullptr);

    s_lblPairBackOrNew = lv_label_create(s_btnPairBackOrNew);
    lv_obj_set_style_text_font(s_lblPairBackOrNew, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblPairBackOrNew, lv_color_hex(SP_CARD_CREAM), 0);
    lv_obj_center(s_lblPairBackOrNew);

    // ========================================================================
    // VISTA B: Dashboard Activo (2 Columnas Interactivas)
    // ========================================================================
    s_dashCont = lv_obj_create(s_rootView);
    lv_obj_set_size(s_dashCont, LCD_WIDTH, LCD_HEIGHT - 38);
    lv_obj_set_pos(s_dashCont, 0, 0);
    lv_obj_set_style_bg_opa(s_dashCont, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_dashCont, 0, 0);
    lv_obj_set_style_pad_all(s_dashCont, 0, 0);
    lv_obj_clear_flag(s_dashCont, LV_OBJ_FLAG_SCROLLABLE);

    // ------------------------------------------------------------------------
    // Columna Izquierda (220x218): Reproductor Remoto -> Telefono Movil
    // ------------------------------------------------------------------------
    lv_obj_t *leftCard = lv_obj_create(s_dashCont);
    lv_obj_set_size(leftCard, 220, 218);
    lv_obj_set_pos(leftCard, 6, 8);
    lv_obj_set_style_radius(leftCard, 10, 0);
    lv_obj_set_style_bg_color(leftCard, lv_color_hex(SP_CARD_CREAM), 0);
    lv_obj_set_style_border_color(leftCard, lv_color_hex(SP_WOOD), 0);
    lv_obj_set_style_border_width(leftCard, 2, 0);
    lv_obj_set_style_pad_all(leftCard, 0, 0);
    lv_obj_clear_flag(leftCard, LV_OBJ_FLAG_SCROLLABLE);

    s_btnPhoneOut = lv_btn_create(leftCard);
    lv_obj_set_size(s_btnPhoneOut, 204, 22);
    lv_obj_set_pos(s_btnPhoneOut, 6, 6);
    lv_obj_set_style_radius(s_btnPhoneOut, 11, 0);
    lv_obj_set_style_bg_color(s_btnPhoneOut, lv_color_hex(SP_EMERALD), 0);
    lv_obj_set_style_border_width(s_btnPhoneOut, 1, 0);
    lv_obj_set_style_border_color(s_btnPhoneOut, lv_color_hex(SP_GOLD), 0);
    lv_obj_set_style_shadow_width(s_btnPhoneOut, 0, 0);
    lv_obj_set_style_pad_hor(s_btnPhoneOut, 6, 0);
    lv_obj_add_event_cb(s_btnPhoneOut, onTransferPhoneClicked, LV_EVENT_CLICKED, nullptr);

    s_lblPhoneOut = lv_label_create(s_btnPhoneOut);
    lv_obj_set_width(s_lblPhoneOut, 188);
    lv_label_set_long_mode(s_lblPhoneOut, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblPhoneOut, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_align(s_lblPhoneOut, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(s_lblPhoneOut);

    // Disco de vinilo giratorio estilizado (40x40 px)
    lv_obj_t *vinylDisc = lv_obj_create(leftCard);
    lv_obj_set_size(vinylDisc, 40, 40);
    lv_obj_set_pos(vinylDisc, 8, 36);
    lv_obj_set_style_radius(vinylDisc, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(vinylDisc, lv_color_hex(SP_INK), 0);
    lv_obj_set_style_border_color(vinylDisc, lv_color_hex(SP_GOLD), 0);
    lv_obj_set_style_border_width(vinylDisc, 2, 0);
    lv_obj_set_style_pad_all(vinylDisc, 0, 0);
    lv_obj_clear_flag(vinylDisc, LV_OBJ_FLAG_SCROLLABLE);

    s_vinylArc = lv_arc_create(vinylDisc);
    lv_obj_set_size(s_vinylArc, 32, 32);
    lv_obj_center(s_vinylArc);
    lv_arc_set_bg_angles(s_vinylArc, 0, 360);
    lv_arc_set_angles(s_vinylArc, 0, 110);
    lv_obj_remove_style(s_vinylArc, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(s_vinylArc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(s_vinylArc, 2, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_vinylArc, lv_color_hex(0x46423D), LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_vinylArc, 3, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_vinylArc, lv_color_hex(SP_GOLD), LV_PART_INDICATOR);

    lv_obj_t *vinylCenter = lv_obj_create(vinylDisc);
    lv_obj_set_size(vinylCenter, 12, 12);
    lv_obj_center(vinylCenter);
    lv_obj_set_style_radius(vinylCenter, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(vinylCenter, lv_color_hex(SP_WAX_RED), 0);
    lv_obj_set_style_border_color(vinylCenter, lv_color_hex(SP_GOLD), 0);
    lv_obj_set_style_border_width(vinylCenter, 1, 0);
    lv_obj_clear_flag(vinylCenter, LV_OBJ_FLAG_SCROLLABLE);

    s_lblNowTitle = lv_label_create(leftCard);
    lv_obj_set_width(s_lblNowTitle, 130);
    lv_obj_set_pos(s_lblNowTitle, 54, 34);
    lv_label_set_long_mode(s_lblNowTitle, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_font(s_lblNowTitle, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_lblNowTitle, lv_color_hex(SP_INK), 0);

    s_lblNowArtist = lv_label_create(leftCard);
    lv_obj_set_width(s_lblNowArtist, 130);
    lv_obj_set_pos(s_lblNowArtist, 54, 53);
    lv_label_set_long_mode(s_lblNowArtist, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblNowArtist, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblNowArtist, lv_color_hex(SP_WOOD), 0);

    s_btnLike = lv_btn_create(leftCard);
    lv_obj_set_size(s_btnLike, 24, 24);
    lv_obj_set_pos(s_btnLike, 188, 36);
    lv_obj_set_style_radius(s_btnLike, 12, 0);
    lv_obj_set_style_bg_color(s_btnLike, lv_color_hex(SP_PARCHMENT), 0);
    lv_obj_set_style_border_width(s_btnLike, 1, 0);
    lv_obj_set_style_border_color(s_btnLike, lv_color_hex(SP_WOOD), 0);
    lv_obj_set_style_shadow_width(s_btnLike, 0, 0);
    lv_obj_set_style_pad_all(s_btnLike, 0, 0);
    lv_obj_add_event_cb(s_btnLike, onLikeClicked, LV_EVENT_CLICKED, nullptr);

    s_lblLike = lv_label_create(s_btnLike);
    lv_label_set_text(s_lblLike, "+");
    lv_obj_set_style_text_font(s_lblLike, &lv_font_montserrat_14, 0);
    lv_obj_center(s_lblLike);

    s_lblNowHint = lv_label_create(leftCard);
    lv_obj_set_width(s_lblNowHint, 200);
    lv_obj_set_pos(s_lblNowHint, 10, 79);
    lv_label_set_long_mode(s_lblNowHint, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblNowHint, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblNowHint, lv_color_hex(SP_INK_MUTED), 0);

    // Barra interactiva de posicion en la cancion
    s_sliderSeek = lv_slider_create(leftCard);
    lv_obj_set_size(s_sliderSeek, 196, 7);
    lv_obj_set_pos(s_sliderSeek, 10, 100);
    lv_slider_set_range(s_sliderSeek, 0, 1000);
    lv_obj_set_style_bg_color(s_sliderSeek, lv_color_hex(SP_PAPER_RULE), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_sliderSeek, lv_color_hex(SP_EMERALD), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_sliderSeek, lv_color_hex(SP_GOLD), LV_PART_KNOB);
    lv_obj_set_style_border_color(s_sliderSeek, lv_color_hex(SP_WOOD), LV_PART_KNOB);
    lv_obj_set_style_border_width(s_sliderSeek, 1, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s_sliderSeek, 3, LV_PART_KNOB);
    lv_obj_add_event_cb(s_sliderSeek, onSeekSliderEvent, LV_EVENT_ALL, nullptr);

    s_lblTimeCur = lv_label_create(leftCard);
    lv_label_set_text(s_lblTimeCur, "00:00");
    lv_obj_set_style_text_font(s_lblTimeCur, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblTimeCur, lv_color_hex(SP_INK_MUTED), 0);
    lv_obj_set_pos(s_lblTimeCur, 10, 112);

    s_lblTimeTot = lv_label_create(leftCard);
    lv_label_set_text(s_lblTimeTot, "00:00");
    lv_obj_set_style_text_font(s_lblTimeTot, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblTimeTot, lv_color_hex(SP_INK_MUTED), 0);
    lv_obj_align(s_lblTimeTot, LV_ALIGN_TOP_RIGHT, -10, 112);

    // Botonera de Transporte (5 botones: Shuffle, Prev, Play/Pause, Next, Repeat)
    auto makeTransportBtn = [&](lv_coord_t x, lv_coord_t w, const char *sym, lv_event_cb_t cb) {
        lv_obj_t *b = lv_btn_create(leftCard);
        lv_obj_set_size(b, w, 32);
        lv_obj_set_pos(b, x, 132);
        lv_obj_set_style_radius(b, 7, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(SP_PARCHMENT), 0);
        lv_obj_set_style_border_color(b, lv_color_hex(SP_WOOD), 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);

        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, sym);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(SP_INK), 0);
        lv_obj_center(l);
        return b;
    };

    s_btnShuffle = makeTransportBtn(8, 32, LV_SYMBOL_SHUFFLE, onShuffleClicked);
    makeTransportBtn(44, 36, LV_SYMBOL_PREV, onPrevClicked);

    s_btnPlayPause = lv_btn_create(leftCard);
    lv_obj_set_size(s_btnPlayPause, 50, 34);
    lv_obj_set_pos(s_btnPlayPause, 83, 131);
    lv_obj_set_style_radius(s_btnPlayPause, 9, 0);
    lv_obj_set_style_bg_color(s_btnPlayPause, lv_color_hex(SP_SAGE), 0);
    lv_obj_set_style_border_color(s_btnPlayPause, lv_color_hex(SP_GOLD), 0);
    lv_obj_set_style_border_width(s_btnPlayPause, 2, 0);
    lv_obj_set_style_shadow_width(s_btnPlayPause, 0, 0);
    lv_obj_add_event_cb(s_btnPlayPause, onPlayPauseClicked, LV_EVENT_CLICKED, nullptr);

    s_lblPlayPause = lv_label_create(s_btnPlayPause);
    lv_label_set_text(s_lblPlayPause, LV_SYMBOL_PLAY);
    lv_obj_set_style_text_font(s_lblPlayPause, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_lblPlayPause, lv_color_hex(SP_CARD_CREAM), 0);
    lv_obj_center(s_lblPlayPause);

    makeTransportBtn(137, 36, LV_SYMBOL_NEXT, onNextClicked);
    s_btnRepeat = makeTransportBtn(177, 33, LV_SYMBOL_LOOP, onRepeatClicked);
    s_lblRepeat = lv_obj_get_child(s_btnRepeat, 0);

    // Control de Volumen del Movil (- / Barra / +)
    lv_obj_t *btnVolDown = lv_btn_create(leftCard);
    lv_obj_set_size(btnVolDown, 32, 26);
    lv_obj_set_pos(btnVolDown, 8, 178);
    lv_obj_set_style_radius(btnVolDown, 6, 0);
    lv_obj_set_style_bg_color(btnVolDown, lv_color_hex(SP_PARCHMENT), 0);
    lv_obj_set_style_border_color(btnVolDown, lv_color_hex(SP_WOOD), 0);
    lv_obj_set_style_border_width(btnVolDown, 1, 0);
    lv_obj_set_style_shadow_width(btnVolDown, 0, 0);
    lv_obj_add_event_cb(btnVolDown, onVolumeStepClicked, LV_EVENT_CLICKED, (void *)(intptr_t)-8);

    lv_obj_t *lVd = lv_label_create(btnVolDown);
    lv_label_set_text(lVd, LV_SYMBOL_MINUS);
    lv_obj_set_style_text_color(lVd, lv_color_hex(SP_INK), 0);
    lv_obj_center(lVd);

    s_barVolume = lv_bar_create(leftCard);
    lv_obj_set_size(s_barVolume, 126, 8);
    lv_obj_set_pos(s_barVolume, 45, 194);
    lv_bar_set_range(s_barVolume, 0, 100);
    lv_obj_set_style_bg_color(s_barVolume, lv_color_hex(SP_PAPER_RULE), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_barVolume, lv_color_hex(SP_WOOD), LV_PART_INDICATOR);

    s_lblVolume = lv_label_create(leftCard);
    lv_label_set_text(s_lblVolume, LV_SYMBOL_VOLUME_MAX " 70%");
    lv_obj_set_style_text_font(s_lblVolume, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblVolume, lv_color_hex(SP_WOOD), 0);
    lv_obj_set_pos(s_lblVolume, 72, 177);

    lv_obj_t *btnVolUp = lv_btn_create(leftCard);
    lv_obj_set_size(btnVolUp, 32, 26);
    lv_obj_set_pos(btnVolUp, 177, 178);
    lv_obj_set_style_radius(btnVolUp, 6, 0);
    lv_obj_set_style_bg_color(btnVolUp, lv_color_hex(SP_PARCHMENT), 0);
    lv_obj_set_style_border_color(btnVolUp, lv_color_hex(SP_WOOD), 0);
    lv_obj_set_style_border_width(btnVolUp, 1, 0);
    lv_obj_set_style_shadow_width(btnVolUp, 0, 0);
    lv_obj_add_event_cb(btnVolUp, onVolumeStepClicked, LV_EVENT_CLICKED, (void *)(intptr_t)8);

    lv_obj_t *lVu = lv_label_create(btnVolUp);
    lv_label_set_text(lVu, LV_SYMBOL_PLUS);
    lv_obj_set_style_text_color(lVu, lv_color_hex(SP_INK), 0);
    lv_obj_center(lVu);

    // ------------------------------------------------------------------------
    // Columna Derecha (242x218): Dashboard Semanal (#1, Semana, Estilo)
    // ------------------------------------------------------------------------
    lv_obj_t *rightCard = lv_obj_create(s_dashCont);
    lv_obj_set_size(rightCard, 242, 218);
    lv_obj_set_pos(rightCard, 232, 8);
    lv_obj_set_style_radius(rightCard, 10, 0);
    lv_obj_set_style_bg_color(rightCard, lv_color_hex(SP_CARD_CREAM), 0);
    lv_obj_set_style_border_color(rightCard, lv_color_hex(SP_WOOD), 0);
    lv_obj_set_style_border_width(rightCard, 2, 0);
    lv_obj_set_style_pad_all(rightCard, 0, 0);
    lv_obj_clear_flag(rightCard, LV_OBJ_FLAG_SCROLLABLE);

    // Barra de 3 subpestanas (#1 | Semana | Estilo) + Refrescar + QR Cuenta
    const lv_coord_t subW[3] = {42, 68, 56};
    lv_coord_t sx = 6;
    for (uint8_t i = 0; i < 3; ++i) {
        lv_obj_t *sb = lv_btn_create(rightCard);
        lv_obj_set_size(sb, subW[i], 24);
        lv_obj_set_pos(sb, sx, 6);
        lv_obj_set_style_radius(sb, 6, 0);
        lv_obj_set_style_shadow_width(sb, 0, 0);
        lv_obj_set_style_pad_all(sb, 0, 0);
        lv_obj_add_event_cb(sb, onSubTabClicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        lv_obj_t *sl = lv_label_create(sb);
        lv_obj_set_style_text_font(sl, &lv_font_montserrat_12, 0);
        lv_obj_center(sl);

        s_subBtns[i] = sb;
        s_subLbls[i] = sl;
        sx += subW[i] + 3;
    }

    lv_obj_t *btnSync = lv_btn_create(rightCard);
    lv_obj_set_size(btnSync, 26, 24);
    lv_obj_set_pos(btnSync, 178, 6);
    lv_obj_set_style_radius(btnSync, 6, 0);
    lv_obj_set_style_bg_color(btnSync, lv_color_hex(SP_WOOD), 0);
    lv_obj_set_style_shadow_width(btnSync, 0, 0);
    lv_obj_set_style_pad_all(btnSync, 0, 0);
    lv_obj_add_event_cb(btnSync, onRefreshStatsClicked, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *lSync = lv_label_create(btnSync);
    lv_label_set_text(lSync, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_font(lSync, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lSync, lv_color_hex(SP_GOLD), 0);
    lv_obj_center(lSync);

    lv_obj_t *btnAcc = lv_btn_create(rightCard);
    lv_obj_set_size(btnAcc, 26, 24);
    lv_obj_set_pos(btnAcc, 207, 6);
    lv_obj_set_style_radius(btnAcc, 6, 0);
    lv_obj_set_style_bg_color(btnAcc, lv_color_hex(SP_WOOD_DARK), 0);
    lv_obj_set_style_shadow_width(btnAcc, 0, 0);
    lv_obj_set_style_pad_all(btnAcc, 0, 0);
    lv_obj_add_event_cb(btnAcc, onOpenPairViewClicked, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *lAcc = lv_label_create(btnAcc);
    lv_label_set_text(lAcc, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_font(lAcc, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lAcc, lv_color_hex(SP_CARD_CREAM), 0);
    lv_obj_center(lAcc);

    auto makeSubPanel = [&]() {
        lv_obj_t *p = lv_obj_create(rightCard);
        lv_obj_set_size(p, 228, 178);
        lv_obj_set_pos(p, 5, 34);
        lv_obj_set_style_bg_opa(p, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(p, 0, 0);
        lv_obj_set_style_pad_all(p, 0, 0);
        lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
        return p;
    };

    // --- Subpanel 0: #1 Cancion Mas Reproducida ---
    s_subPanels[0] = makeSubPanel();

    s_lblTopHdr = lv_label_create(s_subPanels[0]);
    lv_obj_set_pos(s_lblTopHdr, 2, 0);
    lv_obj_set_style_text_font(s_lblTopHdr, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblTopHdr, lv_color_hex(SP_WOOD), 0);

    lv_obj_t *topTicket = lv_obj_create(s_subPanels[0]);
    lv_obj_set_size(topTicket, 224, 86);
    lv_obj_set_pos(topTicket, 2, 18);
    lv_obj_set_style_radius(topTicket, 8, 0);
    lv_obj_set_style_bg_color(topTicket, lv_color_hex(0xF3ECD8), 0);
    lv_obj_set_style_border_color(topTicket, lv_color_hex(SP_GOLD), 0);
    lv_obj_set_style_border_width(topTicket, 2, 0);
    lv_obj_set_style_pad_all(topTicket, 6, 0);
    lv_obj_clear_flag(topTicket, LV_OBJ_FLAG_SCROLLABLE);

    s_lblTopPlaysBadge = lv_label_create(topTicket);
    lv_label_set_text(s_lblTopPlaysBadge, "TOP #1");
    lv_obj_set_style_text_font(s_lblTopPlaysBadge, &lv_font_montserrat_12, 0);
    lv_obj_set_style_bg_color(s_lblTopPlaysBadge, lv_color_hex(SP_WOOD), 0);
    lv_obj_set_style_bg_opa(s_lblTopPlaysBadge, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(s_lblTopPlaysBadge, lv_color_hex(SP_GOLD), 0);
    lv_obj_set_style_radius(s_lblTopPlaysBadge, 4, 0);
    lv_obj_set_style_pad_hor(s_lblTopPlaysBadge, 5, 0);
    lv_obj_set_style_pad_ver(s_lblTopPlaysBadge, 1, 0);
    lv_obj_align(s_lblTopPlaysBadge, LV_ALIGN_TOP_RIGHT, 0, 0);

    s_lblTopTitle = lv_label_create(topTicket);
    lv_obj_set_width(s_lblTopTitle, 150);
    lv_obj_set_pos(s_lblTopTitle, 0, 2);
    lv_label_set_long_mode(s_lblTopTitle, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblTopTitle, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_lblTopTitle, lv_color_hex(SP_INK), 0);

    s_lblTopArtist = lv_label_create(topTicket);
    lv_obj_set_width(s_lblTopArtist, 206);
    lv_obj_set_pos(s_lblTopArtist, 0, 26);
    lv_label_set_long_mode(s_lblTopArtist, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_lblTopArtist, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblTopArtist, lv_color_hex(SP_WOOD), 0);

    s_btnPlayTop1 = lv_btn_create(topTicket);
    lv_obj_set_size(s_btnPlayTop1, 208, 26);
    lv_obj_align(s_btnPlayTop1, LV_ALIGN_BOTTOM_MID, 0, 2);
    lv_obj_set_style_radius(s_btnPlayTop1, 6, 0);
    lv_obj_set_style_bg_color(s_btnPlayTop1, lv_color_hex(SP_EMERALD), 0);
    lv_obj_set_style_shadow_width(s_btnPlayTop1, 0, 0);
    lv_obj_add_event_cb(s_btnPlayTop1, onPlayTop1Clicked, LV_EVENT_CLICKED, nullptr);

    s_lblPlayTop1 = lv_label_create(s_btnPlayTop1);
    lv_obj_set_style_text_font(s_lblPlayTop1, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblPlayTop1, lv_color_hex(SP_CARD_CREAM), 0);
    lv_obj_center(s_lblPlayTop1);

    s_lblTopMeta = lv_label_create(s_subPanels[0]);
    lv_obj_set_width(s_lblTopMeta, 222);
    lv_obj_set_pos(s_lblTopMeta, 4, 112);
    lv_label_set_long_mode(s_lblTopMeta, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_lblTopMeta, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblTopMeta, lv_color_hex(SP_INK_MUTED), 0);

    // --- Subpanel 1: Musica Mas Escuchada Cada Semana ---
    s_subPanels[1] = makeSubPanel();

    s_lblWeekHdr = lv_label_create(s_subPanels[1]);
    lv_obj_set_width(s_lblWeekHdr, 224);
    lv_label_set_long_mode(s_lblWeekHdr, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s_lblWeekHdr, 2, 0);
    lv_obj_set_style_text_font(s_lblWeekHdr, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblWeekHdr, lv_color_hex(SP_WOOD), 0);

    s_weekList = lv_obj_create(s_subPanels[1]);
    lv_obj_set_size(s_weekList, 224, 156);
    lv_obj_set_pos(s_weekList, 2, 18);
    lv_obj_set_style_bg_opa(s_weekList, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_weekList, 0, 0);
    lv_obj_set_style_pad_all(s_weekList, 2, 0);
    lv_obj_set_style_pad_row(s_weekList, 4, 0);
    lv_obj_set_flex_flow(s_weekList, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s_weekList, LV_DIR_VER);

    // --- Subpanel 2: Estilo Musical & Generos ---
    s_subPanels[2] = makeSubPanel();

    lv_obj_t *moodBox = lv_obj_create(s_subPanels[2]);
    lv_obj_set_size(moodBox, 224, 24);
    lv_obj_set_pos(moodBox, 2, 0);
    lv_obj_set_style_radius(moodBox, 6, 0);
    lv_obj_set_style_bg_color(moodBox, lv_color_hex(SP_WOOD_DARK), 0);
    lv_obj_set_style_border_color(moodBox, lv_color_hex(SP_GOLD), 0);
    lv_obj_set_style_border_width(moodBox, 1, 0);
    lv_obj_set_style_pad_all(moodBox, 0, 0);
    lv_obj_clear_flag(moodBox, LV_OBJ_FLAG_SCROLLABLE);

    s_lblMoodPill = lv_label_create(moodBox);
    lv_obj_set_style_text_font(s_lblMoodPill, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblMoodPill, lv_color_hex(SP_GOLD), 0);
    lv_obj_center(s_lblMoodPill);

    const uint32_t barColors[4] = {SP_EMERALD, SP_GOLD, SP_TERRA, SP_SLATE};
    for (int i = 0; i < 4; ++i) {
        lv_coord_t gy = 30 + i * 31;

        s_lblGenreNames[i] = lv_label_create(s_subPanels[2]);
        lv_obj_set_width(s_lblGenreNames[i], 172);
        lv_label_set_long_mode(s_lblGenreNames[i], LV_LABEL_LONG_DOT);
        lv_obj_set_pos(s_lblGenreNames[i], 4, gy);
        lv_obj_set_style_text_font(s_lblGenreNames[i], &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(s_lblGenreNames[i], lv_color_hex(SP_INK), 0);

        s_lblGenrePcts[i] = lv_label_create(s_subPanels[2]);
        lv_obj_set_style_text_font(s_lblGenrePcts[i], &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(s_lblGenrePcts[i], lv_color_hex(SP_WOOD), 0);
        lv_obj_align(s_lblGenrePcts[i], LV_ALIGN_TOP_RIGHT, -4, gy);

        s_barGenres[i] = lv_bar_create(s_subPanels[2]);
        lv_obj_set_size(s_barGenres[i], 218, 8);
        lv_obj_set_pos(s_barGenres[i], 4, gy + 17);
        lv_bar_set_range(s_barGenres[i], 0, 100);
        lv_obj_set_style_radius(s_barGenres[i], 4, LV_PART_MAIN);
        lv_obj_set_style_radius(s_barGenres[i], 4, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(s_barGenres[i], lv_color_hex(SP_PAPER_RULE), LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_barGenres[i], lv_color_hex(barColors[i]), LV_PART_INDICATOR);
    }

    s_lblWeekSummary = lv_label_create(s_subPanels[2]);
    lv_obj_set_pos(s_lblWeekSummary, 4, 158);
    lv_obj_set_style_text_font(s_lblWeekSummary, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_lblWeekSummary, lv_color_hex(SP_INK_MUTED), 0);

    selectSpotifySubTab(0);
    ui_spotify_apply_language(AppLang::ES);
    return s_rootView;
}

void ui_spotify_apply_language(AppLang lang) {
    s_lang = lang;
    const UiStrings &t = spTr();

    if (s_lblPairTitle) lv_label_set_text(s_lblPairTitle, t.spUnlinkedTitle);
    if (s_lblPairBody)  lv_label_set_text(s_lblPairBody, t.spUnlinkedBody);
    if (s_lblPairTg) {
        String btnTxt = String(LV_SYMBOL_OK " ") + t.spLinkBtn;
        lv_label_set_text(s_lblPairTg, btnTxt.c_str());
    }
    if (s_btnPairTg) {
        lv_obj_set_style_bg_color(s_btnPairTg, lv_color_hex(SP_EMERALD), 0);
        lv_obj_set_style_text_color(s_btnPairTg, lv_color_hex(SP_CARD_CREAM), 0);
    }

    if (s_subLbls[0]) lv_label_set_text(s_subLbls[0], "#1");
    if (s_subLbls[1]) lv_label_set_text(s_subLbls[1], t.spRangeWeek);
    if (s_subLbls[2]) {
        const char *stTab = (lang == AppLang::IT) ? "Stile"
                          : (lang == AppLang::EN) ? "Style"
                                                  : "Estilo";
        lv_label_set_text(s_subLbls[2], stTab);
    }

    if (s_lblTopHdr)  lv_label_set_text(s_lblTopHdr, t.spTopSongHdr);
    if (s_lblWeekHdr) lv_label_set_text(s_lblWeekHdr, t.spTopListHdr);
    if (s_lblPlayTop1) {
        const char *play1 = (lang == AppLang::IT) ? (LV_SYMBOL_PLAY " Ascolta #1 sul telefono")
                          : (lang == AppLang::EN) ? (LV_SYMBOL_PLAY " Play #1 on my phone")
                                                  : (LV_SYMBOL_PLAY " Escuchar #1 en mi movil");
        lv_label_set_text(s_lblPlayTop1, play1);
    }

    renderSpotifyState();
}

void ui_spotify_refresh(const JournalSnapshot &snap) {
    s_lang = snap.language;
    bool becameLinked = (!s_sp.linked && snap.spotify.linked);
    s_sp = snap.spotify;
    if (becameLinked) {
        s_forceShowPair = false;
    }
    renderSpotifyState();
}

void ui_spotify_tick_1hz() {
    if (!s_sp.linked || !s_sp.isPlaying || s_forceShowPair) return;

    // 1. Giro suave del vinilo a 1 Hz sin consumo perceptible de CPU
    if (s_vinylArc) {
        s_vinylAngleDeg = (s_vinylAngleDeg + 45) % 360;
        lv_arc_set_angles(s_vinylArc, s_vinylAngleDeg, (s_vinylAngleDeg + 110) % 360);
    }

    // 2. Interpolacion fluida mm:ss entre muestreos HTTPS del Core 0
    if (!s_seekDragging && s_sp.durationMs > 0 && s_sliderSeek && s_lblTimeCur) {
        uint32_t elapsed = millis() - s_sp.progressSyncedMs;
        uint32_t estMs   = s_sp.progressMs + elapsed;
        if (estMs > s_sp.durationMs) estMs = s_sp.durationMs;

        char cBuf[12];
        formatMsToMmSs(estMs, cBuf, sizeof(cBuf));
        lv_label_set_text(s_lblTimeCur, cBuf);

        int32_t permille = (int32_t)(((uint64_t)estMs * 1000ULL) / s_sp.durationMs);
        lv_slider_set_value(s_sliderSeek, constrain(permille, 0, 1000), LV_ANIM_OFF);
    }
}
