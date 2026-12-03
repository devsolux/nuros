#pragma once

namespace nuros {
// Builds the LVGL shell and starts its periodic refresh timer. Call from the
// LVGL owner task after board_display_start() succeeded.
void ui_start();
}  // namespace nuros
