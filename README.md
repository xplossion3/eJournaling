# eJournaling — ESP32-S3 Smart Desk Journal & Spotify Companion

An interactive e-journaling and desk companion device built on the **JC4827W543** (ESP32-S3-WROOM-1-N4R8, 4.3" 480×272 capacitive touch display) using **LVGL 8**, **PlatformIO**, **Telegram Bot** sync, and **Spotify** playback control, complete with a custom 3D-printable enclosure.

## Features

- **Touchscreen Journal UI (LVGL 8):** Distraction-free journaling interface with multi-language support (`include/i18n.h`).
- **Telegram Bot Integration:** Sync journal entries and interact remotely via Telegram (`src/telegram_bot_flow.cpp`).
- **Spotify Companion:** View currently playing track and control playback (`src/spotify_client.cpp`, `src/ui_spotify.cpp`), with a PC pairing helper (`tools/spotify_pair_pc.py`).
- **Custom 3D-Printable Enclosure (`hardware/`):** Full V2 casing designed for the JC4827W543 board, available in `.3mf`, `.stl`, and `.step` formats.

## Hardware

- **Board:** JC4827W543 (ESP32-S3-WROOM-1-N4R8, 4MB Flash QIO, 8MB PSRAM OPI)
- **Display:** 480×272 Capacitive Touch (GT911)
- **Enclosure:** Located in `hardware/` (`Caja_V2`, `ParteDelantera_V2`, `TapaTrasera_V2`, `Tapa_V2`, plus `eJournal_Casing_Completo_V2.step`).

## Project Structure

```text
├── hardware/                  # 3D models (.3mf, .stl, .step), renders, SVGs, and PCB specs
├── include/                   # Headers, LVGL config, i18n, and config.example.h
├── src/                       # Firmware source (HAL, UI, backend sync, Telegram, Spotify)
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
