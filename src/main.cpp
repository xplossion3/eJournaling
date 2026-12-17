#include <Arduino.h>
#include <esp_heap_caps.h>
#include "config.h"
#include "hal_display.h"
#include "backend_sync.h"
#include "ui_journal.h"

static uint32_t s_lastUiSyncMs   = 0;
static uint32_t s_lastMemLogMs   = 0;

void setup() {
    Serial.begin(115200);
    delay(250); // No bloquear indefinidamente si se alimenta por cargador USB-C

    Serial.println("\n====================================================");
    Serial.println("  JC4827W543 Bullet eJournal - ESP32-S3 + LVGL 8.3  ");
    Serial.println("====================================================");
    Serial.printf("[Boot] Core UI: %d | CPU: %u MHz | Flash: %u MB\n",
                  xPortGetCoreID(),
                  (unsigned)getCpuFrequencyMhz(),
                  (unsigned)(ESP.getFlashChipSize() / (1024U * 1024U)));
    Serial.printf("[Boot] SRAM Libre: %u KB | OPI PSRAM Total: %u KB (Libre: %u KB)\n",
                  (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024U),
                  (unsigned)(ESP.getPsramSize() / 1024U),
                  (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024U));

    // 1. Montar LittleFS y cargar estado persistido (sin arrancar WiFi aun)
    backend_sync_init();

    // 2. Inicializar HAL (QSPI NV3041A + I2C GT911 + LEDC PWM + Buffers PSRAM)
    if (!hal_display_init()) {
        Serial.println("[Boot] ERROR FATAL en hal_display_init()");
        while (true) {
            delay(1000);
        }
    }

    // 3. Construir interfaz Bullet Journal en Core 1
    ui_journal_init();

    // 4. Lanzar tarea asincrona WiFi + NTP + Telegram Bot en Core 0
    backend_sync_start_task();
    Serial.println("[Boot] Sistema listo. Envia /libro, /cita, /carta o /debug por Telegram.");
}

void loop() {
    // Ejecutar motor grafico LVGL en Core 1
    uint32_t waitMs = lv_timer_handler();

    const uint32_t now = millis();
    if (now - s_lastUiSyncMs >= 150UL) {
        s_lastUiSyncMs = now;
        ui_journal_tick();
    }

    // Telemetria periodica de memoria cada 15s por puerto serie
    if (now - s_lastMemLogMs >= 15000UL) {
        s_lastMemLogMs = now;
        Serial.printf("[Perf] SRAM Libre: %u KB | PSRAM Libre: %u KB\n",
                      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024U),
                      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024U));
    }

    if (waitMs > 5U) waitMs = 5U;
    delay(waitMs);
}
