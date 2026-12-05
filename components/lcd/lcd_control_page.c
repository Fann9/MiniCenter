/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_control_page.h"

#include <string.h>

#include "motor.h"
#include "status_led.h"

extern const lv_font_t lcd_control_font;
extern const lv_font_t lcd_control_selected_font;

static const struct {
    const char *title;
    const char *options[3];
    int count;
} views[LCD_CONTROL_VIEW_COUNT] = {
    [LCD_CONTROL_OVERVIEW] = {"控制", {[LCD_CONTROL_ITEM_LIGHT] = "灯光", [LCD_CONTROL_ITEM_MOTOR] = "电机"}, 2},
    [LCD_CONTROL_LIGHT] = {"灯光", {[LCD_LIGHT_ITEM_OFF] = "关灯", [LCD_LIGHT_ITEM_ON] = "开灯"}, 2},
    [LCD_CONTROL_MOTOR] = {"电机", {[LCD_MOTOR_ITEM_STOP] = "停止", [LCD_MOTOR_ITEM_FORWARD] = "正转 1 秒",
                                  [LCD_MOTOR_ITEM_REVERSE] = "反转 1 秒"}, 3},
};

int lcd_control_option_count(lcd_control_view_t view)
{
    return views[view].count;
}

static lv_obj_t *create_label(lv_obj_t *screen, const char *text, uint32_t color)
{
    lv_obj_t *label = lv_label_create(screen);
    lv_obj_set_style_text_font(label, &lcd_control_font, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
    lv_label_set_text(label, text);
    return label;
}

static void update_status(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) {
        lv_label_set_text(label, text);
    }
}

static const char *light_status(void)
{
    const status_led_state_t state = status_led_get_state();
    if (state.automatic) {
        return state.on ? "自动 / 已开" : "自动 / 已关";
    }
    return state.on ? "手动 / 已开" : "手动 / 已关";
}

static const char *motor_status(void)
{
    switch (motor_get_state()) {
    case MOTOR_STOPPED:
        return "已停止";
    case MOTOR_FORWARD:
        return "正转输出";
    case MOTOR_REVERSE:
        return "反转输出";
    default:
        return "驱动不可用";
    }
}

lv_obj_t *lcd_control_page_create(lcd_control_page_t *page, lcd_control_view_t view)
{
    lv_obj_t *screen = lv_obj_create(NULL);
    if (!screen) {
        return NULL;
    }
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);

    page->view = view;
    page->selected = -1;
    lv_obj_t *title = create_label(screen, views[view].title, 0x242424);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 22, 13);
    for (int i = 0; i < lcd_control_option_count(view); ++i) {
        page->options[i] = create_label(screen, views[view].options[i], 0x858585);
    }
    page->status[0] = create_label(screen, "", 0x526171);
    if (view == LCD_CONTROL_OVERVIEW) {
        page->status[1] = create_label(screen, "", 0x526171);
        lv_obj_align(page->status[0], LV_ALIGN_RIGHT_MID, -22, -19);
        lv_obj_align(page->status[1], LV_ALIGN_RIGHT_MID, -22, 31);
    } else {
        lv_obj_align(page->status[0], LV_ALIGN_TOP_RIGHT, -22, 13);
    }
    return screen;
}

void lcd_control_page_update(lcd_control_page_t *page, int selected)
{
    const lcd_control_view_t view = page->view;
    if (page->selected != selected) {
        const int count = lcd_control_option_count(view);
        for (int i = 0; i < count; ++i) {
            lv_obj_t *label = page->options[i];
            const bool focused = i == selected;
            lv_obj_set_style_text_font(label, focused ? &lcd_control_selected_font : &lcd_control_font,
                                       LV_PART_MAIN);
            lv_obj_set_style_text_color(label, lv_color_hex(focused ? 0x161616 : 0x858585), LV_PART_MAIN);
            if (view == LCD_CONTROL_OVERVIEW) {
                lv_obj_align(label, LV_ALIGN_LEFT_MID, 22, -19 + 50 * i);
            } else {
                int row = i - selected;
                if (count == 3 && row != 0) {
                    row = (row + count) % count == 1 ? 1 : -1;
                }
                lv_obj_align(label, LV_ALIGN_CENTER, 0, 13 + 40 * row);
            }
        }
        page->selected = selected;
    }

    if (view == LCD_CONTROL_OVERVIEW) {
        update_status(page->status[0], light_status());
        update_status(page->status[1], motor_status());
    } else {
        update_status(page->status[0], view == LCD_CONTROL_LIGHT ? light_status() : motor_status());
    }
}
