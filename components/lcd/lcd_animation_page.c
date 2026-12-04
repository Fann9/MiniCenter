/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_animation_page.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"

#define CAPTION_WIDTH 160
#define CAPTION_HEIGHT 46

static const char *const TAG = "lcd_animation";
extern const uint8_t animation_caption_start[] asm("_binary_animation_caption_rgb565_start");
extern const uint8_t animation_caption_end[] asm("_binary_animation_caption_rgb565_end");

static const lv_image_dsc_t caption_image = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565,
        .w = CAPTION_WIDTH,
        .h = CAPTION_HEIGHT,
        .stride = CAPTION_WIDTH * 2,
    },
    .data_size = CAPTION_WIDTH * CAPTION_HEIGHT * 2,
    .data = animation_caption_start,
};

lv_obj_t *lcd_animation_page_create(lcd_animation_page_t *page)
{
    if ((uintptr_t)animation_caption_end - (uintptr_t)animation_caption_start != caption_image.data_size) {
        return NULL;
    }
    page->screen = lv_obj_create(NULL);
    if (!page->screen) {
        return NULL;
    }
    lv_obj_remove_flag(page->screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(page->screen, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(page->screen, LV_OPA_COVER, 0);

    lv_obj_t *caption = lv_image_create(page->screen);
    lv_image_set_src(caption, &caption_image);

    page->viewport = lv_obj_create(page->screen);
    lv_obj_remove_style_all(page->viewport);
    lv_obj_remove_flag(page->viewport, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_pos(page->viewport, CAPTION_WIDTH, 0);
    lv_obj_set_size(page->viewport, lv_display_get_horizontal_resolution(NULL) - CAPTION_WIDTH,
                    lv_display_get_vertical_resolution(NULL));
    lv_obj_set_style_bg_color(page->viewport, lv_color_hex(0x101216), 0);
    lv_obj_set_style_bg_opa(page->viewport, LV_OPA_COVER, 0);

    page->message = lv_label_create(page->viewport);
    lv_obj_set_width(page->message, lv_pct(90));
    lv_obj_set_style_text_color(page->message, lv_color_white(), 0);
    lv_obj_set_style_text_align(page->message, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(page->message);
    return page->screen;
}

void lcd_animation_page_stop(lcd_animation_page_t *page)
{
    if (page->gif) {
        lv_obj_delete(page->gif);
        page->gif = NULL;
    }
    if (page->source.data) {
        esp_partition_munmap(page->mapping);
        page->source.data = NULL;
    }
}

static void show_error(lcd_animation_page_t *page, const char *message)
{
    lcd_animation_page_stop(page);
    lv_label_set_text(page->message, message);
    lv_obj_remove_flag(page->message, LV_OBJ_FLAG_HIDDEN);
    ESP_LOGW(TAG, "%s", message);
}

void lcd_animation_page_start(lcd_animation_page_t *page)
{
#if LV_USE_GIF
    const esp_partition_t *partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                               ESP_PARTITION_SUBTYPE_ANY, "lcd_anim");
    const void *mapped = NULL;
    if (!partition || LCD_ANIMATION_BYTES > partition->size ||
        esp_partition_mmap(partition, 0, LCD_ANIMATION_BYTES, ESP_PARTITION_MMAP_DATA,
                           &mapped, &page->mapping) != ESP_OK) {
        show_error(page, "Flash GIF data with idf.py flash");
        return;
    }
    page->source.data = mapped;
    const uint8_t *bytes = mapped;
    if (LCD_ANIMATION_BYTES < 14 || (memcmp(bytes, "GIF89a", 6) && memcmp(bytes, "GIF87a", 6))) {
        show_error(page, "GIF data missing");
        return;
    }

    const unsigned width = bytes[6] | ((unsigned)bytes[7] << 8);
    const unsigned height = bytes[8] | ((unsigned)bytes[9] << 8);
    if (!width || !height || width > 128 || height > 122) {
        show_error(page, "GIF dimensions unsupported");
        return;
    }

    // LVGL stores one indexed pixel and one RGB565 pixel per canvas position.
    const size_t frame_bytes = width * height * 3;
    if (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < frame_bytes) {
        show_error(page, "Insufficient RAM for GIF");
        return;
    }
    page->gif = lv_gif_create(page->viewport);
    if (!page->gif || heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < frame_bytes) {
        show_error(page, "Insufficient RAM for GIF");
        return;
    }

    page->source.header.magic = LV_IMAGE_HEADER_MAGIC;
    page->source.header.cf = LV_COLOR_FORMAT_RAW;
    page->source.data_size = LCD_ANIMATION_BYTES;
    lv_gif_set_color_format(page->gif, LV_COLOR_FORMAT_RGB565);
    lv_gif_set_src(page->gif, &page->source);
    if (!lv_gif_is_loaded(page->gif)) {
        show_error(page, "GIF could not be decoded");
        return;
    }
    lv_gif_set_loop_count(page->gif, -1);
    // Fill the right panel without distorting the image and clip the excess at its edges.
    const uint32_t viewport_width = lv_display_get_horizontal_resolution(NULL) - CAPTION_WIDTH;
    const uint32_t viewport_height = lv_display_get_vertical_resolution(NULL);
    const uint32_t scale_x = (viewport_width * LV_SCALE_NONE + width - 1) / width;
    const uint32_t scale_y = (viewport_height * LV_SCALE_NONE + height - 1) / height;
    lv_image_set_scale(page->gif, LV_MAX(scale_x, scale_y));
    lv_obj_center(page->gif);
    lv_obj_add_flag(page->message, LV_OBJ_FLAG_HIDDEN);
#else
    show_error(page, "Enable LV_USE_GIF in sdkconfig");
#endif
}
