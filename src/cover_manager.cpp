#include "cover_manager.h"

#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <esp32s3/rom/tjpgd.h>

namespace {

struct JpegMemReader {
    const uint8_t *data;
    size_t         size;
    size_t         pos;
};

struct CoverDecodeTarget {
    JpegMemReader reader;
    uint16_t     *dstRgb565;   // Buffer 90x132 en PSRAM
    uint32_t     *accR;        // Acumulador de canal R para box-filter
    uint32_t     *accG;        // Acumulador de canal G
    uint32_t     *accB;        // Acumulador de canal B
    uint16_t     *accCnt;      // Contador de muestras por pixel destino
    uint16_t      srcW;        // Ancho decodificado (tras scale)
    uint16_t      srcH;        // Alto decodificado (tras scale)
    int32_t       cropX0;
    int32_t       cropY0;
    int32_t       cropW;
    int32_t       cropH;
};

UINT tjpgdInputCb(JDEC *jd, BYTE *buff, UINT nbyte) {
    CoverDecodeTarget *ctx = (CoverDecodeTarget *)jd->device;
    size_t rem             = ctx->reader.size - ctx->reader.pos;
    size_t toRead          = (nbyte < rem) ? (size_t)nbyte : rem;
    if (buff && toRead > 0) {
        memcpy(buff, ctx->reader.data + ctx->reader.pos, toRead);
    }
    ctx->reader.pos += toRead;
    return (UINT)toRead;
}

UINT tjpgdOutputCb(JDEC *jd, void *bitmap, JRECT *rect) {
    CoverDecodeTarget *ctx = (CoverDecodeTarget *)jd->device;
    const uint8_t *rgb888  = (const uint8_t *)bitmap;
    const uint16_t bw      = (uint16_t)(rect->right - rect->left + 1);

    for (uint16_t sy = rect->top; sy <= rect->bottom; ++sy) {
        if ((int32_t)sy < ctx->cropY0 || (int32_t)sy >= ctx->cropY0 + ctx->cropH) {
            continue;
        }
        const uint32_t dy = (uint32_t)(((int64_t)(sy - ctx->cropY0) * COVER_IMG_HEIGHT) / ctx->cropH);
        if (dy >= COVER_IMG_HEIGHT) continue;

        const uint16_t rowOffset = (uint16_t)(sy - rect->top);
        for (uint16_t sx = rect->left; sx <= rect->right; ++sx) {
            if ((int32_t)sx < ctx->cropX0 || (int32_t)sx >= ctx->cropX0 + ctx->cropW) {
                continue;
            }
            const uint32_t dx = (uint32_t)(((int64_t)(sx - ctx->cropX0) * COVER_IMG_WIDTH) / ctx->cropW);
            if (dx >= COVER_IMG_WIDTH) continue;

            const size_t srcIdx = ((size_t)rowOffset * bw + (sx - rect->left)) * 3U;
            const size_t dstIdx = (size_t)dy * COVER_IMG_WIDTH + dx;

            ctx->accR[dstIdx]   += rgb888[srcIdx + 0];
            ctx->accG[dstIdx]   += rgb888[srcIdx + 1];
            ctx->accB[dstIdx]   += rgb888[srcIdx + 2];
            ctx->accCnt[dstIdx] += 1U;
        }
    }
    return 1;
}

} // namespace

String cover_make_path_for_title(const String &title) {
    uint32_t h = 2166136261UL;
    for (size_t i = 0; i < title.length(); ++i) {
        h ^= (uint8_t)title[i];
        h *= 16777619UL;
    }
    h ^= (uint32_t)millis();
    char buf[28];
    snprintf(buf, sizeof(buf), "/c_%08lx.rgb", (unsigned long)h);
    return String(buf);
}

bool cover_download_and_save_jpeg(const String &url, const String &outPath) {
    if (url.length() == 0 || outPath.length() == 0) return false;

    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(10);

    HTTPClient http;
    http.setConnectTimeout(6000);
    http.setTimeout(10000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("eJournal-JC4827W543/1.0");

    Serial.printf("[Cover] Descargando %s\n", url.c_str());
    if (!http.begin(client, url)) {
        Serial.println("[Cover] Error iniciando HTTPClient");
        return false;
    }

    int code = http.GET();
    if (code != 200) {
        Serial.printf("[Cover] HTTP %d\n", code);
        http.end();
        return false;
    }

    int totalLen = http.getSize();
    if (totalLen > 380000) {
        Serial.printf("[Cover] Imagen demasiado grande (%d bytes)\n", totalLen);
        http.end();
        return false;
    }

    const size_t maxBuf  = (totalLen > 0) ? (size_t)totalLen : 262144U;
    uint8_t     *jpgBuf  = (uint8_t *)heap_caps_malloc(maxBuf, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!jpgBuf) {
        Serial.println("[Cover] Sin PSRAM para descarga JPEG");
        http.end();
        return false;
    }

    WiFiClient *stream = http.getStreamPtr();
    size_t      readBytes = 0;
    uint32_t    lastDataMs = millis();

    while (http.connected() && readBytes < maxBuf) {
        size_t avail = stream->available();
        if (avail > 0) {
            size_t toRead = (avail < (maxBuf - readBytes)) ? avail : (maxBuf - readBytes);
            int r = stream->readBytes(jpgBuf + readBytes, toRead);
            if (r > 0) {
                readBytes += (size_t)r;
                lastDataMs = millis();
            }
        } else {
            if (totalLen > 0 && (int)readBytes >= totalLen) break;
            if (millis() - lastDataMs > 4000UL) break;
            delay(5);
        }
    }
    http.end();

    if (readBytes < 128 || jpgBuf[0] != 0xFF || jpgBuf[1] != 0xD8) {
        Serial.printf("[Cover] Archivo no es JPEG valido (%u bytes)\n", (unsigned)readBytes);
        heap_caps_free(jpgBuf);
        return false;
    }

    // Preparar decodificador ROM TJpgDec
    void *workBuf = heap_caps_malloc(4096, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!workBuf) workBuf = malloc(4096);
    if (!workBuf) {
        heap_caps_free(jpgBuf);
        return false;
    }

    CoverDecodeTarget ctx = {};
    ctx.reader.data = jpgBuf;
    ctx.reader.size = readBytes;
    ctx.reader.pos  = 0;

    JDEC jdec;
    JRESULT res = jd_prepare(&jdec, tjpgdInputCb, workBuf, 4096, &ctx);
    if (res != JDR_OK || jdec.width == 0 || jdec.height == 0) {
        Serial.printf("[Cover] jd_prepare fallo (%d)\n", (int)res);
        free(workBuf);
        heap_caps_free(jpgBuf);
        return false;
    }

    // Elegir factor de desescalado (1/1, 1/2, 1/4, 1/8) para minimizar CPU
    uint8_t scale = 0;
    while (scale < 3 && (jdec.width >> (scale + 1)) >= COVER_IMG_WIDTH &&
           (jdec.height >> (scale + 1)) >= COVER_IMG_HEIGHT) {
        scale++;
    }

    ctx.srcW = (uint16_t)(jdec.width >> scale);
    ctx.srcH = (uint16_t)(jdec.height >> scale);
    if (ctx.srcW == 0) ctx.srcW = 1;
    if (ctx.srcH == 0) ctx.srcH = 1;

    // Calculo de recorte centrado (aspect-fill) para mantener proporcion 90:132
    const float targetRatio = (float)COVER_IMG_WIDTH / (float)COVER_IMG_HEIGHT;
    const float srcRatio    = (float)ctx.srcW / (float)ctx.srcH;
    if (srcRatio > targetRatio) {
        ctx.cropH  = ctx.srcH;
        ctx.cropW  = (int32_t)(ctx.srcH * targetRatio);
        ctx.cropX0 = ((int32_t)ctx.srcW - ctx.cropW) / 2;
        ctx.cropY0 = 0;
    } else {
        ctx.cropW  = ctx.srcW;
        ctx.cropH  = (int32_t)(ctx.srcW / targetRatio);
        ctx.cropX0 = 0;
        ctx.cropY0 = ((int32_t)ctx.srcH - ctx.cropH) / 2;
    }
    if (ctx.cropW < 1) ctx.cropW = 1;
    if (ctx.cropH < 1) ctx.cropH = 1;

    const size_t pxCount = (size_t)COVER_IMG_WIDTH * COVER_IMG_HEIGHT;
    ctx.dstRgb565 = (uint16_t *)heap_caps_malloc(COVER_IMG_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ctx.accR      = (uint32_t *)heap_caps_calloc(pxCount, sizeof(uint32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ctx.accG      = (uint32_t *)heap_caps_calloc(pxCount, sizeof(uint32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ctx.accB      = (uint32_t *)heap_caps_calloc(pxCount, sizeof(uint32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ctx.accCnt    = (uint16_t *)heap_caps_calloc(pxCount, sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    bool ok = false;
    if (ctx.dstRgb565 && ctx.accR && ctx.accG && ctx.accB && ctx.accCnt) {
        res = jd_decomp(&jdec, tjpgdOutputCb, scale);
        if (res == JDR_OK) {
            for (size_t i = 0; i < pxCount; ++i) {
                uint16_t cnt = ctx.accCnt[i];
                if (cnt == 0) {
                    // Vecino inmediato en caso de upscaling desde imagen pequena
                    size_t fallback = (i > 0) ? (i - 1) : 0;
                    ctx.dstRgb565[i] = ctx.dstRgb565[fallback];
                } else {
                    uint8_t r = (uint8_t)(ctx.accR[i] / cnt);
                    uint8_t g = (uint8_t)(ctx.accG[i] / cnt);
                    uint8_t b = (uint8_t)(ctx.accB[i] / cnt);
                    ctx.dstRgb565[i] = (uint16_t)(((r & 0xF8U) << 8) | ((g & 0xFCU) << 3) | (b >> 3));
                }
            }

            File f = LittleFS.open(outPath, "w");
            if (f) {
                size_t written = f.write((const uint8_t *)ctx.dstRgb565, COVER_IMG_BYTES);
                f.close();
                ok = (written == COVER_IMG_BYTES);
                Serial.printf("[Cover] Guardada portada %s (%u bytes, ok=%d)\n",
                              outPath.c_str(), (unsigned)written, (int)ok);
            }
        } else {
            Serial.printf("[Cover] jd_decomp fallo (%d)\n", (int)res);
        }
    }

    if (ctx.dstRgb565) heap_caps_free(ctx.dstRgb565);
    if (ctx.accR)      heap_caps_free(ctx.accR);
    if (ctx.accG)      heap_caps_free(ctx.accG);
    if (ctx.accB)      heap_caps_free(ctx.accB);
    if (ctx.accCnt)    heap_caps_free(ctx.accCnt);
    free(workBuf);
    heap_caps_free(jpgBuf);
    return ok;
}

bool cover_load_rgb565_from_fs(const String &path, uint8_t *dstBuf, size_t dstBytes) {
    if (path.length() == 0 || !dstBuf || dstBytes < COVER_IMG_BYTES) return false;
    if (!LittleFS.exists(path)) return false;
    File f = LittleFS.open(path, "r");
    if (!f) return false;
    size_t r = f.read(dstBuf, COVER_IMG_BYTES);
    f.close();
    return (r == COVER_IMG_BYTES);
}

bool cover_load_thumb_rgb565_from_fs(const String &path, uint8_t *dstBuf, size_t dstBytes) {
    if (path.length() == 0 || !dstBuf || dstBytes < COVER_THUMB_BYTES) return false;
    if (!LittleFS.exists(path)) return false;
    File f = LittleFS.open(path, "r");
    if (!f) return false;

    uint16_t *dst = (uint16_t *)dstBuf;
    uint16_t rowBuf[COVER_IMG_WIDTH];
    const size_t rowBytes = (size_t)COVER_IMG_WIDTH * 2U;

    for (uint16_t dy = 0; dy < COVER_THUMB_HEIGHT; ++dy) {
        uint32_t sy = ((uint32_t)dy * COVER_IMG_HEIGHT) / COVER_THUMB_HEIGHT;
        if (sy >= COVER_IMG_HEIGHT) sy = COVER_IMG_HEIGHT - 1;
        f.seek((uint32_t)(sy * rowBytes));
        if (f.read((uint8_t *)rowBuf, rowBytes) != rowBytes) {
            f.close();
            return false;
        }
        for (uint16_t dx = 0; dx < COVER_THUMB_WIDTH; ++dx) {
            uint32_t sx = ((uint32_t)dx * COVER_IMG_WIDTH) / COVER_THUMB_WIDTH;
            if (sx >= COVER_IMG_WIDTH) sx = COVER_IMG_WIDTH - 1;
            dst[(size_t)dy * COVER_THUMB_WIDTH + dx] = rowBuf[sx];
        }
    }

    f.close();
    return true;
}
