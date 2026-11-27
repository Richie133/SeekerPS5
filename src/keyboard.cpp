/*
 * SeekerPS5 - on-screen keyboard implementation.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "keyboard.hpp"

#include <cstring>

#include "core.hpp"

namespace seeker
{
namespace
{
// Character rows per page. Row 4 is the function row (handled specially).
const char *kLower[4] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm,."};
const char *kUpper[4] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM,."};
const char *kSym[4] = {"1234567890", "!@#$%^&*()", "-_=+[]{};:", "/\\|?.,<>~"};

// Function row tokens.
enum FnKey
{
    FN_SHIFT = 0,
    FN_SPACE,
    FN_SYM,
    FN_AT,
    FN_DOT,
    FN_DEL,
    FN_OK,
    FN_COUNT,
};
const char *kFnLabel[FN_COUNT] = {"Shift", "Space", "?#@", "@", ".", "Del", "Enter"};

constexpr int kCellW = 70;
constexpr int kCellH = 60;
constexpr int kGap = 6;
constexpr int kPanelW = 10 * (kCellW + kGap) + 2 * 18;
constexpr int kPanelH = 5 * (kCellH + kGap) + 118;
} // namespace

void Keyboard::open(const char *title, const char *initial, int max_len, bool password) noexcept
{
    open_ = true;
    done_ = false;
    confirmed_ = false;
    password_ = password;
    max_len_ = max_len > 0 && max_len < 255 ? max_len : 255;
    page_ = 0;
    sel_row_ = 1;
    sel_col_ = 0;
    copy_str(title_, sizeof(title_), title ? title : "Input");
    copy_str(buffer_, sizeof(buffer_), initial ? initial : "");
    len_ = static_cast<int>(std::strlen(buffer_));
}

const char *Keyboard::current_rows(int row) const noexcept
{
    const char **set = page_ == 1 ? kUpper : (page_ == 2 ? kSym : kLower);
    return set[row];
}

int Keyboard::row_len(int row) const noexcept
{
    if (row == 4)
        return FN_COUNT;
    return static_cast<int>(std::strlen(current_rows(row)));
}

void Keyboard::insert(char c) noexcept
{
    if (len_ >= max_len_)
        return;
    buffer_[len_++] = c;
    buffer_[len_] = '\0';
}

void Keyboard::backspace() noexcept
{
    if (len_ > 0)
        buffer_[--len_] = '\0';
}

void Keyboard::press_selected() noexcept
{
    if (sel_row_ < 4)
    {
        const char *r = current_rows(sel_row_);
        int n = static_cast<int>(std::strlen(r));
        if (sel_col_ < n)
            insert(r[sel_col_]);
        return;
    }
    switch (sel_col_)
    {
    case FN_SHIFT:
        page_ = (page_ == 1) ? 0 : 1;
        break;
    case FN_SPACE:
        insert(' ');
        break;
    case FN_SYM:
        page_ = (page_ == 2) ? 0 : 2;
        break;
    case FN_AT:
        insert('@');
        break;
    case FN_DOT:
        insert('.');
        break;
    case FN_DEL:
        backspace();
        break;
    case FN_OK:
        open_ = false;
        done_ = true;
        confirmed_ = true;
        break;
    default:
        break;
    }
}

void Keyboard::handle(const PadState &pad) noexcept
{
    if (!open_)
        return;

    std::uint32_t pressed = pad.pressed;

    if (pressed & kPadDown)
    {
        sel_row_ = (sel_row_ + 1) % 5;
        int n = row_len(sel_row_);
        if (sel_col_ >= n)
            sel_col_ = n - 1;
    }
    if (pressed & kPadUp)
    {
        sel_row_ = (sel_row_ + 4) % 5;
        int n = row_len(sel_row_);
        if (sel_col_ >= n)
            sel_col_ = n - 1;
    }
    if (pressed & kPadRight)
    {
        int n = row_len(sel_row_);
        sel_col_ = (sel_col_ + 1) % n;
    }
    if (pressed & kPadLeft)
    {
        int n = row_len(sel_row_);
        sel_col_ = (sel_col_ + n - 1) % n;
    }
    if (pressed & kPadCross)
        press_selected();
    if (pressed & kPadSquare)
        backspace();
    if (pressed & kPadTriangle)
        page_ = (page_ == 1) ? 0 : 1;
    if (pressed & kPadR1)
        insert(' ');
    if (pressed & kPadOptions)
    {
        open_ = false;
        done_ = true;
        confirmed_ = true;
    }
    if (pressed & kPadCircle)
    {
        open_ = false;
        done_ = true;
        confirmed_ = false;
    }
}

void Keyboard::draw(Draw &d) noexcept
{
    if (!open_)
        return;
    // Dim the backdrop.
    d.fill(0, 0, kScreenW, kScreenH, rgb(0, 0, 0));
    for (int y = 0; y < kScreenH; y += 2)
        d.hline(0, y, kScreenW, rgb(0, 0, 0));

    int px = (kScreenW - kPanelW) / 2;
    int py = (kScreenH - kPanelH) / 2 + 40;
    d.fill(px, py, kPanelW, kPanelH, col::window);
    d.frame(Rect{px, py, kPanelW, kPanelH}, col::accent);
    d.fill(px, py, kPanelW, 30, col::accent);
    d.text(px + 12, py + 8, title_, col::pane, 1);

    // Text field.
    int fx = px + 18;
    int fy = py + 40;
    int fw = kPanelW - 36;
    d.fill(fx, fy, fw, 34, col::field);
    d.frame(Rect{fx, fy, fw, 34}, col::border);
    char shown[256];
    if (password_)
    {
        int n = len_ < 255 ? len_ : 255;
        for (int i = 0; i < n; ++i)
            shown[i] = '*';
        shown[n] = '\0';
    }
    else
        copy_str(shown, sizeof(shown), buffer_);
    d.text(fx + 8, fy + 9, shown, col::text, 2);
    // Caret.
    int caret_x = fx + 8 + Draw::text_width(shown, 2);
    d.fill(caret_x, fy + 7, 2, 20, col::caret);

    // Key grid.
    int gx = px + 18;
    int gy = fy + 48;
    for (int row = 0; row < 4; ++row)
    {
        const char *r = current_rows(row);
        int n = static_cast<int>(std::strlen(r));
        for (int c = 0; c < n; ++c)
        {
            int kx = gx + c * (kCellW + kGap);
            int ky = gy + row * (kCellH + kGap);
            bool selected = (sel_row_ == row && sel_col_ == c);
            d.fill(kx, ky, kCellW, kCellH, selected ? col::button_hi : col::button);
            d.frame(Rect{kx, ky, kCellW, kCellH}, selected ? col::sel : col::border);
            char ch[2] = {r[c], 0};
            int tw = Draw::text_width(ch, 2);
            d.text(kx + (kCellW - tw) / 2, ky + (kCellH - 16) / 2, ch, col::text, 2);
        }
    }

    // Function row.
    int fyrow = gy + 4 * (kCellH + kGap);
    int widths[FN_COUNT] = {110, 180, 90, 60, 60, 100, 118};
    int fxk = gx;
    for (int c = 0; c < FN_COUNT; ++c)
    {
        bool selected = (sel_row_ == 4 && sel_col_ == c);
        bool special = (c == FN_OK);
        std::uint32_t base = special ? col::accent : col::button;
        d.fill(fxk, fyrow, widths[c], kCellH, selected ? col::button_hi : base);
        d.frame(Rect{fxk, fyrow, widths[c], kCellH}, selected ? col::sel : col::border);
        std::uint32_t tc = special && !selected ? col::pane : col::text;
        int tw = Draw::text_width(kFnLabel[c], 1);
        d.text(fxk + (widths[c] - tw) / 2, fyrow + (kCellH - 16) / 2, kFnLabel[c], tc, 1);
        fxk += widths[c] + kGap;
    }

    // Hint bar.
    d.text(px + 18, py + kPanelH - 24,
           "Cross: type   Square: delete   Triangle: shift   R1: space   Options: done   Circle: cancel",
           col::text_dim, 1);
}

} // namespace seeker
