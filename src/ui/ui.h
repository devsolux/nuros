#pragma once

// Internal interface between the UI shell (screens.cpp), the home widget
// (home.cpp) and the settings pages (settings.cpp). UI task only.

#include <cstdint>
#include "app/controller.h"
#include "strings.h"
#include "theme.h"

namespace nuros::ui {

enum class Page : uint8_t {
    Home,
    Menu,
    Language,
    Location,
    DateTime,
    Prayer,
    Adjustments,
    Alerts,
    Display,
    Wifi,
    Device,
    Reset,
};

// First-run setup visits these pages in order before the first save.
constexpr Page kWizardSteps[] = {Page::Language, Page::Location, Page::DateTime, Page::Prayer};
constexpr int kWizardStepCount = sizeof(kWizardSteps) / sizeof(kWizardSteps[0]);

extern Snapshot state;  // Latest controller snapshot
extern Command draft;   // Settings being edited; committed only by Save
extern Page page;
extern bool wizard;     // First-run setup in progress
extern int wizard_step;

// Translation in the language being previewed (draft locale).
const char *t(Text key);

// Navigation and commands
void show(Page next);                         // Rebuild the screen for a page
void open_editor(Page next, Page return_to);  // Fresh draft, then show
void go_home();
void toast(Text message, bool error = false);
bool send(Request request);                   // Non-blocking; false when busy
void attach_keyboard(lv_obj_t *textarea, bool numeric);

// Home widget
void home_mount(lv_obj_t *screen);
void home_refresh();

// Settings pages
Text page_title(Page page);
bool page_is_editor(Page page);
void settings_build(Page page, lv_obj_t *body);
// Copies widget values into the draft. Returns Text::Count on success or the
// message to show for invalid input.
Text settings_collect(Page page);
void settings_refresh(Page page);  // Periodic status updates
void settings_reset_state();       // Called when a fresh draft starts

}  // namespace nuros::ui
