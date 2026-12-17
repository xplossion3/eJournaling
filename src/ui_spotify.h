#pragma once

#include <Arduino.h>
#include <lvgl.h>
#include "backend_sync.h"

/**
 * @brief Construye la vista interactiva de Spotify Connect & Dashboard Semanal
 *        sobre el contenedor padre (480x234 debajo de la barra superior).
 */
lv_obj_t *ui_spotify_build(lv_obj_t *scr);

/**
 * @brief Actualiza todos los textos localizados (ES / IT / EN) del modulo Spotify.
 */
void ui_spotify_apply_language(AppLang lang);

/**
 * @brief Refresca el estado completo del Dashboard Spotify a partir del snapshot.
 */
void ui_spotify_refresh(const JournalSnapshot &snap);

/**
 * @brief Tick ligero de 1 Hz en Core 1 para interpolar la barra de progreso
 *        y animar suavemente el vinilo cuando hay reproduccion activa.
 */
void ui_spotify_tick_1hz();
