#pragma once

#include <Arduino.h>
#include <vector>

struct SpotifyTrackStat {
    String   id;
    String   uri;
    String   title;
    String   artist;
    uint16_t weeklyPlays = 0;
    uint32_t durationMs  = 0;
};

struct SpotifyArtistStat {
    String   name;
    uint16_t weeklyPlays = 0;
};

struct SpotifyGenreStat {
    String  name;
    uint8_t sharePct = 0; // 0..100
};

struct SpotifySnapshot {
    // Estado de configuracion y vinculacion OAuth 2.0 PKCE
    bool     hasClientId       = false;
    bool     linked            = false;
    bool     authInProgress    = false;
    String   clientId          = "";
    String   accountName       = "";
    String   authUrl           = "";
    String   statusMsg         = "";

    // Reproduccion actual (Spotify Connect -> Telefono Movil + Cascos)
    bool     hasActiveTrack    = false;
    bool     isPlaying         = false;
    bool     shuffleOn         = false;
    uint8_t  repeatMode        = 0;   // 0: off, 1: context, 2: track
    bool     isLiked           = false;
    uint8_t  volumePct         = 70;
    uint32_t progressMs        = 0;
    uint32_t durationMs        = 0;
    uint32_t progressSyncedMs  = 0;   // millis() cuando se sincronizo progressMs

    String   trackId           = "";
    String   trackUri          = "";
    String   trackTitle        = "";
    String   trackArtist       = "";
    String   trackAlbum        = "";

    // Dispositivo de salida (prioridad Smartphone + auriculares, CERO audio local)
    String   activeDeviceId    = "";
    String   activeDeviceName  = "";
    String   activeDeviceType  = "";  // "Smartphone", "Computer", etc.
    bool     playingOnPhone    = false;
    bool     phoneAvailable    = false;
    String   phoneDeviceId     = "";
    String   phoneDeviceName   = "";

    // Dashboard Semanal: #1 Cancion, Musica Mas Escuchada Cada Semana y Estilo Musical
    String                         weekLabel         = "";
    uint16_t                       weeklyTotalPlays  = 0;
    uint16_t                       weeklyMinutes     = 0;
    SpotifyTrackStat               topSongWeek;
    bool                           hasTopSong        = false;
    std::vector<SpotifyTrackStat>  weeklyTracks;     // Top canciones de la semana
    std::vector<SpotifyArtistStat> weeklyArtists;    // Top artistas de la semana
    std::vector<SpotifyGenreStat>  topGenres;        // Top 4 estilos musicales (%)
    String                         musicalMoodTag    = ""; // Vibe inferido del ADN musical
    String                         lastSyncTime      = "--:--";
};

enum class SpotifyCmdType : uint8_t {
    NONE = 0,
    PLAY_PAUSE,
    NEXT_TRACK,
    PREV_TRACK,
    TOGGLE_SHUFFLE,
    CYCLE_REPEAT,
    TOGGLE_LIKE,
    SET_VOLUME,
    SEEK_POSITION_MS,
    TRANSFER_TO_PHONE,
    PLAY_TRACK_URI,
    FORCE_REFRESH_STATS,
    START_PKCE_PAIRING,
    UNLINK_ACCOUNT
};

void spotify_client_init(bool fsMounted = true);
void spotify_client_tick_core0(bool wifiConnected, bool spotifyTabVisible = false);

void spotify_client_get_snapshot(SpotifySnapshot &outSnap);
bool spotify_client_consume_dirty();
bool spotify_client_is_linked();

// Configuracion OAuth 2.0 PKCE (sin necesidad de Client Secret)
bool spotify_client_set_client_id(const String &clientId);
String spotify_client_begin_pkce_auth_url();
bool spotify_client_exchange_pkce_code(const String &urlOrCode, String &outMessage);
void spotify_client_unlink();

// Comandos remotos no bloqueantes desde UI Tactil (Core 1) o Bot Telegram
void spotify_client_enqueue_cmd(SpotifyCmdType type, int32_t intArg = 0, const String &strArg = "");

// Enlace proactivo con el ultimo chat activo del Bot de Telegram
void spotify_client_set_last_telegram_chat(const String &chatId);
String spotify_client_get_last_telegram_chat();
bool spotify_client_consume_tg_auth_prompt_req();
void spotify_client_request_tg_auth_prompt();
