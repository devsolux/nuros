# Widget development

The UI shell in `screens.cpp` owns the screen, top bar, status line, body container, keyboard, settings pages, navigation, the visual alert notice and backlight dimming. Feature modules plug into the shell as widgets. Version 1.0.0 registers one widget: the prayer schedule. [Shell and registry](../src/ui/screens.cpp)

## Lifecycle

```cpp
struct Widget {
    Text title;          // Semantic key shown in the top bar
    void (*mount)();     // Create children under the shell's body container
    void (*refresh)();   // Update existing objects from the latest snapshot
};
```

- **Mount** runs each time the home page is built (navigation or language change). Create LVGL objects only under `body` and apply the shared theme styles.
- **Refresh** runs every 250 ms while the widget is visible. Read the snapshot, update existing labels with `set_text()` (which skips unchanged text to avoid redraws) and avoid creating or deleting objects.
- **Unmount** is implicit: navigation loads a new screen and deletes the previous tree asynchronously. A widget must not hold non-LVGL resources across screens; request such work from a service instead.

## Rules for new modules

- Define the module's state and inputs first. Business logic belongs in a platform-independent module with host tests, not in rendering code.
- Reuse shared services: the controller snapshot for time and schedule, preferences for persistent settings, `tr()` for text and the media service for audio. Do not create a second scheduler, clock or playback path.
- Only the main task calls LVGL. Request background work through a bounded command; never block in draw, event or timer callbacks.
- Use semantic message keys for every visible string and check font coverage. Use the theme styles and fonts instead of local colors.
- Budget fonts, stack and LVGL memory before enabling a module. When more than one widget exists, add an explicit navigation control to choose between them.

Calendar, weather, reminder and Quran modules are possible future extensions; none is implemented in 1.0.0. [Architecture](ARCHITECTURE.md) · [Internationalization](INTERNATIONALIZATION.md)
