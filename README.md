# eJournaling — ESP32-S3 Smart Desk Journal & Spotify Companion

![ESP32-S3](https://img.shields.io/badge/ESP32--S3-JC4827W543-blue?logo=espressif)
![LVGL](https://img.shields.io/badge/UI-LVGL%208.4-green)
![PlatformIO](https://img.shields.io/badge/Build-PlatformIO-orange?logo=platformio)
![Release](https://img.shields.io/github/v/release/xplossion3/eJournaling)

An interactive e-journaling and desk companion device built on the **JC4827W543** (ESP32-S3-WROOM-1-N4R8, 4.3" 480×272 capacitive touch display) using **LVGL 8**, **PlatformIO**, **Telegram Bot** sync, and **Spotify** playback control, complete with a custom 3D-printable enclosure.

![eJournaling Enclosure](hardware/render_casing_bottom_front.png)

## Features

- **Touchscreen Journal UI (LVGL 8):** Distraction-free journaling interface with **ES / IT / EN** multi-language support (`include/i18n.h`) and full Latin-1 accented character & `ñ` font rendering (`src/lv_font_latin_ext.c`).
- **Book Covers & Bookshelf Thumbnails:** Automatically fetches exact book covers from **Open Library** (`cover_i`), or lets you send a custom photo directly via **Telegram** (`/portada` or during `/libro`), decoded with the ESP32-S3 ROM JPEG engine into native RGB565 thumbnails on LittleFS (`src/cover_manager.cpp`).
- **Animated Book Details Modal:** Tap any book in the library to view its cover, author, publication year, edition, format, page progress, and estimated reading time.
- **Tap-to-Switch Reading Format:** Tap the format badge (`Physical` / `eBook` / `PDF`) on the active book card to switch formats and recalculate reading time on the fly.
- **Telegram Bot Integration:** Add books, quotes, secret letters, and cover photos remotely via Telegram (`src/telegram_bot_flow.cpp`).
- **Spotify Companion:** View currently playing track, top weekly tracks, and control playback (`src/spotify_client.cpp`, `src/ui_spotify.cpp`), with a PC pairing helper (`tools/spotify_pair_pc.py`).
- **EU/IT Wi-Fi Support (Channels 1–13):** Explicitly configures `WIFI_COUNTRY_POLICY_MANUAL` for European channels 1–13 with Serial scan diagnostics.
- **180° Ergonomic Orientation:** Display and GT911 touch rotated 180° so the USB-C power port sits cleanly on the right side.
- **Custom 3D-Printable Enclosure (`hardware/`):** Full V2 casing designed for the JC4827W543 board, available in `.3mf`, `.stl`, and `.step` formats.

## Hardware

- **Board:** JC4827W543 (ESP32-S3-WROOM-1-N4R8, 4MB Flash QIO, 8MB PSRAM OPI)
- **Display:** 480×272 Capacitive Touch (NV3041A QSPI + GT911 I2C)
- **Enclosure:** Located in `hardware/` (`Caja_V2`, `ParteDelantera_V2`, `ParteTrasera_V2`, `TapaTrasera_V2`, `Tapa_V2`, plus `eJournal_Casing_Completo_V2.step`).

## Project Structure

```text
├── hardware/                  # 3D models (.3mf, .stl, .step), renders, SVGs, and PCB specs
├── include/                   # Headers, LVGL config, i18n, and config.example.h
├── src/                       # Firmware source (HAL, UI, cover manager, backend sync, Telegram, Spotify)
├── tools/                     # Helper scripts (e.g. spotify_pair_pc.py)
├── partitions_4mb_journal.csv # Custom 4MB partition table with LittleFS
└── platformio.ini             # PlatformIO configuration for jc4827w543
```

## Getting Started

1. **Clone the repository:**
   ```bash
   git clone https://github.com/xplossion3/eJournaling.git
   cd eJournaling
   ```

2. **Configure credentials:**
   Copy `include/config.example.h` to `include/config.h` and fill in your Wi-Fi, Telegram, and Spotify credentials:
   ```bash
   cp include/config.example.h include/config.h
   ```
   > `include/config.h` is listed in `.gitignore` so your secrets are never committed.

3. **Build and upload with PlatformIO:**
   ```bash
   pio run -t upload
   ```

## License

This project is open source. See the repository for details.
