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
    enum class Page { Home, Timers, Alarms, Timer, Alarm, EditTimer, EditAlarm,
                      Presets, Recents, Sounds, Days, Label, Date, Settings, Confirm, Alert, Help };
    struct Timer { int id, dur, left; std::string status, sound, label; };
    struct Alarm { int id,h,m,mask; bool enabled; std::string sound; int snooze; std::string status,date,label; };
    struct Recent { int seconds; std::string sound,label; };
    struct Row {
        std::string name,value;
        bool opens;
        std::function<void()> activate;
    };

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
    int home_=0, selected_=0, first_=0, direction_=0, id_=0;
    int draft_id_=0,h_=0,m_=5,s_=0,mask_=0,snooze_=9,year_=2026,month_=1,day_=1;
    bool enabled_=true, draft_alarm_=false, alert_alarm_=false, busy_=false, dated_=true;
    int alert_id_=0;
    uint32_t poll_=0, notice_at_=0, status_at_=0;
    int battery_=-1;
    lv_obj_t *clock_text_=nullptr,*battery_text_=nullptr;
    std::string draft_label_, draft_sound_="BELL", label_buffer_, notice_, pending_text_, delete_command_, pending_command_;
    std::string snapshot_, default_sound_="BELL";
    Page success_=Page::Home;
    std::vector<Timer> timers_;
    std::vector<Alarm> alarms_;
    std::vector<Recent> recent_;
    std::vector<Row> rows_;
    lv_obj_t *root_=nullptr;
    lv_timer_t* refresh_=nullptr;
    Wire wire_;
    cp0_ui::HomeMenu home_menu_;

    static int num(const std::string& x){
        char *end=nullptr;
        long n=std::strtol(x.c_str(),&end,10);
        return end && *end=='\0' && n>=0 && n<=2000000000L ? static_cast<int>(n) : 0;
    }
    static std::string time(int h,int m,int s=-1) {
        char b[32]; if(s<0) std::snprintf(b,sizeof b,"%02d:%02d",h,m);
        else std::snprintf(b,sizeof b,"%02d:%02d:%02d",h,m,s);
        return b;
    }
    static std::string duration(int seconds) { return time(seconds/3600,(seconds/60)%60,seconds%60); }
    static std::string named(const std::string& name,const char* fallback) {return name.empty()?fallback:name;}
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

    uint32_t body() const { return vm_.is_dark_mode()?0x101014:0xffffff; }
    uint32_t bar() const { return vm_.is_dark_mode()?0x0f0f0f:0xfafafc; }
    uint32_t selected_fill() const { return vm_.is_dark_mode()?0x141414:0xf5f5f5; }
    uint32_t border() const { return vm_.is_dark_mode()?0x3d3d3d:0xe0e0e6; }
    uint32_t ink() const {return vm_.is_dark_mode()?0xe6e6e6:0x1f2225;}
    uint32_t secondary() const {return vm_.is_dark_mode()?0xb8b8b8:0x555a5f;}
    uint32_t accent() const {return vm_.is_dark_mode()?0x67ea94:0x139a4d;}
    uint32_t neighbor() const {return vm_.is_dark_mode()?0x616161:0xc2c2c2;}

    lv_obj_t* block(lv_obj_t* parent,int x,int y,int w,int h,uint32_t color,int radius=0) {
        auto* item=lv_obj_create(parent); lv_obj_remove_style_all(item);
        lv_obj_clear_flag(item,LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(item,x,y); lv_obj_set_size(item,w,h);
        lv_obj_set_style_bg_color(item,lv_color_hex(color),0);
        lv_obj_set_style_bg_opa(item,LV_OPA_COVER,0);
        lv_obj_set_style_radius(item,radius,0); return item;
    }
    lv_obj_t* text(lv_obj_t* parent,const std::string& value,int x,int y,int w,int font,
                   uint32_t color,lv_text_align_t align=LV_TEXT_ALIGN_LEFT) {
        auto* l=lv_label_create(parent);
        auto* f=assets_.load_standard_font(font,app::StandardFontWeight::Regular);
        lv_obj_set_style_text_font(l,f?f:&lv_font_montserrat_14,0);
        lv_obj_set_style_text_color(l,lv_color_hex(color),0);
        lv_obj_set_pos(l,x,y);
        lv_obj_set_width(l,w);
        lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(l,align,0);
        lv_label_set_text(l,value.c_str()); return l;
    }
    void refresh_header_status() {
        if(page_==Page::Home){home_menu_.set_battery(battery_);return;}
        if(!clock_text_||!battery_text_)return;
        char now[6]="--:--"; std::time_t t=std::time(nullptr); std::tm local{};
#if defined(_WIN32)
        if(localtime_s(&local,&t)==0) std::strftime(now,sizeof now,"%H:%M",&local);
#else
        if(localtime_r(&t,&local)) std::strftime(now,sizeof now,"%H:%M",&local);
#endif
        lv_label_set_text(clock_text_,now);
        lv_obj_set_x(clock_text_,battery_>=0?211:265);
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
    void heading(const char* title) {
        auto* header=block(root_,0,0,320,30,bar());
        text(header,title,9,7,194,14,ink());
        clock_text_=text(header,"",211,7,46,14,ink(),LV_TEXT_ALIGN_RIGHT);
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
    void go(Page next) { page_=next; selected_=first_=0; notice_.clear(); render(); }
    void add(std::string name,std::string value,bool opens,std::function<void()> fn) {
        rows_.push_back({std::move(name),std::move(value),opens,std::move(fn)});
    }
    void list() {
        if(rows_.empty()) return;
        constexpr int visible=4;
        selected_=std::clamp(selected_,0,static_cast<int>(rows_.size())-1);
        if(selected_<first_)first_=selected_;
        if(selected_>=first_+visible)first_=selected_-visible+1;
        first_=std::clamp(first_,0,std::max(0,static_cast<int>(rows_.size())-visible));
        bool overflow=rows_.size()>visible;
        int width=overflow?298:304;
        for(int i=first_;i<static_cast<int>(rows_.size())&&i<first_+visible;i++){
            auto& r=rows_[i];bool selected=i==selected_;
            const auto row_fill = vm_.is_dark_mode() ? cp0_ui::row_focus::dark_fill : cp0_ui::row_focus::light_fill;
            constexpr int row_height = 25;
            auto* row=block(root_,8,33+(i-first_)*27,width,row_height,selected?row_fill:body(),cp0_ui::row_focus::radius);
            if(selected)block(row,0,0,cp0_ui::row_focus::stripe_width,row_height,accent(),1);
            const bool arrow=selected&&r.opens;
            const int end=width-9-(arrow?13:0);
            int valw=r.value.empty()?0:128;
            text(row,r.name,10,4,end-10-valw,14,ink());
            if(valw)text(row,r.value,end-valw,5,valw,13,secondary(),LV_TEXT_ALIGN_RIGHT);
            if(arrow)text(row,">",width-17,4,12,14,accent(),LV_TEXT_ALIGN_RIGHT);
        }
        if(overflow){
            const int top=36,height=102;
            block(root_,312,top,3,height,border(),1);
            const int marker=std::max(10,height*visible/static_cast<int>(rows_.size()));
            const int offset=(height-marker)*selected_/static_cast<int>(rows_.size()-1);
            block(root_,312,top+offset,3,marker,accent(),1);
        }
    }
    void carousel_update(int dir) {
        static constexpr std::array<const char*,3> icons{LV_SYMBOL_REFRESH,LV_SYMBOL_BELL,LV_SYMBOL_SETTINGS};
        static constexpr std::array<const char*,3> names{"Timers","Alarms","Settings"};
        static constexpr std::array<const char*,3> descriptions{
            "Start or manage countdowns", "Schedule and manage alarms", "Appearance, sounds & help"};
        home_menu_.set_item(home_, icons[(home_+2)%3], icons[home_], icons[(home_+1)%3],
                            names[home_], descriptions[home_]);
        home_menu_.animate(dir);
    }
    void carousel() {
        const cp0_ui::HomeMenuPalette colors{body(),bar(),ink(),accent(),secondary(),border()};
        home_menu_=cp0_ui::HomeMenu::create(root_,colors,3,LV_SYMBOL_BELL,"TICK & BELL",
                                           "Z / C  choose    Enter  open    Fn+H  help");
        home_menu_.set_battery(battery_);
        carousel_update(direction_);direction_=0;
    }
    static std::tm local_now(){
        const std::time_t now=std::time(nullptr);std::tm t{};
#if defined(_WIN32)
        localtime_s(&t,&now);
#else
        localtime_r(&now,&t);
#endif
        return t;
    }
    static int max_day(int year,int month) {
        static constexpr int lengths[]{31,28,31,30,31,30,31,31,30,31,30,31};
        return lengths[month-1]+(month==2 && year%4==0 && (year%100!=0 || year%400==0));
    }
    void load_date(const std::string& date) {
        if(date.size()==10){year_=num(date.substr(0,4));month_=num(date.substr(5,2));day_=num(date.substr(8,2));}
        else {auto now=local_now();year_=now.tm_year+1900;month_=now.tm_mon+1;day_=now.tm_mday;}
        month_=std::clamp(month_,1,12); day_=std::clamp(day_,1,max_day(year_,month_));
    }
    std::string draft_date() const {
        char b[36]; std::snprintf(b,sizeof b,"%04d-%02d-%02d",year_,month_,day_);return b;
    }
    static std::string wall(int h,int m) {
        char b[24]; std::snprintf(b,sizeof b,"%d:%02d %s",h%12?h%12:12,m,h<12?"AM":"PM");return b;
    }
    const Timer* timer(int id) const {
        const auto i=std::find_if(timers_.begin(),timers_.end(),[id](const auto& x){return x.id==id;});
        return i==timers_.end()?nullptr:&*i;
    }
    const Alarm* alarm(int id) const {
        const auto i=std::find_if(alarms_.begin(),alarms_.end(),[id](const auto& x){return x.id==id;});
        return i==alarms_.end()?nullptr:&*i;
    }
    static std::string timer_status(const Timer& t) {
        if(t.status=="RING")return "Ringing";
        if(t.status=="DONE")return "Finished";
        return duration(t.left)+(t.status=="PAUSE"?" paused":"");
    }
    static std::string alarm_status(const Alarm& a) {
        if(a.status=="RING")return "Ringing";
        if(a.status=="SNOOZE")return "Snoozed";
        return a.enabled?"On":"Off";
    }
    static std::string join(const std::string& x,int id){return x+"\t"+std::to_string(id);}
    void act(std::string cmd,Page target,std::string msg) {
        if(busy_)return;
        if(!wire_.send(cmd))pending_command_=std::move(cmd);
        busy_=true; success_=target; pending_text_=std::move(msg); notice("Working...");render();
    }
    void open_timer(const Timer* t=nullptr){
        edit_from_=page_;draft_alarm_=false;draft_id_=t?t->id:0;
        int total=t?t->dur:300;h_=total/3600;m_=(total/60)%60;s_=total%60;
        draft_label_=t?t->label:"";draft_sound_=t?t->sound:default_sound_;
        go(Page::EditTimer);
    }
    void open_alarm(const Alarm* a=nullptr){
        edit_from_=page_;draft_alarm_=true;draft_id_=a?a->id:0;
        if(a){
            h_=a->h;m_=a->m;mask_=a->mask;enabled_=a->enabled;snooze_=a->snooze;
            dated_=a->date!="-";load_date(a->date);draft_label_=a->label;draft_sound_=a->sound;
        } else {
            auto now=local_now(); h_=(now.tm_hour+1)%24;m_=0;s_=0;
            // Tomorrow is a civil-date increment. Avoid DST normalizing the
            // selected hour here; the daemon owns conversion at the selected date.
            year_=now.tm_year+1900;month_=now.tm_mon+1;day_=now.tm_mday;
            if(h_==0 && ++day_>max_day(year_,month_)){day_=1;if(++month_>12){month_=1;++year_;}}
            mask_=0;enabled_=true;snooze_=9;dated_=true;draft_label_.clear();draft_sound_=default_sound_;
        }
        go(Page::EditAlarm);
    }
    void save(){
        if(draft_alarm_){
            std::string c=draft_id_?join("AEDIT",draft_id_):"ACREATE";
            c+="\t"+std::to_string(h_)+"\t"+std::to_string(m_)+"\t"+std::to_string(dated_?0:mask_)+"\t"+(enabled_?"1":"0")
               +"\t"+draft_sound_+"\t"+std::to_string(snooze_)+"\t"+(dated_?draft_date():"-")+"\t"+draft_label_;
            act(std::move(c),Page::Alarms,"Alarm saved");
        } else if(draft_id_){
            act(join("TEDIT",draft_id_)+"\t"+draft_sound_+"\t"+draft_label_,Page::Timers,"Timer saved");
        } else {
            int secs=h_*3600+m_*60+s_;
            if(!secs){notice("Enter a duration greater than zero");render();return;}
            act("TADD\t"+std::to_string(secs)+"\t"+draft_sound_+"\t"+draft_label_,Page::Timers,"Timer started");
        }
    }
    void choose_sounds(){
        sound_from_=page_;go(Page::Sounds);
        const std::vector<std::string> all{"BELL","CHIME","PULSE","MARIMBA","DIGITAL","NONE","STOP"};
        const auto& current=sound_from_==Page::Settings?default_sound_:draft_sound_;
        auto i=std::find(all.begin(),all.end(),current);
        if(i!=all.end()){selected_=static_cast<int>(i-all.begin());render();}
    }
    void confirm_delete(const std::string& cmd) {
        confirmation_from_=page_;delete_command_=cmd;go(Page::Confirm);
    }
    void edit_label(){label_buffer_=draft_label_;label_cursor_=label_buffer_.size();go(Page::Label);}
    void build_rows() {
        rows_.clear();
        switch(page_){
        case Page::Timers:
            add("New timer","",true,[this]{open_timer();});
            add("Preset durations","",true,[this]{go(Page::Presets);});
            add("Recent timers",recent_.empty()?"None":"",true,[this]{go(Page::Recents);});
            for(const auto& t:timers_) add(named(t.label,"Timer"),timer_status(t),true,[this,n=t.id]{id_=n;go(Page::Timer);});
            break;
        case Page::Alarms:
            add("New alarm","",true,[this]{open_alarm();});
            for(const auto& a:alarms_){
                std::string subtitle=wall(a.h,a.m)+"  "+alarm_status(a);
                add(named(a.label,"Alarm"),subtitle,true,[this,n=a.id]{id_=n;go(Page::Alarm);});
            }
            break;
        case Page::Timer:
            if(auto* t=timer(id_)){
                add("Remaining",timer_status(*t),false,[] {});
                if(t->status=="RUN")add("Pause","",false,[this]{act(join("TPAUSE",id_),Page::Timer,"Paused");});
                if(t->status=="PAUSE")add("Resume","",false,[this]{act(join("TRESUME",id_),Page::Timer,"Resumed");});
                if(t->status=="RING")add("Stop alert","",false,[this]{act(join("TDISMISS",id_),Page::Timers,"Alert stopped");});
                add("Reset",duration(t->dur),false,[this]{act(join("TRESET",id_),Page::Timer,"Reset to original duration");});
                add("Edit label and sound","",true,[this]{if(auto* x=timer(id_))open_timer(x);});
                add("Cancel timer","",true,[this]{confirm_delete(join("TDELETE",id_));});
            }
            break;
        case Page::Alarm:
            if(auto* a=alarm(id_)){
                add("Time",wall(a->h,a->m),false,[]{});
                add("Enabled",a->enabled?"On":"Off",false,[this]{act(join("ATOGGLE",id_),Page::Alarm,"Alarm setting saved");});
                add("Schedule",a->date!="-"?a->date:days_name(a->mask),false,[]{});
                if(a->status=="RING"){
                    if(a->snooze>0)add("Snooze",std::to_string(a->snooze)+" min",false,[this]{act(join("ASNOOZE",id_),Page::Alarms,"Alarm snoozed");});
                    add("Dismiss","",false,[this]{act(join("ADISMISS",id_),Page::Alarms,"Alarm dismissed");});
                }
                add("Edit alarm","",true,[this]{if(auto* x=alarm(id_))open_alarm(x);});
                add("Remove alarm","",true,[this]{confirm_delete(join("ADELETE",id_));});
            }
            break;
        case Page::EditTimer:
            if(!draft_id_){
                add("Hours",std::to_string(h_),false,[this]{adjust(1);});
                add("Minutes",std::to_string(m_),false,[this]{adjust(1);});
                add("Seconds",std::to_string(s_),false,[this]{adjust(1);});
            }
            add("Label",named(draft_label_,"Optional"),true,[this]{edit_label();});
            add("When timer ends",sound_name(draft_sound_),true,[this]{choose_sounds();});
            break;
        case Page::EditAlarm:
            add("Hour",wall(h_,m_),false,[this]{adjust(1);});
            add("Minute",std::to_string(m_),false,[this]{adjust(1);});
            add("Specific date",dated_?"On":"Off",false,[this]{dated_=!dated_;render();});
            if(dated_)add("Date",draft_date(),true,[this]{go(Page::Date);});
            else add("Repeat",days_name(mask_),true,[this]{go(Page::Days);});
            add("Label",named(draft_label_,"Optional"),true,[this]{edit_label();});
            add("Sound",sound_name(draft_sound_),true,[this]{choose_sounds();});
            add("Snooze",snooze_?"On":"Off",false,[this]{snooze_=snooze_?0:9;render();});
            if(snooze_)add("Snooze duration",std::to_string(snooze_)+" min",false,[this]{adjust(1);});
            add("Enabled",enabled_?"On":"Off",false,[this]{enabled_=!enabled_;render();});
            break;
        case Page::Date:
            add("Year",std::to_string(year_),false,[this]{adjust(1);});
            add("Month",std::to_string(month_),false,[this]{adjust(1);});
            add("Day",std::to_string(day_),false,[this]{adjust(1);});
            add("Done",draft_date(),false,[this]{go(Page::EditAlarm);});
            break;
        case Page::Days: {
            const char* days[]={"Monday","Tuesday","Wednesday","Thursday","Friday","Saturday","Sunday"};
            for(int i=0;i<7;i++)add(days[i],(mask_&(1<<i))?"On":"Off",false,[this,i]{mask_^=1<<i;render();});
            add("Done",days_name(mask_),false,[this]{go(Page::EditAlarm);});
            break;
        }
        case Page::Presets:
            for(int n:{1,5,10,15,30,60})add(std::to_string(n)+" minute"+(n==1?"":"s"),"",false,[this,n]{
                act("TADD\t"+std::to_string(n*60)+"\t"+default_sound_+"\t",Page::Timers,"Timer started");
            });
            break;
        case Page::Recents:
            for(const auto& r:recent_)add(named(r.label,"Timer"),duration(r.seconds),false,[this,r]{
                act("TADD\t"+std::to_string(r.seconds)+"\t"+r.sound+"\t"+r.label,Page::Timers,"Timer started");
            });
            break;
        case Page::Sounds:
            for(std::string tone:{"BELL","CHIME","PULSE","MARIMBA","DIGITAL","NONE","STOP"}){
                if(tone=="STOP" && sound_from_!=Page::EditTimer)continue;
                const auto& current=sound_from_==Page::Settings?default_sound_:draft_sound_;
                add(sound_name(tone),tone==current?"Selected":"",false,[this,tone]{
                    if(sound_from_==Page::Settings)act("SETTONE\t"+tone,Page::Settings,"Default sound saved");
                    else {draft_sound_=tone;go(sound_from_);}
                });
            }
            break;
        case Page::Settings:
            add("Appearance",vm_.is_dark_mode()?"Dark":"Light",false,[this]{vm_.set_dark_mode(!vm_.is_dark_mode());render();});
            add("Default sound",sound_name(default_sound_),true,[this]{choose_sounds();});
            add("Help","",true,[this]{return_=Page::Settings;go(Page::Help);});
            break;
        case Page::Confirm:
            add("Cancel","",false,[this]{go(confirmation_from_);});
            add(confirmation_from_==Page::Alarm?"Remove alarm":"Cancel timer","",false,[this]{act(delete_command_,confirmation_from_==Page::Alarm?Page::Alarms:Page::Timers,confirmation_from_==Page::Alarm?"Alarm removed":"Timer canceled");});
            break;
        case Page::Alert:
            add("Dismiss","",false,[this]{act(join(alert_alarm_?"ADISMISS":"TDISMISS",alert_id_),alert_from_,"Alert dismissed");});
            if(alert_alarm_){
                auto* a=alarm(alert_id_);
                if(a&&a->snooze>0)add("Snooze",std::to_string(a->snooze)+" min",false,[this]{act(join("ASNOOZE",alert_id_),alert_from_,"Alarm snoozed");});
            } else if(auto* t=timer(alert_id_)){
                add("Run again",duration(t->dur),false,[this]{act(join("TREPEAT",alert_id_),alert_from_,"Timer restarted");});
            }
            break;
        case Page::Home:case Page::Label:case Page::Help:break;
        }
    }
    struct Number {int* value;int minimum,maximum;const char* title;};
    Number number(){
        if(page_==Page::EditTimer && !draft_id_){
            if(selected_==0)return {&h_,0,23,"Hours"};
            if(selected_==1)return {&m_,0,59,"Minutes"};
            if(selected_==2)return {&s_,0,59,"Seconds"};
        }
        if(page_==Page::EditAlarm){
            if(selected_==0)return {&h_,0,23,"Hour (0-23)"};
            if(selected_==1)return {&m_,0,59,"Minute"};
            if(selected_==7 && snooze_)return {&snooze_,1,30,"Snooze minutes"};
        }
        if(page_==Page::Date){
            if(selected_==0)return {&year_,1970,2099,"Year"};
            if(selected_==1)return {&month_,1,12,"Month"};
            if(selected_==2)return {&day_,1,max_day(year_,month_),"Day"};
        }
        return {nullptr,0,0,""};
    }
    void adjust(int steps){
        auto n=number();if(!n.value)return;
        int v=*n.value+steps;
        if(v<n.minimum)v=n.maximum;else if(v>n.maximum)v=n.minimum;
        *n.value=v;
        if(page_==Page::Date)day_=std::min(day_,max_day(year_,month_));
        render();
    }
    bool entering_number_=false;
    int number_page_selected_=0;
    std::string digits_;
    size_t label_cursor_=0, digits_cursor_=0;
    bool help_from_number_=false;
    void number_action(){
        auto n=number(); if(!n.value)return;
        entering_number_=true;number_page_selected_=selected_;digits_.clear();digits_cursor_=0;render();
    }
    void back(){
        if(entering_number_){entering_number_=false;selected_=number_page_selected_;render();return;}
        switch(page_){
        case Page::Timers:case Page::Alarms:case Page::Settings:go(Page::Home);break;
        case Page::Timer:case Page::Presets:case Page::Recents:go(Page::Timers);break;
        case Page::Alarm:go(Page::Alarms);break;
        case Page::EditTimer:case Page::EditAlarm:go(edit_from_);break;
        case Page::Date:case Page::Days:go(Page::EditAlarm);break;
        case Page::Sounds:go(sound_from_);break;
        case Page::Label:go(draft_alarm_?Page::EditAlarm:Page::EditTimer);break;
        case Page::Confirm:go(confirmation_from_);break;
        case Page::Alert:go(alert_from_);break;
        case Page::Help:go(return_);break;
        case Page::Home:break;
        }
    }
    std::string page_name() const {
        switch(page_){
        case Page::Timers:return "Timers";
        case Page::Alarms:return "Alarms";
        case Page::Timer:return "Timer detail";
        case Page::Alarm:return "Alarm detail";
        case Page::EditTimer:return draft_id_?"Edit timer":"New timer";
        case Page::EditAlarm:return draft_id_?"Edit alarm":"New alarm";
        case Page::Presets:return "Preset durations";
        case Page::Recents:return "Recent timers";
        case Page::Sounds:return "Choose a sound";
        case Page::Days:return "Repeat on";
        case Page::Label:return "Edit label";
        case Page::Date:return "Alarm date";
        case Page::Settings:return "Settings";
        case Page::Confirm:return confirmation_from_==Page::Alarm?"Remove this alarm?":"Cancel this timer?";
        case Page::Alert:return alert_alarm_?"Alarm ringing":"Timer finished";
        case Page::Help:return "Keyboard help";
        case Page::Home:return "Tick & Bell";
        }
        return "";
    }
    void render(){
        home_menu_={};
        clock_text_=battery_text_=nullptr;
        lv_obj_clean(root_);
        rows_.clear();
        lv_obj_set_style_bg_color(root_,lv_color_hex(body()),0);
        lv_obj_set_style_bg_opa(root_,LV_OPA_COVER,0);
        if(page_==Page::Home){carousel();return;}
        if(entering_number_){
            selected_=number_page_selected_;
            auto n=number();heading(n.title);
            auto shown=digits_;shown.insert(std::min(digits_cursor_,shown.size()),"|");
            text(root_,shown,16,56,288,28,ink(),LV_TEXT_ALIGN_CENTER);
            text(root_,std::to_string(n.minimum)+" to "+std::to_string(n.maximum),16,100,288,14,secondary(),LV_TEXT_ALIGN_CENTER);
            footer("Enter: Set   Esc: Cancel");
            return;
        }
        heading(page_name().c_str());
        if(page_==Page::Label){
            block(root_,12,57,296,45,selected_fill(),6);
            auto shown=label_buffer_;shown.insert(std::min(label_cursor_,shown.size()),"|");
            text(root_,shown,21,70,278,16,ink());
            text(root_,std::to_string(label_buffer_.size())+" / 24 characters",12,111,296,12,secondary());
            footer("Enter: Keep label   Esc: Cancel");return;
        }
        if(page_==Page::Help){
            text(root_,"Home: Left / Right, then Enter",12,40,296,14,ink());
            text(root_,"Lists: Up / Down (F / X), then Enter",12,63,296,14,ink());
            text(root_,"Forms: Left / Right or Enter to edit",12,86,296,14,ink());
            text(root_,"Hold Esc on home to exit",12,109,296,14,ink());
            footer("Esc: Back");return;
        }
        build_rows();list();
        if(rows_.empty())text(root_,page_==Page::Recents?"No recent timers yet":"No longer available",12,58,296,15,secondary());
        std::string hint="Up/Down: Move   Enter: Open   Esc: Back";
        if(page_==Page::EditTimer)hint=draft_id_?"1: Save   Enter: Edit   Esc: Back":"1: Start   Enter: Edit   Esc: Back";
        if(page_==Page::EditAlarm)hint="1: Save   Enter: Edit   Esc: Back";
        if(page_==Page::Sounds)hint="2: Preview   Enter: Choose   Esc: Back";
        if(page_==Page::Days)hint="Enter: Toggle   1: Done   Esc: Back";
        if(page_==Page::Date)hint="Enter: Edit value   1: Done   Esc: Back";
        if(page_==Page::Alert)hint="Enter: Choose   Esc: Hide";
        footer(hint);
    }
    static std::vector<std::string> split(const std::string& s){
        std::vector<std::string> out; std::size_t start=0;
        for(;;){auto pos=s.find('\t',start);out.push_back(s.substr(start,pos-start));if(pos==std::string::npos)return out;start=pos+1;}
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
        if(!was_alert && !busy_ && !entering_number_ && page_!=Page::Label &&
           page_!=Page::Confirm && page_!=Page::EditAlarm && page_!=Page::EditTimer &&
           page_!=Page::Days && page_!=Page::Date && page_!=Page::Sounds) {
            for(const auto& a:alarms_)if(a.status=="RING" && ignored_alarm_!=a.id) {
                alert_from_=page_;alert_alarm_=true;alert_id_=a.id;go(Page::Alert);return;
            }
            for(const auto& t:timers_)if(t.status=="RING" && ignored_timer_!=t.id) {
                alert_from_=page_;alert_alarm_=false;alert_id_=t.id;go(Page::Alert);return;
            }
        }
        if(ignored_alarm_ && (!alarm(ignored_alarm_)||alarm(ignored_alarm_)->status!="RING"))ignored_alarm_=0;
        if(ignored_timer_ && (!timer(ignored_timer_)||timer(ignored_timer_)->status!="RING"))ignored_timer_=0;
        switch(page_){
        case Page::Timers:case Page::Alarms:case Page::Timer:case Page::Alarm:
        case Page::Settings:case Page::Recents:case Page::Alert:render();break;
        default:break;
        }
    }
    int ignored_alarm_=0, ignored_timer_=0;
    void tick(){
        if(lv_tick_elaps(status_at_)>=5000)read_status();
        std::string reply; bool mutation=false;
        if(wire_.collect(reply,mutation)){
            if(mutation){
                busy_=false;
                if(reply.rfind("OK",0)==0){
                    Page p=success_;std::string msg=pending_text_;
                    if(page_!=p)go(p);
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
        if(!busy_ && !notice_.empty() && lv_tick_elaps(notice_at_)>3200){notice_.clear();render();}
    }
    void key(uint32_t k,bool held){
        if(held){if(k==LV_KEY_ESC && page_==Page::Home)running_=false;return;}
        if(busy_)return;
        if(page_==Page::Help){
            if(k==LV_KEY_ESC||k==platform::kKeyHelp){page_=return_;entering_number_=help_from_number_;render();}
            return;
        }
        if(k==platform::kKeyHelp || (!entering_number_ && page_!=Page::Label && (k=='h'||k=='H'))){
            return_=page_;help_from_number_=entering_number_;entering_number_=false;page_=Page::Help;render();return;
        }
        if(k==platform::kKeyPrintScreen){platform::screenshot::capture_active_screen();return;}
        if(entering_number_){
            if(k==LV_KEY_ESC){back();return;}
            if(k==LV_KEY_ENTER){
                auto n=number();
                if(!digits_.empty()){
                    int v=num(digits_);
                    if(v<n.minimum||v>n.maximum){notice("Value is out of range");render();return;}
                    *n.value=v;
                    if(page_==Page::Date)day_=std::min(day_,max_day(year_,month_));
                }
                entering_number_=false;notice_.clear();render();return;
            }
            if(k==LV_KEY_LEFT){if(digits_cursor_)--digits_cursor_;}
            else if(k==LV_KEY_RIGHT){digits_cursor_=std::min(digits_.size(),digits_cursor_+1);}
            else if(k==LV_KEY_HOME)digits_cursor_=0;
            else if(k==LV_KEY_END)digits_cursor_=digits_.size();
            else if(k==LV_KEY_BACKSPACE){if(digits_cursor_)digits_.erase(--digits_cursor_,1);}
            else if(k==LV_KEY_DEL){if(digits_cursor_<digits_.size())digits_.erase(digits_cursor_,1);}
            else if(k>='0'&&k<='9'&&digits_.size()<4)digits_.insert(digits_cursor_++,1,static_cast<char>(k));
            notice_.clear();render();return;
        }
        if(page_==Page::Label){
            if(k==LV_KEY_ESC){back();return;}
            if(k==LV_KEY_ENTER){draft_label_=label_buffer_;go(draft_alarm_?Page::EditAlarm:Page::EditTimer);return;}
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
            if(k==LV_KEY_LEFT||k=='z'||k=='Z'){home_=(home_+2)%3;carousel_update(-1);}
            else if(k==LV_KEY_RIGHT||k=='c'||k=='C'){home_=(home_+1)%3;carousel_update(1);}
            else if(k==LV_KEY_ENTER||k=='8')go(home_==0?Page::Timers:home_==1?Page::Alarms:Page::Settings);
            return;
        }
        if(k=='1'){
            if(page_==Page::EditTimer||page_==Page::EditAlarm){save();return;}
            if(page_==Page::Days||page_==Page::Date){go(Page::EditAlarm);return;}
        }
        if(k=='2' && page_==Page::Sounds){
            std::vector<std::string> all{"BELL","CHIME","PULSE","MARIMBA","DIGITAL"};
            if(selected_<static_cast<int>(all.size()))act("PREVIEW\t"+all[selected_],Page::Sounds,"Preview");
            else {notice("This choice has no sound");render();}
            return;
        }
        if(rows_.empty())return;
        if(k==LV_KEY_ENTER||k=='8'){
            if(number().value){number_action();return;}
            auto fn=rows_[selected_].activate;fn();return;
        }
        if((k==LV_KEY_LEFT||k==LV_KEY_RIGHT)&&number().value){adjust(k==LV_KEY_LEFT?-1:1);return;}
        // F/X are the printed Up/Down positions on CardputerZero.
        // Keep those aliases out of text/number editors (handled above).
        const bool down=k==LV_KEY_DOWN||k==LV_KEY_NEXT||k==platform::kKeyPageDown||k=='x'||k=='X';
        const bool up=k==LV_KEY_UP||k==LV_KEY_PREV||k==platform::kKeyPageUp||k=='f'||k=='F';
        if(down||up){
            int count=static_cast<int>(rows_.size());
            bool next=down;
            int step=(k==platform::kKeyPageDown||k==platform::kKeyPageUp)?std::min(3,count):1;
            selected_=(selected_+count+(next?step:-step))%count; render();
        }
    }
    static bool typing(void* context){auto& self=*static_cast<ClockUi*>(context);return self.entering_number_||self.page_==Page::Label;}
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
