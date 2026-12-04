/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_playback_page.h"

extern const lv_font_t lcd_audio_font;
extern const lv_font_t lcd_audio_selected_font;

lv_obj_t *lcd_playback_page_create(lv_obj_t **roller, uint32_t option)
{
    lv_obj_t *screen = lv_obj_create(NULL);
    if (!screen) {
        return NULL;
    }
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);

    lv_obj_t *selector = lv_roller_create(screen);
    lv_obj_set_style_text_font(selector, &lcd_audio_font, LV_PART_MAIN);
    lv_obj_set_style_text_font(selector, &lcd_audio_selected_font, LV_PART_SELECTED);
    lv_obj_set_style_text_align(selector, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_align(selector, LV_TEXT_ALIGN_CENTER, LV_PART_SELECTED);
    lv_obj_set_style_text_line_space(selector, 26, LV_PART_MAIN);
    lv_obj_set_style_text_color(selector, lv_color_hex(0x858585), LV_PART_MAIN);
    lv_obj_set_style_text_color(selector, lv_color_hex(0x161616), LV_PART_SELECTED);
    lv_obj_set_style_bg_opa(selector, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(selector, LV_OPA_TRANSP, LV_PART_SELECTED);
    lv_obj_set_style_border_width(selector, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(selector, 0, LV_PART_MAIN);
    lv_obj_set_style_anim_duration(selector, 170, LV_PART_MAIN);
    // Repeat the pair so LVGL can distinguish the two scroll directions when wrapping.
    lv_roller_set_options(selector, "语音播报\n春日影\n语音播报\n春日影", LV_ROLLER_MODE_INFINITE);
    lv_roller_set_visible_row_count(selector, 3);
    lv_obj_set_width(selector, 260);
    lv_obj_center(selector);
    lv_roller_set_selected(selector, option, LV_ANIM_OFF);

    *roller = selector;
    return screen;
}

void lcd_playback_page_select(lv_obj_t *roller, uint32_t option)
{
    if (lv_roller_get_selected(roller) != option) {
        lv_roller_set_selected(roller, option, LV_ANIM_ON);
    }
}
