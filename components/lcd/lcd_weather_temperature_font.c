/* Glyphs rasterized from Montserrat Bold. See Montserrat-OFL.txt. */

#include "lvgl.h"

extern const uint8_t temperature_glyphs[] asm("_binary_weather_temperature_glyphs_bin_start");

static const lv_font_fmt_txt_cmap_t temperature_cmaps[] = {
    {.range_start = '-', .range_length = 1, .glyph_id_start = 1, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = '0', .range_length = 10, .glyph_id_start = 2, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
};

static const lv_font_fmt_txt_glyph_dsc_t bold_glyphs[] = {
    {0},
    {.bitmap_index = 0, .adv_w = 348, .box_w = 16, .box_h = 9, .ofs_x = 3, .ofs_y = 12}, /* - */
    {.bitmap_index = 72, .adv_w = 612, .box_w = 34, .box_h = 43, .ofs_x = 2, .ofs_y = -1}, /* 0 */
    {.bitmap_index = 803, .adv_w = 353, .box_w = 18, .box_h = 42, .ofs_x = 0, .ofs_y = 0}, /* 1 */
    {.bitmap_index = 1181, .adv_w = 532, .box_w = 32, .box_h = 43, .ofs_x = 0, .ofs_y = 0}, /* 2 */
    {.bitmap_index = 1869, .adv_w = 534, .box_w = 32, .box_h = 43, .ofs_x = -1, .ofs_y = -1}, /* 3 */
    {.bitmap_index = 2557, .adv_w = 621, .box_w = 38, .box_h = 42, .ofs_x = 1, .ofs_y = 0}, /* 4 */
    {.bitmap_index = 3355, .adv_w = 536, .box_w = 32, .box_h = 43, .ofs_x = 0, .ofs_y = -1}, /* 5 */
    {.bitmap_index = 4043, .adv_w = 574, .box_w = 33, .box_h = 44, .ofs_x = 2, .ofs_y = -1}, /* 6 */
    {.bitmap_index = 4769, .adv_w = 559, .box_w = 32, .box_h = 42, .ofs_x = 1, .ofs_y = 0}, /* 7 */
    {.bitmap_index = 5441, .adv_w = 595, .box_w = 33, .box_h = 44, .ofs_x = 2, .ofs_y = -1}, /* 8 */
    {.bitmap_index = 6167, .adv_w = 574, .box_w = 33, .box_h = 44, .ofs_x = 1, .ofs_y = -1}, /* 9 */
};

static const lv_font_fmt_txt_dsc_t bold_font = {
    .glyph_bitmap = temperature_glyphs,
    .glyph_dsc = bold_glyphs,
    .cmaps = temperature_cmaps,
    .cmap_num = 2,
    .bpp = 4,
    .bitmap_format = LV_FONT_FMT_TXT_PLAIN,
};

const lv_font_t lcd_temperature_bold = {
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = 44,
    .base_line = 1,
    .dsc = &bold_font,
};

static const lv_font_fmt_txt_glyph_dsc_t compact_glyphs[] = {
    {0},
    {.bitmap_index = 6893, .adv_w = 272, .box_w = 13, .box_h = 7, .ofs_x = 2, .ofs_y = 9}, /* - */
    {.bitmap_index = 6939, .adv_w = 478, .box_w = 28, .box_h = 33, .ofs_x = 1, .ofs_y = -1}, /* 0 */
    {.bitmap_index = 7401, .adv_w = 276, .box_w = 14, .box_h = 31, .ofs_x = 0, .ofs_y = 0}, /* 1 */
    {.bitmap_index = 7618, .adv_w = 415, .box_w = 25, .box_h = 32, .ofs_x = 0, .ofs_y = 0}, /* 2 */
    {.bitmap_index = 8018, .adv_w = 417, .box_w = 25, .box_h = 32, .ofs_x = 0, .ofs_y = -1}, /* 3 */
    {.bitmap_index = 8418, .adv_w = 485, .box_w = 29, .box_h = 31, .ofs_x = 1, .ofs_y = 0}, /* 4 */
    {.bitmap_index = 8868, .adv_w = 419, .box_w = 25, .box_h = 32, .ofs_x = 0, .ofs_y = -1}, /* 5 */
    {.bitmap_index = 9268, .adv_w = 448, .box_w = 27, .box_h = 33, .ofs_x = 1, .ofs_y = -1}, /* 6 */
    {.bitmap_index = 9714, .adv_w = 436, .box_w = 25, .box_h = 31, .ofs_x = 1, .ofs_y = 0}, /* 7 */
    {.bitmap_index = 10102, .adv_w = 465, .box_w = 27, .box_h = 33, .ofs_x = 1, .ofs_y = -1}, /* 8 */
    {.bitmap_index = 10548, .adv_w = 448, .box_w = 27, .box_h = 33, .ofs_x = 0, .ofs_y = -1}, /* 9 */
};

static const lv_font_fmt_txt_dsc_t compact_font = {
    .glyph_bitmap = temperature_glyphs,
    .glyph_dsc = compact_glyphs,
    .cmaps = temperature_cmaps,
    .cmap_num = 2,
    .bpp = 4,
    .bitmap_format = LV_FONT_FMT_TXT_PLAIN,
};

const lv_font_t lcd_temperature_compact = {
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = 33,
    .base_line = 1,
    .dsc = &compact_font,
};
