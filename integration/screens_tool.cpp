// SPDX-License-Identifier: MIT
// Walks the real pages against a running scheduler and saves each screen.
// It starts a short timer and an alarm for the next minute and waits for both
// to ring, so point TICKBELL_SOCKET and XDG_STATE_HOME at disposable paths:
//
//   export TICKBELL_SOCKET=/tmp/tb/sock XDG_STATE_HOME=/tmp/tb/state
//   tick-bell-scheduler &            # then:
//   tick_bell_screens <output-directory>
//
// Captures are 320x170 renders with made-up data, not handheld photographs.
#include "tick_bell_ui.h"
#include <png.h>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>
#define CHECK(x) do { if (!(x)) { std::cerr << "walk failure at " << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while (false)
namespace tickbell {
struct KeyboardTest {
 using Page=ClockUi::Page;
 using Editor=ClockUi::Editor;
 ClockUi& u;
 std::filesystem::path out;
 int count=0;
 void pump(int milliseconds){
  for(int spent=0;spent<milliseconds;spent+=5){
   std::this_thread::sleep_for(std::chrono::milliseconds(5));lv_tick_inc(5);lv_timer_handler();
  }
 }
 // Wait for the scheduler's answer and the state refresh that follows it.
 void settle(){ pump(150);for(int i=0;i<200&&u.busy_;++i)pump(20);CHECK(!u.busy_);pump(700); }
 void keys(std::initializer_list<uint32_t> list){for(auto k:list){u.key(k,false);pump(30);}}
 void shot(const std::string& name){
  pump(260);
  auto* image=lv_snapshot_take(lv_screen_active(),LV_COLOR_FORMAT_ARGB8888);
  CHECK(image);
  png_image png{};png.version=PNG_IMAGE_VERSION;png.width=image->header.w;png.height=image->header.h;png.format=PNG_FORMAT_BGRA;
  char file[64];std::snprintf(file,sizeof file,"%02d-%s.png",++count,name.c_str());
  CHECK(png_image_write_to_file(&png,(out/file).c_str(),0,image->data,static_cast<png_int_32>(image->header.stride),nullptr));
  lv_draw_buf_destroy(image);
  std::cout << file << '\n';
 }
 void state(const char* when){ std::cout << "--- scheduler state " << when << " ---\n" << request("SNAP"); }
 void wait_for(Page page,int seconds){
  for(int i=0;i<seconds*10&&u.page_!=page;++i)pump(100);
  CHECK(u.page_==page);
 }
 void walk(){
  pump(900);state("at start");
  CHECK(u.timers_.empty()&&u.alarms_.empty());
  shot("home-timers-empty");

  // A five-second timer: Enter, clear minutes, five seconds, Enter, Enter.
  keys({LV_KEY_ENTER});shot("timers-empty");
  keys({LV_KEY_ENTER});CHECK(u.editor_==Editor::Duration);shot("timer-duration");
  keys({'0',LV_KEY_RIGHT,'5'});shot("timer-duration-typed");
  keys({LV_KEY_ENTER});CHECK(u.page_==Page::EditTimer);shot("timer-form");
  keys({LV_KEY_ENTER});settle();CHECK(u.page_==Page::Timers&&u.timers_.size()==1);

  // A labelled ten-minute timer from the presets.
  keys({LV_KEY_DOWN,LV_KEY_ENTER,LV_KEY_ENTER});CHECK(u.page_==Page::EditTimer);
  keys({LV_KEY_UP,LV_KEY_UP,LV_KEY_ENTER,'T','e','a',LV_KEY_ENTER});
  keys({LV_KEY_DOWN,LV_KEY_ENTER});CHECK(u.page_==Page::Sounds);shot("sounds");
  keys({LV_KEY_DOWN,LV_KEY_DOWN,LV_KEY_DOWN,LV_KEY_ENTER});CHECK(u.page_==Page::EditTimer&&u.draft_sound_=="MARIMBA");
  keys({LV_KEY_DOWN,LV_KEY_DOWN,LV_KEY_ENTER});CHECK(u.page_==Page::Presets);shot("presets");
  keys({LV_KEY_DOWN,LV_KEY_DOWN,LV_KEY_ENTER});settle();
  CHECK(u.page_==Page::Timers&&u.timers_.size()==2);shot("timers-running");

  // The short timer rings on its own.
  wait_for(Page::Alert,12);shot("timer-finished");state("with a timer ringing");
  keys({LV_KEY_ENTER});settle();CHECK(u.page_==Page::Timers);

  // Pause and resume from the list, then from the detail page.
  for(int i=0;i<static_cast<int>(u.rows_.size());++i)if(u.rows_[i].value=="Tea"){u.selected_=i;u.keep_key_=u.rows_[i].key;}
  u.render();
  keys({' '});settle();shot("timers-paused");
  CHECK(u.rows_[u.selected_].value=="Tea, Paused");
  keys({LV_KEY_ENTER});CHECK(u.page_==Page::Timer);shot("timer-detail-paused");
  keys({LV_KEY_ENTER});settle();shot("timer-detail-running");
  keys({LV_KEY_ESC});
  // Remove the finished one: confirmation with Cancel first.
  for(int i=0;i<static_cast<int>(u.rows_.size());++i)if(u.rows_[i].value=="Finished"){u.selected_=i;u.keep_key_=u.rows_[i].key;}
  u.render();
  keys({LV_KEY_DEL});CHECK(u.page_==Page::Confirm);shot("timer-remove-confirm");
  keys({LV_KEY_DOWN,LV_KEY_ENTER});settle();CHECK(u.page_==Page::Timers&&u.timers_.size()==1);
  shot("timers-with-recents");
  keys({LV_KEY_ESC});shot("home-timers-running");

  // A weekday alarm at 7:30 AM with a label.
  keys({'c',LV_KEY_ENTER});CHECK(u.page_==Page::Alarms);shot("alarms-empty");
  keys({LV_KEY_ENTER});CHECK(u.editor_==Editor::Time);shot("alarm-time");
  keys({'7','3','0','a'});shot("alarm-time-typed");
  keys({LV_KEY_ENTER});shot("alarm-form");
  u.selected_=1;u.render();keys({LV_KEY_ENTER});shot("alarm-when");
  keys({LV_KEY_DOWN,LV_KEY_ENTER,LV_KEY_ENTER,LV_KEY_DOWN,LV_KEY_ENTER,LV_KEY_DOWN,LV_KEY_ENTER,
        LV_KEY_DOWN,LV_KEY_ENTER,LV_KEY_DOWN,LV_KEY_ENTER});shot("alarm-days");
  keys({'1',LV_KEY_DOWN,LV_KEY_ENTER,'W','o','r','k',LV_KEY_ENTER});shot("alarm-form-filled");
  keys({'1'});settle();CHECK(u.page_==Page::Alarms&&u.alarms_.size()==1);

  // An alarm for the next minute, so a real one rings.
  auto soon=std::time(nullptr)+60;
  std::tm at{};localtime_r(&soon,&at);
  if(at.tm_sec>45){soon+=60;localtime_r(&soon,&at);}
  const int hour=at.tm_hour%12?at.tm_hour%12:12;
  keys({LV_KEY_DOWN,LV_KEY_ENTER});CHECK(u.editor_==Editor::Time);
  if(hour>=10)keys({'1',static_cast<uint32_t>('0'+hour-10)});else keys({'0',static_cast<uint32_t>('0'+hour)});
  keys({static_cast<uint32_t>('0'+at.tm_min/10),static_cast<uint32_t>('0'+at.tm_min%10),
        static_cast<uint32_t>(at.tm_hour>=12?'p':'a'),LV_KEY_ENTER});
  CHECK(u.h_==at.tm_hour&&u.m_==at.tm_min);
  keys({LV_KEY_ENTER});settle();CHECK(u.page_==Page::Alarms&&u.alarms_.size()==2);
  shot("alarms-list");state("with two alarms set");
  keys({LV_KEY_ESC});shot("home-alarms-next");
  wait_for(Page::Alert,130);shot("alarm-ringing");state("with an alarm ringing");
  // Enter takes the first choice, which is Snooze.
  keys({LV_KEY_ENTER});settle();CHECK(u.page_==Page::Home);
  keys({LV_KEY_ENTER});CHECK(u.page_==Page::Alarms);shot("alarms-snoozed");
  int snoozed=0;for(const auto& a:u.alarms_)if(a.status=="SNOOZE")snoozed=a.id;
  CHECK(snoozed);
  u.keep_key_=snoozed;u.render();
  keys({' '});settle();
  for(const auto& a:u.alarms_)CHECK(a.status=="IDLE");
  // Switch the weekday alarm off from the list.
  int work=0;for(const auto& a:u.alarms_)if(a.label=="Work")work=a.id;
  u.keep_key_=work;u.render();
  keys({' '});settle();CHECK(!u.alarm(work)->enabled);shot("alarms-off");
  // Open it, change it, and decline to discard the change.
  keys({LV_KEY_ENTER});CHECK(u.page_==Page::EditAlarm&&u.editor_==Editor::None);
  keys({LV_KEY_RIGHT,LV_KEY_ESC});CHECK(u.page_==Page::Confirm);shot("discard-confirm");
  keys({LV_KEY_ENTER});CHECK(u.page_==Page::EditAlarm&&u.m_==31);
  // Saving switches it back on.
  keys({'1'});settle();CHECK(u.page_==Page::Alarms&&u.alarm(work)->enabled&&u.alarm(work)->m==31);

  keys({LV_KEY_ESC,'c',LV_KEY_ENTER});CHECK(u.page_==Page::Settings);shot("settings");
  keys({platform::kKeyHelp});shot("help");
  keys({LV_KEY_ESC,LV_KEY_ENTER});
  // The same pages in the dark theme.
  keys({LV_KEY_ESC});shot("dark-home");
  keys({'z',LV_KEY_ENTER});shot("dark-alarms");
  keys({LV_KEY_ENTER});shot("dark-alarm-form");
  keys({LV_KEY_ENTER});shot("dark-alarm-time");
  keys({LV_KEY_ESC,LV_KEY_ESC,LV_KEY_ESC,'z',LV_KEY_ENTER});CHECK(u.page_==Page::Timers);shot("dark-timers");
  state("at the end");
 }
};
}
int main(int argc,char** argv){
 if(argc!=2){std::cerr << "usage: tick_bell_screens <output-directory>\n";return 2;}
 std::filesystem::create_directories(argv[1]);
 lv_init();auto* display=lv_display_create(320,170);if(!display)return 1;
 {app::AssetManager assets;viewmodel::BaseViewModel vm;vm.set_dark_mode(false);bool running=true;
  tickbell::ClockUi ui(assets,vm,running);tickbell::KeyboardTest{ui,argv[1]}.walk();
  vm.set_dark_mode(false);}
 lv_display_delete(display);lv_deinit();
 std::cout << "Walked every page against the running scheduler\n";
}
