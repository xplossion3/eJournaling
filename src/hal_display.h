#pragma once

#include <Arduino.h>
#include <lvgl.h>

/**
 * @brief Inicializa bus QSPI (NV3041A), panel tactil I2C (GT911),
 *        PWM de retroiluminacion (LEDC) y drivers de LVGL con buffer en PSRAM.
 */
bool hal_display_init();

/**
 * @brief Establece el porcentaje de brillo de retroiluminacion mediante PWM LEDC (5..100%).
 */
void hal_display_set_brightness_pct(uint8_t percent);

/**
 * @brief Obtiene el porcentaje actual de brillo PWM (0..100%).
 */
uint8_t hal_display_get_brightness_pct();

/**
 * @brief Alterna o fija el Modo Noche (15% brillo) vs Modo Dia (100% brillo).
 */
void hal_display_set_night_mode(bool nightMode);

/**
 * @brief Consulta si el Modo Noche esta activo actualmente.
 */
bool hal_display_is_night_mode();
