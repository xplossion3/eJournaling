#pragma once

#include <Arduino.h>

// Dimensiones fijas de la portada en formato RGB565 crudo (90x132 = 23,760 bytes)
#define COVER_IMG_WIDTH   90
#define COVER_IMG_HEIGHT  132
#define COVER_IMG_BYTES   ((size_t)COVER_IMG_WIDTH * (size_t)COVER_IMG_HEIGHT * 2U)

// Miniatura para la estanteria (46x66 = 6,072 bytes en PSRAM)
#define COVER_THUMB_WIDTH   46
#define COVER_THUMB_HEIGHT  66
#define COVER_THUMB_BYTES   ((size_t)COVER_THUMB_WIDTH * (size_t)COVER_THUMB_HEIGHT * 2U)

/**
 * @brief Descarga una imagen JPEG desde una URL HTTPS, la decodifica con el
 *        motor ROM TJpgDec del ESP32-S3, la recorta/reescala con proporcion
 *        aspect-fill a 90x132 RGB565 y la guarda en LittleFS.
 */
bool cover_download_and_save_jpeg(const String &url, const String &outPath);

/**
 * @brief Genera una ruta unica en LittleFS para la portada de un libro.
 */
String cover_make_path_for_title(const String &title);

/**
 * @brief Carga una portada RGB565 desde LittleFS a un buffer en PSRAM.
 *        El caller es responsable de liberar *outBuf con heap_caps_free() si
 *        se reasigna, o reutilizar el mismo puntero.
 */
bool cover_load_rgb565_from_fs(const String &path, uint8_t *dstBuf, size_t dstBytes);

/**
 * @brief Carga y reescala (90x132 -> 46x66) una portada RGB565 para la estanteria
 *        leyendo fila a fila con minimo uso de RAM.
 */
bool cover_load_thumb_rgb565_from_fs(const String &path, uint8_t *dstBuf, size_t dstBytes);
