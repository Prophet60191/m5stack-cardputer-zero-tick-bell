# Keyboard contribution attribution

The app framework and original input adapter are from CardputerZero/Template,
revision 477fa6d217b683e3084c361a757f03dc8ca9f753, MIT licensed.
Preserve the repository LICENSE and existing M5Stack copyright headers.

The decoder, expanded adapter and regression foundation were adapted from
Prophet60191/m5stack-cardputer-zero-mesh-app at
f1c2c77b9ccb1a26ff366539af7d51f371a3e8af, MIT-licensed files only.
Copyright 2026 Jose Di Lenola and M5Stack Technology CO LTD as marked in sources.
No GPL radio, firewall, daemon or supervisor component is included.

The 32 symbol assignments and independent fixture come from M5Stack's system
keymap and launcher cp0_keyboard_keymap.c at
4c05b444cb977cb90e2f33eb4c8261226e370713. See tests/fixtures/README.md for the
unmodified fixture hash and provenance. The official map was already correct.

The optional editor, Template integration and additional focus/navigation/poll
regressions are MIT licensed. LVGL and other linked dependencies retain their
own notices. The handheld example does not persist field text. Watch mode
keeps a desktop-only checkpoint in the local build directory.

## Official audio mixer reused for system keys

`src/platform/system_keys/upstream/` contains unmodified M5Stack MIT-licensed
audio-mixer and PulseAudio client source from CardputerZero/launcher commit
`d59f15918c473bc61de13b4960d69ce0e7514899`. The per-file notices and MIT license
are retained; `src/platform/system_keys/upstream.json` records hashes.
The small app-owned key/worker/UI adapter is MIT and adapts the standalone
Template input path; it does not replace the official shared runtime.
