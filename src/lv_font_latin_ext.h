#pragma once
#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

extern lv_font_t lv_font_latin_ext_12;
extern lv_font_t lv_font_latin_ext_14;
extern lv_font_t lv_font_latin_ext_16;
extern lv_font_t lv_font_latin_ext_18;
extern lv_font_t lv_font_latin_ext_20;
extern lv_font_t lv_font_latin_ext_22;
extern lv_font_t lv_font_latin_ext_24;

extern lv_font_t ui_font_12;
extern lv_font_t ui_font_14;
extern lv_font_t ui_font_16;
extern lv_font_t ui_font_18;
extern lv_font_t ui_font_20;
extern lv_font_t ui_font_22;
extern lv_font_t ui_font_24;

void ui_fonts_init(void);

#ifdef __cplusplus
}
#endif
