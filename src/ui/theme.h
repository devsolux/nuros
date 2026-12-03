#pragma once

// Visual design system: palette, fonts, shared styles and widget factories.
// Only the UI task may call these functions.

#include "lvgl.h"

namespace nuros::ui {

struct Palette {
    lv_color_t background;   // Screen
    lv_color_t surface;      // Cards and list rows
    lv_color_t surface_alt;  // Pressed rows, inactive tracks
    lv_color_t text;
    lv_color_t muted;        // Secondary text
    lv_color_t accent;       // Primary actions and the current prayer
    lv_color_t accent_soft;  // Tinted background of the current prayer
    lv_color_t on_accent;    // Text on accent
    lv_color_t gold;         // Next prayer
    lv_color_t danger;
    lv_color_t divider;
};

extern Palette palette;
extern lv_font_t font_body;     // 20 px multilingual
extern lv_font_t font_heading;  // 28 px multilingual
extern const lv_font_t *font_clock;  // 96 px digits

// Style objects; property values follow the active palette.
extern lv_style_t style_screen, style_card, style_current, style_next, style_muted, style_heading,
    style_button, style_button_secondary, style_button_danger, style_icon_button, style_row, style_toast,
    style_backdrop, style_header, style_input;

constexpr int kScreenSize = 480;
constexpr int kPad = 16;
constexpr int kGap = 12;
constexpr int kRadius = 16;
constexpr int kHeaderHeight = 64;
constexpr int kTouchTarget = 52;

void theme_init(lv_display_t *display);
// Switches palette and LVGL's default widget theme. Existing objects update
// through lv_obj_report_style_change(); callers rebuild screens as needed.
void theme_apply(bool dark);
bool theme_is_dark();

// Factories. All return the created object.
lv_obj_t *column(lv_obj_t *parent, int gap = kGap);
lv_obj_t *row(lv_obj_t *parent, int gap = kGap);
lv_obj_t *card(lv_obj_t *parent);
lv_obj_t *text(lv_obj_t *parent, const char *value, const lv_style_t *style = nullptr);
lv_obj_t *wrapped_text(lv_obj_t *parent, const char *value, const lv_style_t *style = nullptr);
lv_obj_t *button(lv_obj_t *parent, const char *label, lv_event_cb_t callback, void *user_data = nullptr,
                 const lv_style_t *style = &style_button);
lv_obj_t *icon_button(lv_obj_t *parent, const char *symbol, lv_event_cb_t callback, void *user_data = nullptr);
// Non-interactive symbol on a tinted circle, used at the top of dialogs.
lv_obj_t *icon_badge(lv_obj_t *parent, const char *symbol, lv_color_t color);
void set_text(lv_obj_t *label, const char *value);

}  // namespace nuros::ui
