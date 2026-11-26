// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace tickbell {

using Id = std::uint32_t;
using Time = std::int64_t; // Unix seconds.
enum class Sound { Chime, Bell, Pulse, Marimba, Digital, Silent, StopPlaying };
enum class TimerStatus { Running, Paused, Finished };
enum class EventType { Timer, Alarm };

struct TimerSpec {
    int seconds = 300;
    std::string label;
    Sound sound = Sound::Chime;
};
struct Timer {
    Id id = 0;
    TimerSpec spec;
    TimerStatus status = TimerStatus::Running;
    Time deadline = 0;
    int paused_seconds = 0;
    bool ringing = false;
    int remaining(Time now) const;
};
struct AlarmSpec {
    int hour = 7, minute = 0;
    unsigned repeat = 0; // Monday = bit 0, Sunday = bit 6; zero = once.
    std::string label;
    Sound sound = Sound::Bell;
    bool snooze = true;
    int snooze_minutes = 9;
    std::string date; // local ISO YYYY-MM-DD; empty if no specific date.
};
struct Alarm {
    Id id = 0;
    AlarmSpec spec;
    bool enabled = true;
    Time next = 0;
    Time snoozed_until = 0;
    bool ringing = false;
};
struct Event {
    Id id = 0;
    EventType type = EventType::Timer;
    Sound sound = Sound::Chime;
    std::string label;
};

class Scheduler {
public:
    const std::vector<Timer>& timers() const noexcept { return timers_; }
    const std::vector<TimerSpec>& recents() const noexcept { return recents_; }
    const std::vector<Alarm>& alarms() const noexcept { return alarms_; }
    Id add_timer(const TimerSpec&, Time now);
    bool pause_timer(Id, Time now);
    bool resume_timer(Id, Time now);
    bool repeat_timer(Id, Time now);
    bool reset_timer(Id);
    bool remove_timer(Id);
    bool dismiss_timer(Id);
    bool edit_timer(Id, const std::string& label, Sound);
    Id add_alarm(const AlarmSpec&, Time now, bool enabled = true);
    bool edit_alarm(Id, const AlarmSpec&, Time now);
    bool enable_alarm(Id, bool enable, Time now);
    bool remove_alarm(Id);
    bool dismiss_alarm(Id);
    bool snooze_alarm(Id, Time now);
    std::vector<Event> tick(Time now, bool* changed = nullptr);
    Sound default_sound() const noexcept { return default_sound_; }
    bool set_default_sound(Sound);
    bool rebase_running_timers(Time old_now, Time new_now);
    bool save(const std::filesystem::path&, std::string* error = nullptr) const;
    bool load(const std::filesystem::path&, std::string* error = nullptr);
private:
    std::vector<Timer> timers_;
    std::vector<TimerSpec> recents_;
    std::vector<Alarm> alarms_;
    Id next_id_ = 1;
    Sound default_sound_ = Sound::Bell;
    Id allocate_id();
};


class ClockCore {
public:
    explicit ClockCore(std::string state_path);
    std::string request(const std::string& line);
    std::string request_at(const std::string& line, Time now);
    void tick();
    void tick_at(Time now);
    std::vector<std::string> drain_events();
private:
    std::filesystem::path state_path_;
    Scheduler scheduler_;
    std::vector<std::string> events_;
    std::string storage_error_;
    bool synced_clock_ = false;
    Time last_wall_ = 0, last_elapsed_ = 0;
    bool dirty_ = false;
    Time retry_write_at_ = 0;
    void synchronize_timer_clock(Time wall_now);
};

}
