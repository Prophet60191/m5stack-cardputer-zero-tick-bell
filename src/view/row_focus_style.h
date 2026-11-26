// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

// Preview-safe style values only. Keep widget structure and behavior in
// page_shell.h so the running app and the layout module share the same ABI.
namespace cp0_ui::row_focus {
inline constexpr uint32_t light_fill = 0xF1F1F2;
inline constexpr uint32_t dark_fill = 0x252428;
inline constexpr uint32_t light_accent = 0x9B6008;
inline constexpr uint32_t dark_accent = 0xFFAF32;
inline constexpr int radius = 6;
inline constexpr int stripe_width = 3;
} // namespace cp0_ui::row_focus
