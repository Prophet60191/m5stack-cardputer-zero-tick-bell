// SPDX-License-Identifier: MIT
#include "clock_core.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <ctime>
#include <deque>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace tickbell {
namespace {

constexpr unsigned kRecords = 32;
constexpr unsigned kRecents = 12;
constexpr int kMaxSeconds = 24 * 60 * 60 - 1;
constexpr int kMaxLabelBytes = 80;
constexpr int kLateGraceSeconds = 300;
constexpr Time kMaxTime = 253402300799; // 9999-12-31T23:59:59 UTC.
constexpr int kMaxFile = 32768;

bool time_ok(Time t) { return t >= 0 && t <= kMaxTime; }

bool label_ok(std::string_view s) {
    if (s.size() > kMaxLabelBytes) return false;
    // Require well-formed UTF-8 and reject control characters.
    for (std::size_t i = 0; i < s.size();) {
        const auto a = static_cast<unsigned char>(s[i++]);
        if (a < 0x80) {
            if (a < 0x20 || a == 0x7f) return false;
            continue;
        }
        unsigned cp = 0;
        int n = 0;
        if (a >= 0xc2 && a <= 0xdf) { n = 1; cp = a & 31; }
        else if (a >= 0xe0 && a <= 0xef) { n = 2; cp = a & 15; }
        else if (a >= 0xf0 && a <= 0xf4) { n = 3; cp = a & 7; }
        else return false;
        if (i + static_cast<unsigned>(n) > s.size()) return false;
        const unsigned low = n == 1 ? 0x80 : n == 2 ? 0x800 : 0x10000;
        for (int j = 0; j < n; ++j) {
            const auto c = static_cast<unsigned char>(s[i++]);
            if ((c & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (c & 63);
        }
        if (cp < low || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)
            || (cp >= 0x80 && cp <= 0x9f)) return false;
    }
    return true;
}

const char* sound_token(Sound s) {
    switch (s) {
        case Sound::Chime: return "CHIME";
        case Sound::Bell: return "BELL";
        case Sound::Pulse: return "PULSE";
        case Sound::Marimba: return "MARIMBA";
        case Sound::Digital: return "DIGITAL";
        case Sound::Silent: return "NONE";
        case Sound::StopPlaying: return "STOP";
    }
    return "NONE";
}

bool decode_sound(std::string_view s, Sound& out) {
    if (s == "CHIME") out = Sound::Chime;
    else if (s == "BELL") out = Sound::Bell;
    else if (s == "PULSE") out = Sound::Pulse;
    else if (s == "MARIMBA") out = Sound::Marimba;
    else if (s == "DIGITAL") out = Sound::Digital;
    else if (s == "NONE") out = Sound::Silent;
    else if (s == "STOP") out = Sound::StopPlaying;
    else return false;
    return true;
}

bool audible(Sound s) {
    return s == Sound::Bell || s == Sound::Chime || s == Sound::Pulse ||
           s == Sound::Marimba || s == Sound::Digital;
}

bool date_parts(std::string_view date, int& year, int& month, int& day) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    auto parse = [](std::string_view token, int& result) {
        result = 0;
        for (const char ch : token) {
            if (ch < '0' || ch > '9') return false;
            result = result * 10 + ch - '0';
        }
        return true;
    };
    if (!parse(date.substr(0, 4), year) || !parse(date.substr(5, 2), month)
        || !parse(date.substr(8, 2), day) || year < 1970 || month < 1 || month > 12) return false;
    const int days[]{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return day >= 1 && day <= days[month - 1] + (month == 2 && leap);
}
bool valid(const TimerSpec& s) {
    return s.seconds > 0 && s.seconds <= kMaxSeconds && label_ok(s.label)
        && (audible(s.sound) || s.sound == Sound::Silent || s.sound == Sound::StopPlaying);
}
bool valid(const AlarmSpec& s) {
    int y, m, d;
    return s.hour >= 0 && s.hour <= 23 && s.minute >= 0 && s.minute <= 59 && s.repeat <= 127
        && s.snooze_minutes >= 0 && (s.snooze ? s.snooze_minutes > 0 : s.snooze_minutes == 0)
        && s.snooze_minutes <= 60 && (audible(s.sound) || s.sound == Sound::Silent)
        && label_ok(s.label) && (s.date.empty() || (!s.repeat && date_parts(s.date, y, m, d)));
}

template<typename T> auto by_id(T& list, Id id) {
    return std::find_if(list.begin(), list.end(), [id](const auto& item) { return item.id == id; });
}

template<typename T> bool erase_id(std::vector<T>& list, Id id) {
    const auto i = by_id(list, id);
    if (i == list.end()) return false;
    list.erase(i);
    return true;
}

void remember(std::vector<TimerSpec>& list, const TimerSpec& s) {
    list.erase(std::remove_if(list.begin(), list.end(), [&](const auto& x) {
        return x.seconds == s.seconds && x.label == s.label && x.sound == s.sound;
    }), list.end());
    list.insert(list.begin(), s);
    if (list.size() > kRecents) list.resize(kRecents);
}

Time next_alarm(const AlarmSpec& spec, Time now) {
    const auto base = static_cast<std::time_t>(now);
    if (!spec.date.empty()) {
        int year, month, day;
        if (!date_parts(spec.date, year, month, day)) return 0;
        std::tm date{};
        date.tm_year = year - 1900;
        date.tm_mon = month - 1;
        date.tm_mday = day;
        date.tm_hour = spec.hour;
        date.tm_min = spec.minute;
        date.tm_isdst = -1;
        const auto t = std::mktime(&date);
        return t > base && time_ok(t) && date.tm_year == year - 1900 &&
            date.tm_mon == month - 1 && date.tm_mday == day ? t : 0;
    }
    std::tm today{};
    if (!localtime_r(&base, &today)) return 0;

    for (int days = 0; days <= 7; ++days) {
        // Normalize the calendar date at noon before evaluating its weekday, so
        // choosing a weekday does not depend on a fixed number of seconds per day.
        std::tm candidate = today;
        candidate.tm_mday += days;
        candidate.tm_hour = 12;
        candidate.tm_min = candidate.tm_sec = 0;
        candidate.tm_isdst = -1;
        if (std::mktime(&candidate) == static_cast<std::time_t>(-1)) continue;
        const unsigned weekday = (candidate.tm_wday + 6) % 7;
        if (spec.repeat && !(spec.repeat & (1u << weekday))) continue;
        candidate.tm_hour = spec.hour;
        candidate.tm_min = spec.minute;
        candidate.tm_sec = 0;
        candidate.tm_isdst = -1;
        // Local libc normalizes nonexistent spring-forward times. Use its
        // chosen occurrence for duplicated hours, rather than ringing twice.
        const auto t = std::mktime(&candidate);
        if (t == static_cast<std::time_t>(-1)) continue;
        if (t > base && time_ok(t)) return t;
    }
    return 0;
}

Time unix_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

std::vector<std::string_view> fields(std::string_view line) {
    std::vector<std::string_view> out;
    while (true) {
        const auto tab = line.find('\t');
        out.push_back(line.substr(0, tab));
        if (tab == std::string_view::npos) return out;
        line.remove_prefix(tab + 1);
    }
}
template<typename T> bool number(std::string_view s, T& n) {
    if (s.empty()) return false;
    const auto p = std::from_chars(s.data(), s.data() + s.size(), n);
    return p.ec == std::errc{} && p.ptr == s.data() + s.size();
}
bool boolean(std::string_view s, bool& out) {
    if (s == "0") out = false;
    else if (s == "1") out = true;
    else return false;
    return true;
}

const char* timer_token(const Timer& t) {
    if (t.status == TimerStatus::Running) return "RUN";
    if (t.status == TimerStatus::Paused) return "PAUSE";
    return t.ringing ? "RING" : "DONE";
}
std::string error_reply(const char* s) { return std::string("ERR\t") + s + "\n"; }
std::string snapshot(const Scheduler& s, Time now) {
    std::ostringstream out;
    for (const auto& t : s.timers()) {
        out << "T\t" << t.id << '\t' << t.spec.seconds << '\t' << t.remaining(now)
            << '\t' << timer_token(t) << '\t' << sound_token(t.spec.sound) << '\t' << t.spec.label << '\n';
    }
    for (const auto& r : s.recents()) {
        out << "R\t" << r.seconds << '\t' << sound_token(r.sound) << '\t' << r.label << '\n';
    }
    for (const auto& a : s.alarms()) {
        const auto& x = a.spec;
        out << "A\t" << a.id << '\t' << x.hour << '\t' << x.minute << '\t' << x.repeat << '\t' << a.enabled
            << '\t' << sound_token(x.sound) << '\t' << x.snooze_minutes << '\t'
            << (a.ringing ? "RING" : a.snoozed_until ? "SNOOZE" : "IDLE") << '\t'
            << (x.date.empty() ? "-" : x.date) << '\t' << x.label << '\n';
    }
    out << "S\t" << sound_token(s.default_sound()) << '\n';
    return out.str();
}

}

int Timer::remaining(Time now) const {
    if (status == TimerStatus::Paused) return paused_seconds;
    if (status != TimerStatus::Running) return 0;
    return static_cast<int>(std::clamp<Time>(deadline - now, 0, spec.seconds));
}

Id Scheduler::allocate_id() {
    if (next_id_ == 0 || next_id_ == std::numeric_limits<Id>::max()) return 0;
    return next_id_++;
}

Id Scheduler::add_timer(const TimerSpec& s, Time now) {
    if (!valid(s) || !time_ok(now) || now > kMaxTime - s.seconds) return 0;
    if (timers_.size() >= kRecords) {
        const auto old = std::find_if(timers_.begin(), timers_.end(), [](const Timer& t) {
            return t.status == TimerStatus::Finished && !t.ringing;
        });
        if (old == timers_.end()) return 0;
        timers_.erase(old);
    }
    const auto id = allocate_id();
    if (!id) return 0;
    timers_.push_back({id, s, TimerStatus::Running, now + s.seconds, 0, false});
    remember(recents_, s);
    return id;
}
bool Scheduler::pause_timer(Id id, Time now) {
    auto it = by_id(timers_, id);
    if (it == timers_.end() || it->status != TimerStatus::Running || it->deadline <= now) return false;
    it->paused_seconds = it->remaining(now);
    it->deadline = 0;
    it->status = TimerStatus::Paused;
    return true;
}
bool Scheduler::resume_timer(Id id, Time now) {
    auto it = by_id(timers_, id);
    if (it == timers_.end() || it->status != TimerStatus::Paused || now > kMaxTime - it->paused_seconds) return false;
    it->deadline = now + it->paused_seconds;
    it->paused_seconds = 0;
    it->status = TimerStatus::Running;
    return true;
}
bool Scheduler::repeat_timer(Id id, Time now) {
    auto it = by_id(timers_, id);
    if (it == timers_.end() || now > kMaxTime - it->spec.seconds) return false;
    it->deadline = now + it->spec.seconds;
    it->paused_seconds = 0;
    it->status = TimerStatus::Running;
    it->ringing = false;
    remember(recents_, it->spec);
    return true;
}
bool Scheduler::reset_timer(Id id) {
    auto it = by_id(timers_, id);
    if (it == timers_.end()) return false;
    it->deadline = 0;
    it->paused_seconds = it->spec.seconds;
    it->status = TimerStatus::Paused;
    it->ringing = false;
    return true;
}

bool Scheduler::rebase_running_timers(Time old_now, Time new_now) {
    bool changed = false;
    for (auto& t : timers_) {
        if (t.status != TimerStatus::Running) continue;
        const Time left = std::clamp<Time>(t.deadline - old_now, 0, t.spec.seconds);
        const Time deadline = std::clamp<Time>(new_now + left, 1, kMaxTime);
        if (deadline != t.deadline) { t.deadline = deadline; changed = true; }
    }
    return changed;
}

bool Scheduler::remove_timer(Id id) { return erase_id(timers_, id); }
bool Scheduler::dismiss_timer(Id id) {
    auto it = by_id(timers_, id);
    if (it == timers_.end() || !it->ringing) return false;
    it->ringing = false;
    return true;
}
bool Scheduler::edit_timer(Id id, const std::string& label, Sound sound) {
    auto it = by_id(timers_, id);
    if (it == timers_.end() || it->ringing) return false;
    TimerSpec spec{it->spec.seconds, label, sound};
    if (!valid(spec)) return false;
    it->spec = std::move(spec);
    remember(recents_, it->spec);
    return true;
}

Id Scheduler::add_alarm(const AlarmSpec& s, Time now, bool enabled) {
    if (!valid(s) || !time_ok(now) || alarms_.size() >= kRecords) return 0;
    const auto next = enabled ? next_alarm(s, now) : 0;
    if (enabled && !next) return 0;
    const auto id = allocate_id();
    if (!id) return 0;
    alarms_.push_back({id, s, enabled, next, 0, false});
    return id;
}
bool Scheduler::edit_alarm(Id id, const AlarmSpec& s, Time now) {
    auto it = by_id(alarms_, id);
    if (it == alarms_.end() || !valid(s) || !time_ok(now)) return false;
    const auto next = it->enabled ? next_alarm(s, now) : 0;
    if (it->enabled && !next) return false;
    it->spec = s;
    it->next = next;
    it->snoozed_until = 0;
    it->ringing = false;
    return true;
}
bool Scheduler::enable_alarm(Id id, bool enable, Time now) {
    auto it = by_id(alarms_, id);
    if (it == alarms_.end() || !time_ok(now)) return false;
    const auto next = enable ? next_alarm(it->spec, now) : 0;
    if (enable && !next) return false;
    it->enabled = enable;
    it->next = next;
    it->snoozed_until = 0;
    it->ringing = false;
    return true;
}
bool Scheduler::set_default_sound(Sound s) {
    if (!audible(s)) return false;
    default_sound_ = s;
    return true;
}

bool Scheduler::remove_alarm(Id id) { return erase_id(alarms_, id); }
bool Scheduler::dismiss_alarm(Id id) {
    auto it = by_id(alarms_, id);
    if (it == alarms_.end() || (!it->ringing && !it->snoozed_until)) return false;
    it->ringing = false;
    it->snoozed_until = 0;
    return true;
}
bool Scheduler::snooze_alarm(Id id, Time now) {
    auto it = by_id(alarms_, id);
    if (it == alarms_.end() || !it->ringing || !it->spec.snooze || now > kMaxTime - it->spec.snooze_minutes * 60) return false;
    it->snoozed_until = now + it->spec.snooze_minutes * 60;
    it->ringing = false;
    return true;
}

std::vector<Event> Scheduler::tick(Time now, bool* changed) {
    if (changed) *changed = false;
    auto changed_state = [&] { if (changed) *changed = true; };
    std::vector<Event> alarms_due, timers_due;
    if (!time_ok(now)) return {};
    for (auto& t : timers_) {
        if (t.status == TimerStatus::Running && t.deadline <= now) {
            const auto lag = now - t.deadline;
            t.status = TimerStatus::Finished;
            t.deadline = 0;
            t.ringing = lag <= kLateGraceSeconds;
            if (t.ringing) timers_due.push_back({t.id, EventType::Timer, t.spec.sound, t.spec.label});
            changed_state();
        }
    }
    for (auto& a : alarms_) {
        bool timely = false;
        if (a.next && a.next <= now) {
            timely = now - a.next <= kLateGraceSeconds;
            if (a.spec.repeat) {
                a.next = next_alarm(a.spec, now);
                a.enabled = a.next != 0;
            } else {
                a.next = 0;
                a.enabled = false;
            }
            changed_state();
        }
        if (a.snoozed_until && a.snoozed_until <= now) {
            timely = timely || now - a.snoozed_until <= kLateGraceSeconds;
            a.snoozed_until = 0;
            changed_state();
        }
        if (timely) {
            a.ringing = true;
            alarms_due.push_back({a.id, EventType::Alarm, a.spec.sound, a.spec.label});
        }
    }
    // Prioritize alarms over timers if the handheld is stopped and restarted
    // near simultaneous events. The caller can choose how to present them.
    alarms_due.insert(alarms_due.end(), timers_due.begin(), timers_due.end());
    return alarms_due;
}

bool Scheduler::save(const std::filesystem::path& path, std::string* error) const {
    auto fail = [error](const char* s) { if (error) *error = s; return false; };
    if (path.empty() || path.filename().empty()) return fail("No state file path");
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) return fail("Cannot create state folder");
    }
    std::ostringstream out;
    out << "TICKBELL1 " << next_id_ << ' ' << sound_token(default_sound_) << '\n';
    for (const auto& t : timers_) {
        out << "T " << t.id << ' ' << t.spec.seconds << ' ' << static_cast<int>(t.status) << ' '
            << t.deadline << ' ' << t.paused_seconds << ' ' << t.ringing << ' ' << sound_token(t.spec.sound)
            << ' ' << std::quoted(t.spec.label) << '\n';
    }
    for (const auto& r : recents_) {
        out << "R " << r.seconds << ' ' << sound_token(r.sound) << ' ' << std::quoted(r.label) << '\n';
    }
    for (const auto& a : alarms_) {
        const auto& s = a.spec;
        out << "A " << a.id << ' ' << s.hour << ' ' << s.minute << ' ' << s.repeat << ' ' << a.enabled << ' '
            << a.next << ' ' << a.snoozed_until << ' ' << a.ringing << ' ' << sound_token(s.sound)
            << ' ' << s.snooze_minutes << ' ' << std::quoted(s.date) << ' ' << std::quoted(s.label) << '\n';
    }
    const auto data = out.str();
    if (data.size() > kMaxFile) return fail("State exceeds size limit");
    auto tmp = path.string() + ".tmp.XXXXXX";
    const int fd = mkstemp(tmp.data()); // privately created in the same directory
    if (fd < 0) return fail("Cannot create state file");
    bool ok = true;
    for (std::size_t n = 0; n < data.size();) {
        const auto written = write(fd, data.data() + n, data.size() - n);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) { ok = false; break; }
        n += static_cast<std::size_t>(written);
    }
    if (ok && fsync(fd) != 0) ok = false;
    if (close(fd) != 0) ok = false;
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) {
        unlink(tmp.c_str());
        return fail("Cannot commit state file");
    }
    // File contents are synced and ordinary restart is supported. Parent
    // directory sync is best effort (some filesystems reject it).
    const auto dir = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
    const int parent = open(dir.c_str(), O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (parent >= 0) { (void)fsync(parent); (void)close(parent); }
    return true;
}

bool Scheduler::load(const std::filesystem::path& path, std::string* error) {
    auto fail = [error](const char* s) { if (error) *error = s; return false; };
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory || (!ec && !std::filesystem::exists(st))) {
        return true;
    }
    if (ec || !std::filesystem::is_regular_file(st)) return fail("State file is not a regular file");
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > kMaxFile) return fail("Cannot read bounded state file");
    std::ifstream input(path);
    if (!input) return fail("Cannot open state file");
    std::string line, fmt, tone;
    Scheduler found;
    if (!std::getline(input, line)) return fail("State file is empty");
    std::istringstream header(line);
    if (!(header >> fmt >> found.next_id_ >> tone) || fmt != "TICKBELL1" || !found.next_id_ ||
        !decode_sound(tone, found.default_sound_) || !audible(found.default_sound_)) return fail("State format is not supported");
    if (header >> fmt) return fail("Invalid state header");

    std::unordered_set<Id> ids;
    const auto id_ok = [&](Id id) { return id > 0 && id < found.next_id_ && ids.insert(id).second; };
    std::size_t bytes = line.size() + 1;
    while (std::getline(input, line)) {
        bytes += line.size() + 1;
        if (bytes > kMaxFile || line.size() > 512) return fail("State bounds exceeded");
        std::istringstream row(line);
        char kind;
        if (!(row >> kind)) return fail("Empty state row");
        if (kind == 'T') {
            Timer t;
            int status;
            if (!(row >> t.id >> t.spec.seconds >> status >> t.deadline >> t.paused_seconds >> t.ringing
                  >> tone >> std::quoted(t.spec.label)) ||
                found.timers_.size() >= kRecords || !id_ok(t.id) || !decode_sound(tone, t.spec.sound) ||
                !valid(t.spec) || status < 0 || status > 2 || !time_ok(t.deadline) ||
                t.paused_seconds < 0 || t.paused_seconds > t.spec.seconds) return fail("Invalid timer state");
            t.status = static_cast<TimerStatus>(status);
            const bool running = t.status == TimerStatus::Running;
            const bool paused = t.status == TimerStatus::Paused;
            if (running != (t.deadline > 0) || paused != (t.paused_seconds > 0) ||
                (t.ringing && t.status != TimerStatus::Finished)) return fail("Inconsistent timer state");
            found.timers_.push_back(std::move(t));
        } else if (kind == 'R') {
            TimerSpec s;
            if (!(row >> s.seconds >> tone >> std::quoted(s.label)) || found.recents_.size() >= kRecents ||
                !decode_sound(tone, s.sound) || !valid(s)) return fail("Invalid recent timer state");
            found.recents_.push_back(std::move(s));
        } else if (kind == 'A') {
            Alarm a;
            auto& s = a.spec;
            if (!(row >> a.id >> s.hour >> s.minute >> s.repeat >> a.enabled >> a.next >> a.snoozed_until
                >> a.ringing >> tone >> s.snooze_minutes >> std::quoted(s.date) >> std::quoted(s.label)) ||
                found.alarms_.size() >= kRecords || !id_ok(a.id) || !decode_sound(tone, s.sound) ||
                !time_ok(a.next) || !time_ok(a.snoozed_until) || a.enabled != (a.next > 0) ||
                (a.ringing && a.snoozed_until)) return fail("Invalid alarm state");
            s.snooze = s.snooze_minutes > 0;
            if (!valid(s) || (a.snoozed_until && !s.snooze)) return fail("Invalid alarm options");
            found.alarms_.push_back(std::move(a));
        } else return fail("Unknown state row");
        if (row >> fmt) return fail("Unexpected state data");
    }
    if (!input.eof()) return fail("Incomplete state read");
    *this = std::move(found);
    return true;
}

ClockCore::ClockCore(std::string state_path) : state_path_(std::move(state_path)) {
    if (!state_path_.empty()) scheduler_.load(state_path_, &storage_error_);
}

namespace {
Time elapsed_now() {
#ifdef CLOCK_BOOTTIME
    timespec v{};
    if (clock_gettime(CLOCK_BOOTTIME, &v) == 0) return v.tv_sec;
#endif
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
}

void ClockCore::synchronize_timer_clock(Time now) {
    const auto elapsed = elapsed_now();
    if (synced_clock_ && elapsed >= last_elapsed_) {
        const auto expected_wall = last_wall_ + (elapsed - last_elapsed_);
        // Seconds are sampled independently. Treat 0–1 second mismatches as
        // quantization, but don't let a manual wall-clock change reset timers.
        if ((now - expected_wall > 1 || expected_wall - now > 1) &&
            scheduler_.rebase_running_timers(expected_wall, now)) {
            dirty_ = true;
            retry_write_at_ = 0;
        }
    }
    synced_clock_ = true;
    last_wall_ = now;
    last_elapsed_ = elapsed;
}

std::string ClockCore::request(const std::string& line) {
    const auto now = unix_now();
    synchronize_timer_clock(now);
    return request_at(line, now);
}

std::string ClockCore::request_at(const std::string& raw, Time now) {
    if (!time_ok(now) || raw.size() > 512) return error_reply("Invalid request");
    std::string_view line(raw);
    if (!line.empty() && line.back() == '\n') line.remove_suffix(1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.empty() || line.find_first_of("\r\n") != std::string_view::npos ||
        line.find('\0') != std::string_view::npos) return error_reply("Invalid command line");
    const auto f = fields(line);
    const auto command = f[0];

    tick_at(now);
    if (!storage_error_.empty()) return error_reply(storage_error_.c_str());
    if (command == "SNAP" && f.size() == 1) return snapshot(scheduler_, now);

    auto next = scheduler_;
    bool ok = false;
    Id id = 0;
    if (command == "TADD" && f.size() == 4) {
        TimerSpec spec;
        if (number(f[1], spec.seconds) && decode_sound(f[2], spec.sound)) {
            spec.label = f[3];
            ok = next.add_timer(spec, now) != 0;
        }
    } else if (command == "SETTONE" && f.size() == 2) {
        Sound s;
        ok = decode_sound(f[1], s) && next.set_default_sound(s);
    } else if (command == "TEDIT" && f.size() == 4) {
        Sound s;
        ok = number(f[1], id) && decode_sound(f[2], s) && next.edit_timer(id, std::string(f[3]), s);
    } else if (command == "ACREATE" || command == "AEDIT") {
        const std::size_t start = command == "AEDIT" ? 2 : 1;
        if ((f.size() == start + 7 || f.size() == start + 8) &&
            (start == 1 || number(f[1], id))) {
            AlarmSpec s;
            bool enabled;
            if (number(f[start], s.hour) && number(f[start + 1], s.minute) && number(f[start + 2], s.repeat) &&
                boolean(f[start + 3], enabled) && decode_sound(f[start + 4], s.sound) &&
                number(f[start + 5], s.snooze_minutes)) {
                s.snooze = s.snooze_minutes > 0;
                if (f.size() == start + 8 && f[start + 6] != "-") s.date = f[start + 6];
                s.label = f.back();
                if (start == 1) ok = next.add_alarm(s, now, enabled) != 0;
                else {
                    // Disable first when requested so past dated alarms can be
                    // edited while off; rescheduling is atomic with the edit.
                    if (!enabled) ok = next.enable_alarm(id, false, now) && next.edit_alarm(id, s, now);
                    else {
                        const auto it = std::find_if(next.alarms().begin(), next.alarms().end(),
                            [id](const Alarm& a) { return a.id == id; });
                        ok = it != next.alarms().end() && next.edit_alarm(id, s, now) &&
                            next.enable_alarm(id, true, now);
                    }
                }
            }
        }
    } else if (f.size() == 2 && number(f[1], id)) {
        if (command == "TPAUSE") ok = next.pause_timer(id, now);
        else if (command == "TRESUME") ok = next.resume_timer(id, now);
        else if (command == "TREPEAT") ok = next.repeat_timer(id, now);
        else if (command == "TRESET") ok = next.reset_timer(id);
        else if (command == "TDELETE") ok = next.remove_timer(id);
        else if (command == "TDISMISS") ok = next.dismiss_timer(id);
        else if (command == "ADELETE") ok = next.remove_alarm(id);
        else if (command == "ADISMISS") ok = next.dismiss_alarm(id);
        else if (command == "ASNOOZE") ok = next.snooze_alarm(id, now);
        else if (command == "ATOGGLE") {
            const auto it = std::find_if(next.alarms().begin(), next.alarms().end(),
                [id](const Alarm& a) { return a.id == id; });
            if (it != next.alarms().end()) ok = next.enable_alarm(id, !it->enabled, now);
        }
    }
    if (!ok) return error_reply("Invalid fields or action unavailable");
    std::string error;
    if (!state_path_.empty() && !next.save(state_path_, &error)) return error_reply(error.c_str());
    scheduler_ = std::move(next);
    dirty_ = false;
    return "OK\n";
}

void ClockCore::tick() {
    const auto now = unix_now();
    synchronize_timer_clock(now);
    tick_at(now);
}

void ClockCore::tick_at(Time now) {
    if (!storage_error_.empty()) return;
    bool changed;
    const auto events = scheduler_.tick(now, &changed);
    if (changed) dirty_ = true;
    if (dirty_ && (changed || now >= retry_write_at_)) {
        // Alert once in memory even if saving is temporarily impossible.
        // Retry without reclaiming a delivered event during this run.
        dirty_ = !state_path_.empty() && !scheduler_.save(state_path_);
        retry_write_at_ = dirty_ ? now + 5 : 0;
    }
    for (const auto& e : events) {
        events_.push_back(std::string(e.type == EventType::Timer ? "T" : "A") + '\t' +
            std::to_string(e.id) + '\t' + sound_token(e.sound) + '\t' + e.label);
    }
}

std::vector<std::string> ClockCore::drain_events() {
    auto pending = std::exchange(events_, {});
    pending.erase(std::remove_if(pending.begin(), pending.end(), [&](const std::string& e) {
        const auto f = fields(e);
        Id id;
        if (f.size() != 4 || !number(f[1], id)) return true;
        if (f[0] == "T") {
            const auto it = by_id(scheduler_.timers(), id);
            return it == scheduler_.timers().end() || !it->ringing;
        }
        const auto it = by_id(scheduler_.alarms(), id);
        return it == scheduler_.alarms().end() || !it->ringing;
    }), pending.end());
    return pending;
}

}
