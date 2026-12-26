#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

extern lv_font_t ui_font_12;
extern lv_font_t ui_font_14;
extern lv_font_t ui_font_16;
extern lv_font_t ui_font_20;

void ui_fonts_init(void);

#ifdef __cplusplus
}
#endif
