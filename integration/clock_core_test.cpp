// SPDX-License-Identifier: MIT
#include "clock_core.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace tickbell;

static void test(bool assertion, const char* scenario) {
    if (!assertion) throw std::runtime_error(scenario);
}
static bool has(const std::string& text, const std::string& pattern) { return text.find(pattern) != std::string::npos; }
static Time local(int y, int m, int d, int hour, int minute) {
    std::tm x{};
    x.tm_year = y - 1900; x.tm_mon = m - 1; x.tm_mday = d;
    x.tm_hour = hour; x.tm_min = minute; x.tm_isdst = -1;
    return std::mktime(&x);
}

int main(int argc, char** argv) {
    test(argc == 2, "pass a fresh empty scratch directory");
    setenv("TZ", "UTC", 1);
    tzset();
    const auto scratch = std::filesystem::path(argv[1]);
    const auto path = scratch / "tickbell.state";
    test(!std::filesystem::exists(path), "scratch state must not already exist");
    const auto now = local(2026, 11, 30, 12, 0); // Monday.
    ClockCore b(path);
    auto req = [&](const char* s, Time delta = 0) { return b.request_at(s, now + delta); };
    test(req("SNAP") == "S\tBELL\n", "default settings shown");
    test(req("SETTONE\tPULSE") == "OK\n", "set default alert");
    test(req("SETTONE\tSTOP").rfind("ERR\t", 0) == 0, "reject stop as default");
    test(req("TADD\t8\tSTOP\tRadio") == "OK\n", "add stop-playing timer");
    test(req("TADD\t5\tDIGITAL\tTea") == "OK\n", "add concurrent labelled timer");
    test(req("TPAUSE\t1", 2) == "OK\n", "pause first");
    test(has(req("SNAP", 5), "T\t1\t8\t6\tPAUSE\tSTOP\tRadio"), "pause keeps remaining seconds");
    auto events = b.drain_events();
    test(events.size() == 1 && events[0] == "T\t2\tDIGITAL\tTea", "only concurrent running timer alerts");
    test(req("TDISMISS\t2", 5) == "OK\n", "dismiss timer");
    test(req("TRESUME\t1", 6) == "OK\n", "resume timer");
    test(req("TEDIT\t1\tSTOP\tMusic", 6) == "OK\n", "edit timer during run");
    ClockCore restart(path);
    test(has(restart.request_at("SNAP", now + 7), "T\t1\t8\t5\tRUN\tSTOP\tMusic"), "state and deadline persist");
    test(has(restart.request_at("SNAP", now + 7), "S\tPULSE\n"), "default persists");
    restart.tick_at(now + 12);
    events = restart.drain_events();
    test(events.size() == 1 && events[0] == "T\t1\tSTOP\tMusic", "stop-playing alert survives restart");
    test(restart.request_at("TREPEAT\t1", now + 12) == "OK\n", "repeat timer");
    test(restart.request_at("TRESET\t1", now + 13) == "OK\n", "reset pauses at original duration");
    test(has(restart.request_at("SNAP", now + 13), "T\t1\t8\t8\tPAUSE"), "reset clears deadline");
    test(restart.request_at("TDELETE\t1", now + 13) == "OK\n", "delete timer");
    test(has(restart.request_at("SNAP", now + 13), "R\t8\tSTOP\tMusic"), "recent survives deletion");

    ClockCore alarms("");
    auto a = [&](const char* s, Time delta = 0) { return alarms.request_at(s, now + delta); };
    test(a("ACREATE\t12\t01\t1\t1\tMARIMBA\t2\t-\tWeekly") == "OK\n", "Monday repeat alarm");
    test(a("ACREATE\t12\t01\t0\t1\tBELL\t3\t2026-11-30\tOnce") == "OK\n", "dated alarm");
    test(a("ACREATE\t12\t01\t1\t1\tBELL\t3\t2026-11-30\tIncompatible").rfind("ERR", 0) == 0, "date and repeat conflict");
    test(a("ACREATE\t12\t01\t0\t1\tBELL\t3\t2027-02-29\tInvalid").rfind("ERR", 0) == 0, "reject invalid Gregorian date");
    test(a("ACREATE\t12\t01\t0\t1\tBELL\t3\t2028-02-29\tLeap") == "OK\n", "accept valid leap date");
    alarms.tick_at(now + 60);
    events = alarms.drain_events();
    test(events.size() == 2 && events[0] == "A\t1\tMARIMBA\tWeekly" && events[1] == "A\t2\tBELL\tOnce", "two due alarms");
    test(has(a("SNAP", 60), "A\t2\t12\t1\t0\t0\tBELL\t3\tRING\t2026-11-30\tOnce"), "one shot disables while ringing");
    test(a("ASNOOZE\t2", 61) == "OK\n", "snooze disabled one-shot schedule");
    test(a("ADISMISS\t1", 65) == "OK\n", "dismiss recurring alert");
    alarms.tick_at(now + 241);
    events = alarms.drain_events();
    test(events.size() == 1 && events[0] == "A\t2\tBELL\tOnce", "snooze fires once");
    test(a("ADISMISS\t2", 242) == "OK\n", "dismiss snooze");
    test(a("ATOGGLE\t2", 242).rfind("ERR", 0) == 0, "past exact date cannot reenable");
    test(a("AEDIT\t2\t12\t15\t0\t1\tCHIME\t0\t-\tUpdated", 242) == "OK\n", "edit past alarm to new schedule");
    test(a("ATOGGLE\t2", 243) == "OK\n", "toggle alarm off");
    test(a("ADELETE\t2", 243) == "OK\n", "delete alarm");
    alarms.tick_at(now + 60 + 7 * 86400);
    events = alarms.drain_events();
    test(events.size() == 1 && events[0] == "A\t1\tMARIMBA\tWeekly", "Monday repeats next week");

    ClockCore overdue("");
    test(overdue.request_at("TADD\t5\tCHIME\tOff", now) == "OK\n", "overdue setup");
    overdue.tick_at(now + 9999);
    test(overdue.drain_events().empty(), "no overdue catchup storm");
    test(has(overdue.request_at("SNAP", now + 9999), "\tDONE\t"), "missed timer marked done");
    test(overdue.request_at("TADD\t5\tCHIME\tbad\tlabel", now + 9999).rfind("ERR", 0) == 0, "delimiter injection rejected");
    ClockCore unwritable((path / "x").string());
    test(unwritable.request_at("TADD\t5\tCHIME\tnot committed", now).rfind("ERR", 0) == 0, "state failure blocks unsafe mutations");
    std::cout << "Clock core lifecycle, persistence, timers, calendar and validation passed\n";
}
