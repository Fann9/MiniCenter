/* Glyphs rasterized from Noto Sans CJK SC Medium. See NotoSansCJK-OFL.txt. */

#include "lvgl.h"

extern const uint8_t control_glyphs[] asm("_binary_control_glyphs_bin_start");

static const lv_font_fmt_txt_glyph_dsc_t regular_glyphs[] = {
    {0},
    {.bitmap_index = 0, .adv_w = 65, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0}, /* space */
    {.bitmap_index = 0, .adv_w = 112, .box_w = 7, .box_h = 18, .ofs_x = 0, .ofs_y = -3}, /* / */
    {.bitmap_index = 63, .adv_w = 164, .box_w = 9, .box_h = 14, .ofs_x = 1, .ofs_y = 0}, /* 1 */
    {.bitmap_index = 126, .adv_w = 288, .box_w = 18, .box_h = 17, .ofs_x = 0, .ofs_y = -2}, /* 不 */
    {.bitmap_index = 279, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 停 */
    {.bitmap_index = 441, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 光 */
    {.bitmap_index = 603, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 关 */
    {.bitmap_index = 765, .adv_w = 288, .box_w = 16, .box_h = 18, .ofs_x = 1, .ofs_y = -2}, /* 出 */
    {.bitmap_index = 909, .adv_w = 288, .box_w = 17, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 制 */
    {.bitmap_index = 1062, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 动 */
    {.bitmap_index = 1224, .adv_w = 288, .box_w = 17, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 反 */
    {.bitmap_index = 1377, .adv_w = 288, .box_w = 18, .box_h = 17, .ofs_x = 0, .ofs_y = -2}, /* 可 */
    {.bitmap_index = 1530, .adv_w = 288, .box_w = 17, .box_h = 16, .ofs_x = 1, .ofs_y = -1}, /* 已 */
    {.bitmap_index = 1666, .adv_w = 288, .box_w = 18, .box_h = 17, .ofs_x = 0, .ofs_y = -2}, /* 开 */
    {.bitmap_index = 1819, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 手 */
    {.bitmap_index = 1981, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 控 */
    {.bitmap_index = 2143, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 机 */
    {.bitmap_index = 2305, .adv_w = 288, .box_w = 18, .box_h = 17, .ofs_x = 0, .ofs_y = -1}, /* 止 */
    {.bitmap_index = 2458, .adv_w = 288, .box_w = 18, .box_h = 16, .ofs_x = 0, .ofs_y = -1}, /* 正 */
    {.bitmap_index = 2602, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 灯 */
    {.bitmap_index = 2764, .adv_w = 288, .box_w = 17, .box_h = 17, .ofs_x = 0, .ofs_y = -2}, /* 用 */
    {.bitmap_index = 2909, .adv_w = 288, .box_w = 16, .box_h = 18, .ofs_x = 2, .ofs_y = -2}, /* 电 */
    {.bitmap_index = 3053, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 秒 */
    {.bitmap_index = 3215, .adv_w = 288, .box_w = 14, .box_h = 18, .ofs_x = 2, .ofs_y = -2}, /* 自 */
    {.bitmap_index = 3341, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 转 */
    {.bitmap_index = 3503, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 输 */
    {.bitmap_index = 3665, .adv_w = 288, .box_w = 18, .box_h = 18, .ofs_x = 0, .ofs_y = -2}, /* 驱 */
};

static const lv_font_fmt_txt_cmap_t regular_cmaps[] = {
    {.range_start = 0x0020, .range_length = 1, .glyph_id_start = 1, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x002f, .range_length = 1, .glyph_id_start = 2, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x0031, .range_length = 1, .glyph_id_start = 3, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x4e0d, .range_length = 1, .glyph_id_start = 4, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x505c, .range_length = 1, .glyph_id_start = 5, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x5149, .range_length = 1, .glyph_id_start = 6, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x5173, .range_length = 1, .glyph_id_start = 7, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x51fa, .range_length = 1, .glyph_id_start = 8, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x5236, .range_length = 1, .glyph_id_start = 9, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x52a8, .range_length = 1, .glyph_id_start = 10, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x53cd, .range_length = 1, .glyph_id_start = 11, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x53ef, .range_length = 1, .glyph_id_start = 12, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x5df2, .range_length = 1, .glyph_id_start = 13, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x5f00, .range_length = 1, .glyph_id_start = 14, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x624b, .range_length = 1, .glyph_id_start = 15, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x63a7, .range_length = 1, .glyph_id_start = 16, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x673a, .range_length = 1, .glyph_id_start = 17, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x6b62, .range_length = 1, .glyph_id_start = 18, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x6b63, .range_length = 1, .glyph_id_start = 19, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x706f, .range_length = 1, .glyph_id_start = 20, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x7528, .range_length = 1, .glyph_id_start = 21, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x7535, .range_length = 1, .glyph_id_start = 22, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x79d2, .range_length = 1, .glyph_id_start = 23, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x81ea, .range_length = 1, .glyph_id_start = 24, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x8f6c, .range_length = 1, .glyph_id_start = 25, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x8f93, .range_length = 1, .glyph_id_start = 26, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x9a71, .range_length = 1, .glyph_id_start = 27, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
};

static const lv_font_fmt_txt_dsc_t regular_font = {
    .glyph_bitmap = control_glyphs,
    .glyph_dsc = regular_glyphs,
    .cmaps = regular_cmaps,
    .cmap_num = sizeof(regular_cmaps) / sizeof(regular_cmaps[0]),
    .bpp = 4,
    .bitmap_format = LV_FONT_FMT_TXT_PLAIN,
};

const lv_font_t lcd_control_font = {
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = 21,
    .base_line = 4,
    .dsc = &regular_font,
};

static const lv_font_fmt_txt_glyph_dsc_t selected_glyphs[] = {
    {0},
    {.bitmap_index = 3827, .adv_w = 94, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0}, /* space */
    {.bitmap_index = 3827, .adv_w = 237, .box_w = 12, .box_h = 19, .ofs_x = 2, .ofs_y = 0}, /* 1 */
    {.bitmap_index = 3941, .adv_w = 416, .box_w = 25, .box_h = 26, .ofs_x = 0, .ofs_y = -3}, /* 停 */
    {.bitmap_index = 4266, .adv_w = 416, .box_w = 26, .box_h = 26, .ofs_x = 0, .ofs_y = -3}, /* 光 */
    {.bitmap_index = 4604, .adv_w = 416, .box_w = 25, .box_h = 26, .ofs_x = 1, .ofs_y = -3}, /* 关 */
    {.bitmap_index = 4929, .adv_w = 416, .box_w = 24, .box_h = 26, .ofs_x = 1, .ofs_y = -3}, /* 反 */
    {.bitmap_index = 5241, .adv_w = 416, .box_w = 24, .box_h = 24, .ofs_x = 1, .ofs_y = -3}, /* 开 */
    {.bitmap_index = 5529, .adv_w = 416, .box_w = 26, .box_h = 26, .ofs_x = 0, .ofs_y = -3}, /* 机 */
    {.bitmap_index = 5867, .adv_w = 416, .box_w = 24, .box_h = 24, .ofs_x = 1, .ofs_y = -1}, /* 止 */
    {.bitmap_index = 6155, .adv_w = 416, .box_w = 24, .box_h = 23, .ofs_x = 1, .ofs_y = -2}, /* 正 */
    {.bitmap_index = 6431, .adv_w = 416, .box_w = 25, .box_h = 26, .ofs_x = 1, .ofs_y = -3}, /* 灯 */
    {.bitmap_index = 6756, .adv_w = 416, .box_w = 23, .box_h = 25, .ofs_x = 3, .ofs_y = -2}, /* 电 */
    {.bitmap_index = 7044, .adv_w = 416, .box_w = 25, .box_h = 26, .ofs_x = 0, .ofs_y = -3}, /* 秒 */
    {.bitmap_index = 7369, .adv_w = 416, .box_w = 25, .box_h = 26, .ofs_x = 0, .ofs_y = -3}, /* 转 */
};

static const lv_font_fmt_txt_cmap_t selected_cmaps[] = {
    {.range_start = 0x0020, .range_length = 1, .glyph_id_start = 1, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x0031, .range_length = 1, .glyph_id_start = 2, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x505c, .range_length = 1, .glyph_id_start = 3, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x5149, .range_length = 1, .glyph_id_start = 4, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x5173, .range_length = 1, .glyph_id_start = 5, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x53cd, .range_length = 1, .glyph_id_start = 6, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x5f00, .range_length = 1, .glyph_id_start = 7, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x673a, .range_length = 1, .glyph_id_start = 8, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x6b62, .range_length = 1, .glyph_id_start = 9, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x6b63, .range_length = 1, .glyph_id_start = 10, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x706f, .range_length = 1, .glyph_id_start = 11, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x7535, .range_length = 1, .glyph_id_start = 12, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x79d2, .range_length = 1, .glyph_id_start = 13, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x8f6c, .range_length = 1, .glyph_id_start = 14, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
};

static const lv_font_fmt_txt_dsc_t selected_font = {
    .glyph_bitmap = control_glyphs,
    .glyph_dsc = selected_glyphs,
    .cmaps = selected_cmaps,
    .cmap_num = sizeof(selected_cmaps) / sizeof(selected_cmaps[0]),
    .bpp = 4,
    .bitmap_format = LV_FONT_FMT_TXT_PLAIN,
};

const lv_font_t lcd_control_selected_font = {
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = 31,
    .base_line = 6,
    .dsc = &selected_font,
};
