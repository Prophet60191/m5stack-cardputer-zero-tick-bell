# Tick & Bell documentation

[The project README](../README.md) owns current user flows, screenshots,
build/install routes, scheduling limits and physical-verification boundaries.
[CHANGELOG](../CHANGELOG.md) records the later 0.1.6/0.1.7 workflow and navigation
updates; [AGENTS](../AGENTS.md) governs changes.

| Task | Read |
|---|---|
| Use timers, alarms, time format and alert controls | [Overview and workflows](../README.md) |
| Understand scheduler ownership, persistence and time semantics | [Clock-core contract](../integration/CORE.md) |
| Inspect system-key qualification | [Keyboard audit](keyboard-audit-20261127.md) |
| Inspect behavior references and original attribution | [Clock references](apple-clock-reference.md), [upstream Template](../UPSTREAM.md), [license](../LICENSE) |
| Reproduce the synthetic page walk | [Screen tool](../integration/screens_tool.cpp) |
| Upgrade with preserved state | [Guide walkthrough](https://prophet60191.github.io/m5stack-cardputer-zero-app-guide/docs/upgrade-existing-app.html) |

The keyboard audit is a 0.1.5-era record; later changelog/README entries own
0.1.7's source and installed replay checks. Physical key presses, speaker output
and suspended/powered-off behavior retain their stated limits. The scheduler
must run in the user session; the app does not wake a powered-off device.

Current local work includes existing uncommitted source and screenshots. Keep
them together and preserve them during documentation work; a local installed
candidate does not imply that GitHub or the published guide contains it.
The newer screenshots/ tree is referenced by the README. Older screenshot/ and
ignored Template export files retain their existing meaning and are not release
metadata. Build/package output remains under the existing build/ and dist/ paths.
