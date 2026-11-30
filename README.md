# Tick & Bell

[Documentation map](docs/README.md) · [Project instructions](AGENTS.md) · [Session history](CHANGELOG.md)

[Read the Cardputer Zero App Guide](https://prophet60191.github.io/m5stack-cardputer-zero-app-guide/)

An independent native Cardputer Zero teaching app. Three home cards open
**Timers**, **Alarms**, and **Settings**. The top bar shows the device battery percentage as right-aligned text, without an icon.
The printed arrow keys work on every page without Fn: F up, X down, Z left,
C right. The one exception is typing a label, where those keys are letters and
Fn+Z/C move the cursor. Use Z/C on the carousel,
Enter or 8 to open, and Esc to go back. In a list, use F/X; left and right do
not move the selector. Tab and Shift+Tab also move, Fn+K/N jump to the first
or last row, and Fn+L/M move three rows. Lists wrap and show position only when
they overflow. Settings offers five original
tones: Bell, Chime, Pulse, Marimba, and Digital, plus a silent selection, and
a 12-hour or 24-hour clock that the header and every alarm time follow.

- **Home:** each card's description line reports what is happening: the time
  left on a running timer, or the next alarm and its day.
- **Lists lead with the time.** Running timers and saved alarms come first, the
  most urgent timer on top and alarms in day order; New follows them, then
  recent timers to start again. Space pauses or resumes the selected timer, or
  switches the selected alarm on or off. Del removes it after a Cancel-first
  confirmation. The footer names what each key does for the selected row.
- **Timers:** New timer opens on its duration. Type into the highlighted field
  (5 for five minutes), move between hours, minutes and seconds with Z/C, step
  the value with F/X (Fn+L/M for ten at a time), then Enter lands on Start timer. Labels, end sound, presets, concurrent
  countdowns, pause/resume, reset, remove and run again are unchanged. A timer's
  own page shows the remaining time large, with when it ends.
- **Alarms:** New alarm opens on its time; typing 7 3 0 gives 7:30, and A or P
  sets the half of the day. **When** is one choice: once (the next time that
  hour comes round), chosen weekdays, or one date. Label, sound, snooze and
  snooze length are on the same form, with Save alarm and, for an existing
  alarm, Remove alarm. Opening an alarm from the list opens this form. Saving
  an alarm switches it on.
- **Forms:** 1 saves, and Save is also a row. Esc with unsaved changes asks
  before discarding them. Backing out of a new item's first field abandons it.
- **Alerts:** a ringing alarm or finished timer takes the screen with its time
  or "Time's up" in large type. A ringing alarm offers Snooze first, so a stray
  Enter cannot cancel a wake-up; a timer offers Stop, then Run again. An alert
  never replaces a form that is being filled in.
- **Background behavior:** a user-session scheduler owns state and alerts and
  continues after the launcher app closes while that user session is running.
  It does not wake a suspended or powered-off device. Sound uses the session's
  current output route and volume. Stop Playing pauses compatible MPRIS media
  players, not arbitrary apps. This is not iOS Lock Screen, Siri, haptics,
  Apple Health, or all iPhone notification behavior.

The client uses a private local socket; there is no network listener. State
belongs to the normal user, not root, under XDG state or
`~/.local/state/tick-bell/`. Only the scheduler writes state. No package scripts
change the device clock, system services, or other apps.

Uses upstream [CardputerZero Template 477fa6d](https://github.com/CardputerZero/Template/tree/477fa6d217b683e3084c361a757f03dc8ca9f753)
and LVGL 9.5.0 (85aa60d18b3d5e5588d7b247abf90198f07c8a63). See the original
[Template instructions](UPSTREAM.md), MIT notice and font licenses. The carousel
and menu behaviors follow this guide's preferences; no Apple artwork or sound
is used. Behavior references: [Apple Timers](https://support.apple.com/guide/iphone/iph8241d6b2a/ios)
and [Apple Alarms](https://support.apple.com/guide/iphone/iph2909d3a74/ios).

## Screenshots

| Home | Timers | Alarms |
| --- | --- | --- |
| ![Alarms card showing the next alarm and its day](screenshots/home-carousel.png) | ![A running timer first, then New timer and a recent timer](screenshots/timers.png) | ![Two alarms listed by time with their label and schedule](screenshots/alarms.png) |

| Setting a duration | Setting a time | Alarm form |
| --- | --- | --- |
| ![Hours, minutes and seconds with minutes highlighted](screenshots/timer-duration.png) | ![7:30 with the AM field highlighted](screenshots/alarm-time.png) | ![Time, When, Label and Sound rows](screenshots/alarm-form.png) |

| Timer page | Alarm ringing | Sound picker |
| --- | --- | --- |
| ![Remaining time in large type above Pause and Reset](screenshots/timer-detail.png) | ![The alarm time in large type above Snooze and Stop](screenshots/alarm-ringing.png) | ![Bell selected in the list of tones](screenshots/alarm-sounds.png) |

These are 320×170 desktop renders with made-up data, taken while the pages ran
against a real scheduler process: the timer and the alarm shown ringing did
ring. The 100% battery value is not a reading from a handheld, and the desktop
build draws text in LVGL's built-in face, where the handheld uses its own.
`tick_bell_screens` in a desktop build repeats the walk; its header comment in
[integration/screens_tool.cpp](integration/screens_tool.cpp) has the commands.

## Build and test

Version 0.1.7 is a source example, not an M5Stack Store listing. The native package
was built in a network-disabled Debian 13 arm64 container and installed on a
Cardputer Zero, with the saved timers unchanged across each upgrade.
On the handheld, a script sent keys through the keyboard's input device and read
the screen back. For 0.1.6 a silent timer and a silent alarm were created, rang
and were stopped, and the time format was switched. For 0.1.7 the bare F, X, Z
and C key codes were sent on the home, list, form and number-field pages.
That is not a person pressing keys.
Physical keypad, speaker and suspended-device behavior are not comprehensively
qualified.

For a native build on Debian 13 arm64, install a C/C++ toolchain, CMake 3.31+
and Ninja, plus the development headers for FreeType, libpng, JPEG, zlib and fmt.
Use a local LVGL checkout pinned to
`85aa60d18b3d5e5588d7b247abf90198f07c8a63`. No private device files are needed:

```sh
cmake -S . -B build/arm64 -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DUSE_DESKTOP=OFF -DAPP_USE_DRM=OFF -DCM0_SDK_ROOT=/ \
  -DCM0_ALLOW_FETCH_DEPS=OFF -DFETCHCONTENT_SOURCE_DIR_LVGL=/path/to/lvgl \
  -DAPP_INSTALL_SYSTEMD_SERVICE=OFF
cmake --build build/arm64 --parallel 4
(cd build/arm64 && cpack)
```

The build writes `dist/tick-bell_0.1.7_rev1_arm64.deb`. The repository does not ship a binary. A desktop build can
connect to a separately launched scheduler through a disposable
`TICKBELL_SOCKET` and `XDG_STATE_HOME`. Desktop state is not a hardware test.

To run the clock-core tests without LVGL or a device:

```sh
c++ -std=c++17 -O2 integration/clock_core.cpp integration/clock_core_test.cpp -o /tmp/tick-bell-core-test
/tmp/tick-bell-core-test "$(mktemp -d)"
```

To build the desktop simulator and run all desktop checks (row selection in
both themes, keyboard mapping, keyboard UI, clock core and system keys), on
Apple Silicon with Homebrew (`brew install cmake ninja sdl2 fmt freetype libpng jpeg-turbo`):

```sh
cmake -S . -B build/desktop -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DUSE_DESKTOP=ON -DCMAKE_PREFIX_PATH="$(brew --prefix)"
cmake --build build/desktop
ctest --test-dir build/desktop --output-on-failure
```

On Linux, install the same libraries from your package manager and omit
`CMAKE_PREFIX_PATH`. These checks use synthetic state; they do not exercise the
real scheduler, speaker or physical keypad.

For an upgrade or rollback, use the App Guide’s
[worked Tick & Bell walkthrough](https://prophet60191.github.io/m5stack-cardputer-zero-app-guide/docs/upgrade-existing-app.html).
It uses a disabled example alarm to check data preservation separately from
the package version and the running scheduler. Keep a matching rollback
installer and stop the scheduler before copying its state.

If the Tick & Bell icon appears but its window won’t open, start with the
[device launch checks](https://prophet60191.github.io/m5stack-cardputer-zero-app-guide/docs/device-app-troubleshooting.html#if-the-executable-is-there-check-what-linux-can-load).
Those checks are for the app window, not for alarms that fail to ring.

Before uninstalling, close the app and run
`systemctl --user disable --now tick-bell.service` as the device user.
Then preview removal with `apt -s remove tick-bell`. Only remove the named
package; retain its private state unless deliberately clearing the demo.

## Shared UI pattern

The home page uses the shared NFC Tools-inspired [menu component](src/view/home_menu.h):
a compact header, numeric battery, title and description, subdued side icons,
position dots, and keyboard hints at the bottom. The clock remains visible on
the timer and alarm pages, where it is useful. This carousel is a design
preference, not a Cardputer Zero requirement. Left/Right stays on the carousel,
adjusts the focused value on a form, or moves between the fields of a time,
duration or date. Up/Down changes the selected submenu row, or steps the
focused field. Those field editors reuse the row marks: the neutral fill,
rounded corners and accent bar show which field is being typed into.

## Shared row selection

Selectable lists use the App Shell Start form pattern: a neutral fill,
rounded corners and a full-height left stripe in this app’s accent.
The app retains its own row content and keyboard behavior. The copied
MIT style values come from the App Shell's `src/shared/row_focus_style.h`.
The timer and alarm workflows, including Save, sound preview and confirmations,
remain Tick & Bell behaviors. The desktop checks in
[Build and test](#build-and-test) cover row selection in both themes. They do
not use the real scheduler or physical controls.

The shared row style first shipped in Debian revision `0.1.4-rev2`; it is part
of every later version, including 0.1.7.

## System keys

Fn+A/S/D controls mute/volume and Fn+U/I brightness.
See [keyboard integration](docs/keyboard-audit-20261127.md) for sources and limits.
