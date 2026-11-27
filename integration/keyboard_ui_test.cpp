// SPDX-License-Identifier: MIT
// Keyboard and flow regressions for the Tick & Bell pages. No scheduler runs:
// state arrives through the same snapshot text the scheduler would send.
#include "tick_bell_ui.h"
#include "application_config.h"
#include "keyboard_decoder.h"
#include <fstream>
#include <iterator>
#include <unistd.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#define EXPECT(x) do { if (!(x)) { std::cerr << "ui failure at " << __LINE__ << ": " << #x << '\n'; std::abort(); } } while (false)
namespace tickbell {
struct KeyboardTest {
 using Page=ClockUi::Page;
 using Editor=ClockUi::Editor;
 using When=ClockUi::When;
 // Every footer hint must fit its single line without being cut short.
 static void hint_fits(ClockUi& u){
  if(u.page_==Page::Home||u.page_==Page::Help||u.page_==Page::Label||u.editor_!=Editor::None||u.rows_.empty())return;
  auto* probe=lv_label_create(lv_screen_active());
  lv_obj_set_style_text_font(probe,u.typeface(12),0);
  lv_obj_set_width(probe,LV_SIZE_CONTENT);
  lv_label_set_text(probe,u.hint().c_str());
  lv_obj_update_layout(probe);
  const auto width=lv_obj_get_width(probe);
  lv_obj_delete(probe);
  if(width>304){std::cerr << "hint too wide (" << width << "): " << u.hint() << '\n';std::abort();}
 }
 static void keys(ClockUi& u,std::initializer_list<uint32_t> list){for(auto k:list){u.key(k,false);hint_fits(u);}}
 // Let a request to the absent scheduler fail and be reported.
 static void settle(ClockUi& u){
  for(int i=0;i<400&&u.busy_;++i){std::this_thread::sleep_for(std::chrono::milliseconds(5));u.tick();}
  EXPECT(!u.busy_);
 }
 static void label_editor(ClockUi& u){
  u.go(Page::Alarms);u.open_alarm();keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::Alarms);
  u.open_alarm();keys(u,{LV_KEY_ENTER});
  u.draft_label_="fxzc";u.selected_=2;keys(u,{LV_KEY_ENTER});
  EXPECT(u.page_==Page::Label&&platform::text_entry_active());
  keys(u,{LV_KEY_HOME,LV_KEY_DEL,'/'});
  EXPECT(u.label_buffer_=="/xzc");keys(u,{LV_KEY_END,'4',LV_KEY_BACKSPACE});EXPECT(u.label_buffer_=="/xzc");
  const auto cursor=u.label_cursor_;keys(u,{platform::kKeyHelp});EXPECT(u.page_==Page::Help);
  keys(u,{'a',LV_KEY_ENTER});EXPECT(u.page_==Page::Help);
  keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::Label&&u.label_buffer_=="/xzc"&&u.label_cursor_==cursor);
  // Leaving the label editor returns to the row that opened it.
  keys(u,{LV_KEY_ENTER});EXPECT(u.page_==Page::EditAlarm&&u.selected_==2&&u.draft_label_=="/xzc");
  EXPECT(!platform::text_entry_active());
 }
 static void new_timer(ClockUi& u){
  u.go(Page::Timers);EXPECT(u.rows_.size()==1&&u.rows_[0].name=="New timer");
  // Backing out of the opening field abandons the new timer without a prompt.
  keys(u,{LV_KEY_ENTER});EXPECT(u.page_==Page::EditTimer&&u.editor_==Editor::Duration&&u.seg_==1);
  // A number field is not text entry, so the printed arrow keys stay arrows.
  EXPECT(!platform::text_entry_active());
  keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::Timers&&u.editor_==Editor::None);

  keys(u,{LV_KEY_ENTER,'4','5'});EXPECT(u.edit_[1]==45&&u.seg_==2);
  // Help keeps the field being edited and what was typed into it.
  keys(u,{LV_KEY_HOME,'1',platform::kKeyHelp});EXPECT(u.page_==Page::Help);
  keys(u,{'9',LV_KEY_ENTER,LV_KEY_ESC});
  EXPECT(u.page_==Page::EditTimer&&u.editor_==Editor::Duration&&u.seg_==0&&u.typed_=="1"&&u.edit_[1]==45);
  keys(u,{LV_KEY_END});EXPECT(u.edit_[0]==1&&u.seg_==2);
  keys(u,{LV_KEY_BACKSPACE});EXPECT(u.seg_==1);
  keys(u,{LV_KEY_DEL});EXPECT(u.edit_[1]==0);
  // A digit that cannot extend the field moves on to the next one.
  keys(u,{'9','0'});EXPECT(u.edit_[1]==9&&u.seg_==2&&u.typed_=="0");
  keys(u,{LV_KEY_UP});EXPECT(u.edit_[2]==1);
  keys(u,{LV_KEY_DOWN,LV_KEY_DOWN});EXPECT(u.edit_[2]==59);
  keys(u,{LV_KEY_PREV});EXPECT(u.seg_==1);keys(u,{LV_KEY_NEXT,LV_KEY_NEXT});EXPECT(u.seg_==0);
  keys(u,{LV_KEY_ENTER});
  EXPECT(u.editor_==Editor::None&&u.h_==1&&u.m_==9&&u.s_==59&&!platform::text_entry_active());
  // Finishing the opening field lands on the form's action.
  EXPECT(u.page_==Page::EditTimer&&u.rows_[u.selected_].name=="Start timer");

  // A changed form asks before it is thrown away, and Cancel comes first.
  keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::Confirm&&u.rows_[0].name=="Keep editing"&&u.selected_==0);
  keys(u,{LV_KEY_ENTER});EXPECT(u.page_==Page::EditTimer&&u.rows_[u.selected_].name=="Start timer"&&u.m_==9);
  keys(u,{LV_KEY_ESC,LV_KEY_DOWN,LV_KEY_ENTER});EXPECT(u.page_==Page::Timers);

  // A zero duration is refused in place.
  keys(u,{LV_KEY_ENTER,LV_KEY_DEL,LV_KEY_ENTER});
  EXPECT(u.editor_==Editor::Duration&&u.notice_=="Enter a duration greater than zero");
  keys(u,{LV_KEY_ESC});
  if(u.page_==Page::Confirm)keys(u,{LV_KEY_DOWN,LV_KEY_ENTER});
  EXPECT(u.page_==Page::Timers);
 }
 static void new_alarm(ClockUi& u){
  u.go(Page::Alarms);keys(u,{LV_KEY_ENTER});
  EXPECT(u.page_==Page::EditAlarm&&u.editor_==Editor::Time&&u.seg_==0);
  keys(u,{'7','3','0'});EXPECT(u.edit_[0]==7&&u.edit_[1]==30&&u.seg_==2);
  keys(u,{'p',LV_KEY_ENTER});EXPECT(u.h_==19&&u.m_==30&&u.editor_==Editor::None);
  EXPECT(u.rows_[u.selected_].name=="Save alarm");
  u.selected_=0;keys(u,{LV_KEY_ENTER,'1','2','3','0','a',LV_KEY_ENTER});EXPECT(u.h_==0&&u.m_==30&&u.selected_==0);
  keys(u,{LV_KEY_ENTER,'1','3','0',LV_KEY_ENTER});EXPECT(u.h_==1&&u.m_==30);
  keys(u,{LV_KEY_ENTER,LV_KEY_END,' ',LV_KEY_UP,LV_KEY_DOWN,LV_KEY_ENTER});EXPECT(u.h_==13&&u.m_==30);
  // Left and Right adjust the focused value across the hour.
  u.h_=7;u.m_=59;u.render();keys(u,{LV_KEY_RIGHT});EXPECT(u.h_==8&&u.m_==0);
  keys(u,{LV_KEY_LEFT});EXPECT(u.h_==7&&u.m_==59&&u.selected_==0);

  // When: once, chosen weekdays, or one date.
  EXPECT(u.rows_[1].name=="When"&&u.rows_[1].value.rfind("Once, ",0)==0);
  keys(u,{LV_KEY_DOWN,LV_KEY_ENTER});EXPECT(u.page_==Page::When&&u.selected_==0);
  keys(u,{LV_KEY_DOWN,LV_KEY_ENTER});EXPECT(u.page_==Page::Days);
  keys(u,{LV_KEY_ENTER,'1'});EXPECT(u.page_==Page::EditAlarm&&u.when_==When::Days&&u.mask_==1&&u.selected_==1);
  EXPECT(u.rows_[1].value=="Mo");
  // Clearing every day falls back to a single alarm.
  keys(u,{LV_KEY_ENTER});EXPECT(u.page_==Page::When&&u.selected_==1);
  keys(u,{LV_KEY_ENTER,LV_KEY_ENTER,LV_KEY_ESC});EXPECT(u.page_==Page::EditAlarm&&u.when_==When::Once&&u.mask_==0);
  keys(u,{LV_KEY_ENTER,LV_KEY_DOWN,LV_KEY_DOWN,LV_KEY_ENTER});EXPECT(u.editor_==Editor::Date&&u.seg_==1);
  keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::When&&u.when_==When::Once);
  keys(u,{LV_KEY_ENTER,LV_KEY_ENTER});EXPECT(u.page_==Page::EditAlarm&&u.when_==When::Date&&u.selected_==1);
  // February never keeps a day it does not have.
  keys(u,{LV_KEY_ENTER});EXPECT(u.page_==Page::When&&u.selected_==2);
  keys(u,{LV_KEY_ENTER,LV_KEY_END,'3','1',LV_KEY_LEFT,'2'});
  EXPECT(u.edit_[1]==2&&u.edit_[2]<=29);
  keys(u,{LV_KEY_ESC,LV_KEY_ESC});EXPECT(u.page_==Page::EditAlarm);
  // A date already past is explained here, never sent to the scheduler.
  u.year_=2020;u.month_=1;u.day_=1;u.when_=When::Date;u.render();keys(u,{'1'});
  EXPECT(!u.busy_&&u.page_==Page::EditAlarm&&u.notice_=="That date and time has passed");

  // Snooze is a direct On/Off row; its length appears only when it is on.
  u.when_=When::Once;u.selected_=4;u.render();EXPECT(u.rows_[4].name=="Snooze"&&u.rows_[5].name=="Snooze length");
  keys(u,{LV_KEY_ENTER});EXPECT(u.snooze_==0&&u.rows_[5].name=="Save alarm");
  keys(u,{LV_KEY_ENTER,LV_KEY_DOWN,LV_KEY_ENTER});EXPECT(u.editor_==Editor::Snooze);
  keys(u,{'1','5',LV_KEY_ENTER});EXPECT(u.snooze_==15&&u.selected_==5);
  keys(u,{LV_KEY_ENTER,'4',LV_KEY_ENTER});EXPECT(u.snooze_==4);
  keys(u,{LV_KEY_ESC,LV_KEY_DOWN,LV_KEY_ENTER});EXPECT(u.page_==Page::Alarms);
 }
 static void lists(ClockUi& u){
  u.go(Page::Timers);
  u.accept_snapshot("T\t1\t300\t200\tRUN\tBELL\tTea\nT\t2\t600\t50\tRUN\tBELL\t\nT\t3\t60\t0\tRING\tBELL\tEggs\n"
                    "R\t300\tBELL\tTea\nA\t4\t7\t30\t31\t1\tBELL\t9\tIDLE\t-\tWork\n"
                    "A\t5\t6\t0\t0\t0\tBELL\t0\tIDLE\t-\t\nS\tCHIME\n");
  // A finished timer takes the screen: large text, Stop first.
  EXPECT(u.page_==Page::Alert&&!u.alert_alarm_&&u.alert_id_==3);
  EXPECT(u.rows_.size()==2&&u.rows_[0].name=="Stop"&&u.rows_[1].name=="Run again"&&u.rows_[1].value=="1:00");
  EXPECT(u.home_detail(0)=="Timer finished"&&u.home_detail(1).rfind("Next: 7:30 AM ",0)==0);
  keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::Timers&&u.ignored_timer_==3);

  // Timers lead with the time, most urgent first; New and recents follow.
  EXPECT(u.rows_.size()==5);
  EXPECT(u.rows_[0].key==3&&u.rows_[0].name=="1:00"&&u.rows_[0].value=="Eggs, Ringing");
  EXPECT(u.rows_[1].key==2&&u.rows_[1].name=="0:50"&&u.rows_[1].value=="Running");
  EXPECT(u.rows_[2].key==1&&u.rows_[2].name=="3:20"&&u.rows_[2].value=="Tea");
  EXPECT(u.rows_[3].name=="New timer"&&u.rows_[4].name=="5:00"&&u.rows_[4].dim&&u.rows_[4].value=="Tea, Start again");
  EXPECT(u.hint()=="Enter: Open   Space: Stop   Del: Remove");
  keys(u,{LV_KEY_DOWN,LV_KEY_DOWN});EXPECT(u.rows_[u.selected_].key==1&&u.hint()=="Enter: Open   Space: Pause   Del: Remove");
  // Selection stays on the same timer when the order under it changes.
  u.accept_snapshot("T\t1\t300\t199\tRUN\tBELL\tTea\nT\t2\t600\t50\tPAUSE\tBELL\t\nT\t3\t60\t0\tRING\tBELL\tEggs\n"
                    "A\t4\t7\t30\t31\t1\tBELL\t9\tIDLE\t-\tWork\nA\t5\t6\t0\t0\t0\tBELL\t0\tIDLE\t-\t\nS\tCHIME\n");
  EXPECT(u.page_==Page::Timers&&u.selected_==1&&u.rows_[1].key==1&&u.rows_[2].value=="Paused");
  // Space asks the scheduler; nothing is shown as done until it answers.
  keys(u,{' '});EXPECT(u.busy_&&u.page_==Page::Timers);settle(u);EXPECT(!u.notice_.empty());
  // Removing asks first, and declining returns to the same timer.
  keys(u,{LV_KEY_DEL});EXPECT(u.page_==Page::Confirm&&u.rows_[0].name=="Keep timer"&&u.rows_[1].name=="Remove timer");
  keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::Timers&&u.rows_[u.selected_].key==1);

  // Timer detail: large remaining time above its actions.
  keys(u,{LV_KEY_ENTER});EXPECT(u.page_==Page::Timer&&u.id_==1&&u.rows_[0].name=="Pause");
  EXPECT(u.rows_[1].name=="Reset"&&u.rows_[2].name=="Label and sound"&&u.rows_[3].name=="Remove timer");
  keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::Timers&&u.rows_[u.selected_].key==1);

  // Alarms lead with the time in day order; an alarm that is off says so.
  u.go(Page::Alarms);EXPECT(u.rows_.size()==3&&u.default_sound_=="CHIME");
  EXPECT(u.rows_[0].name=="6:00 AM"&&u.rows_[0].value=="Off"&&u.rows_[0].dim);
  EXPECT(u.rows_[1].name=="7:30 AM"&&u.rows_[1].value=="Work, Weekdays"&&!u.rows_[1].dim&&u.rows_[2].name=="New alarm");
  EXPECT(u.hint()=="Enter: Edit   Space: On   Del: Remove");
  keys(u,{LV_KEY_DOWN});EXPECT(u.hint()=="Enter: Edit   Space: Off   Del: Remove");
  // Enter opens the alarm's own form, which also holds Remove.
  keys(u,{LV_KEY_ENTER});
  EXPECT(u.page_==Page::EditAlarm&&u.editor_==Editor::None&&u.draft_id_==4&&u.when_==When::Days&&u.mask_==31);
  EXPECT(u.rows_.back().name=="Remove alarm"&&u.rows_[u.rows_.size()-2].name=="Save alarm");
  keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::Alarms&&u.rows_[u.selected_].key==4);

  // A ringing alarm offers Snooze first, so a stray Enter cannot cancel it.
  u.accept_snapshot("A\t4\t7\t30\t31\t1\tBELL\t9\tRING\t-\tWork\nS\tCHIME\n");
  EXPECT(u.page_==Page::Alert&&u.alert_alarm_&&u.rows_.size()==2&&u.rows_[0].name=="Snooze"&&u.rows_[1].name=="Stop");
  EXPECT(u.home_detail(1)=="Alarm ringing");
  u.accept_snapshot("A\t4\t7\t30\t31\t1\tBELL\t0\tRING\t-\tWork\nS\tCHIME\n");
  EXPECT(u.page_==Page::Alert&&u.rows_.size()==1&&u.rows_[0].name=="Stop");
  // The alert closes itself once the alarm is no longer ringing.
  u.accept_snapshot("A\t4\t7\t30\t31\t1\tBELL\t0\tIDLE\t-\tWork\nS\tCHIME\n");
  EXPECT(u.page_==Page::Alarms);
  // An alert never replaces a form in progress.
  keys(u,{LV_KEY_ENTER});EXPECT(u.page_==Page::EditAlarm);
  u.accept_snapshot("A\t4\t7\t30\t31\t1\tBELL\t9\tRING\t-\tWork\nS\tCHIME\n");
  EXPECT(u.page_==Page::EditAlarm);
  keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::Alarms);
  u.accept_snapshot("S\tCHIME\n");
  EXPECT(u.rows_.size()==1&&u.home_detail(0)=="Start or manage countdowns"&&u.home_detail(1)=="Schedule and manage alarms");
 }
 static lv_obj_t* find_text(lv_obj_t* object,const std::string& wanted){
  if(lv_obj_check_type(object,&lv_label_class)&&wanted==lv_label_get_text(object))return object;
  for(uint32_t i=0;i<lv_obj_get_child_count(object);++i)
   if(auto* found=find_text(lv_obj_get_child(object,i),wanted))return found;
  return nullptr;
 }
 // One setting decides how every clock time is written and typed.
 static void time_format(ClockUi& u){
  u.go(Page::Settings);EXPECT(u.rows_[1].name=="Time format"&&u.rows_[1].value=="12-hour"&&!u.rows_[1].opens);
  EXPECT(u.wall(19,5)=="7:05 PM"&&u.wall(0,30)=="12:30 AM");
  const auto now=ClockUi::local_now();
  EXPECT(find_text(lv_screen_active(),u.wall(now.tm_hour,now.tm_min)));
  keys(u,{LV_KEY_DOWN,LV_KEY_ENTER});
  EXPECT(u.vm_.is_hour24()&&u.rows_[1].value=="24-hour"&&u.selected_==1&&u.wall(19,5)=="19:05"&&u.wall(0,30)=="00:30");
  EXPECT(find_text(lv_screen_active(),u.wall(now.tm_hour,now.tm_min)));
  u.go(Page::Alarms);keys(u,{LV_KEY_ENTER});
  EXPECT(u.editor_==Editor::Time&&u.segs_.size()==2);
  // No AM/PM field: A and P are ignored, and 19 is an hour.
  keys(u,{'1','9','3','0','p',LV_KEY_ENTER});EXPECT(u.h_==19&&u.m_==30&&u.rows_[0].value=="19:30");
  keys(u,{LV_KEY_ESC,LV_KEY_DOWN,LV_KEY_ENTER});EXPECT(u.page_==Page::Alarms);
  u.go(Page::Settings);keys(u,{LV_KEY_DOWN,LV_KEY_ENTER});EXPECT(!u.vm_.is_hour24());
  // The saved default sound returns to its own row.
  keys(u,{LV_KEY_DOWN,LV_KEY_ENTER});EXPECT(u.page_==Page::Sounds);
  keys(u,{LV_KEY_ESC});EXPECT(u.page_==Page::Settings&&u.rows_[u.selected_].name=="Default sound");
 }
 // Saving one setting keeps the other, and keeps the rest of the file.
 static void saved_settings(){
  char name[]="/tmp/tick-bell-config-XXXXXX";const int fd=mkstemp(name);EXPECT(fd>=0);close(fd);
  { std::ofstream out(name);out << "# kept\n[application]\ndark_mode=yes\n\n[other]\nvalue=1\n"; }
  app::ApplicationConfig config;std::string error;
  EXPECT(app::load_application_config(name,config,error)&&config.dark_mode&&!config.hour24);
  config.hour24=true;EXPECT(app::save_application_config(name,config,error));
  app::ApplicationConfig again;
  EXPECT(app::load_application_config(name,again,error)&&again.dark_mode&&again.hour24);
  std::ifstream in(name);const std::string text{std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
  EXPECT(text=="# kept\n[application]\ndark_mode=yes\ntime_format=24\n\n[other]\nvalue=1\n");
  again.dark_mode=false;again.hour24=false;EXPECT(app::save_application_config(name,again,error));
  app::ApplicationConfig last;last.dark_mode=true;last.hour24=true;
  EXPECT(app::load_application_config(name,last,error)&&!last.dark_mode&&!last.hour24);
  { std::ofstream out(name);out << "[application]\ntime_format=13\n"; }
  EXPECT(!app::load_application_config(name,last,error)&&error.find("time_format")!=std::string::npos);
  std::remove(name);
 }
 // The handheld's own key codes, decoded exactly as the input layer does:
 // whether a key is a letter or an arrow depends on what the page reports.
 static void press(ClockUi& u,platform::KeyboardDecoder& d,std::initializer_list<uint16_t> codes){
  for(auto code:codes){
   const auto down=d.feed(code,1,u.typing_now());
   if(down&&down->pressed)u.key(down->key,false);
   d.feed(code,0,u.typing_now());
   hint_fits(u);
  }
 }
 struct Arrows { uint16_t up,down,left,right; const char* name; };
 static void physical_arrows(ClockUi& u,const Arrows& a){
  platform::KeyboardDecoder d;
  constexpr uint16_t enter=28,esc=1,tab=15,home=102,end=107,page_up=104,page_down=109,space=57;
  constexpr uint16_t k0=11,k1=2,k3=4,k5=6;
  u.vm_.set_hour24(false);
  u.accept_snapshot("S\tBELL\n");
  u.accept_snapshot("T\t1\t300\t200\tRUN\tBELL\tTea\nT\t2\t600\t400\tRUN\tBELL\t\nT\t3\t900\t800\tRUN\tBELL\t\n"
                    "A\t4\t7\t30\t31\t1\tBELL\t9\tIDLE\t-\tWork\nS\tBELL\n");
  // Home: left and right turn the carousel; so do Tab and Shift+Tab.
  u.go(Page::Home);u.home_=0;u.render();
  press(u,d,{a.right});EXPECT(u.home_==1);press(u,d,{a.left});EXPECT(u.home_==0);
  press(u,d,{a.left});EXPECT(u.home_==2);press(u,d,{a.right});EXPECT(u.home_==0);
  press(u,d,{tab});EXPECT(u.home_==1);press(u,d,{42});d.feed(42,1,false);press(u,d,{tab});d.feed(42,0,false);EXPECT(u.home_==0);
  // Lists: up and down move and wrap; Home, End and the page keys jump.
  press(u,d,{enter});EXPECT(u.page_==Page::Timers&&u.rows_.size()==4&&u.selected_==0);
  press(u,d,{a.down});EXPECT(u.selected_==1);press(u,d,{a.down,a.down,a.down});EXPECT(u.selected_==0);
  press(u,d,{a.up});EXPECT(u.selected_==3);press(u,d,{a.up});EXPECT(u.selected_==2);
  press(u,d,{home});EXPECT(u.selected_==0);press(u,d,{end});EXPECT(u.selected_==3);
  press(u,d,{page_up});EXPECT(u.selected_==0);press(u,d,{page_down});EXPECT(u.selected_==3);
  press(u,d,{page_down});EXPECT(u.selected_==3);
  // Left and right never move a list selection.
  press(u,d,{a.left,a.right});EXPECT(u.selected_==3&&u.page_==Page::Timers);
  // Duration field: left/right change field, up/down change the value.
  press(u,d,{enter});EXPECT(u.editor_==Editor::Duration&&u.seg_==1&&u.edit_[1]==5);
  press(u,d,{a.left});EXPECT(u.seg_==0);press(u,d,{a.left});EXPECT(u.seg_==0);
  press(u,d,{a.right,a.right});EXPECT(u.seg_==2);press(u,d,{a.right});EXPECT(u.seg_==2);
  press(u,d,{a.up});EXPECT(u.edit_[2]==1);press(u,d,{a.down,a.down});EXPECT(u.edit_[2]==59);
  press(u,d,{a.left,a.up});EXPECT(u.seg_==1&&u.edit_[1]==6);
  press(u,d,{page_up});EXPECT(u.edit_[1]==16);press(u,d,{page_down,page_down});EXPECT(u.edit_[1]==0);
  press(u,d,{home});EXPECT(u.seg_==0);press(u,d,{end});EXPECT(u.seg_==2);
  press(u,d,{tab});EXPECT(u.seg_==0);
  // Digits still type, and an arrow finishes the field being typed.
  press(u,d,{a.right,k1,a.right});EXPECT(u.edit_[1]==1&&u.seg_==2);
  press(u,d,{enter});EXPECT(u.page_==Page::EditTimer&&u.editor_==Editor::None&&u.m_==1&&u.s_==59);
  // Form: left/right adjust the focused value; up/down change row.
  press(u,d,{home});EXPECT(u.rows_[u.selected_].name=="Duration");
  press(u,d,{a.right});EXPECT(u.m_==2);press(u,d,{a.left,a.left});EXPECT(u.m_==1&&u.s_==0);
  press(u,d,{a.down});EXPECT(u.rows_[u.selected_].name=="Label");
  press(u,d,{a.up,a.up});EXPECT(u.rows_[u.selected_].name=="Presets");
  // Label: letters are letters here, and the Fn-layer arrows move the cursor.
  press(u,d,{home,a.down,enter});EXPECT(u.page_==Page::Label&&u.typing_now());
  press(u,d,{33,45,44,46});EXPECT(u.label_buffer_=="fxzc"&&u.label_cursor_==4);
  press(u,d,{105,105});EXPECT(u.label_cursor_==2);press(u,d,{106});EXPECT(u.label_cursor_==3);
  press(u,d,{home});EXPECT(u.label_cursor_==0);press(u,d,{end});EXPECT(u.label_cursor_==4);
  press(u,d,{esc});EXPECT(u.page_==Page::EditTimer&&u.draft_label_.empty());
  // Sound list and presets.
  press(u,d,{a.down,enter});EXPECT(u.page_==Page::Sounds&&u.selected_==0);
  press(u,d,{a.down,a.down});EXPECT(u.selected_==2);press(u,d,{a.up});EXPECT(u.selected_==1);
  press(u,d,{esc,end,enter});EXPECT(u.page_==Page::Presets);
  press(u,d,{a.down});EXPECT(u.selected_==1);press(u,d,{a.up,a.up});EXPECT(u.selected_==5);
  // Discard confirmation.
  press(u,d,{esc,esc});EXPECT(u.page_==Page::Confirm&&u.selected_==0);
  press(u,d,{a.down});EXPECT(u.selected_==1);press(u,d,{a.up});EXPECT(u.selected_==0);
  press(u,d,{a.down,enter});EXPECT(u.page_==Page::Timers);
  // Timer page.
  press(u,d,{home,enter});EXPECT(u.page_==Page::Timer&&u.selected_==0);
  press(u,d,{a.down});EXPECT(u.selected_==1);press(u,d,{a.up});EXPECT(u.selected_==0);
  press(u,d,{esc,esc});EXPECT(u.page_==Page::Home);
  // Alarm time: hour, minute, AM/PM.
  press(u,d,{a.right,enter,end,enter});EXPECT(u.page_==Page::EditAlarm&&u.editor_==Editor::Time&&u.seg_==0);
  const int hour=u.edit_[0];
  press(u,d,{a.up});EXPECT(u.edit_[0]==(hour==12?1:hour+1));press(u,d,{a.down});EXPECT(u.edit_[0]==hour);
  press(u,d,{a.right});EXPECT(u.seg_==1);press(u,d,{a.down});EXPECT(u.edit_[1]==59);
  press(u,d,{a.right});EXPECT(u.seg_==2);
  const int half=u.meridiem_;
  press(u,d,{a.up});EXPECT(u.meridiem_!=half);press(u,d,{a.down});EXPECT(u.meridiem_==half);
  press(u,d,{space});EXPECT(u.meridiem_!=half);press(u,d,{25});EXPECT(u.meridiem_==1);press(u,d,{30});EXPECT(u.meridiem_==0);
  press(u,d,{a.left,a.left,k0,k3,k3,k0,enter});EXPECT(u.editor_==Editor::None&&u.h_==3&&u.m_==30);
  // Alarm form rows, When, Days, the date field and the snooze field.
  press(u,d,{home,a.left});EXPECT(u.m_==29);press(u,d,{a.right});EXPECT(u.m_==30);
  press(u,d,{a.down,enter});EXPECT(u.page_==Page::When&&u.selected_==0);
  press(u,d,{a.down});EXPECT(u.selected_==1);press(u,d,{a.up,a.up});EXPECT(u.selected_==2);
  press(u,d,{enter});EXPECT(u.editor_==Editor::Date&&u.seg_==1);
  const int month=u.edit_[1];
  press(u,d,{a.up});EXPECT(u.edit_[1]==(month==12?1:month+1));press(u,d,{a.down});EXPECT(u.edit_[1]==month);
  press(u,d,{a.left});EXPECT(u.seg_==0);press(u,d,{a.right,a.right});EXPECT(u.seg_==2);
  press(u,d,{esc});EXPECT(u.page_==Page::When);
  press(u,d,{a.up,enter});EXPECT(u.page_==Page::Days&&u.selected_==0);
  press(u,d,{a.down,a.down});EXPECT(u.selected_==2);press(u,d,{a.up,a.up,a.up});EXPECT(u.selected_==7);
  press(u,d,{esc});EXPECT(u.page_==Page::EditAlarm&&u.selected_==1);
  press(u,d,{a.down,a.down,a.down});EXPECT(u.rows_[u.selected_].name=="Snooze"&&u.snooze_==9);
  press(u,d,{a.right});EXPECT(u.snooze_==0);press(u,d,{a.left});EXPECT(u.snooze_==9);
  press(u,d,{a.down,a.right});EXPECT(u.snooze_==10);press(u,d,{a.left,a.left});EXPECT(u.snooze_==8);
  press(u,d,{enter});EXPECT(u.editor_==Editor::Snooze);
  press(u,d,{a.up});EXPECT(u.edit_[0]==9);press(u,d,{a.down,a.down});EXPECT(u.edit_[0]==7);
  press(u,d,{k1,k5,enter});EXPECT(u.snooze_==15&&u.editor_==Editor::None);
  press(u,d,{esc,a.down,enter});EXPECT(u.page_==Page::Alarms);
  // Alarms list, settings and a ringing alert.
  // Abandoning a new alarm returns to the New alarm row it came from.
  EXPECT(u.rows_[u.selected_].name=="New alarm");
  press(u,d,{home,a.down});EXPECT(u.selected_==1);press(u,d,{a.up});EXPECT(u.selected_==0);
  press(u,d,{esc,a.right,enter});EXPECT(u.page_==Page::Settings&&u.selected_==0);
  press(u,d,{a.down,a.down});EXPECT(u.selected_==2);press(u,d,{a.up});EXPECT(u.selected_==1);
  // Help opens over a number field and returns to it untouched.
  press(u,d,{esc,a.left,a.left,enter,end,enter});EXPECT(u.editor_==Editor::Duration);
  press(u,d,{a.right,35});EXPECT(u.page_==Page::Help);press(u,d,{a.up,a.down,enter});EXPECT(u.page_==Page::Help);
  press(u,d,{esc});EXPECT(u.editor_==Editor::Duration&&u.seg_==2);
  press(u,d,{esc});EXPECT(u.page_==Page::Timers);
  u.accept_snapshot("A\t4\t7\t30\t31\t1\tBELL\t9\tRING\t-\tWork\nS\tBELL\n");
  EXPECT(u.page_==Page::Alert&&u.selected_==0);
  press(u,d,{a.down});EXPECT(u.selected_==1);press(u,d,{a.up});EXPECT(u.selected_==0);
  press(u,d,{a.up});EXPECT(u.selected_==1);
  u.accept_snapshot("S\tBELL\n");EXPECT(u.page_==Page::Timers);
  std::cout << a.name << " arrows work on every page\n";
 }
 static void run(ClockUi& u){
  // Bare F/X/Z/C as printed on the keys, then the Fn-layer arrow codes.
  physical_arrows(u,{33,45,44,46,"Printed"});physical_arrows(u,{103,108,105,106,"Fn-layer"});
  saved_settings();time_format(u);
  label_editor(u);new_timer(u);new_alarm(u);lists(u);
  u.go(Page::Settings);const auto before=u.selected_;keys(u,{LV_KEY_NEXT});EXPECT(u.selected_!=before);
  keys(u,{LV_KEY_PREV});EXPECT(u.selected_==before);
 }
};
}
int main(){lv_init();auto* display=lv_display_create(320,170);if(!display)return 1;
 {app::AssetManager assets;viewmodel::BaseViewModel vm;bool running=true;tickbell::ClockUi ui(assets,vm,running);tickbell::KeyboardTest::run(ui);}
 lv_display_delete(display);lv_deinit();
 std::cout << "Tick & Bell editor, form, list and alert flows passed\n";}
