/*
 * SPDX-License-Identifier: MIT
 * The shared home menu follows the NFC Tools visual reference. Official Template owns
 * display, keyboard routing and theme persistence.
 */
#pragma once

#include "clock_client.h"
#include "home_menu.h"
#include "row_focus_style.h"
#include "device_status.h"
#include "asset_manager.h"
#include "base_viewmodel.h"
#include "linux_input.h"
#include "screenshot_service.h"
#include "lvgl.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <cstdio>
#include <ctime>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace tickbell {
class ClockUi {
    friend struct KeyboardTest;
    enum class Page { Home, Timers, Alarms, Timer, EditTimer, EditAlarm, Presets, Sounds,
                      When, Days, Label, Settings, Confirm, Alert, Help };
    // A segmented field editor (hours:minutes:seconds, hour:minute AM/PM,
    // year-month-day, or a single number) drawn over the page that opened it.
    enum class Editor { None, Duration, Time, Date, Snooze };
    enum class When { Once, Days, Date };
    struct Timer { int id, dur, left; std::string status, sound, label; };
    struct Alarm { int id,h,m,mask; bool enabled; std::string sound; int snooze; std::string status,date,label; };
    struct Recent { int seconds; std::string sound,label; };
    struct Row {
        std::string name,value;
        bool opens;
        std::function<void()> activate;
        std::function<void(int)> adjust{};
        int key=0;        // Stable identity, so selection follows a row that moves.
        bool dim=false;   // Inactive entry: an alarm that is off, a recent timer.
        int value_width=128;
    };
    struct Seg { int* value; int minimum,maximum,digits; const char* name; bool meridiem; };

    // The scheduler and IPC do not run on LVGL's input or draw thread.
    class Wire {
        std::mutex lock_;
        std::condition_variable wake_;
        bool stop_ = false, queued_ = false, busy_ = false, ready_ = false, was_mutator_ = false;
        std::string command_, answer_;
        std::thread worker_;
    public:
        Wire() : worker_([this]{
            for (;;) {
                std::unique_lock<std::mutex> lock(lock_);
                wake_.wait(lock,[this]{return stop_ || queued_;});
                if (stop_) return;
                auto command = command_;
                queued_ = false;
                busy_ = true;
                lock.unlock();
                std::string answer;
                try { answer = request(command); }
                catch (...) { answer = "ERR\tScheduler unavailable\n"; }
                lock.lock();
                answer_ = std::move(answer);
                was_mutator_ = (command != "SNAP");
                busy_ = false;
                ready_ = true;
            }
        }) {}
        ~Wire(){ {std::lock_guard<std::mutex> lock(lock_); stop_=true;} wake_.notify_one(); worker_.join(); }
        bool send(std::string command){
            std::lock_guard<std::mutex> lock(lock_);
            if(queued_ || busy_ || ready_) return false;
            command_=std::move(command); queued_=true; wake_.notify_one(); return true;
        }
        bool collect(std::string& result,bool& mutation){
            std::lock_guard<std::mutex> lock(lock_);
            if(!ready_) return false;
            result=std::move(answer_); mutation=was_mutator_; ready_=false; return true;
        }
    };

    app::AssetManager& assets_;
    viewmodel::BaseViewModel& vm_;
    bool& running_;
    Page page_=Page::Home, return_=Page::Home, edit_from_=Page::Timers, sound_from_=Page::EditTimer,
         confirmation_from_=Page::Timer, alert_from_=Page::Home;
    int home_=0, selected_=0, first_=0, direction_=0, id_=0, keep_key_=0;
    int draft_id_=0,h_=0,m_=5,s_=0,mask_=0,snooze_=9,year_=2026,month_=1,day_=1;
    bool draft_alarm_=false, alert_alarm_=false, busy_=false;
    When when_=When::Once;
    int alert_id_=0, form_row_=0, confirm_row_=0;
    uint32_t poll_=0, notice_at_=0, status_at_=0, busy_at_=0;
    int battery_=-1;
    lv_obj_t *clock_text_=nullptr,*battery_text_=nullptr;
    std::string draft_label_, draft_sound_="BELL", draft_saved_, label_buffer_, notice_, pending_text_, pending_command_;
    std::string confirm_title_, confirm_no_, confirm_yes_, home_detail_;
    std::function<void()> confirm_action_;
    std::string snapshot_, default_sound_="BELL";
    Page success_=Page::Home;
    int success_key_=0;
    std::vector<Timer> timers_;
    std::vector<Alarm> alarms_;
    std::vector<Recent> recent_;
    std::vector<Row> rows_;
    Editor editor_=Editor::None;
    std::vector<Seg> segs_;
    int seg_=0, edit_[3]{}, meridiem_=0;
    bool editor_first_=false;
    std::string typed_;
    size_t label_cursor_=0;
    int ignored_alarm_=0, ignored_timer_=0;
    lv_obj_t *root_=nullptr;
    lv_timer_t* refresh_=nullptr;
    Wire wire_;
    cp0_ui::HomeMenu home_menu_;

    static int num(const std::string& x){
        char *end=nullptr;
        long n=std::strtol(x.c_str(),&end,10);
        return end && *end=='\0' && n>=0 && n<=2000000000L ? static_cast<int>(n) : 0;
    }
    // ---- Text helpers ---------------------------------------------------
    // Countdown text: 4:59 under an hour, 1:04:59 above it.
    static std::string clock(int seconds) {
        char b[32];
        if(seconds>=3600) std::snprintf(b,sizeof b,"%d:%02d:%02d",seconds/3600,(seconds/60)%60,seconds%60);
        else std::snprintf(b,sizeof b,"%d:%02d",seconds/60,seconds%60);
        return b;
    }
    // Clock time in the format chosen in Settings: 7:30 PM or 19:30.
    std::string wall(int h,int m) const {
        char b[24];
        if(vm_.is_hour24())std::snprintf(b,sizeof b,"%02d:%02d",h,m);
        else std::snprintf(b,sizeof b,"%d:%02d %s",h%12?h%12:12,m,h<12?"AM":"PM");
        return b;
    }
    static std::string named(const std::string& name,const char* fallback) {return name.empty()?fallback:name;}
    static std::string both(const std::string& first,const std::string& second) {
        if(first.empty())return second;
        if(second.empty())return first;
        return first+", "+second;
    }
    static std::string sound_name(const std::string& sound) {
        if(sound=="NONE") return "Silent";
        if(sound=="STOP") return "Stop playing";
        if(sound=="PULSE") return "Pulse";
        if(sound=="MARIMBA") return "Marimba";
        if(sound=="DIGITAL") return "Digital";
        return sound=="CHIME"?"Chime":"Bell";
    }
    static std::string days_name(int days) {
        if(!days) return "Once";
        if(days==127) return "Every day";
        if(days==31) return "Weekdays";
        if(days==96) return "Weekends";
        const std::array<const char*,7> day{"Mo","Tu","We","Th","Fr","Sa","Su"};
        std::string text; for(int i=0;i<7;i++) if(days&(1<<i)){ if(!text.empty())text+=" ";text+=day[i]; }
        return text;
    }
    static std::tm local_at(std::time_t when){
        std::tm t{};
#if defined(_WIN32)
        localtime_s(&t,&when);
#else
        localtime_r(&when,&t);
#endif
        return t;
    }
    static std::tm local_now(){ return local_at(std::time(nullptr)); }
    static int max_day(int year,int month) {
        static constexpr int lengths[]{31,28,31,30,31,30,31,31,30,31,30,31};
        return lengths[month-1]+(month==2 && year%4==0 && (year%100!=0 || year%400==0));
    }
    static std::string iso_date(int year,int month,int day) {
        char b[36]; std::snprintf(b,sizeof b,"%04d-%02d-%02d",year,month,day);return b;
    }
    static bool date_parts(const std::string& date,int& year,int& month,int& day) {
        if(date.size()!=10)return false;
        year=num(date.substr(0,4));month=num(date.substr(5,2));day=num(date.substr(8,2));
        return year>=1970 && month>=1 && month<=12 && day>=1 && day<=max_day(year,month);
    }
    // "Dec 1" this year, "Dec 1 2027" otherwise.
    static std::string date_text(const std::string& date) {
        int year,month,day;
        if(!date_parts(date,year,month,day))return date;
        static constexpr std::array<const char*,12> names{"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
        std::string out=std::string(names[month-1])+" "+std::to_string(day);
        if(year!=local_now().tm_year+1900)out+=" "+std::to_string(year);
        return out;
    }
    // The next moment an alarm with this schedule would ring, or 0 when it
    // cannot (a date and time already past). Mirrors the scheduler's rule so
    // the screen can explain itself; the scheduler remains the authority.
    static std::time_t occurrence(int h,int m,int mask,const std::string& date) {
        const std::time_t now=std::time(nullptr);
        int year,month,day;
        if(date_parts(date,year,month,day)){
            std::tm at{};at.tm_year=year-1900;at.tm_mon=month-1;at.tm_mday=day;at.tm_hour=h;at.tm_min=m;at.tm_isdst=-1;
            const auto t=std::mktime(&at);
            return t>now?t:0;
        }
        const std::tm today=local_at(now);
        for(int ahead=0;ahead<=7;++ahead){
            std::tm candidate=today;
            candidate.tm_mday+=ahead;candidate.tm_hour=12;candidate.tm_min=candidate.tm_sec=0;candidate.tm_isdst=-1;
            if(std::mktime(&candidate)==static_cast<std::time_t>(-1))continue;
            const int weekday=(candidate.tm_wday+6)%7;
            if(mask && !(mask&(1<<weekday)))continue;
            candidate.tm_hour=h;candidate.tm_min=m;candidate.tm_sec=0;candidate.tm_isdst=-1;
            const auto t=std::mktime(&candidate);
            if(t!=static_cast<std::time_t>(-1) && t>now)return t;
        }
        return 0;
    }
    // "today", "tomorrow", a weekday within the week, otherwise a date.
    static std::string day_word(std::time_t when) {
        if(!when)return "";
        auto noon=[](std::time_t t){std::tm x=local_at(t);x.tm_hour=12;x.tm_min=x.tm_sec=0;x.tm_isdst=-1;return std::mktime(&x);};
        const long days=std::lround(std::difftime(noon(when),noon(std::time(nullptr)))/86400.0);
        if(days==0)return "today";
        if(days==1)return "tomorrow";
        const std::tm at=local_at(when);
        if(days>1 && days<7){
            static constexpr std::array<const char*,7> names{"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
            return names[at.tm_wday];
        }
        return date_text(iso_date(at.tm_year+1900,at.tm_mon+1,at.tm_mday));
    }
    static std::string capital(std::string text) {
        if(!text.empty() && text[0]>='a' && text[0]<='z')text[0]=static_cast<char>(text[0]-'a'+'A');
        return text;
    }

    // ---- Palette and drawing primitives ---------------------------------
    uint32_t body() const { return vm_.is_dark_mode()?0x101014:0xffffff; }
    uint32_t bar() const { return vm_.is_dark_mode()?0x0f0f0f:0xfafafc; }
    uint32_t selected_fill() const { return vm_.is_dark_mode()?0x141414:0xf5f5f5; }
    uint32_t row_fill() const { return vm_.is_dark_mode()?cp0_ui::row_focus::dark_fill:cp0_ui::row_focus::light_fill; }
    uint32_t border() const { return vm_.is_dark_mode()?0x3d3d3d:0xe0e0e6; }
    uint32_t ink() const {return vm_.is_dark_mode()?0xe6e6e6:0x1f2225;}
    uint32_t secondary() const {return vm_.is_dark_mode()?0xb8b8b8:0x555a5f;}
    uint32_t accent() const {return vm_.is_dark_mode()?0x67ea94:0x139a4d;}

    lv_obj_t* block(lv_obj_t* parent,int x,int y,int w,int h,uint32_t color,int radius=0) {
        auto* item=lv_obj_create(parent); lv_obj_remove_style_all(item);
        lv_obj_clear_flag(item,LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(item,x,y); lv_obj_set_size(item,w,h);
        lv_obj_set_style_bg_color(item,lv_color_hex(color),0);
        lv_obj_set_style_bg_opa(item,LV_OPA_COVER,0);
        lv_obj_set_style_radius(item,radius,0); return item;
    }
    // The handheld loads its text face at the requested size. Where that face
    // is absent (the desktop simulator) use the built-in face at the same
    // size, so a simulator capture keeps the handheld's proportions.
    const lv_font_t* typeface(int size) {
        if(auto* loaded=assets_.load_standard_font(size,app::StandardFontWeight::Regular))return loaded;
        if(size>=28)return &lv_font_montserrat_28;
        if(size>=24)return &lv_font_montserrat_24;
        if(size>=16)return &lv_font_montserrat_16;
        if(size>=14)return &lv_font_montserrat_14;
        return &lv_font_montserrat_12;
    }
    lv_obj_t* text(lv_obj_t* parent,const std::string& value,int x,int y,int w,int font,
                   uint32_t color,lv_text_align_t align=LV_TEXT_ALIGN_LEFT) {
        auto* l=lv_label_create(parent);
        const auto* f=typeface(font);
        lv_obj_set_style_text_font(l,f,0);
        lv_obj_set_style_text_color(l,lv_color_hex(color),0);
        lv_obj_set_pos(l,x,y);
        // One line, shortened with dots: text never spills into the next row.
        lv_obj_set_size(l,w,lv_font_get_line_height(f));
        lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(l,align,0);
        lv_label_set_text(l,value.c_str()); return l;
    }
    void refresh_header_status() {
        if(page_==Page::Home){home_menu_.set_battery(battery_);return;}
        if(!clock_text_||!battery_text_)return;
        // The header clock follows the same format as every alarm time.
        const auto local=local_now();
        lv_label_set_text(clock_text_,wall(local.tm_hour,local.tm_min).c_str());
        lv_obj_set_x(clock_text_,(battery_>=0?257:311)-clock_width());
        auto percent=battery_>=0?std::to_string(battery_)+"%":std::string{};
        lv_label_set_text(battery_text_,percent.c_str());
    }
    void read_status() {
        const auto status=platform::read_device_status();
        battery_=status.battery_present&&status.battery_percent>=0&&status.battery_percent<=100
            ? status.battery_percent : -1;
        status_at_=lv_tick_get();
        refresh_header_status();
    }
    int clock_width() const { return vm_.is_hour24()?46:74; }
    void heading(const std::string& title) {
        auto* header=block(root_,0,0,320,30,bar());
        text(header,title,9,7,240-clock_width(),14,ink());
        clock_text_=text(header,"",257-clock_width(),7,clock_width(),14,ink(),LV_TEXT_ALIGN_RIGHT);
        battery_text_=text(header,"",264,7,47,14,ink(),LV_TEXT_ALIGN_RIGHT);
        refresh_header_status();
        block(root_,0,29,320,1,border());
    }
    void footer(const std::string& hint) {
        auto* f=block(root_,0,145,320,25,bar());
        block(f,0,0,320,1,border());
        text(f,notice_.empty()?hint:notice_,8,5,304,12,notice_.empty()?secondary():ink());
    }
    void notice(std::string text) { notice_=std::move(text);notice_at_=lv_tick_get(); }
    // keep: the row identity to select on arrival; row: a fixed row index.
    void go(Page next,int keep=0,int row=0) {
        page_=next; selected_=row; first_=0; keep_key_=keep; editor_=Editor::None; notice_.clear(); render();
    }
    Row& add(std::string name,std::string value,bool opens,std::function<void()> fn) {
        rows_.push_back({std::move(name),std::move(value),opens,std::move(fn)});
        return rows_.back();
    }
    // The shared submenu list: neutral fill, rounded corners and an accent
    // stripe on the selected row only, a chevron when that row opens another
    // page, and a position bar when the rows do not all fit.
    void list(int top=33,int visible=4) {
        if(rows_.empty()) return;
        selected_=std::clamp(selected_,0,static_cast<int>(rows_.size())-1);
        if(selected_<first_)first_=selected_;
        if(selected_>=first_+visible)first_=selected_-visible+1;
        first_=std::clamp(first_,0,std::max(0,static_cast<int>(rows_.size())-visible));
        const bool overflow=static_cast<int>(rows_.size())>visible;
        const int width=overflow?298:304;
        for(int i=first_;i<static_cast<int>(rows_.size())&&i<first_+visible;i++){
            auto& r=rows_[i];const bool selected=i==selected_;
            constexpr int row_height = 25;
            auto* row=block(root_,8,top+(i-first_)*27,width,row_height,selected?row_fill():body(),cp0_ui::row_focus::radius);
            if(selected)block(row,0,0,cp0_ui::row_focus::stripe_width,row_height,accent(),1);
            const bool arrow=selected&&r.opens;
            const int end=width-9-(arrow?13:0);
            const int valw=r.value.empty()?0:std::min(r.value_width,end-70);
            text(row,r.name,10,4,end-10-valw,14,r.dim?secondary():ink());
            if(valw)text(row,r.value,end-valw,5,valw,13,secondary(),LV_TEXT_ALIGN_RIGHT);
            if(arrow)text(row,">",width-17,4,12,14,accent(),LV_TEXT_ALIGN_RIGHT);
        }
        if(overflow){
            const int bar_top=top+3,height=visible*27-6;
            block(root_,312,bar_top,3,height,border(),1);
            const int marker=std::max(10,height*visible/static_cast<int>(rows_.size()));
            const int offset=(height-marker)*selected_/static_cast<int>(rows_.size()-1);
            block(root_,312,bar_top+offset,3,marker,accent(),1);
        }
    }
    // A large value with one supporting line, above a two-row list.
    void hero(const std::string& large,const std::string& small) {
        text(root_,large,16,32,288,24,ink(),LV_TEXT_ALIGN_CENTER);
        text(root_,small,16,67,288,12,secondary(),LV_TEXT_ALIGN_CENTER);
    }

    // ---- Lookups and summaries ------------------------------------------
    const Timer* timer(int id) const {
        const auto i=std::find_if(timers_.begin(),timers_.end(),[id](const auto& x){return x.id==id;});
        return i==timers_.end()?nullptr:&*i;
    }
    const Alarm* alarm(int id) const {
        const auto i=std::find_if(alarms_.begin(),alarms_.end(),[id](const auto& x){return x.id==id;});
        return i==alarms_.end()?nullptr:&*i;
    }
    static int rank(const Timer& t) { return t.status=="RING"?0:t.status=="RUN"?1:t.status=="PAUSE"?2:3; }
    std::vector<const Timer*> timers_in_order() const {
        std::vector<const Timer*> out;
        for(const auto& t:timers_)out.push_back(&t);
        std::stable_sort(out.begin(),out.end(),[](const Timer* a,const Timer* b){
            if(rank(*a)!=rank(*b))return rank(*a)<rank(*b);
            return a->left<b->left;
        });
        return out;
    }
    std::vector<const Alarm*> alarms_in_order() const {
        std::vector<const Alarm*> out;
        for(const auto& a:alarms_)out.push_back(&a);
        std::stable_sort(out.begin(),out.end(),[](const Alarm* a,const Alarm* b){
            return a->h*60+a->m<b->h*60+b->m;
        });
        return out;
    }
    static std::string timer_time(const Timer& t) {
        if(t.status=="RING"||t.status=="DONE")return clock(t.dur);
        return clock(t.left);
    }
    static std::string timer_note(const Timer& t) {
        if(t.status=="RING")return both(t.label,"Ringing");
        if(t.status=="DONE")return both(t.label,"Finished");
        if(t.status=="PAUSE")return both(t.label,"Paused");
        return named(t.label,"Running");
    }
    static const char* timer_verb(const Timer& t) {
        return t.status=="RUN"?"Pause":t.status=="PAUSE"?"Resume":t.status=="RING"?"Stop":"Restart";
    }
    static std::time_t next_ring(const Alarm& a) { return occurrence(a.h,a.m,a.mask,a.date=="-"?"":a.date); }
    static std::string alarm_note(const Alarm& a) {
        if(a.status=="RING")return both(a.label,"Ringing");
        if(a.status=="SNOOZE")return both(a.label,"Snoozed");
        if(!a.enabled)return both(a.label,"Off");
        if(a.date!="-")return both(a.label,date_text(a.date));
        if(a.mask)return both(a.label,days_name(a.mask));
        return both(a.label,capital(day_word(next_ring(a))));
    }
    std::string home_detail(int item) const {
        if(item==0){
            int running=0,paused=0,ringing=0,soonest=0;
            for(const auto& t:timers_){
                if(t.status=="RING")++ringing;
                else if(t.status=="PAUSE")++paused;
                else if(t.status=="RUN"){ if(!running||t.left<soonest)soonest=t.left; ++running; }
            }
            if(ringing)return "Timer finished";
            if(running==1)return clock(soonest)+" left";
            if(running>1)return std::to_string(running)+" running, next in "+clock(soonest);
            if(paused)return std::to_string(paused)+" paused";
            return "Start or manage countdowns";
        }
        if(item==1){
            std::time_t soonest=0;const Alarm* next=nullptr;
            for(const auto& a:alarms_){
                if(a.status=="RING")return "Alarm ringing";
                if(!a.enabled)continue;
                const auto at=next_ring(a);
                if(at && (!soonest||at<soonest)){soonest=at;next=&a;}
            }
            if(next)return "Next: "+wall(next->h,next->m)+" "+day_word(soonest);
            if(!alarms_.empty())return "All alarms are off";
            return "Schedule and manage alarms";
        }
        return "Appearance, sounds & help";
    }
    void carousel_update(int dir) {
        static constexpr std::array<const char*,3> icons{LV_SYMBOL_REFRESH,LV_SYMBOL_BELL,LV_SYMBOL_SETTINGS};
        static constexpr std::array<const char*,3> names{"Timers","Alarms","Settings"};
        home_detail_=home_detail(home_);
        home_menu_.set_item(home_, icons[(home_+2)%3], icons[home_], icons[(home_+1)%3],
                            names[home_], home_detail_.c_str());
        home_menu_.animate(dir);
    }
    void carousel() {
        const cp0_ui::HomeMenuPalette colors{body(),bar(),ink(),accent(),secondary(),border()};
        home_menu_=cp0_ui::HomeMenu::create(root_,colors,3,LV_SYMBOL_BELL,"TICK & BELL",
                                           "Z / C  choose    Enter  open    Fn+H  help");
        home_menu_.set_battery(battery_);
        carousel_update(direction_);direction_=0;
    }

    // ---- Scheduler requests ----------------------------------------------
    static std::string join(const std::string& x,int id){return x+"\t"+std::to_string(id);}
    // target: the page to show once the scheduler confirms; key: the row to
    // select there. Nothing is shown as done before that confirmation.
    void act(std::string cmd,Page target,std::string msg,int key=0) {
        if(busy_)return;
        if(!wire_.send(cmd))pending_command_=std::move(cmd);
        busy_=true; busy_at_=lv_tick_get(); success_=target; success_key_=key; pending_text_=std::move(msg);
    }

    // ---- Drafts and forms -------------------------------------------------
    Page form_page() const { return draft_alarm_?Page::EditAlarm:Page::EditTimer; }
    std::string draft_date() const { return iso_date(year_,month_,day_); }
    std::string draft_state() const {
        std::ostringstream out;
        out<<h_<<'|'<<m_<<'|'<<s_<<'|'<<mask_<<'|'<<snooze_<<'|'<<static_cast<int>(when_)<<'|'
           <<draft_date()<<'|'<<draft_sound_<<'|'<<draft_label_;
        return out.str();
    }
    bool draft_changed() const { return draft_state()!=draft_saved_; }
    void to_form(int row) { go(form_page(),0,row); }
    void leave_form(Page next,int keep=0,int row=0) { form_row_=selected_; go(next,keep,row); }
    void open_timer(const Timer* t=nullptr){
        edit_from_=page_;draft_alarm_=false;draft_id_=t?t->id:0;
        const int total=t?t->dur:300;h_=total/3600;m_=(total/60)%60;s_=total%60;
        draft_label_=t?t->label:"";draft_sound_=t?t->sound:default_sound_;
        draft_saved_=draft_state();
        go(Page::EditTimer);
        // A new timer starts where the choice is: on its duration.
        if(!t){open_editor(Editor::Duration);editor_first_=true;render();}
    }
    void open_alarm(const Alarm* a=nullptr){
        edit_from_=page_;draft_alarm_=true;draft_id_=a?a->id:0;
        const auto now=local_now();
        year_=now.tm_year+1900;month_=now.tm_mon+1;day_=now.tm_mday;
        if(a){
            h_=a->h;m_=a->m;mask_=a->mask;snooze_=a->snooze;draft_label_=a->label;draft_sound_=a->sound;
            when_=a->date!="-"?When::Date:a->mask?When::Days:When::Once;
            int year,month,day;
            if(date_parts(a->date,year,month,day)){year_=year;month_=month;day_=day;}
        } else {
            h_=(now.tm_hour+1)%24;m_=0;s_=0;mask_=0;snooze_=9;when_=When::Once;
            draft_label_.clear();draft_sound_=default_sound_;
        }
        draft_saved_=draft_state();
        go(Page::EditAlarm);
        if(!a){open_editor(Editor::Time);editor_first_=true;render();}
    }
    void save(){
        if(draft_alarm_){
            const bool dated=when_==When::Date;
            if(dated && !occurrence(h_,m_,0,draft_date())){notice("That date and time has passed");render();return;}
            // Saving an alarm switches it on, as setting one always does.
            std::string c=draft_id_?join("AEDIT",draft_id_):"ACREATE";
            c+="\t"+std::to_string(h_)+"\t"+std::to_string(m_)+"\t"+std::to_string(when_==When::Days?mask_:0)+"\t1"
               +"\t"+draft_sound_+"\t"+std::to_string(snooze_)+"\t"+(dated?draft_date():"-")+"\t"+draft_label_;
            act(std::move(c),Page::Alarms,"Alarm saved",draft_id_);
        } else if(draft_id_){
            act(join("TEDIT",draft_id_)+"\t"+draft_sound_+"\t"+draft_label_,edit_from_,"Timer saved",draft_id_);
        } else {
            const int secs=h_*3600+m_*60+s_;
            if(!secs){notice("Enter a duration greater than zero");render();return;}
            act("TADD\t"+std::to_string(secs)+"\t"+draft_sound_+"\t"+draft_label_,Page::Timers,"Timer started");
        }
    }
    void choose_sounds(){
        sound_from_=page_;
        const std::vector<std::string> all{"BELL","CHIME","PULSE","MARIMBA","DIGITAL","NONE","STOP"};
        const auto& current=sound_from_==Page::Settings?default_sound_:draft_sound_;
        const auto i=std::find(all.begin(),all.end(),current);
        leave_form(Page::Sounds,0,i==all.end()?0:static_cast<int>(i-all.begin()));
    }
    void edit_label(){
        label_buffer_=draft_label_;label_cursor_=label_buffer_.size();leave_form(Page::Label);
    }
    // Cancel is first, so a second Enter never destroys anything.
    void confirm(std::string title,std::string no,std::string yes,std::function<void()> action) {
        confirmation_from_=page_;confirm_row_=selected_;
        confirm_title_=std::move(title);confirm_no_=std::move(no);confirm_yes_=std::move(yes);
        confirm_action_=std::move(action);
        const int keep=keep_key_;
        go(Page::Confirm);
        keep_key_=keep;
    }
    void leave_confirm() {
        const int keep=keep_key_;
        go(confirmation_from_,keep,confirm_row_);
    }
    void remove_timer(int id) {
        confirm("Remove this timer?","Keep timer","Remove timer",[this,id]{
            act(join("TDELETE",id),Page::Timers,"Timer removed");});
    }
    void remove_alarm(int id) {
        confirm("Remove this alarm?","Keep alarm","Remove alarm",[this,id]{
            act(join("ADELETE",id),Page::Alarms,"Alarm removed");});
    }
    void toggle_timer(const Timer& t,Page stay) {
        if(t.status=="RUN")act(join("TPAUSE",t.id),stay,"Paused",t.id);
        else if(t.status=="PAUSE")act(join("TRESUME",t.id),stay,"Resumed",t.id);
        else if(t.status=="RING")act(join("TDISMISS",t.id),stay,"Alert stopped",t.id);
        else act(join("TREPEAT",t.id),stay,"Timer restarted",t.id);
    }
    void toggle_alarm(const Alarm& a) {
        if(a.status=="RING")act(join("ADISMISS",a.id),Page::Alarms,"Alarm stopped",a.id);
        else if(a.status=="SNOOZE")act(join("ADISMISS",a.id),Page::Alarms,"Snooze stopped",a.id);
        else if(!a.enabled && !next_ring(a)){notice("That date has passed. Open it to change the date.");render();}
        else act(join("ATOGGLE",a.id),Page::Alarms,a.enabled?"Alarm off":"Alarm on",a.id);
    }

    // ---- Segmented editor -------------------------------------------------
    int seg_max(const Seg& s) const {
        return editor_==Editor::Date && s.value==&edit_[2] ? max_day(edit_[0],edit_[1]) : s.maximum;
    }
    void open_editor(Editor kind) {
        form_row_=selected_;editor_=kind;editor_first_=false;segs_.clear();typed_.clear();seg_=0;notice_.clear();
        switch(kind){
        case Editor::Duration:
            edit_[0]=h_;edit_[1]=m_;edit_[2]=s_;
            segs_={{&edit_[0],0,23,2,"Hours",false},{&edit_[1],0,59,2,"Minutes",false},{&edit_[2],0,59,2,"Seconds",false}};
            seg_=1;break;
        case Editor::Time:
            edit_[1]=m_;meridiem_=h_>=12;
            if(vm_.is_hour24()){
                edit_[0]=h_;
                segs_={{&edit_[0],0,23,2,"Hour",false},{&edit_[1],0,59,2,"Minute",false}};
            } else {
                edit_[0]=h_%12?h_%12:12;
                segs_={{&edit_[0],1,12,2,"Hour",false},{&edit_[1],0,59,2,"Minute",false},{&meridiem_,0,1,0,"AM or PM",true}};
            }
            break;
        case Editor::Date:
            edit_[0]=year_;edit_[1]=month_;edit_[2]=day_;
            segs_={{&edit_[0],std::min(year_,local_now().tm_year+1900),2099,4,"Year",false},
                   {&edit_[1],1,12,2,"Month",false},{&edit_[2],1,31,2,"Day",false}};
            seg_=1;break;
        case Editor::Snooze:
            edit_[0]=snooze_;
            segs_={{&edit_[0],1,30,2,"Minutes",false}};
            break;
        case Editor::None:break;
        }
    }
    void commit_segment() {
        auto& s=segs_[seg_];
        if(!typed_.empty()){*s.value=std::clamp(num(typed_),s.minimum,seg_max(s));typed_.clear();}
        if(editor_==Editor::Date)edit_[2]=std::min(edit_[2],max_day(edit_[0],edit_[1]));
    }
    void move_segment(int to) {
        commit_segment();
        seg_=std::clamp(to,0,static_cast<int>(segs_.size())-1);
    }
    void step_segment(int by) {
        commit_segment();
        auto& s=segs_[seg_];
        const int top=seg_max(s);
        int v=*s.value+by;
        if(v<s.minimum)v=top;else if(v>top)v=s.minimum;
        *s.value=v;
        if(editor_==Editor::Date)edit_[2]=std::min(edit_[2],max_day(edit_[0],edit_[1]));
    }
    // Page Up/Down: ten at a time, stopping at the field's limits.
    void leap_segment(int by) {
        commit_segment();
        auto& s=segs_[seg_];
        if(s.meridiem){*s.value=by>0;return;}
        *s.value=std::clamp(*s.value+by,s.minimum,seg_max(s));
        if(editor_==Editor::Date)edit_[2]=std::min(edit_[2],max_day(edit_[0],edit_[1]));
    }
    // Digits fill the focused field and move on once it is full or no longer
    // digit could fit, so 7 3 0 reads as 7:30 and 1 2 3 0 as 12:30.
    void type_digit(char digit) {
        if(segs_[seg_].meridiem)return;
        for(int attempt=0;attempt<2;++attempt){
            auto& s=segs_[seg_];
            const std::string candidate=typed_+digit;
            const int value=num(candidate);
            const int top=seg_max(s);
            const bool last=seg_+1>=static_cast<int>(segs_.size());
            if(static_cast<int>(candidate.size())<=s.digits && value<=top){
                typed_=candidate;
                if(static_cast<int>(candidate.size())==s.digits || value*10>top){
                    commit_segment();
                    if(!last)++seg_;
                }
                return;
            }
            // It does not fit here: finish this field and offer the digit to
            // the next one, or start this field again when there is none.
            if(typed_.empty())return;
            if(!last && !segs_[seg_+1].meridiem){commit_segment();++seg_;}
            else typed_.clear();
        }
    }
    void accept_editor() {
        commit_segment();
        const Editor kind=editor_;
        switch(kind){
        case Editor::Duration:
            if(!(edit_[0]||edit_[1]||edit_[2])){notice("Enter a duration greater than zero");render();return;}
            h_=edit_[0];m_=edit_[1];s_=edit_[2];break;
        case Editor::Time:
            h_=vm_.is_hour24()?edit_[0]:edit_[0]%12+(meridiem_?12:0);m_=edit_[1];break;
        case Editor::Date:
            year_=edit_[0];month_=edit_[1];day_=edit_[2];when_=When::Date;break;
        case Editor::Snooze:
            snooze_=edit_[0];break;
        case Editor::None:break;
        }
        const bool first=editor_first_;
        editor_=Editor::None;editor_first_=false;notice_.clear();
        // Finishing the opening field lands on the form's main action.
        if(kind==Editor::Date)to_form(1);
        else if(first)to_form(kind==Editor::Duration?3:static_cast<int>(alarm_save_row()));
        else {selected_=form_row_;render();}
    }
    std::size_t alarm_save_row() const { return snooze_?6:5; }
    std::string editor_title() const {
        switch(editor_){
        case Editor::Duration:return "Duration";
        case Editor::Time:return "Alarm time";
        case Editor::Date:return "Alarm date";
        case Editor::Snooze:return "Snooze length";
        case Editor::None:break;
        }
        return "";
    }
    void draw_editor() {
        heading(editor_title());
        const char* separator=editor_==Editor::Date?"-":":";
        std::vector<int> widths;int total=0;
        for(std::size_t i=0;i<segs_.size();++i){
            const int w=segs_[i].meridiem?64:segs_[i].digits==4?92:58;
            widths.push_back(w);total+=w+(i?16:0);
        }
        int x=(320-total)/2;
        for(std::size_t i=0;i<segs_.size();++i){
            const auto& s=segs_[i];const bool focus=static_cast<int>(i)==seg_;
            if(i){
                if(!s.meridiem)text(root_,separator,x,49,16,28,secondary(),LV_TEXT_ALIGN_CENTER);
                x+=16;
            }
            auto* field=block(root_,x,44,widths[i],46,focus?row_fill():body(),cp0_ui::row_focus::radius);
            if(focus)block(field,8,41,widths[i]-16,cp0_ui::row_focus::stripe_width,accent(),1);
            std::string shown;
            if(s.meridiem)shown=*s.value?"PM":"AM";
            else if(focus && !typed_.empty())shown=typed_;
            else {
                char b[16];
                std::snprintf(b,sizeof b,editor_==Editor::Time&&i==0&&!vm_.is_hour24()?"%d":s.digits==4?"%04d":"%02d",*s.value);
                shown=b;
            }
            text(field,shown,0,4,widths[i],28,ink(),LV_TEXT_ALIGN_CENTER);
            x+=widths[i];
        }
        const auto& s=segs_[seg_];
        const std::string guide=s.meridiem?std::string("A or P")
            :std::string(s.name)+", "+std::to_string(s.minimum)+" to "+std::to_string(seg_max(s));
        text(root_,guide,16,104,288,14,secondary(),LV_TEXT_ALIGN_CENTER);
        footer(segs_.size()>1?"Enter: Done   Arrows: Move   Esc: Back":"Enter: Done   Up/Down: Change   Esc: Back");
    }
    void editor_key(uint32_t k) {
        const int last=static_cast<int>(segs_.size())-1;
        if(k==LV_KEY_ENTER){accept_editor();return;}
        if(k==LV_KEY_LEFT)move_segment(seg_-1);
        else if(k==LV_KEY_RIGHT)move_segment(seg_+1);
        else if(k==LV_KEY_NEXT)move_segment(seg_==last?0:seg_+1);
        else if(k==LV_KEY_PREV)move_segment(seg_==0?last:seg_-1);
        else if(k==LV_KEY_HOME)move_segment(0);
        else if(k==LV_KEY_END)move_segment(last);
        else if(k==LV_KEY_UP)step_segment(1);
        else if(k==LV_KEY_DOWN)step_segment(-1);
        else if(k==platform::kKeyPageUp)leap_segment(10);
        else if(k==platform::kKeyPageDown)leap_segment(-10);
        else if(k==LV_KEY_BACKSPACE){
            if(!typed_.empty())typed_.pop_back();
            else if(seg_>0)--seg_;
        }
        else if(k==LV_KEY_DEL){typed_.clear();*segs_[seg_].value=segs_[seg_].minimum;}
        else if(k>='0'&&k<='9')type_digit(static_cast<char>(k));
        else if(editor_==Editor::Time && segs_.size()==3 && (k=='a'||k=='A')){commit_segment();meridiem_=0;}
        else if(editor_==Editor::Time && segs_.size()==3 && (k=='p'||k=='P')){commit_segment();meridiem_=1;}
        else if(k==' ' && segs_[seg_].meridiem)meridiem_=!meridiem_;
        notice_.clear();render();
    }

    // ---- Pages ------------------------------------------------------------
    std::string when_text() const {
        if(when_==When::Date)return date_text(draft_date());
        if(when_==When::Days)return days_name(mask_);
        return "Once, "+day_word(occurrence(h_,m_,0,""));
    }
    void nudge_minutes(int by) {
        int total=((h_*60+m_+by)%1440+1440)%1440;
        h_=total/60;m_=total%60;render();
    }
    void build_rows() {
        rows_.clear();
        switch(page_){
        case Page::Timers:
            // What is running comes first; making a new one follows it.
            for(const auto* t:timers_in_order()){
                auto& row=add(timer_time(*t),timer_note(*t),true,[this,n=t->id]{id_=n;go(Page::Timer);});
                row.key=t->id;row.value_width=190;
            }
            add("New timer","",true,[this]{open_timer();}).key=-1;
            for(std::size_t i=0;i<recent_.size();++i){
                const auto r=recent_[i];
                auto& row=add(clock(r.seconds),both(r.label,"Start again"),false,[this,r]{
                    act("TADD\t"+std::to_string(r.seconds)+"\t"+r.sound+"\t"+r.label,Page::Timers,"Timer started");
                });
                row.key=-100-static_cast<int>(i);row.dim=true;row.value_width=190;
            }
            break;
        case Page::Alarms:
            for(const auto* a:alarms_in_order()){
                auto& row=add(wall(a->h,a->m),alarm_note(*a),true,[this,n=a->id]{if(auto* x=alarm(n))open_alarm(x);});
                row.key=a->id;row.dim=!a->enabled && a->status=="IDLE";row.value_width=190;
            }
            add("New alarm","",true,[this]{open_alarm();}).key=-1;
            break;
        case Page::Timer:
            if(auto* t=timer(id_)){
                auto toggle=[this]{if(auto* x=timer(id_))toggle_timer(*x,Page::Timer);};
                if(t->status=="RUN")add("Pause","",false,toggle);
                else if(t->status=="PAUSE")add("Resume","",false,toggle);
                else if(t->status=="RING")add("Stop alert","",false,toggle);
                else add("Run again",clock(t->dur),false,toggle);
                if(t->status!="DONE")add("Reset",clock(t->dur),false,[this]{act(join("TRESET",id_),Page::Timer,"Reset to the full duration");});
                if(t->status!="RING")add("Label and sound",sound_name(t->sound),true,[this]{if(auto* x=timer(id_))open_timer(x);});
                add("Remove timer","",true,[this]{remove_timer(id_);});
            }
            break;
        case Page::EditTimer:
            if(!draft_id_){
                auto& row=add("Duration",clock(h_*3600+m_*60+s_),true,[this]{open_editor(Editor::Duration);render();});
                row.adjust=[this](int by){
                    const int total=std::clamp(h_*3600+m_*60+s_+by*60,60,23*3600+59*60+59);
                    h_=total/3600;m_=(total/60)%60;s_=total%60;render();
                };
            }
            add("Label",named(draft_label_,"Optional"),true,[this]{edit_label();});
            add("When timer ends",sound_name(draft_sound_),true,[this]{choose_sounds();});
            add(draft_id_?"Save timer":"Start timer","",false,[this]{save();});
            if(!draft_id_)add("Presets","",true,[this]{leave_form(Page::Presets);});
            break;
        case Page::EditAlarm: {
            add("Time",wall(h_,m_),true,[this]{open_editor(Editor::Time);render();})
                .adjust=[this](int by){nudge_minutes(by);};
            add("When",when_text(),true,[this]{leave_form(Page::When,0,static_cast<int>(when_));});
            add("Label",named(draft_label_,"Optional"),true,[this]{edit_label();});
            add("Sound",sound_name(draft_sound_),true,[this]{choose_sounds();});
            auto toggle=[this]{snooze_=snooze_?0:9;render();};
            add("Snooze",snooze_?"On":"Off",false,toggle).adjust=[toggle](int){toggle();};
            if(snooze_)add("Snooze length",std::to_string(snooze_)+" min",true,[this]{open_editor(Editor::Snooze);render();})
                .adjust=[this](int by){snooze_=snooze_+by<1?30:snooze_+by>30?1:snooze_+by;render();};
            add("Save alarm","",false,[this]{save();});
            if(draft_id_)add("Remove alarm","",true,[this]{remove_alarm(draft_id_);});
            break;
        }
        case Page::When:
            add("Once",when_==When::Once?"Selected":"",false,[this]{when_=When::Once;to_form(1);});
            add("Repeat on days",when_==When::Days?days_name(mask_):"",true,[this]{go(Page::Days);});
            add("On a date",when_==When::Date?date_text(draft_date()):"",true,[this]{
                if(when_!=When::Date){
                    // Start from the day this time would next come round.
                    const auto at=local_at(occurrence(h_,m_,0,""));
                    year_=at.tm_year+1900;month_=at.tm_mon+1;day_=at.tm_mday;
                }
                const int row=selected_;open_editor(Editor::Date);form_row_=row;render();
            });
            break;
        case Page::Days: {
            const char* days[]={"Monday","Tuesday","Wednesday","Thursday","Friday","Saturday","Sunday"};
            for(int i=0;i<7;i++)add(days[i],(mask_&(1<<i))?"On":"Off",false,[this,i]{mask_^=1<<i;render();});
            add("Done",days_name(mask_),false,[this]{finish_days();});
            break;
        }
        case Page::Presets:
            for(int n:{1,5,10,15,30,60})add(std::to_string(n)+" minute"+(n==1?"":"s"),"",false,[this,n]{
                act("TADD\t"+std::to_string(n*60)+"\t"+draft_sound_+"\t"+draft_label_,Page::Timers,"Timer started");
            });
            break;
        case Page::Sounds:
            for(std::string tone:{"BELL","CHIME","PULSE","MARIMBA","DIGITAL","NONE","STOP"}){
                if(tone=="STOP" && sound_from_!=Page::EditTimer)continue;
                const auto& current=sound_from_==Page::Settings?default_sound_:draft_sound_;
                add(sound_name(tone),tone==current?"Selected":"",false,[this,tone]{
                    if(sound_from_==Page::Settings)act("SETTONE\t"+tone,Page::Settings,"Default sound saved");
                    else {draft_sound_=tone;to_form(form_row_);}
                });
            }
            break;
        case Page::Settings:
            add("Appearance",vm_.is_dark_mode()?"Dark":"Light",false,[this]{vm_.set_dark_mode(!vm_.is_dark_mode());render();});
            add("Time format",vm_.is_hour24()?"24-hour":"12-hour",false,[this]{vm_.set_hour24(!vm_.is_hour24());render();});
            add("Default sound",sound_name(default_sound_),true,[this]{choose_sounds();});
            add("Help","",true,[this]{return_=Page::Settings;go(Page::Help);});
            break;
        case Page::Confirm:
            add(confirm_no_,"",false,[this]{leave_confirm();});
            add(confirm_yes_,"",false,[this]{auto action=confirm_action_;action();});
            break;
        case Page::Alert:
            if(alert_alarm_){
                auto* a=alarm(alert_id_);
                // Snooze first: a stray Enter should never cancel a wake-up.
                if(a&&a->snooze>0)add("Snooze",std::to_string(a->snooze)+" min",false,[this]{act(join("ASNOOZE",alert_id_),alert_from_,"Alarm snoozed");});
                add("Stop","",false,[this]{act(join("ADISMISS",alert_id_),alert_from_,"Alarm stopped");});
            } else {
                add("Stop","",false,[this]{act(join("TDISMISS",alert_id_),alert_from_,"Alert stopped");});
                if(auto* t=timer(alert_id_))add("Run again",clock(t->dur),false,[this]{act(join("TREPEAT",alert_id_),alert_from_,"Timer restarted");});
            }
            break;
        case Page::Home:case Page::Label:case Page::Help:break;
        }
    }
    void finish_days() {
        // Choosing no days is the same as a single alarm.
        when_=mask_?When::Days:When::Once;
        to_form(1);
    }
    void leave_edit() {
        go(edit_from_,draft_id_?draft_id_:-1);
    }
    void back(){
        if(editor_!=Editor::None){
            const bool first=editor_first_;
            editor_=Editor::None;editor_first_=false;selected_=form_row_;notice_.clear();
            // Backing out of a new item's opening field abandons the new item.
            if(first && !draft_changed()){leave_edit();return;}
            render();return;
        }
        switch(page_){
        case Page::Timers:case Page::Alarms:case Page::Settings:go(Page::Home);break;
        case Page::Timer:go(Page::Timers,id_);break;
        case Page::EditTimer:case Page::EditAlarm:
            if(draft_changed())confirm("Discard changes?","Keep editing","Discard changes",[this]{leave_edit();});
            else leave_edit();
            break;
        case Page::Presets:to_form(form_row_);break;
        case Page::When:to_form(1);break;
        case Page::Days:finish_days();break;
        case Page::Sounds:
            if(sound_from_==Page::Settings)go(Page::Settings,0,2);else to_form(form_row_);
            break;
        case Page::Label:to_form(form_row_);break;
        case Page::Confirm:leave_confirm();break;
        case Page::Alert:go(alert_from_);break;
        case Page::Help:go(return_);break;
        case Page::Home:break;
        }
    }
    std::string page_name() const {
        switch(page_){
        case Page::Timers:return "Timers";
        case Page::Alarms:return "Alarms";
        case Page::Timer:if(auto* t=timer(id_))return named(t->label,"Timer");return "Timer";
        case Page::EditTimer:return draft_id_?"Label and sound":"New timer";
        case Page::EditAlarm:return draft_id_?"Edit alarm":"New alarm";
        case Page::Presets:return "Presets";
        case Page::Sounds:return "Choose a sound";
        case Page::When:return "When";
        case Page::Days:return "Repeat on";
        case Page::Label:return "Edit label";
        case Page::Settings:return "Settings";
        case Page::Confirm:return confirm_title_;
        case Page::Alert:return alert_alarm_?"Alarm ringing":"Timer finished";
        case Page::Help:return "Keyboard help";
        case Page::Home:return "Tick & Bell";
        }
        return "";
    }
    std::string hint() const {
        const Row* row=rows_.empty()?nullptr:&rows_[std::clamp(selected_,0,static_cast<int>(rows_.size())-1)];
        switch(page_){
        case Page::Timers:
            if(row && row->key>0)if(auto* t=timer(row->key))
                return std::string("Enter: Open   Space: ")+timer_verb(*t)+"   Del: Remove";
            return row && row->key==-1?"Enter: New timer   Esc: Back":"Enter: Start again   Esc: Back";
        case Page::Alarms:
            if(row && row->key>0)if(auto* a=alarm(row->key)){
                if(a->status!="IDLE")return "Enter: Edit   Space: Stop   Del: Remove";
                return std::string("Enter: Edit   Space: ")+(a->enabled?"Off":"On")+"   Del: Remove";
            }
            return "Enter: New alarm   Esc: Back";
        case Page::Timer:return "Enter: Choose   Esc: Back";
        case Page::EditTimer:case Page::EditAlarm:
            if(row && !row->opens && !row->adjust)return "Enter: "+row->name+"   Esc: Back";
            if(row && row->adjust && !row->opens)return "Enter: Switch   1: Save   Esc: Back";
            return row && row->adjust?"Enter: Edit   Left/Right: +/-   1: Save":"Enter: Edit   1: Save   Esc: Back";
        case Page::Sounds:return "2: Preview   Enter: Choose   Esc: Back";
        case Page::Presets:return "Enter: Start   Esc: Back";
        case Page::When:return "Enter: Choose   Esc: Back";
        case Page::Days:return "Enter: Toggle   1: Done   Esc: Back";
        case Page::Alert:return "Enter: Choose   Esc: Hide";
        case Page::Confirm:return "Enter: Choose   Esc: Back";
        case Page::Settings:
            return row && !row->opens?"Enter: Switch   Esc: Back":"Enter: Open   Esc: Back";
        default:return "Enter: Open   Esc: Back";
        }
    }
    void render(){
        home_menu_={};
        clock_text_=battery_text_=nullptr;
        lv_obj_clean(root_);
        rows_.clear();
        lv_obj_set_style_bg_color(root_,lv_color_hex(body()),0);
        lv_obj_set_style_bg_opa(root_,LV_OPA_COVER,0);
        if(page_==Page::Home){carousel();return;}
        if(page_==Page::Help){
            heading(page_name());
            text(root_,"Arrows: F up, X down, Z left, C right",12,36,296,14,ink());
            text(root_,"Typing a label: hold Fn for arrows",12,58,296,14,ink());
            text(root_,"Space: pause a timer, switch an alarm",12,80,296,14,ink());
            text(root_,"Del: remove.  1: save a form",12,102,296,14,ink());
            text(root_,"Hold Esc on home to exit",12,124,296,14,ink());
            footer("Esc: Back");return;
        }
        if(editor_!=Editor::None){draw_editor();return;}
        heading(page_name());
        if(page_==Page::Label){
            block(root_,12,57,296,45,selected_fill(),6);
            auto shown=label_buffer_;shown.insert(std::min(label_cursor_,shown.size()),"|");
            text(root_,shown,21,70,278,16,ink());
            text(root_,std::to_string(label_buffer_.size())+" / 24 characters",12,111,296,12,secondary());
            footer("Enter: Keep   Esc: Cancel   Fn+Z/C: Cursor");return;
        }
        build_rows();
        if(keep_key_)for(std::size_t i=0;i<rows_.size();++i)if(rows_[i].key==keep_key_){selected_=static_cast<int>(i);break;}
        if(page_==Page::Timer||page_==Page::Alert){
            if(page_==Page::Alert && alert_alarm_){
                if(auto* a=alarm(alert_id_))hero(wall(a->h,a->m),named(a->label,"Alarm"));
            } else if(auto* t=timer(page_==Page::Alert?alert_id_:id_)){
                if(t->status=="RING")hero("Time's up",both(t->label,clock(t->dur)+" timer"));
                else if(t->status=="DONE")hero("Finished",both(t->label,clock(t->dur)+" timer"));
                else if(t->status=="PAUSE")hero(clock(t->left),"Paused, of "+clock(t->dur));
                else {
                    const auto end=local_at(std::time(nullptr)+t->left);
                    hero(clock(t->left),"Ends at "+wall(end.tm_hour,end.tm_min));
                }
            }
            list(86,2);
        } else list();
        if(rows_.empty())text(root_,"No longer available",12,58,296,15,secondary());
        else if(page_==Page::Timers && timers_.empty() && recent_.empty())
            text(root_,"No timers yet",18,66,286,12,secondary());
        else if(page_==Page::Alarms && alarms_.empty())
            text(root_,"No alarms yet",18,66,286,12,secondary());
        footer(hint());
    }

    // ---- Scheduler state ----------------------------------------------------
    static std::vector<std::string> split(const std::string& s){
        std::vector<std::string> out; std::size_t start=0;
        for(;;){auto pos=s.find('\t',start);out.push_back(s.substr(start,pos-start));if(pos==std::string::npos)return out;start=pos+1;}
    }
    bool interruptible() const {
        if(busy_||editor_!=Editor::None)return false;
        switch(page_){
        // An alert never discards a form or a choice in progress.
        case Page::Label:case Page::Confirm:case Page::EditAlarm:case Page::EditTimer:case Page::Days:
        case Page::When:case Page::Sounds:case Page::Presets:case Page::Alert:return false;
        default:return true;
        }
    }
    void accept_snapshot(const std::string& s) {
        if(s==snapshot_)return;
        const bool was_alert=page_==Page::Alert;
        snapshot_=s;
        timers_.clear();alarms_.clear();recent_.clear();
        std::istringstream lines(s);std::string line;
        while(std::getline(lines,line)){
            auto fields=split(line);
            if(fields[0]=="T" && fields.size()==7)
                timers_.push_back({num(fields[1]),num(fields[2]),num(fields[3]),fields[4],fields[5],fields[6]});
            if(fields[0]=="A" && fields.size()==11)
                alarms_.push_back({num(fields[1]),num(fields[2]),num(fields[3]),num(fields[4]),
                    fields[5]=="1",fields[6],num(fields[7]),fields[8],fields[9],fields[10]});
            if(fields[0]=="R" && fields.size()==4)
                recent_.push_back({num(fields[1]),fields[2],fields[3]});
            if(fields[0]=="S" && fields.size()>=2)default_sound_=fields[1];
        }
        if(was_alert){
            bool still_active = alert_alarm_ ? alarm(alert_id_) && alarm(alert_id_)->status=="RING"
                                               : timer(alert_id_) && timer(alert_id_)->status=="RING";
            if(!still_active){go(alert_from_);return;}
        }
        if(interruptible()) {
            for(const auto& a:alarms_)if(a.status=="RING" && ignored_alarm_!=a.id) {
                alert_from_=page_;alert_alarm_=true;alert_id_=a.id;go(Page::Alert);return;
            }
            for(const auto& t:timers_)if(t.status=="RING" && ignored_timer_!=t.id) {
                alert_from_=page_;alert_alarm_=false;alert_id_=t.id;go(Page::Alert);return;
            }
        }
        if(ignored_alarm_ && (!alarm(ignored_alarm_)||alarm(ignored_alarm_)->status!="RING"))ignored_alarm_=0;
        if(ignored_timer_ && (!timer(ignored_timer_)||timer(ignored_timer_)->status!="RING"))ignored_timer_=0;
        if(editor_!=Editor::None)return;
        switch(page_){
        case Page::Home:
            if(home_detail(home_)!=home_detail_){
                home_detail_=home_detail(home_);
                if(home_menu_.subtitle)lv_label_set_text(home_menu_.subtitle,home_detail_.c_str());
            }
            break;
        case Page::Timers:case Page::Alarms:case Page::Timer:
        case Page::Settings:case Page::Alert:render();break;
        default:break;
        }
    }
    void tick(){
        if(lv_tick_elaps(status_at_)>=5000)read_status();
        std::string reply; bool mutation=false;
        if(wire_.collect(reply,mutation)){
            if(mutation){
                busy_=false;
                if(reply.rfind("OK",0)==0){
                    const Page p=success_;const std::string msg=pending_text_;const int key=success_key_;
                    if(page_!=p)go(p,key);else if(key)keep_key_=key;
                    if(msg.empty())notice_.clear();else notice(msg);
                    render(); poll_=0;
                } else {
                    auto parts=split(reply.substr(0,reply.find('\n')));
                    notice(parts.size()>1?parts[1]:"No confirmation from scheduler");render();
                }
            } else if(reply.rfind("ERR",0)==0){
                if(!busy_ && page_!=Page::Home && notice_.empty()){notice("Scheduler unavailable. Try again.");render();}
            } else accept_snapshot(reply);
        }
        if(!pending_command_.empty()){
            if(wire_.send(pending_command_))pending_command_.clear();
        } else if(lv_tick_elaps(poll_)>=500 && wire_.send("SNAP"))poll_=lv_tick_get();
        // Say so only when a request is actually slow.
        if(busy_ && notice_!="Working..." && lv_tick_elaps(busy_at_)>400){notice("Working...");render();}
        if(!busy_ && !notice_.empty() && lv_tick_elaps(notice_at_)>3200){notice_.clear();render();}
    }

    // ---- Keys -------------------------------------------------------------
    // Only the label editor takes letters. Everywhere else, including the
    // number fields, the printed arrow keys (F, X, Z, C) must stay arrows, and
    // the keyboard only delivers them as arrows while no text is being typed.
    bool typing_now() const { return page_==Page::Label; }
    // One place where a key becomes a direction, so every page agrees. The
    // handheld already sends arrows for bare F/X/Z/C outside text entry; this
    // gives a desktop keyboard the same behavior.
    uint32_t direction(uint32_t k) const {
        if(typing_now())return k;
        switch(k){
        case 'f':case 'F':return LV_KEY_UP;
        case 'x':case 'X':return LV_KEY_DOWN;
        case 'z':case 'Z':return LV_KEY_LEFT;
        case 'c':case 'C':return LV_KEY_RIGHT;
        default:return k;
        }
    }
    void key(uint32_t k,bool held){
        if(held){if(k==LV_KEY_ESC && page_==Page::Home)running_=false;return;}
        if(busy_)return;
        k=direction(k);
        if(page_==Page::Help){
            // Help sits over whatever was open and hands it back untouched.
            if(k==LV_KEY_ESC||k==platform::kKeyHelp){page_=return_;render();}
            return;
        }
        if(k==platform::kKeyHelp || (!typing_now() && (k=='h'||k=='H'))){
            return_=page_;page_=Page::Help;render();return;
        }
        if(k==platform::kKeyPrintScreen){platform::screenshot::capture_active_screen();return;}
        if(editor_!=Editor::None){
            if(k==LV_KEY_ESC)back();else editor_key(k);
            return;
        }
        if(page_==Page::Label){
            if(k==LV_KEY_ESC){back();return;}
            if(k==LV_KEY_ENTER){draft_label_=label_buffer_;to_form(form_row_);return;}
            if(k==LV_KEY_LEFT){if(label_cursor_)--label_cursor_;}
            else if(k==LV_KEY_RIGHT){label_cursor_=std::min(label_buffer_.size(),label_cursor_+1);}
            else if(k==LV_KEY_HOME)label_cursor_=0;
            else if(k==LV_KEY_END)label_cursor_=label_buffer_.size();
            else if(k==LV_KEY_BACKSPACE){if(label_cursor_)label_buffer_.erase(--label_cursor_,1);}
            else if(k==LV_KEY_DEL){if(label_cursor_<label_buffer_.size())label_buffer_.erase(label_cursor_,1);}
            else if(k>=32 && k<=126 && label_buffer_.size()<24)label_buffer_.insert(label_cursor_++,1,static_cast<char>(k));
            render();return;
        }
        if(k==LV_KEY_ESC){
            if(page_==Page::Alert){if(alert_alarm_)ignored_alarm_=alert_id_;else ignored_timer_=alert_id_;}
            back();return;
        }
        if(page_==Page::Home){
            if(k==LV_KEY_LEFT||k==LV_KEY_PREV){home_=(home_+2)%3;carousel_update(-1);}
            else if(k==LV_KEY_RIGHT||k==LV_KEY_NEXT){home_=(home_+1)%3;carousel_update(1);}
            else if(k==LV_KEY_ENTER||k=='8')go(home_==0?Page::Timers:home_==1?Page::Alarms:Page::Settings);
            return;
        }
        if(k=='1'){
            if(page_==Page::EditTimer||page_==Page::EditAlarm){save();return;}
            if(page_==Page::Days){finish_days();return;}
        }
        if(k=='2' && page_==Page::Sounds){
            std::vector<std::string> all{"BELL","CHIME","PULSE","MARIMBA","DIGITAL"};
            if(selected_<static_cast<int>(all.size()))act("PREVIEW\t"+all[selected_],Page::Sounds,"Preview");
            else {notice("This choice has no sound");render();}
            return;
        }
        if(rows_.empty())return;
        const int item=rows_[selected_].key;
        if(item>0 && (page_==Page::Timers||page_==Page::Alarms)){
            const bool remove=k==LV_KEY_DEL||k==LV_KEY_BACKSPACE;
            if(page_==Page::Timers)if(auto* t=timer(item)){
                if(k==' '){toggle_timer(*t,Page::Timers);return;}
                if(remove){keep_key_=item;remove_timer(item);return;}
            }
            if(page_==Page::Alarms)if(auto* a=alarm(item)){
                if(k==' '){toggle_alarm(*a);return;}
                if(remove){keep_key_=item;remove_alarm(item);return;}
            }
        }
        if(k==LV_KEY_ENTER||k=='8'){auto fn=rows_[selected_].activate;fn();return;}
        if((k==LV_KEY_LEFT||k==LV_KEY_RIGHT)&&rows_[selected_].adjust){
            auto fn=rows_[selected_].adjust;fn(k==LV_KEY_LEFT?-1:1);return;
        }
        const int count=static_cast<int>(rows_.size());
        const bool page=k==platform::kKeyPageDown||k==platform::kKeyPageUp;
        const bool down=k==LV_KEY_DOWN||k==LV_KEY_NEXT||k==platform::kKeyPageDown;
        const bool up=k==LV_KEY_UP||k==LV_KEY_PREV||k==platform::kKeyPageUp;
        if(k==LV_KEY_HOME||k==LV_KEY_END)selected_=k==LV_KEY_HOME?0:count-1;
        // A page stops at either end; single steps wrap round.
        else if(page)selected_=std::clamp(selected_+(down?3:-3),0,count-1);
        else if(down||up)selected_=(selected_+count+(down?1:-1))%count;
        else return;
        keep_key_=rows_[selected_].key;
        render();
    }
    static bool typing(void* context){return static_cast<ClockUi*>(context)->typing_now();}
    static bool input(uint32_t key,const char*,bool held,void* context) {
        static_cast<ClockUi*>(context)->key(key,held);return true;
    }
    static void tick_cb(lv_timer_t* timer){static_cast<ClockUi*>(lv_timer_get_user_data(timer))->tick();}
public:
    ClockUi(app::AssetManager& assets,viewmodel::BaseViewModel& vm,bool& running)
      :assets_(assets),vm_(vm),running_(running),root_(lv_screen_active()){
        lv_obj_remove_style_all(root_);lv_obj_clear_flag(root_,LV_OBJ_FLAG_SCROLLABLE);
        platform::set_global_key_listener(input,this);
        platform::set_text_entry_query(typing,this);
        read_status();refresh_=lv_timer_create(tick_cb,50,this);poll_=lv_tick_get();wire_.send("SNAP");render();
    }
    ~ClockUi(){platform::clear_text_entry_query(typing,this);platform::clear_global_key_listener(input,this);lv_timer_delete(refresh_);}
};
} // namespace tickbell
