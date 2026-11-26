# Tick & Bell clock core

C++17, no UI, network, asset, device or system-settings dependency. Run the
core inside one per-user scheduler process; only that process should write the
app's state. The caller supplies a private app-specific path, or an empty one
for in-memory use. Persisted state is bounded, validated and replaced
atomically (including syncing the new file). An unreadable or invalid file is
not silently replaced. Timers, presets used recently, alarms and the default
alarm tone survive an ordinary process restart.

`request()` accepts tab-separated commands and `SNAP` emits the current
state. Tests can inject Unix seconds via `request_at()` and `tick_at()`.
`drain_events()` returns new pending alerts; it never plays audio, stops media
or raises a system notification itself. The presentation layer owns those
actions. Without a running clock process no new alert can fire. On restart,
due alerts less than five minutes late can ring; older ones are advanced
without a ring. An alert that was already marked ringing before abrupt
termination remains visible but is not automatically replayed; avoid claiming
power-off or restart guarantees.

Ordinary live timers use elapsed time, including suspend on Linux. A manual
wall-clock jump detected in the same scheduler process rebases their
deadlines. Restored timer state uses persisted epoch deadlines, so a clock jump
while the scheduler was stopped cannot reliably be distinguished from real
elapsed time. Alarm schedules use the device's local civil time; if the
system timezone changes, edit or re-enable existing alarms to confirm the new
local schedule. A dated alarm can be enabled only for its specific future
local date; weekly alarms accept weekday masks starting Monday. In a
spring-forward gap, local libc normalizes the time within that date; ambiguous
fall-back times use the occurrence chosen by local libc and an alarm is
not intentionally duplicated.

Validate with:

```sh
c++ -std=c++17 -Wall -Wextra -Werror -pedantic clock_core_test.cpp clock_core.cpp -o test-core
./test-core "$(mktemp -d)"
```

Passed on Apple Silicon macOS and Debian 13 arm64 in a network-disabled
container with existing development tools. This does not qualify the device
sound path, screen, keyboard, boot integration or actual timed alerts.
