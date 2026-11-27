/*
 * SeekerPS5 - CPU 2D drawing implementation.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "gfx.hpp"

#include <cstring>

#include "font8x16.h"

namespace seeker
{

void Draw::clear(std::uint32_t color) noexcept
{
    for (std::size_t i = 0; i < static_cast<std::size_t>(kScreenW) * kScreenH; ++i)
        pixels_[i] = color;
}

void Draw::fill(const Rect &r, std::uint32_t color) noexcept
{
    int x0 = r.x < clip_.x ? clip_.x : r.x;
    int y0 = r.y < clip_.y ? clip_.y : r.y;
    int x1 = r.x + r.w;
    int y1 = r.y + r.h;
    if (x1 > clip_.x + clip_.w)
        x1 = clip_.x + clip_.w;
    if (y1 > clip_.y + clip_.h)
        y1 = clip_.y + clip_.h;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > kScreenW)
        x1 = kScreenW;
    if (y1 > kScreenH)
        y1 = kScreenH;
    for (int y = y0; y < y1; ++y)
    {
        std::uint32_t *row = pixels_ + static_cast<std::size_t>(y) * kScreenW;
        for (int x = x0; x < x1; ++x)
            row[x] = color;
    }
}

void Draw::hline(int x, int y, int w, std::uint32_t color) noexcept
{
    fill(Rect{x, y, w, 1}, color);
}

void Draw::vline(int x, int y, int h, std::uint32_t color) noexcept
{
    fill(Rect{x, y, 1, h}, color);
}

void Draw::frame(const Rect &r, std::uint32_t color) noexcept
{
    hline(r.x, r.y, r.w, color);
    hline(r.x, r.y + r.h - 1, r.w, color);
    vline(r.x, r.y, r.h, color);
    vline(r.x + r.w - 1, r.y, r.h, color);
}

void Draw::glyph(int x, int y, char c, std::uint32_t color, int scale) noexcept
{
    auto uc = static_cast<unsigned char>(c);
    if (uc < kFontFirst || uc > kFontLast)
        uc = '?';
    const std::uint8_t *rows = kFont8x16[uc - kFontFirst];
    for (int ry = 0; ry < kFontH; ++ry)
    {
        std::uint8_t bits = rows[ry];
        if (!bits)
            continue;
        for (int rx = 0; rx < kFontW; ++rx)
        {
            if (bits & (0x80 >> rx))
            {
                if (scale == 1)
                    put(x + rx, y + ry, color);
                else
                    for (int sy = 0; sy < scale; ++sy)
                        for (int sx = 0; sx < scale; ++sx)
                            put(x + rx * scale + sx, y + ry * scale + sy, color);
            }
        }
    }
}

int Draw::text_n(int x, int y, const char *s, int n, std::uint32_t color, int scale) noexcept
{
    int cx = x;
    for (int i = 0; i < n && s[i]; ++i)
    {
        glyph(cx, y, s[i], color, scale);
        cx += kFontW * scale;
    }
    return cx;
}

int Draw::text(int x, int y, const char *s, std::uint32_t color, int scale) noexcept
{
    if (!s)
        return x;
    return text_n(x, y, s, static_cast<int>(std::strlen(s)), color, scale);
}

int Draw::text_width(const char *s, int scale) noexcept
{
    if (!s)
        return 0;
    return static_cast<int>(std::strlen(s)) * kFontW * scale;
}

} // namespace seeker
