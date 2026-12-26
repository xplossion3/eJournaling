#pragma once

#include <Arduino.h>
#include <UniversalTelegramBot.h>

/**
 * @brief Procesa un mensaje o pulsacion de boton inline (callback_query)
 *        recibido por UniversalTelegramBot en el Core 0.
 */
void telegram_bot_handle_update(UniversalTelegramBot &bot, const telegramMessage &msg);

/**
 * @brief Envia proactivamente el asistente de vinculacion OAuth2 PKCE de Spotify
 *        al chat de Telegram cuando el usuario pulsa "Vincular Spotify" en la pantalla.
 */
void telegram_bot_push_spotify_wizard(UniversalTelegramBot &bot, const String &chatId);

/**
 * @brief Indica si el bot esta esperando una foto de portada desde Telegram.
 */
bool telegram_bot_is_waiting_photo();

/**
 * @brief Poll especial cuando el bot espera una foto (soporta message.photo y document).
 */
void telegram_bot_poll_photo_or_update(UniversalTelegramBot &bot, const String &allowedChatId);
