# Tick & Bell

[Read the Cardputer Zero App Guide](https://prophet60191.github.io/m5stack-cardputer-zero-app-guide/)

An independent native Cardputer Zero teaching app. Three home cards open
**Timers**, **Alarms**, and **Settings**. The top bar shows the device battery percentage as right-aligned text, without an icon.
Use C/Z or left/right on the carousel,
Enter or 8 to open, and Esc to go back. In a list, use Up/Down (F/X on
CardputerZero); left and right do not move the selector. Lists wrap and show position only when
they overflow; forms show an explicit save action. Settings offers five original
tones: Bell, Chime, Pulse, Marimba, and Digital, plus a silent selection.

- **Timers:** custom hours/minutes/seconds, labels, end behavior, presets and
  recents, concurrent countdowns, pause/resume, reset, cancel, and replay.
- **Alarms:** specific date and time or recurring weekdays, labels, sound,
  enabled state, adjustable snooze and dismiss. A new alarm defaults to the next
  whole hour in device local time, advancing its date at midnight. Editing does
  not re-default the saved fields.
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

| Home carousel | New alarm at midnight |
| --- | --- |
| ![Alarms selected, with the active dot centered below the label](screenshots/home-carousel.png) | ![New alarm defaults to midnight on the next date](screenshots/alarm-midnight.png) |

[Date selector](screenshots/alarm-date.png) · [Sound picker](screenshots/alarm-sounds.png)

These are 320×170 desktop simulator captures with synthetic data. The
simulator’s 100% battery value is not a reading from a handheld.

## Build and test

Version 0.1.5 is a source example, not an M5Stack Store listing. The native package
was built and installed for review; physical keypad, speaker and suspended-device
behavior are not comprehensively qualified.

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

The build writes `dist/tick-bell_0.1.5_rev1_arm64.deb`. The repository does not ship a binary. A desktop build can
connect to a separately launched scheduler through a disposable
`TICKBELL_SOCKET` and `XDG_STATE_HOME`. Desktop state is not a hardware test.

To run the clock-core tests without LVGL or a device:

```sh
c++ -std=c++17 -O2 integration/clock_core.cpp integration/clock_core_test.cpp -o /tmp/tick-bell-core-test
/tmp/tick-bell-core-test "$(mktemp -d)"
```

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
preference, not a Cardputer Zero requirement. Left/Right stays on the carousel
or adjusts numeric fields. Up/Down changes the selected submenu row.

## Shared row selection

Selectable lists use the App Shell Start form pattern: a neutral fill,
rounded corners and a full-height left stripe in this app’s accent.
The app retains its own row content and keyboard behavior. The copied
MIT style values come from the App Shell's `src/shared/row_focus_style.h`.
The timer and alarm workflows, including Save, sound preview and confirmations,
remain Tick & Bell behaviors. Run `ctest --test-dir build/desktop --output-on-failure`
after configuring a desktop build in `build/desktop` to check row selection in
both themes. That check does not use the real scheduler or physical controls.

The shared-style update is packaged as Debian version `0.1.4-rev2`.

## System keys

Fn+A/S/D controls mute/volume and Fn+U/I brightness.
See [keyboard integration](docs/keyboard-audit-20261127.md) for sources and limits.
