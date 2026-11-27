/*
 * SeekerPS5 - SoulseekQt-style interface, controller driven.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "core.hpp"
#include "gfx.hpp"
#include "keyboard.hpp"
#include "platform.hpp"
#include "slsk.hpp"

namespace seeker
{

enum FocusKind : int
{
    FK_NONE = 0,
    FK_TOGGLE,
    FK_BUTTON,
    FK_FIELD,
    FK_ROW,
    FK_CHECK,
};

struct FocusItem
{
    int id;
    Rect rect;
    int kind;
};

class Ui
{
  public:
    explicit Ui(SlskClient &client) noexcept;

    // One frame: handle input, then draw to the back buffer.
    void frame(const PadState &pad) noexcept;

  private:
    void handle_global(const PadState &pad) noexcept;
    void navigate(int dir) noexcept; // 0 up 1 down 2 left 3 right
    void activate(int id) noexcept;
    void edit_field(int id, const char *title, char *buf, int cap, bool password) noexcept;
    void apply_keyboard_result() noexcept;

    void begin_items() noexcept
    {
        items_.clear();
    }
    void add_item(int id, const Rect &r, int kind) noexcept;
    FocusItem *find(int id) noexcept;

    void draw_login(Draw &d) noexcept;
    void draw_main(Draw &d) noexcept;
    void draw_toolbar(Draw &d) noexcept;
    void draw_tabbar(Draw &d) noexcept;
    void draw_search(Draw &d, const Rect &area) noexcept;
    void draw_transfers(Draw &d, const Rect &area) noexcept;
    void draw_rooms(Draw &d, const Rect &area) noexcept;
    void draw_chat(Draw &d, const Rect &area) noexcept;
    void draw_browse(Draw &d, const Rect &area) noexcept;
    void draw_users(Draw &d, const Rect &area) noexcept;
    void draw_options(Draw &d, const Rect &area) noexcept;
    void draw_statusbar(Draw &d) noexcept;

    bool is_focus(int id) const noexcept
    {
        return focus_id_ == id;
    }
    void draw_button(Draw &d, int id, const Rect &r, const char *label, bool primary) noexcept;
    void draw_field(Draw &d, int id, const Rect &r, const char *text, const char *placeholder,
                    bool password) noexcept;
    void draw_toggle(Draw &d, int id, const Rect &r, const char *label, bool on) noexcept;
    void sort_results() noexcept;

    SlskClient &client_;
    Keyboard keyboard_;

    bool logged_in_ = false;
    int tab_ = 3; // default to Search, matching the screenshot
    int focus_id_ = 0;
    int editing_id_ = 0;

    Vec<FocusItem> items_;

    // text buffers
    char login_user_[64] = {};
    char login_pass_[64] = {};
    char login_server_[128] = {};
    char search_query_[128] = {};
    char filter_[128] = {};
    char chat_input_[256] = {};
    char room_input_[32] = {};

    // toolbar toggles / search view
    bool order_available_ = true;
    bool order_fastest_ = false;
    bool expand_folders_ = true;
    bool expand_users_ = true;
    bool default_filter_ = false;
    int search_target_ = 0; // 0 All, 1 Rooms, 2 Buddies
    int active_search_tab_ = 0;
    int result_scroll_ = 0;
    int result_sel_ = 0;

    Vec<int> order_; // display order into results

  public:
#ifdef SEEKER_DEBUG
    void debug_set_logged_in(bool v) noexcept
    {
        logged_in_ = v;
    }
    void debug_set_tab(int t) noexcept
    {
        tab_ = t;
    }
    void debug_set_text(const char *search, const char *filter) noexcept
    {
        if (search)
            copy_str(search_query_, sizeof(search_query_), search);
        if (filter)
            copy_str(filter_, sizeof(filter_), filter);
    }
    Keyboard &debug_keyboard() noexcept
    {
        return keyboard_;
    }
#endif
};

} // namespace seeker
