/*
 * SeekerPS5 - CPU 2D drawing on the linear back buffer.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <cstdint>

#include "platform.hpp"

namespace seeker
{

inline constexpr std::uint32_t rgb(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept
{
    return 0xff000000u | (static_cast<std::uint32_t>(b) << 16) | (static_cast<std::uint32_t>(g) << 8) |
           static_cast<std::uint32_t>(r);
}

// SoulseekQt (Windows/Fusion light) palette approximations.
namespace col
{
inline constexpr std::uint32_t window = rgb(0xf0, 0xf0, 0xf0);
inline constexpr std::uint32_t pane = rgb(0xff, 0xff, 0xff);
inline constexpr std::uint32_t toolbar = rgb(0xea, 0xea, 0xea);
inline constexpr std::uint32_t border = rgb(0xa8, 0xa8, 0xa8);
inline constexpr std::uint32_t border_lt = rgb(0xcf, 0xcf, 0xcf);
inline constexpr std::uint32_t header = rgb(0xe4, 0xe4, 0xe4);
inline constexpr std::uint32_t header_hi = rgb(0xf6, 0xf6, 0xf6);
inline constexpr std::uint32_t text = rgb(0x1a, 0x1a, 0x1a);
inline constexpr std::uint32_t text_dim = rgb(0x70, 0x70, 0x70);
inline constexpr std::uint32_t text_hdr = rgb(0x30, 0x30, 0x55);
inline constexpr std::uint32_t tab_active = rgb(0xff, 0xff, 0xff);
inline constexpr std::uint32_t tab_inactive = rgb(0xdc, 0xdc, 0xdc);
inline constexpr std::uint32_t sel = rgb(0x33, 0x99, 0xff);
inline constexpr std::uint32_t sel_soft = rgb(0xcd, 0xe8, 0xff);
inline constexpr std::uint32_t row_alt = rgb(0xf5, 0xf7, 0xfa);
inline constexpr std::uint32_t button = rgb(0xe1, 0xe1, 0xe1);
inline constexpr std::uint32_t button_hi = rgb(0xd0, 0xe8, 0xff);
inline constexpr std::uint32_t field = rgb(0xff, 0xff, 0xff);
inline constexpr std::uint32_t link = rgb(0x18, 0x5a, 0xbd);
inline constexpr std::uint32_t ok = rgb(0x1f, 0x9d, 0x3a);
inline constexpr std::uint32_t warn = rgb(0xc8, 0x28, 0x28);
inline constexpr std::uint32_t accent = rgb(0x2b, 0x57, 0x9a);
inline constexpr std::uint32_t caret = rgb(0x20, 0x20, 0x20);
} // namespace col

struct Rect
{
    int x, y, w, h;
    bool contains(int px, int py) const noexcept
    {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
};

class Draw
{
  public:
    Draw() noexcept : pixels_(back_buffer()), clip_{0, 0, kScreenW, kScreenH}
    {
    }

    void set_clip(const Rect &r) noexcept
    {
        clip_ = r;
    }
    void reset_clip() noexcept
    {
        clip_ = Rect{0, 0, kScreenW, kScreenH};
    }

    void clear(std::uint32_t color) noexcept;
    void fill(const Rect &r, std::uint32_t color) noexcept;
    void fill(int x, int y, int w, int h, std::uint32_t color) noexcept
    {
        fill(Rect{x, y, w, h}, color);
    }
    void frame(const Rect &r, std::uint32_t color) noexcept;
    void hline(int x, int y, int w, std::uint32_t color) noexcept;
    void vline(int x, int y, int h, std::uint32_t color) noexcept;

    // Draws text; returns the x advance. scale multiplies the 8x16 cell.
    int text(int x, int y, const char *s, std::uint32_t color, int scale = 1) noexcept;
    int text_n(int x, int y, const char *s, int n, std::uint32_t color, int scale = 1) noexcept;
    static int text_width(const char *s, int scale = 1) noexcept;

  private:
    void put(int x, int y, std::uint32_t color) noexcept
    {
        if (x < clip_.x || y < clip_.y || x >= clip_.x + clip_.w || y >= clip_.y + clip_.h)
            return;
        if (x < 0 || y < 0 || x >= kScreenW || y >= kScreenH)
            return;
        pixels_[static_cast<std::size_t>(y) * kScreenW + x] = color;
    }
    void glyph(int x, int y, char c, std::uint32_t color, int scale) noexcept;

    std::uint32_t *pixels_;
    Rect clip_;
};

} // namespace seeker
