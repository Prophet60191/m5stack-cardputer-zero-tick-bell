// SPDX-License-Identifier: MIT
#include "tick_bell_ui.h"
#include <cstdlib>
namespace tickbell {
struct KeyboardTest {
 static void expect(bool x){if(!x)std::abort();}
 static void run(ClockUi& u){
  using Page=ClockUi::Page;
  u.draft_label_="fxzc";u.edit_label();expect(platform::text_entry_active());
  u.key(LV_KEY_HOME,false);u.key(LV_KEY_DEL,false);u.key('/',false);
  expect(u.label_buffer_=="/xzc");u.key(LV_KEY_END,false);u.key('4',false);
  u.key(LV_KEY_BACKSPACE,false);expect(u.label_buffer_=="/xzc");
  auto cursor=u.label_cursor_;u.key(platform::kKeyHelp,false);expect(u.page_==Page::Help);
  u.key('a',false);u.key(LV_KEY_ENTER,false);expect(u.page_==Page::Help);
  u.key(LV_KEY_ESC,false);expect(u.page_==Page::Label&&u.label_buffer_=="/xzc"&&u.label_cursor_==cursor);
  u.key(LV_KEY_ESC,false);expect(!platform::text_entry_active());
  u.go(Page::EditTimer);u.selected_=1;u.number_action();
  u.key('4',false);u.key('5',false);u.key(LV_KEY_HOME,false);u.key(LV_KEY_DEL,false);u.key('2',false);
  expect(u.digits_=="25");u.key(platform::kKeyHelp,false);u.key(LV_KEY_ESC,false);
  expect(u.entering_number_&&u.selected_==1&&u.digits_=="25");
  u.key(LV_KEY_ENTER,false);expect(u.m_==25&&!u.entering_number_);
  u.go(Page::Settings);auto before=u.selected_;u.key(LV_KEY_NEXT,false);expect(u.selected_!=before);
  u.key(LV_KEY_PREV,false);expect(u.selected_==before);
 }
};
}
int main(){lv_init();auto* display=lv_display_create(320,170);if(!display)return 1;
 {app::AssetManager assets;viewmodel::BaseViewModel vm;bool running=true;tickbell::ClockUi ui(assets,vm,running);tickbell::KeyboardTest::run(ui);}
 lv_display_delete(display);lv_deinit();}
