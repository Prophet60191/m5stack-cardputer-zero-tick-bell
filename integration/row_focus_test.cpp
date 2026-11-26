// SPDX-License-Identifier: MIT
#include "tick_bell_ui.h"
#include "desktop_virtual_keypad.h"
#include <cstdlib>
#include <string_view>
namespace {
void expect(bool result) { if (!result) std::abort(); }
lv_obj_t* find_text(lv_obj_t* object, std::string_view text) {
    if (lv_obj_check_type(object, &lv_label_class) && text == lv_label_get_text(object)) return object;
    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
        if (auto* found = find_text(lv_obj_get_child(object, i), text)) return found;
    return nullptr;
}
}
int main() {
    lv_init();
    auto* display = lv_display_create(320, 170);
    expect(display);
    for (bool dark : {false, true}) {
        viewmodel::BaseViewModel vm;
        vm.set_dark_mode(dark);
        app::AssetManager assets;
        bool running = true;
        app::DesktopVirtualKeypad keypad(display);
        tickbell::ClockUi ui(assets, vm, running);
        keypad.emit_key(LV_KEY_LEFT); // Settings.
        keypad.emit_key(LV_KEY_ENTER);
        auto* screen = lv_screen_active();
        lv_obj_update_layout(screen);
        auto* label = find_text(screen, "Appearance");
        expect(label);
        auto* row = lv_obj_get_parent(label);
        auto* stripe = lv_obj_get_child(row, 0);
        expect(lv_color_eq(lv_obj_get_style_bg_color(row, LV_PART_MAIN),
            lv_color_hex(dark ? cp0_ui::row_focus::dark_fill : cp0_ui::row_focus::light_fill)));
        expect(lv_obj_get_style_radius(row, LV_PART_MAIN) == cp0_ui::row_focus::radius);
        expect(lv_obj_get_width(stripe) == cp0_ui::row_focus::stripe_width &&
               lv_obj_get_y(stripe) == 0 && lv_obj_get_height(stripe) == lv_obj_get_height(row));
        keypad.emit_key(LV_KEY_DOWN);
        label = find_text(screen, "Appearance");
        expect(label && !lv_color_eq(lv_obj_get_style_bg_color(lv_obj_get_parent(label), LV_PART_MAIN),
            lv_color_hex(dark ? cp0_ui::row_focus::dark_fill : cp0_ui::row_focus::light_fill)));
    }
    lv_display_delete(display);
    lv_deinit();
}
