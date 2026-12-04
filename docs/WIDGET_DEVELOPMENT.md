# UI and widget development

The interface is designed for the 4-inch 480 × 480 touch panel: large touch targets (at least 52 px), a 96 px clock, high-contrast dark and light palettes, and one consistent component set. Only the main task calls LVGL.

![Home screen, dark theme](images/home-dark.png) ![Settings menu](images/settings.png) ![First-run setup](images/setup.png)

## Source layout

| File | Responsibility |
| --- | --- |
| `src/ui/theme.*` | Palettes, fonts, shared styles and widget factories (`card`, `row`, `column`, `button`, `icon_button`, `text`). |
| `src/ui/screens.cpp` | Shell: screen lifecycle, navigation, page header, setup wizard frame, keyboard, toasts, prayer alert overlay, SD format dialog ([Storage](STORAGE.md#format-recovery)), theme selection, backlight dimming and the widget registry. |
| `src/ui/home.cpp` | Prayer widget: status bar, clock, Hijri date, next-prayer card and the daily grid. |
| `src/ui/settings.cpp` | Settings menu, editor pages and setup steps. |
| `src/ui/ui.h` | Internal interface shared by those files. |
| `src/ui/strings.*`, `messages.inc` | Translations and locale-aware formatting (platform independent, host tested). |

## Interaction model

- **Home** shows the information at a glance; the gear opens **Settings**. When the clock is invalid or no schedule exists, the next-prayer card offers a direct action (**Set clock** or **Location**).
- **Settings** is a list of sections with the current value as subtitle. Each editor page edits a draft: **Save** in the header validates and commits it, the back arrow discards it. Invalid input and results appear as toasts.
- **First-run setup** has three steps: language, Wi-Fi, and **Almost done**, a summary of the place, time zone, date and time, and calculation method whose rows open the matching pages. With Wi-Fi the summary fills itself; **Skip** leads through the time zone search instead. No SD card is needed.
- A **prayer alert** opens a full-screen card with the prayer name and time; **Dismiss** also stops playback.
- After two minutes without touch, settings pages return to Home and discard the draft. When the screen is dimmed, the first tap only wakes it.
- **Appearance** is Auto (dark from Maghrib to sunrise), Dark or Light. Language, theme and brightness changes preview immediately.

## Widgets

```cpp
struct Widget {
    Text title;                     // Semantic title
    void (*mount)(lv_obj_t *screen); // Create objects on the home screen
    void (*refresh)();               // Update them from the latest snapshot
};
```

- **Mount** runs whenever the home screen is built (navigation, language or theme change).
- **Refresh** runs every 250 ms. Update existing objects only when values change (`set_text()`, guarded style and visibility changes); every style change invalidates and redraws the object.
- **Unmount** is implicit: navigation loads a new screen and deletes the previous tree asynchronously. A widget must not hold non-LVGL resources across screens.

## Rules

- Define state and inputs first. Business logic belongs in a platform-independent module with host tests, not in rendering code.
- Reuse shared services: the controller snapshot for time and schedule, preferences for persistent settings, `tr()` for text and the media service for audio. Do not create a second scheduler, clock or playback path.
- Request background work through a bounded command; never block in draw, event or timer callbacks.
- A handler that reads a control's value must run after the control has changed it. A button matrix reports a change on press unless `LV_BUTTONMATRIX_CTRL_CLICK_TRIG` is set, but selects the tapped button only on release; the `segmented()` factory sets that flag.
- Use theme styles, palette colors and factories instead of local colors and sizes.
- Put numbers (times, dates, countdowns) in their own left-to-right labels and let flex rows mirror the layout for Arabic. LVGL's bidirectional algorithm misorders digits and separators inside mixed right-to-left labels.
- Use semantic message keys for every visible string, then run the font coverage check.
- Budget fonts, stack and LVGL memory before enabling a module.

## Previewing without hardware

`tools/ui-preview` compiles the unmodified UI sources with LVGL on the workstation, feeds representative snapshots and writes PNG files for every page, theme and several locales. Use it to review layout, clipping and right-to-left behavior before testing on the panel. It does not replace checks of colors, touch and performance on the real display. [Development](DEVELOPMENT.md#ui-preview)

Calendar, weather, reminder and Quran modules are possible future extensions; none is implemented in 1.0.0. [Architecture](ARCHITECTURE.md) · [Internationalization](INTERNATIONALIZATION.md)
