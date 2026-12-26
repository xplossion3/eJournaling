#include "hal_display.h"
#include "config.h"

#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include <TAMC_GT911.h>
#include <esp_heap_caps.h>

// Instancias estaticas de Bus QSPI y Panel NV3041A (480x272 IPS)
static Arduino_DataBus *s_bus = new Arduino_ESP32QSPI(
    LCD_QSPI_CS,
    LCD_QSPI_SCK,
    LCD_QSPI_D0,
    LCD_QSPI_D1,
    LCD_QSPI_D2,
    LCD_QSPI_D3
);

static Arduino_GFX *s_gfx = new Arduino_NV3041A(
    s_bus,
    GFX_NOT_DEFINED, // RST conectado a linea de reset de placa
    2,               // Orientacion paisaje 180 grados (USB-C a la derecha)
    true             // Panel IPS
);

// Controlador tactil capacitivo GT911 en bus I2C (SDA=8, SCL=4, INT=3, RST=38)
static TAMC_GT911 s_touch(
    TOUCH_I2C_SDA,
    TOUCH_I2C_SCL,
    TOUCH_PIN_INT,
    TOUCH_PIN_RST,
    LCD_WIDTH,
    LCD_HEIGHT
);

// Descriptores y buffer de renderizado LVGL en PSRAM
static lv_disp_draw_buf_t s_drawBuf;
static lv_disp_drv_t      s_dispDrv;
static lv_indev_drv_t     s_indevDrv;
static lv_color_t        *s_psramBuf1 = nullptr;

static bool     s_nightMode     = false;
static uint8_t  s_brightnessPct = LCD_BRIGHTNESS_DAY_PCT;
static int16_t  s_lastTouchX    = 0;
static int16_t  s_lastTouchY    = 0;

static void disp_flush_cb(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p) {
    const uint32_t w = (uint32_t)(area->x2 - area->x1 + 1);
    const uint32_t h = (uint32_t)(area->y2 - area->y1 + 1);

#if (LV_COLOR_16_SWAP != 0)
    s_gfx->draw16bitBeRGBBitmap(area->x1, area->y1, (uint16_t *)&color_p->full, w, h);
#else
    s_gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t *)&color_p->full, w, h);
#endif

    lv_disp_flush_ready(disp);
}

static void touchpad_read_cb(lv_indev_drv_t *indev_driver, lv_indev_data_t *data) {
    (void)indev_driver;
    s_touch.read();

    if (s_touch.isTouched) {
        int32_t x = s_touch.points[0].x;
        int32_t y = s_touch.points[0].y;

        if (x < 0) x = 0;
        if (x >= LCD_WIDTH) x = LCD_WIDTH - 1;
        if (y < 0) y = 0;
        if (y >= LCD_HEIGHT) y = LCD_HEIGHT - 1;

        s_lastTouchX = (int16_t)x;
        s_lastTouchY = (int16_t)y;
        data->state = LV_INDEV_STATE_PR;
    } else {
        data->state = LV_INDEV_STATE_REL;
    }

    data->point.x = s_lastTouchX;
    data->point.y = s_lastTouchY;
}

void hal_display_set_brightness_pct(uint8_t percent) {
    if (percent < 5) percent = 5;
    if (percent > 100) percent = 100;
    s_brightnessPct = percent;
    s_nightMode = (percent <= 20);
    const uint32_t maxDuty = (1U << LCD_BL_LEDC_RES_BITS) - 1U; // 255
    const uint32_t duty = (percent * maxDuty + 50U) / 100U;
    ledcWrite(LCD_BL_LEDC_CHANNEL, duty);
}

uint8_t hal_display_get_brightness_pct() {
    return s_brightnessPct;
}

void hal_display_set_night_mode(bool nightMode) {
    hal_display_set_brightness_pct(nightMode ? LCD_BRIGHTNESS_NIGHT_PCT : LCD_BRIGHTNESS_DAY_PCT);
    s_nightMode = nightMode;
}

bool hal_display_is_night_mode() {
    return s_nightMode;
}

bool hal_display_init() {
    // 1. Configurar PWM (LEDC) en pin BL=1 apagado inicialmente para evitar parpadeo
    ledcSetup(LCD_BL_LEDC_CHANNEL, LCD_BL_LEDC_FREQ_HZ, LCD_BL_LEDC_RES_BITS);
    ledcAttachPin(LCD_PIN_BL, LCD_BL_LEDC_CHANNEL);
    ledcWrite(LCD_BL_LEDC_CHANNEL, 0);

    // 2. Inicializar panel QSPI NV3041A
    if (!s_gfx->begin()) {
        Serial.println("[HAL] ERROR: Fallo al inicializar panel QSPI NV3041A");
        return false;
    }
    s_gfx->fillScreen(0xF79D); // Tono pergamino inicial (#F4F1EA en RGB565 aprox)

    // 3. Inicializar panel tactil capacitivo GT911 por I2C
    s_touch.begin();
    Wire.setClock(400000UL); // I2C Fast Mode 400 kHz para lectura tactil sin latencia
    // Nota: en TAMC_GT911, ROTATION_NORMAL aplica x = width - x, y = height - y (180 grados)
    s_touch.setRotation(ROTATION_NORMAL);

    // 4. Inicializar nucleo LVGL y reservar buffer de renderizado en OPI PSRAM (8MB)
    lv_init();

    const size_t bufPixels = (size_t)LCD_WIDTH * (LCD_HEIGHT / 2); // 480x136 px (~130.5 KB)
    const size_t bufBytes  = bufPixels * sizeof(lv_color_t);

    s_psramBuf1 = (lv_color_t *)heap_caps_malloc(bufBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t activePixels = bufPixels;

    if (!s_psramBuf1) {
        Serial.println("[HAL] WARN: PSRAM no disponible, usando buffer reducido en SRAM interna");
        activePixels = (size_t)LCD_WIDTH * 34;
        s_psramBuf1 = (lv_color_t *)heap_caps_malloc(activePixels * sizeof(lv_color_t), MALLOC_CAP_8BIT);
        if (!s_psramBuf1) {
            Serial.println("[HAL] ERROR CRITICO: Sin memoria para buffer de LVGL");
            return false;
        }
    } else {
        Serial.printf("[HAL] Buffer LVGL alojado en PSRAM (%u bytes). PSRAM libre: %u KB\n",
                      (unsigned)bufBytes,
                      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    }

    lv_disp_draw_buf_init(&s_drawBuf, s_psramBuf1, nullptr, activePixels);

    lv_disp_drv_init(&s_dispDrv);
    s_dispDrv.hor_res  = LCD_WIDTH;
    s_dispDrv.ver_res  = LCD_HEIGHT;
    s_dispDrv.flush_cb = disp_flush_cb;
    s_dispDrv.draw_buf = &s_drawBuf;
    lv_disp_drv_register(&s_dispDrv);

    lv_indev_drv_init(&s_indevDrv);
    s_indevDrv.type    = LV_INDEV_TYPE_POINTER;
    s_indevDrv.read_cb = touchpad_read_cb;
    lv_indev_drv_register(&s_indevDrv);

    // 5. Encender retroiluminacion en Modo Dia (100%) por defecto
    hal_display_set_night_mode(false);

    Serial.println("[HAL] NV3041A (QSPI) + GT911 (I2C) + LVGL 8.3 inicializados OK");
    return true;
}
