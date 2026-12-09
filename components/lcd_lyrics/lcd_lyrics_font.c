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

/* The two heading sizes resample the same CJK atlas into LVGL's glyph buffer. */
static int32_t scale_metric(int32_t value, unsigned percent)
{
    const int32_t sign = value < 0 ? -1 : 1;
    return sign * ((value * sign * (int32_t)percent + 50) / 100);
}

static bool scaled_glyph_dsc(const lv_font_t *font, lv_font_glyph_dsc_t *glyph,
                             uint32_t letter, uint32_t next)
{
    if (!lv_font_get_glyph_dsc_fmt_txt(&lcd_lyrics_font, glyph, letter, next)) {
        return false;
    }
    const unsigned percent = *(const uint8_t *)font->dsc;
    glyph->adv_w = scale_metric(glyph->adv_w, percent);
    glyph->box_w = scale_metric(glyph->box_w, percent);
    glyph->box_h = scale_metric(glyph->box_h, percent);
    glyph->ofs_x = scale_metric(glyph->ofs_x, percent);
    glyph->ofs_y = scale_metric(glyph->ofs_y, percent);
    glyph->format = LV_FONT_GLYPH_FORMAT_A8;
    return true;
}

static unsigned glyph_alpha(const uint8_t *bitmap, unsigned pixel)
{
    return ((bitmap[pixel / 4] >> (6 - 2 * (pixel % 4))) & 3) * 85;
}

static unsigned sample_coord(unsigned index, unsigned source, unsigned target)
{
    const int32_t coord = (int32_t)((2 * index + 1) * source * 128 / target) - 128;
    return (unsigned)LV_CLAMP(0, coord, (int32_t)((source - 1) * 256));
}

static const void *scaled_glyph_bitmap(lv_font_glyph_dsc_t *glyph, lv_draw_buf_t *buffer)
{
    const lv_font_fmt_txt_glyph_dsc_t *source = &glyph_index[glyph->gid.index];
    if (!buffer || !glyph->box_w || !glyph->box_h || !source->box_w || !source->box_h) {
        return NULL;
    }
    const uint8_t *bitmap = glyph_pixels + source->bitmap_index;
    uint8_t *row = buffer->data;
    for (unsigned y = 0; y < glyph->box_h; ++y) {
        const unsigned sy = sample_coord(y, source->box_h, glyph->box_h);
        const unsigned y0 = sy / 256;
        const unsigned y1 = LV_MIN(y0 + 1, source->box_h - 1U);
        const unsigned fy = sy % 256;
        for (unsigned x = 0; x < glyph->box_w; ++x) {
            const unsigned sx = sample_coord(x, source->box_w, glyph->box_w);
            const unsigned x0 = sx / 256;
            const unsigned x1 = LV_MIN(x0 + 1, source->box_w - 1U);
            const unsigned fx = sx % 256;
            const unsigned upper = glyph_alpha(bitmap, y0 * source->box_w + x0) * (256 - fx) +
                                   glyph_alpha(bitmap, y0 * source->box_w + x1) * fx;
            const unsigned lower = glyph_alpha(bitmap, y1 * source->box_w + x0) * (256 - fx) +
                                   glyph_alpha(bitmap, y1 * source->box_w + x1) * fx;
            row[x] = (uint8_t)((upper * (256 - fy) + lower * fy + 32768) >> 16);
        }
        row += buffer->header.stride;
    }
    lv_draw_buf_flush_cache(buffer, NULL);
    return buffer;
}

static const uint8_t title_scale = 80;
static const uint8_t artist_scale = 60;

const lv_font_t lcd_title_font = {
    .get_glyph_dsc = scaled_glyph_dsc,
    .get_glyph_bitmap = scaled_glyph_bitmap,
    .line_height = 21,
    .base_line = 4,
    .dsc = &title_scale,
};

const lv_font_t lcd_artist_font = {
    .get_glyph_dsc = scaled_glyph_dsc,
    .get_glyph_bitmap = scaled_glyph_bitmap,
    .line_height = 16,
    .base_line = 3,
    .dsc = &artist_scale,
};
