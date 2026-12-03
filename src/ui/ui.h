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
    Format,  // Confirmation and progress of a user-requested SD card format
    Adhan,   // Recording picker; edits the Alerts draft and returns there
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
// Non-blocking; false when busy. storage_token accompanies Request::FormatCard.
bool send(Request request, uint32_t storage_token = 0);
// Fire-and-forget media request: Preview of `preview` (an asset name, or
// empty for the chime) at the draft's volume, or StopPreview. The latest one
// is delivered even when the command slot is busy at first.
void media_request(Request request, const char *preview = nullptr);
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
// Prepares the Adhan picker (Page::Adhan) for the Adhan or the Fajr Adhan.
void settings_select_picker(bool fajr);
bool settings_busy();              // True while the page must not be left

// microSD presentation shared by the settings pages and the format dialog
Text storage_fault_text(const StorageInfo &info);
void storage_size_text(char *out, size_t size, uint64_t bytes);  // "31.9 GB"; "" when unknown

}  // namespace nuros::ui
