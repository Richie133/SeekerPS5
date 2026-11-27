/*
 * SeekerPS5 - custom controller-driven on-screen keyboard.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A self-contained virtual keyboard (no system IME) so every text field in
 * Seeker - login, search, chat, options - is editable with the DualSense.
 */
#pragma once

#include "gfx.hpp"
#include "platform.hpp"

namespace seeker
{

class Keyboard
{
  public:
    void open(const char *title, const char *initial, int max_len, bool password) noexcept;
    void cancel() noexcept
    {
        open_ = false;
        done_ = true;
        confirmed_ = false;
    }

    bool is_open() const noexcept
    {
        return open_;
    }
    // True for exactly one frame after confirm/cancel; caller reads result then.
    bool consume_done(bool &confirmed) noexcept
    {
        if (!done_)
            return false;
        done_ = false;
        confirmed = confirmed_;
        return true;
    }
    const char *text() const noexcept
    {
        return buffer_;
    }

    void handle(const PadState &pad) noexcept;
    void draw(Draw &d) noexcept;

  private:
    void insert(char c) noexcept;
    void backspace() noexcept;
    void press_selected() noexcept;
    const char *current_rows(int row) const noexcept;
    int row_len(int row) const noexcept;

    bool open_ = false;
    bool done_ = false;
    bool confirmed_ = false;
    bool password_ = false;
    int max_len_ = 255;
    int page_ = 0; // 0 lower, 1 upper, 2 symbols
    int sel_row_ = 1;
    int sel_col_ = 0;
    char title_[64] = {};
    char buffer_[256] = {};
    int len_ = 0;
};

} // namespace seeker
