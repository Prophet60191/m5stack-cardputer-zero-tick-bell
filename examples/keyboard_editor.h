// SPDX-License-Identifier: MIT
#pragma once
#include "lvgl.h"

namespace examples {
// Call on the LVGL thread after initializing the keyboard/default focus group.
// The parent owns the widgets; this example stores no pointers or user text.
lv_obj_t* make_keyboard_editor(lv_obj_t* parent);
}
