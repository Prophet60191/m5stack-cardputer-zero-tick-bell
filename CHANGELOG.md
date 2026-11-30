# Changelog

## 2026-11-30 — Owner identity privacy

- Use the owner's GitHub handle for attribution and no-reply contact; preserve other authors and license terms.
- Rewrite owner-identifying source/history references and require privacy checks for future exported documents/packages.
- Privacy maintenance only; no new device qualification or installed-build claim. Historical GitHub caches require separate provider cleanup.


## 2026-11-27 — Keyboard integration

- Reuse the official normal-user mixer and standalone system-key bridge.
- Adopt complete official symbol/action decoding, Shift+Tab, safe input lifecycle and SDL semantic mappings.
- Retain newer published row styling and saved scheduler behavior.

## 2026-11-27 — Faster flows on the same components

- Timers and Alarms list what exists first, led by the time; New and recent timers follow.
- Space pauses or resumes a timer and switches an alarm on or off from the list; Del removes after a Cancel-first confirmation.
- One typed field editor replaces the separate hour, minute, second, year, month and day rows. New timers and alarms open on it.
- An alarm's When is a single choice of once, weekdays or a date. Opening an alarm opens its form, which now holds Save and Remove rows. Saving switches the alarm on.
- Forms ask before discarding unsaved changes.
- Ringing alarms and finished timers show large text; a ringing alarm offers Snooze first.
- Home descriptions report the time left and the next alarm.
- The desktop build draws each text size with the matching built-in face, and no label wraps onto a second line.
- Scheduler, saved state, sounds, system keys and the shared home menu and row styling are unchanged.
- Settings gains Time format (12-hour or 24-hour). The header clock and every alarm time follow it, and it is saved as `time_format` beside `dark_mode` without disturbing the rest of the settings file.
- Verified on the desktop build: 5/5 suites, plus a page walk against a real scheduler in which a timer and an alarm rang.

## 2026-11-27 — 0.1.6 on the handheld

- Built `tick-bell_0.1.6_rev1_arm64.deb` in a network-disabled Debian 13 arm64 container; 5/5 suites pass there. SHA-256 `be18bbf32479210da1d5a2ff04d187d775272a5ed8109e1dafd7ac888d8697b3`.
- Upgraded a Cardputer Zero from 0.1.5-rev1 following the App Guide walkthrough: simulation showed only Tick & Bell changing, the scheduler was stopped, and its state plus the 0.1.5 installer were backed up with checksums. The saved state was byte-identical after the upgrade.
- On the handheld, scripted key events through the keyboard's input device drove the installed app while its screen was read back: a silent 5-second timer and a silent alarm for the next minute were created, rang and were stopped, and Time format was switched both ways. The test items were then removed by restoring the backed-up state and settings file.
- Not checked: keys pressed by hand, speaker output, suspend.

## 2026-11-27 — 0.1.7: arrows in the number fields

- Fault: in 0.1.6 the duration, time, date and snooze fields reported themselves as text entry. The keyboard only sends bare F/X/Z/C as arrows outside text entry, so the printed arrow keys did nothing in those fields unless Fn was held. The 0.1.6 device check missed it because its script sent the Fn-layer arrow codes.
- Fix: only the label editor is text entry. One function now turns a key into a direction for every page, so F/X/Z/C behave the same on the handheld and on a desktop keyboard.
- Completed the rest of the key contract: Tab and Shift+Tab turn the home carousel, Fn+K/N jump to the first or last row of a list, Fn+L/M move three rows and stop at the ends, and step a number field by ten.
- The label editor's footer and the Help page now say that arrows need Fn while typing a label.
- New regression: every page is driven with the handheld's own key codes through the real decoder, once with the printed arrows (33, 45, 44, 46) and once with the Fn-layer codes (103, 108, 105, 106). Desktop 5/5 and Debian arm64 5/5.
- Built `tick-bell_0.1.7_rev1_arm64.deb`, SHA-256 `2de8dde5750f19e751843b41d6533e2c8682a0a5bd873cce44f5f7b7e603bd35`, and upgraded the Cardputer Zero from 0.1.6 with state and rollback installer backed up; saved state was byte-identical before and after.
- On the handheld, scripted bare F/X/Z/C key events moved the carousel, list selection, duration and time fields, form values and the confirmation, and typed as letters in the label editor. Nothing was created or saved.
- Not changed: holding an arrow does not repeat. The shared input layer delivers one event per press plus a single long-press, the same as in the other apps.
- Not checked: keys pressed by hand, speaker output, suspend.

## 2026-11-27 — Documentation organization

- Add a documentation map and README/instruction links separating current flows,
  clock-core ownership, older keyboard evidence and later 0.1.7 replay checks.
- Preserve the pre-existing uncommitted source, screenshot additions/deletions and
  README/changelog work; no scheduler, app-source or state change in this pass.
- Local Markdown targets/headings pass. No build, device operation, commit,
  published-guide regeneration or release was performed.

## 2026-11-27 — Authorized source synchronization

- Owner authorized committing completed work and updating the existing GitHub
  repositories after other app sessions stopped. Private snapshots retain their
  reviewed export boundary; no device operation or new binary release is implied.
- Current desktop build is up to date; all five CTest suites pass before commit.
