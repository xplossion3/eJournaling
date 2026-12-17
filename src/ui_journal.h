#pragma once

#include <Arduino.h>
#include <lvgl.h>

/**
 * @brief Construye las pantallas y modales del Bullet Journal en LVGL 8.3
 *        y carga el estado inicial desde backend_sync.
 */
void ui_journal_init();

/**
 * @brief Sincroniza periodicamente desde Core 1 cualquier cambio recibido
 *        por el backend del Core 0 (nuevos libros, citas, cartas o reloj NTP).
 */
void ui_journal_tick();
