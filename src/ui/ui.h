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
    Adhan,     // Recording picker; edits the Alerts draft and returns there
    WifiJoin,  // Password (and, for a hidden network, name) of the network to join
    Zone,      // Time zone search; edits the Location draft and returns there
    Summary,   // Last setup step: detected or chosen values, each opening its page
};

// First-run setup: Language, then Wi-Fi, then the summary. Skipping Wi-Fi
// shows the time zone search before the summary; the pages opened from the
// summary (Location, Zone, DateTime, Prayer) return to it.
constexpr int kWizardStepCount = 3;
int wizard_step(Page page);  // 1-based position shown in the header

extern Snapshot state;  // Latest controller snapshot
extern Command draft;   // Settings being edited; committed only by Save
extern Page page;
extern bool wizard;     // First-run setup in progress

// Translation in the language being previewed (draft locale).
const char *t(Text key);

// Navigation and commands
void show(Page next);                         // Rebuild the screen for a page
void open_editor(Page next, Page return_to);  // Fresh draft, then show
void go_home();
void toast(Text message, bool error = false);
// Non-blocking; false when busy. storage_token accompanies Request::FormatCard
// and `on` Request::WifiEnable; WifiConnect sends and then wipes the draft
// credentials.
bool send(Request request, uint32_t storage_token = 0, bool on = false);
bool busy();  // A sent request awaits its result
// Fire-and-forget request without a result (WifiScan, Locate). The latest one
// is delivered even when the command slot is busy at first.
void post(Request request);
void wizard_start();
void wizard_goto(Page next);  // A setup page that finishes on its own moves on
// Opens the keyboard for `textarea`; called while a page is being built, once
// the page is complete.
void show_keyboard(lv_obj_t *textarea, bool numeric);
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
void settings_wizard_start();       // Resets the setup state of the pages
// Text::Count when setup can finish, otherwise what is missing.
Text settings_wizard_missing();
bool settings_busy();              // True while the page must not be left

// microSD presentation shared by the settings pages and the format dialog
Text storage_fault_text(const StorageInfo &info);
void storage_size_text(char *out, size_t size, uint64_t bytes);  // "31.9 GB"; "" when unknown

}  // namespace nuros::ui
