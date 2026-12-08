/* 20 px Noto Sans CJK SC Medium bitmap subset. See NotoSansCJK-OFL.txt. */

#include "lvgl.h"

/* ESP32/LVGL small format stores each glyph descriptor in eight little-endian bytes. */
_Static_assert(!LV_FONT_FMT_TXT_LARGE && sizeof(lv_font_fmt_txt_glyph_dsc_t) == 8,
               "LCD lyrics font requires LVGL's compact glyph descriptors");

extern const uint16_t glyph_map[] asm("_binary_lyrics_font_map_bin_start");
extern const lv_font_fmt_txt_glyph_dsc_t glyph_index[] asm("_binary_lyrics_font_index_bin_start");
extern const uint8_t glyph_pixels[] asm("_binary_lyrics_font_pixels_bin_start");

static const lv_font_fmt_txt_cmap_t lyrics_map = {
    .range_start = 0x0020,
    .range_length = 0xffe6 - 0x0020 + 1,
    .glyph_id_start = 1,
    .unicode_list = glyph_map,
    .list_length = 7898,
    .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY,
};

static const lv_font_fmt_txt_dsc_t lyrics_font = {
    .glyph_bitmap = glyph_pixels,
    .glyph_dsc = glyph_index,
    .cmaps = &lyrics_map,
    .cmap_num = 1,
    .bpp = 2,
    .bitmap_format = LV_FONT_FMT_TXT_PLAIN,
};

const lv_font_t lcd_lyrics_font = {
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = 26,
    .base_line = 5,
    .dsc = &lyrics_font,
};
