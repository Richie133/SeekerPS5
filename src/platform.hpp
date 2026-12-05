/*
 * SeekerPS5 - platform layer: VideoOut framebuffer, pad input, timing.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <cstdint>
#include <string_view>

namespace seeker
{

inline constexpr int kScreenW = 1920;
inline constexpr int kScreenH = 1080;

// ORBIS pad button masks.
enum PadButton : std::uint32_t
{
    kPadL3 = 0x00000002,
    kPadR3 = 0x00000004,
    kPadOptions = 0x00000008,
    kPadUp = 0x00000010,
    kPadRight = 0x00000020,
    kPadDown = 0x00000040,
    kPadLeft = 0x00000080,
    kPadL2 = 0x00000100,
    kPadR2 = 0x00000200,
    kPadL1 = 0x00000400,
    kPadR1 = 0x00000800,
    kPadTriangle = 0x00001000,
    kPadCircle = 0x00002000,
    kPadCross = 0x00004000,
    kPadSquare = 0x00008000,
    kPadTouchpad = 0x00100000,
};

struct PadState
{
    std::uint32_t buttons = 0; // currently held
    std::uint32_t pressed = 0; // edge: newly pressed this poll
    std::uint32_t released = 0;
    int lx = 0, ly = 0; // -128..127
    int rx = 0, ry = 0;
};

// Brings up the user service, pad, and VideoOut double buffer.
bool platform_init() noexcept;

// Linear RGBA (0xAARRGGBB little-endian as RGBA8 sRGB) back buffer.
std::uint32_t *back_buffer() noexcept;

// Blits the back buffer to the GPU-tiled display buffer and flips.
void platform_present() noexcept;

// Reads the controller, filling edge-triggered pressed/released since last poll.
void pad_poll(PadState &state) noexcept;

std::uint64_t now_ms() noexcept;
void sleep_ms(std::uint32_t ms) noexcept;
void notify(std::string_view message) noexcept;

// App data folder (/data/Seeker, falling back to /download0/Seeker) and its
// Downloads subfolder; both are created on first use.
const char *data_dir() noexcept;
const char *download_dir() noexcept;
// Appends a line to <data dir>/log.txt (start-up steps and failures).
void log_line(const char *fmt, ...) noexcept __attribute__((format(printf, 1, 2)));

} // namespace seeker
