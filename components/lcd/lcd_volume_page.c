/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_volume_page.h"

#include "iis_voice.h"

extern const lv_font_t lcd_audio_font;

lv_obj_t *lcd_volume_page_create(lcd_volume_page_t *page)
{
    lv_obj_t *screen = lv_obj_create(NULL);
    if (!screen) {
        return NULL;
    }
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0xf8fafb), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(screen);
    lv_label_set_text(title, "音量");
    lv_obj_set_style_text_font(title, &lcd_audio_font, LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(0x203040), 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -42);

    page->value = lv_label_create(screen);
    lv_label_set_text(page->value, "0%");
#if LV_FONT_MONTSERRAT_22
    lv_obj_set_style_text_font(page->value, &lv_font_montserrat_22, 0);
#endif
    lv_obj_set_style_text_color(page->value, lv_color_hex(0x126e97), 0);
    lv_obj_align(page->value, LV_ALIGN_CENTER, 0, -10);

    page->bar = lv_bar_create(screen);
    lv_bar_set_range(page->bar, 0, IIS_AUDIO_VOLUME_MAX);
    lv_obj_set_size(page->bar, 224, 16);
    lv_obj_align(page->bar, LV_ALIGN_CENTER, 0, 24);
    lv_obj_set_style_bg_color(page->bar, lv_color_hex(0xdfebf2), LV_PART_MAIN);
    lv_obj_set_style_bg_color(page->bar, lv_color_hex(0x126e97), LV_PART_INDICATOR);
    lcd_volume_page_update(page);
    return screen;
}

void lcd_volume_page_update(lcd_volume_page_t *page)
{
    const int volume = iis_audio_get_volume();
    if (lv_bar_get_value(page->bar) != volume) {
        lv_bar_set_value(page->bar, volume, LV_ANIM_OFF);
        lv_label_set_text_fmt(page->value, "%d%%", volume);
    }
}

