#pragma once

#include <stdint.h>

enum class AppLang : uint8_t {
    ES = 0, // Espanol
    IT = 1, // Italiano
    EN = 2  // English
};

struct UiStrings {
    // Barra superior / Pestanas
    const char *tabHome;
    const char *tabShelf;
    const char *tabQuotes;
    const char *tabMusic;
    const char *btnDay;

    // Pantalla 1: Home
    const char *homeHeader;
    const char *statusReading;
    const char *statusDone;
    const char *fmtPhysical;
    const char *fmtEbook;
    const char *fmtPdf;
    const char *pageFmt;         // "Pagina %u de %u"
    const char *timeLeftFmt;     // "~%uh %02um rest."
    const char *noActiveBook;
    const char *emptyBookHint;
    const char *summaryFmt;      // "Leidos:%u | TBR:%u | Hoy:%u/%up"

    // Pantalla 2: Estanteria y Oraculo
    const char *shelfPendingHdr;
    const char *shelfReadHdr;
    const char *shelfEmptyTbr;
    const char *shelfEmptyRead;
    const char *oracleHeader;
    const char *oracleIdle;
    const char *oracleSpinning;
    const char *oracleChosenSub;
    const char *oracleSingleSub;
    const char *oracleNoneTitle;
    const char *oracleNoneSub;
    const char *oracleSelectedHome;
    const char *oraclePendingFmt; // "%u pendientes"
    const char *oracleBtn;

    // Pantalla 3: Citas
    const char *quoteHeader;
    const char *quotesEmpty;
    const char *quotesHintFmt;    // "Desliza las tarjetas (%u citas)"

    // Modales
    const char *letterBadge;
    const char *letterEmpty;
    const char *letterSaveBtn;
    const char *oracleModalHdr;
    const char *oracleModalPagesFmt;
    const char *oracleStartBtn;
    const char *oracleLaterBtn;

    // Ruleta de Opciones (lv_roller, separado por \n)
    const char *rollerOptions;

    // Paneles de la Ruleta
    const char *optBrightnessTitle;
    const char *optBrightnessSub;
    const char *presetNight;
    const char *presetWarm;
    const char *presetDay;

    const char *optLangTitle;
    const char *optLangSub;

    const char *optWifiTitle;
    const char *wifiConnected;
    const char *wifiDisconnected;
    const char *wifiConnecting;
    const char *wifiScanBtn;
    const char *wifiReconnectBtn;
    const char *wifiPickerHdr;
    const char *wifiScanningMsg;
    const char *wifiNoNetsMsg;
    const char *wifiSavedTag;
    const char *wifiPassPlaceholder;
    const char *wifiConnectBtn;
    const char *wifiCancelBtn;

    const char *optTimerTitle;
    const char *timerReady;
    const char *timerRunning;
    const char *timerDone;
    const char *timerStartBtn;
    const char *timerPauseBtn;
    const char *timerResetBtn;

    const char *optGoalTitle;
    const char *goalProgressFmt;  // "Hoy: %u de %u paginas"
    const char *goalDoneMsg;

    const char *optBotTitle;
    const char *botActive;
    const char *botNoToken;
    const char *botLastCmdFmt;    // "Ultimo: %s"

    // Pantalla 4: Dashboard e Interfaz Remota Spotify Connect (Movil + Cascos)
    const char *spRemoteHdr;
    const char *spNoDevice;
    const char *spIdleTrack;
    const char *spPhoneHint;
    const char *spRangeWeek;
    const char *spRange6m;
    const char *spRangeAll;
    const char *spStyleFmt;       // "Estilo: %s"
    const char *spArtistFmt;      // "Artista #1: %s"
    const char *spTopSongHdr;
    const char *spTopListHdr;
    const char *spPlaysWeekFmt;   // "%ux sem"
    const char *spUnlinkedTitle;
    const char *spUnlinkedBody;
    const char *spLinkBtn;
    const char *spLinkSent;

    // Modal 5: Ficha Detallada de Libro
    const char *detailMetaFmt;
    const char *detailReadBtn;
    const char *detailCloseBtn;
};

static const UiStrings kStringsES = {
    "Inicio", "Libros", "Citas", "Musica", "Dia",
    "BITACORA DE LECTURA ACTUAL", "EN LECTURA", "COMPLETADO",
    "FISICO", "EBOOK", "PDF",
    "Pag. %u/%u", "~%uh %02um rest.", "Sin lectura activa", "Usa el bot de Telegram para anadir un libro",
    "Leidos: %u  |  TBR: %u  |  Meta hoy: %u/%up",

    "PENDIENTES / EN CURSO (Toca un libro)", "LIBROS TERMINADOS",
    "Balda TBR libre. Usa /libro en Telegram", "Completa un libro al 100% para verlo aqui",
    "ORACULO TBR", "Deja que el azar elija tu proxima lectura",
    "Consultando destino...", "!El Oraculo ha hablado!", "!Unica joya pendiente!",
    "Sin pendientes", "Envia /libro por Telegram", "Seleccionado en Inicio",
    "%u pendientes en TBR", "?Que leo hoy?",

    "CITA LITERARIA",
    "Aun no hay citas guardadas.\nEnvia /cita [Texto] desde Telegram.",
    "Desliza las tarjetas (%u citas guardadas)",

    "CARTA SECRETA",
    "Aun no has recibido una /carta secreta por Telegram.",
    "Guardar en el diario",
    "EL ORACULO TBR HA ELEGIDO",
    "%u paginas te esperan hoy",
    "Empezar a leer", "Mas tarde",

    "Brillo\nIdioma\nConexion WiFi\nTemporizador\nMeta Diaria\nBot Telegram",

    "BRILLO DE PANTALLA", "Ajusta la retroiluminacion PWM en tiempo real",
    "Noche 15%", "Calido 55%", "Dia 100%",

    "IDIOMA DEL DIARIO", "Selecciona el idioma de toda la interfaz",

    "CONEXION WIFI Y RED", "Conectada", "Desconectada", "Conectando...",
    "Buscar / Cambiar WiFi", "Reconectar",
    "SELECCIONA UNA RED WIFI", "Buscando redes WiFi cercanas...",
    "No se encontraron redes. Pulsa refrescar.", "[Guardada]",
    "Escribe la contrasena WiFi...", "Conectar", "Cancelar",

    "TEMPORIZADOR DE LECTURA", "Elige duracion para concentrarte",
    "Sesion de lectura en curso", "!Sesion completada! Buen trabajo",
    "Iniciar", "Pausar", "Reiniciar",

    "META DIARIA DE PAGINAS", "Hoy: %u de %u paginas leidas",
    "!Meta diaria alcanzada!",

    "ESTADO BOT TELEGRAM Y MEMORIA", "Polling activo en Core 0", "Token no configurado",
    "Ultimo: %s",

    "EN TU MOVIL / CASCOS",
    "Abre Spotify en el movil",
    "Pon musica en tus cascos",
    "Suena en tu movil (sin altavoz local)",
    "Semana", "6 Meses", "Siempre",
    "Estilo: %s",
    "Top Artista: %s",
    "CANCION #1 MAS REPRODUCIDA",
    "TOP SEMANAL (Toca para reproducir)",
    "%ux sem",
    "CONECTA TU SPOTIFY CONNECT",
    "Controla desde aqui la musica que escuchas en tu movil con tus cascos y descubre tu estilo musical, tu musica mas escuchada cada semana y tu cancion #1.\n\nEnvia /spotify en Telegram o pulsa abajo para recibir el enlace de conexion en tu movil.",
    "Enviar enlace a Telegram",
    "!Mira tu chat de Telegram!",
    "Año: %s\nEdición: %s\nFormato: %s\nPáginas: %u / %u (%u%%)\nDuración: ~%uh %02um",
    "Leer ahora",
    "Cerrar"
};

static const UiStrings kStringsIT = {
    "Home", "Libreria", "Citaz.", "Musica", "Giorno",
    "DIARIO DI LETTURA ATTUALE", "IN LETTURA", "COMPLETATO",
    "CARTACEO", "EBOOK", "PDF",
    "Pag. %u/%u", "~%uh %02um rim.", "Nessuna lettura attiva", "Usa il bot Telegram per aggiungere un libro",
    "Letti: %u  |  TBR: %u  |  Oggi: %u/%up",

    "DA LEGGERE / IN CORSO (Tocca un libro)", "LIBRI COMPLETATI",
    "Scaffale vuoto. Usa /libro su Telegram", "Completa un libro al 100% per vederlo qui",
    "ORACOLO TBR", "Lascia che il destino scelga la tua lettura",
    "Consultando le stelle...", "L'Oracolo ha scelto!", "Unico libro in attesa!",
    "Nessun libro", "Invia /libro su Telegram", "Selezionato in Home",
    "%u libri in attesa", "Cosa leggo?",

    "CITAZIONE LETTERARIA",
    "Nessuna citazione salvata.\nInvia /cita [Testo] da Telegram.",
    "Scorri le schede (%u citazioni salvate)",

    "LETTERA SEGRETA",
    "Non hai ancora ricevuto una /carta segreta su Telegram.",
    "Custodisci nel diario",
    "L'ORACOLO TBR HA SCELTO",
    "%u pagine ti aspettano oggi",
    "Inizia a leggere", "Piu tardi",

    "Luminosita\nLingua\nRete WiFi\nTimer Lettura\nObiettivo\nBot Telegram",

    "LUMINOSITA SCHERMO", "Regola la retroilluminazione PWM in tempo reale",
    "Notte 15%", "Caldo 55%", "Giorno 100%",

    "LINGUA DEL DIARIO", "Seleziona la lingua dell'interfaccia",

    "RETE WIFI E NTP", "Connessa", "Disconnessa", "Connessione...",
    "Cerca / Cambia WiFi", "Riconnetti",
    "SCEGLI UNA RETE WIFI", "Ricerca reti WiFi vicine...",
    "Nessuna rete trovata. Premi aggiorna.", "[Salvata]",
    "Inserisci la password WiFi...", "Connetti", "Annulla",

    "TIMER DI LETTURA", "Scegli la durata della sessione",
    "Sessione di lettura attiva", "Sessione completata! Ottimo lavoro",
    "Avvia", "Pausa", "Reset",

    "OBIETTIVO GIORNALIERO", "Oggi: %u di %u pagine lette",
    "Obiettivo giornaliero raggiunto!",

    "STATO BOT TELEGRAM E MEMORIA", "Polling attivo su Core 0", "Token mancante",
    "Ultimo: %s",

    "SUL TELEFONO / CUFFIE",
    "Apri Spotify sul telefono",
    "Avvia musica sulle cuffie",
    "Audio sul telefono (zero speaker qui)",
    "Settim.", "6 Mesi", "Sempre",
    "Stile: %s",
    "Top Artista: %s",
    "BRANO #1 PIU ASCOLTATO",
    "TOP SETTIMANA (Tocca per ascoltare)",
    "%ux sett",
    "COLLEGA IL TUO SPOTIFY CONNECT",
    "Controlla da qui la musica che ascolti sul telefono con le tue cuffie e scopri il tuo stile musicale, i brani piu ascoltati ogni settimana e la tua canzone #1.\n\nInvia /spotify su Telegram o tocca qui sotto per ricevere il link sul telefono.",
    "Invia link su Telegram",
    "Controlla la chat Telegram!",
    "Anno: %s\nEdizione: %s\nFormato: %s\nPagine: %u / %u (%u%%)\nDurata: ~%uh %02um",
    "Leggi ora",
    "Chiudi"
};

static const UiStrings kStringsEN = {
    "Home", "Shelf", "Quotes", "Music", "Day",
    "CURRENT READING LOG", "READING", "COMPLETED",
    "PRINT", "EBOOK", "PDF",
    "Page %u/%u", "~%uh %02um left", "No active book", "Use the Telegram bot to add a book",
    "Read: %u  |  TBR: %u  |  Today: %u/%up",

    "TO BE READ / IN PROGRESS (Tap a book)", "FINISHED BOOKS",
    "TBR shelf empty. Send /libro on Telegram", "Finish a book at 100% to place it here",
    "TBR ORACLE", "Let fate pick your next cozy read",
    "Consulting fate...", "The Oracle has spoken!", "Only one gem waiting!",
    "No pending books", "Send /libro via Telegram", "Selected on Home",
    "%u pending in TBR", "Read today?",

    "LITERARY QUOTE",
    "No quotes saved yet.\nSend /cita [Text] via Telegram.",
    "Swipe cards (%u saved quotes)",

    "SECRET LETTER",
    "You haven't received a secret /carta on Telegram yet.",
    "Keep in journal",
    "THE TBR ORACLE CHOSE",
    "%u pages await you today",
    "Start reading", "Maybe later",

    "Brightness\nLanguage\nWiFi Network\nReading Timer\nDaily Goal\nTelegram Bot",

    "SCREEN BRIGHTNESS", "Adjust PWM backlight smoothly in real time",
    "Night 15%", "Warm 55%", "Day 100%",

    "JOURNAL LANGUAGE", "Choose the display language",

    "WIFI & NTP NETWORK", "Connected", "Disconnected", "Connecting...",
    "Scan / Change WiFi", "Reconnect",
    "CHOOSE A WIFI NETWORK", "Scanning nearby WiFi networks...",
    "No networks found. Tap refresh.", "[Saved]",
    "Enter WiFi password...", "Connect", "Cancel",

    "READING FOCUS TIMER", "Pick a cozy reading session length",
    "Reading session in progress", "Session complete! Happy reading",
    "Start", "Pause", "Reset",

    "DAILY PAGE GOAL", "Today: %u of %u pages read",
    "Daily reading goal reached!",

    "TELEGRAM BOT & SYSTEM", "Async polling on Core 0", "Token missing",
    "Last: %s",

    "ON PHONE / HEADPHONES",
    "Open Spotify on your phone",
    "Play music on your headphones",
    "Plays on phone (no local speaker)",
    "Weekly", "6 Months", "All Time",
    "Style: %s",
    "Top Artist: %s",
    "#1 MOST PLAYED TRACK",
    "WEEKLY TOP (Tap a song to play)",
    "%ux wk",
    "CONNECT YOUR SPOTIFY",
    "Control the Spotify music playing on your phone & headphones right from your desk, and explore your musical style, weekly most-listened tracks, and #1 song.\n\nSend /spotify on Telegram or tap below to receive the login link on your phone.",
    "Send link to Telegram",
    "Check your Telegram chat!",
    "Year: %s\nEdition: %s\nFormat: %s\nPages: %u / %u (%u%%)\nDuration: ~%uh %02um",
    "Read now",
    "Close"
};

static inline const UiStrings &i18n_get(AppLang lang) {
    switch (lang) {
        case AppLang::IT: return kStringsIT;
        case AppLang::EN: return kStringsEN;
        case AppLang::ES:
        default:          return kStringsES;
    }
}
