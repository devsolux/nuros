#include "theme.h"

#include <cstring>
#include <initializer_list>

LV_FONT_DECLARE(nuros_font_20);
LV_FONT_DECLARE(nuros_font_28);
LV_FONT_DECLARE(nuros_clock_96);

namespace nuros::ui {

Palette palette;
lv_font_t font_body;
lv_font_t font_heading;
const lv_font_t *font_clock = &nuros_clock_96;

lv_style_t style_screen, style_card, style_current, style_next, style_muted, style_heading, style_button,
    style_button_secondary, style_button_danger, style_icon_button, style_row, style_toast, style_backdrop,
    style_header, style_input;

namespace {

lv_display_t *active_display;
bool dark_active = true;
bool initialized;

const Palette kDark = {
    lv_color_hex(0x0B1416), lv_color_hex(0x16242A), lv_color_hex(0x223640), lv_color_hex(0xECF2F0),
    lv_color_hex(0x8FA5A1), lv_color_hex(0x2BB39A), lv_color_hex(0x163F38), lv_color_hex(0x04201B),
    lv_color_hex(0xE2B458), lv_color_hex(0xE5675C), lv_color_hex(0x263A42),
};

const Palette kLight = {
    lv_color_hex(0xF2F0E9), lv_color_hex(0xFFFFFF), lv_color_hex(0xE4EAE7), lv_color_hex(0x13201E),
    lv_color_hex(0x5A6B67), lv_color_hex(0x15806C), lv_color_hex(0xD3EDE5), lv_color_hex(0xFFFFFF),
    lv_color_hex(0xB07A1E), lv_color_hex(0xC0392B), lv_color_hex(0xD9E0DD),
};

// The generated multilingual fonts reserve vertical room for rare stacked
// Arabic marks (line height 40/55). These metrics still cover regular Arabic,
// Latin with diacritics and Han glyphs while keeping layouts compact.
void set_metrics()
{
    font_body = nuros_font_20;
    font_body.fallback = &lv_font_montserrat_20;
    font_body.line_height = 30;
    font_body.base_line = 8;
    font_heading = nuros_font_28;
    font_heading.fallback = &lv_font_montserrat_28;
    font_heading.line_height = 42;
    font_heading.base_line = 11;
}

void build_styles()
{
    const Palette &p = palette;
    lv_style_set_bg_color(&style_screen, p.background);
    lv_style_set_bg_opa(&style_screen, LV_OPA_COVER);
    lv_style_set_text_color(&style_screen, p.text);
    lv_style_set_text_font(&style_screen, &font_body);
    lv_style_set_pad_all(&style_screen, 0);
    lv_style_set_border_width(&style_screen, 0);

    lv_style_set_bg_color(&style_card, p.surface);
    lv_style_set_bg_opa(&style_card, LV_OPA_COVER);
    lv_style_set_radius(&style_card, kRadius);
    lv_style_set_border_width(&style_card, 0);
    lv_style_set_pad_hor(&style_card, 16);
    lv_style_set_pad_ver(&style_card, 12);
    lv_style_set_pad_row(&style_card, 8);
    lv_style_set_text_color(&style_card, p.text);

    lv_style_set_bg_color(&style_current, p.accent_soft);
    lv_style_set_bg_opa(&style_current, LV_OPA_COVER);
    lv_style_set_border_color(&style_current, p.accent);
    lv_style_set_border_width(&style_current, 2);

    lv_style_set_border_color(&style_next, p.gold);
    lv_style_set_border_width(&style_next, 2);

    lv_style_set_text_color(&style_muted, p.muted);
    lv_style_set_text_font(&style_heading, &font_heading);

    lv_style_set_bg_color(&style_button, p.accent);
    lv_style_set_bg_opa(&style_button, LV_OPA_COVER);
    lv_style_set_text_color(&style_button, p.on_accent);
    lv_style_set_radius(&style_button, 14);
    lv_style_set_pad_hor(&style_button, 20);
    lv_style_set_pad_ver(&style_button, 12);
    lv_style_set_shadow_width(&style_button, 0);
    lv_style_set_border_width(&style_button, 0);
    lv_style_set_min_height(&style_button, kTouchTarget);

    lv_style_set_bg_color(&style_button_secondary, p.surface_alt);
    lv_style_set_text_color(&style_button_secondary, p.text);

    lv_style_set_bg_color(&style_button_danger, p.danger);
    lv_style_set_text_color(&style_button_danger, lv_color_white());

    lv_style_set_bg_opa(&style_icon_button, LV_OPA_TRANSP);
    lv_style_set_bg_color(&style_icon_button, p.surface_alt);
    lv_style_set_text_color(&style_icon_button, p.text);
    lv_style_set_text_font(&style_icon_button, &font_heading);
    lv_style_set_radius(&style_icon_button, LV_RADIUS_CIRCLE);
    lv_style_set_border_width(&style_icon_button, 0);
    lv_style_set_shadow_width(&style_icon_button, 0);

    lv_style_set_bg_color(&style_row, p.surface);
    lv_style_set_bg_opa(&style_row, LV_OPA_COVER);
    lv_style_set_radius(&style_row, 14);
    lv_style_set_border_width(&style_row, 0);
    lv_style_set_pad_hor(&style_row, 16);
    lv_style_set_pad_ver(&style_row, 12);
    lv_style_set_pad_column(&style_row, 14);
    lv_style_set_min_height(&style_row, 64);
    lv_style_set_text_color(&style_row, p.text);

    lv_style_set_bg_color(&style_toast, p.text);
    lv_style_set_bg_opa(&style_toast, LV_OPA_COVER);
    lv_style_set_text_color(&style_toast, p.background);
    lv_style_set_radius(&style_toast, LV_RADIUS_CIRCLE);
    lv_style_set_pad_hor(&style_toast, 22);
    lv_style_set_pad_ver(&style_toast, 12);
    lv_style_set_text_font(&style_toast, &font_body);

    lv_style_set_bg_color(&style_backdrop, lv_color_black());
    lv_style_set_bg_opa(&style_backdrop, LV_OPA_70);

    lv_style_set_bg_color(&style_header, p.background);
    lv_style_set_bg_opa(&style_header, LV_OPA_COVER);
    lv_style_set_border_side(&style_header, LV_BORDER_SIDE_BOTTOM);
    lv_style_set_border_color(&style_header, p.divider);
    lv_style_set_border_width(&style_header, 1);
    lv_style_set_pad_hor(&style_header, 8);
    lv_style_set_pad_column(&style_header, 4);
    lv_style_set_text_font(&style_header, &font_heading);

    lv_style_set_bg_color(&style_input, p.background);
    lv_style_set_bg_opa(&style_input, LV_OPA_COVER);
    lv_style_set_border_color(&style_input, p.divider);
    lv_style_set_border_width(&style_input, 1);
    lv_style_set_radius(&style_input, 12);
    lv_style_set_text_color(&style_input, p.text);
    lv_style_set_pad_hor(&style_input, 14);
    lv_style_set_pad_ver(&style_input, 10);
}

void init_styles()
{
    for (lv_style_t *style : {&style_screen, &style_card, &style_current, &style_next, &style_muted, &style_heading,
                              &style_button, &style_button_secondary, &style_button_danger, &style_icon_button,
                              &style_row, &style_toast, &style_backdrop, &style_header, &style_input}) {
        lv_style_init(style);
    }
}

}  // namespace

void theme_init(lv_display_t *display)
{
    active_display = display;
    init_styles();
    initialized = true;
    theme_apply(true);
}

void theme_apply(bool dark)
{
    dark_active = dark;
    palette = dark ? kDark : kLight;
    set_metrics();
    build_styles();
    lv_theme_t *theme = lv_theme_default_init(active_display, palette.accent, palette.gold, dark, &font_body);
    if (theme) lv_display_set_theme(active_display, theme);
    if (initialized) lv_obj_report_style_change(nullptr);
}

bool theme_is_dark() { return dark_active; }

lv_obj_t *column(lv_obj_t *parent, int gap)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(obj, gap, 0);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);  // Let taps reach the parent
    return obj;
}

lv_obj_t *row(lv_obj_t *parent, int gap)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(obj, gap, 0);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);  // Let taps reach the parent
    return obj;
}

lv_obj_t *card(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_add_style(obj, &style_card, LV_PART_MAIN);
    lv_obj_set_size(obj, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);  // Let taps reach the parent
    return obj;
}

lv_obj_t *text(lv_obj_t *parent, const char *value, const lv_style_t *style)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, value);
    if (style) lv_obj_add_style(label, style, LV_PART_MAIN);
    return label;
}

lv_obj_t *wrapped_text(lv_obj_t *parent, const char *value, const lv_style_t *style)
{
    lv_obj_t *label = text(parent, value, style);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    return label;
}

lv_obj_t *button(lv_obj_t *parent, const char *label, lv_event_cb_t callback, void *user_data,
                 const lv_style_t *style)
{
    lv_obj_t *obj = lv_button_create(parent);
    lv_obj_add_style(obj, &style_button, LV_PART_MAIN);
    if (style && style != &style_button) lv_obj_add_style(obj, style, LV_PART_MAIN);
    lv_obj_t *caption = lv_label_create(obj);
    lv_label_set_text(caption, label);
    lv_obj_center(caption);
    if (callback) lv_obj_add_event_cb(obj, callback, LV_EVENT_CLICKED, user_data);
    return obj;
}

lv_obj_t *icon_button(lv_obj_t *parent, const char *symbol, lv_event_cb_t callback, void *user_data)
{
    lv_obj_t *obj = lv_button_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_add_style(obj, &style_icon_button, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_size(obj, kTouchTarget, kTouchTarget);
    lv_obj_t *icon = lv_label_create(obj);
    lv_label_set_text(icon, symbol);
    lv_obj_center(icon);
    if (callback) lv_obj_add_event_cb(obj, callback, LV_EVENT_CLICKED, user_data);
    return obj;
}

lv_obj_t *icon_badge(lv_obj_t *parent, const char *symbol, lv_color_t color)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, 64, 64);
    lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(obj, color, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_20, 0);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);
    lv_obj_t *icon = text(obj, symbol, &style_heading);
    lv_obj_set_style_text_color(icon, color, 0);
    lv_obj_center(icon);
    return obj;
}

void set_text(lv_obj_t *label, const char *value)
{
    if (std::strcmp(lv_label_get_text(label), value) != 0) lv_label_set_text(label, value);
}

}  // namespace nuros::ui
