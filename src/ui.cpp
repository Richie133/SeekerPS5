/*
 * SeekerPS5 - interface implementation.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "ui.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace seeker
{
namespace
{
const char *kTabs[7] = {"Transfers", "Rooms", "Chat", "Search", "Users", "Browse", "Options"};

// Stable widget identifiers for the focus system.
enum WidgetId
{
    ID_NONE = 0,
    ID_TB_AVAIL,
    ID_TB_FASTEST,
    ID_TB_EXPFOLD,
    ID_TB_EXPUSER,
    ID_TB_WISHLIST,
    ID_TB_REENTER,
    ID_TB_STOP,
    ID_SEARCH_FIELD,
    ID_SEARCH_BTN,
    ID_SEARCH_TARGET,
    ID_FILTER_FIELD,
    ID_FILTER_CLEAR,
    ID_FILTER_SAVE,
    ID_FILTER_DEFAULT,
    ID_CHAT_FIELD,
    ID_CHAT_SEND,
    ID_ROOM_FIELD,
    ID_ROOM_JOIN,
    ID_OPT_USER,
    ID_OPT_PASS,
    ID_OPT_SERVER,
    ID_OPT_LOGOUT,
    ID_LOGIN_USER,
    ID_LOGIN_PASS,
    ID_LOGIN_SERVER,
    ID_LOGIN_BTN,
    ID_BROWSE_FIELD,
    ID_BROWSE_BTN,
    ID_ROW_BASE = 10000,
    ID_ROOM_BASE = 20000,
};

bool ci_contains(const char *hay, const char *needle) noexcept
{
    if (!needle[0])
        return true;
    for (const char *h = hay; *h; ++h)
    {
        const char *a = h;
        const char *b = needle;
        while (*a && *b)
        {
            char ca = *a, cb = *b;
            if (ca >= 'A' && ca <= 'Z')
                ca = static_cast<char>(ca + 32);
            if (cb >= 'A' && cb <= 'Z')
                cb = static_cast<char>(cb + 32);
            if (ca != cb)
                break;
            ++a;
            ++b;
        }
        if (!*b)
            return true;
    }
    return false;
}

void human_size(std::uint64_t bytes, char *out, int cap) noexcept
{
    const char *u[] = {"B", "KB", "MB", "GB"};
    double v = static_cast<double>(bytes);
    int i = 0;
    while (v >= 1024.0 && i < 3)
    {
        v /= 1024.0;
        ++i;
    }
    std::snprintf(out, cap, "%.1f %s", v, u[i]);
}

SlskClient *g_sort_client = nullptr;
bool g_sort_fastest = false;
bool g_sort_avail = false;

int result_cmp(const void *a, const void *b) noexcept
{
    int ia = *static_cast<const int *>(a);
    int ib = *static_cast<const int *>(b);
    auto &ra = g_sort_client->results()[ia];
    auto &rb = g_sort_client->results()[ib];
    if (g_sort_avail && ra.slot_free != rb.slot_free)
        return rb.slot_free - ra.slot_free; // free slots first
    if (g_sort_fastest && ra.speed != rb.speed)
        return ra.speed < rb.speed ? 1 : -1; // fastest first
    return 0;
}
} // namespace

Ui::Ui(SlskClient &client) noexcept : client_(client)
{
    focus_id_ = ID_LOGIN_USER;
}

void Ui::add_item(int id, const Rect &r, int kind) noexcept
{
    FocusItem &it = items_.push_blank();
    it.id = id;
    it.rect = r;
    it.kind = kind;
}

FocusItem *Ui::find(int id) noexcept
{
    for (std::size_t i = 0; i < items_.size(); ++i)
        if (items_[i].id == id)
            return &items_[i];
    return nullptr;
}

void Ui::navigate(int dir) noexcept
{
    FocusItem *cur = find(focus_id_);
    if (!cur)
    {
        if (items_.size())
            focus_id_ = items_[0].id;
        return;
    }
    int cx = cur->rect.x + cur->rect.w / 2;
    int cy = cur->rect.y + cur->rect.h / 2;
    long best = 0x7fffffff;
    int best_id = -1;
    for (std::size_t i = 0; i < items_.size(); ++i)
    {
        if (items_[i].id == focus_id_)
            continue;
        int ix = items_[i].rect.x + items_[i].rect.w / 2;
        int iy = items_[i].rect.y + items_[i].rect.h / 2;
        int dx = ix - cx;
        int dy = iy - cy;
        bool ok = false;
        long primary = 0, cross = 0;
        if (dir == 0)
        {
            ok = dy < -4;
            primary = -dy;
            cross = dx < 0 ? -dx : dx;
        }
        else if (dir == 1)
        {
            ok = dy > 4;
            primary = dy;
            cross = dx < 0 ? -dx : dx;
        }
        else if (dir == 2)
        {
            ok = dx < -4;
            primary = -dx;
            cross = dy < 0 ? -dy : dy;
        }
        else
        {
            ok = dx > 4;
            primary = dx;
            cross = dy < 0 ? -dy : dy;
        }
        if (!ok)
            continue;
        long score = primary + cross * 3;
        if (score < best)
        {
            best = score;
            best_id = items_[i].id;
        }
    }
    if (best_id >= 0)
        focus_id_ = best_id;
}

void Ui::edit_field(int id, const char *title, char *buf, int cap, bool password) noexcept
{
    editing_id_ = id;
    keyboard_.open(title, buf, cap - 1, password);
}

void Ui::apply_keyboard_result() noexcept
{
    const char *t = keyboard_.text();
    switch (editing_id_)
    {
    case ID_SEARCH_FIELD:
        copy_str(search_query_, sizeof(search_query_), t);
        break;
    case ID_FILTER_FIELD:
        copy_str(filter_, sizeof(filter_), t);
        break;
    case ID_CHAT_FIELD:
        copy_str(chat_input_, sizeof(chat_input_), t);
        break;
    case ID_ROOM_FIELD:
        copy_str(room_input_, sizeof(room_input_), t);
        break;
    case ID_LOGIN_USER:
    case ID_OPT_USER:
        copy_str(login_user_, sizeof(login_user_), t);
        break;
    case ID_LOGIN_PASS:
    case ID_OPT_PASS:
        copy_str(login_pass_, sizeof(login_pass_), t);
        break;
    case ID_LOGIN_SERVER:
    case ID_OPT_SERVER:
        copy_str(login_server_, sizeof(login_server_), t);
        break;
    case ID_BROWSE_FIELD:
        copy_str(room_input_, sizeof(room_input_), t); // reuse buffer
        break;
    default:
        break;
    }
    editing_id_ = 0;
}

void Ui::activate(int id) noexcept
{
    if (id >= ID_ROW_BASE && id < ID_ROOM_BASE)
    {
        int rowi = id - ID_ROW_BASE;
        if (rowi < static_cast<int>(order_.size()))
            client_.download(client_.results()[order_[rowi]]);
        return;
    }
    if (id >= ID_ROOM_BASE)
    {
        int ri = id - ID_ROOM_BASE;
        if (ri < static_cast<int>(client_.room_list().size()))
            client_.join_room(client_.room_list()[ri].name);
        return;
    }
    switch (id)
    {
    case ID_TB_AVAIL:
        order_available_ = !order_available_;
        break;
    case ID_TB_FASTEST:
        order_fastest_ = !order_fastest_;
        break;
    case ID_TB_EXPFOLD:
        expand_folders_ = !expand_folders_;
        break;
    case ID_TB_EXPUSER:
        expand_users_ = !expand_users_;
        break;
    case ID_TB_WISHLIST:
        break;
    case ID_TB_REENTER:
    case ID_SEARCH_BTN:
        if (search_query_[0])
        {
            client_.search(search_query_);
            active_search_tab_ = static_cast<int>(client_.search_tabs().size()) - 1;
            result_sel_ = 0;
            result_scroll_ = 0;
        }
        break;
    case ID_TB_STOP:
        break;
    case ID_SEARCH_FIELD:
        edit_field(ID_SEARCH_FIELD, "Search", search_query_, sizeof(search_query_), false);
        break;
    case ID_SEARCH_TARGET:
        search_target_ = (search_target_ + 1) % 3;
        break;
    case ID_FILTER_FIELD:
        edit_field(ID_FILTER_FIELD, "Filter", filter_, sizeof(filter_), false);
        break;
    case ID_FILTER_CLEAR:
        filter_[0] = '\0';
        break;
    case ID_FILTER_SAVE:
        break;
    case ID_FILTER_DEFAULT:
        default_filter_ = !default_filter_;
        break;
    case ID_CHAT_FIELD:
        edit_field(ID_CHAT_FIELD, "Message", chat_input_, sizeof(chat_input_), false);
        break;
    case ID_CHAT_SEND:
        if (chat_input_[0] && client_.active_room()[0])
        {
            client_.say_room(client_.active_room(), chat_input_);
            chat_input_[0] = '\0';
        }
        break;
    case ID_ROOM_FIELD:
        edit_field(ID_ROOM_FIELD, "Room name", room_input_, sizeof(room_input_), false);
        break;
    case ID_ROOM_JOIN:
        if (room_input_[0])
            client_.join_room(room_input_);
        break;
    case ID_BROWSE_FIELD:
        edit_field(ID_BROWSE_FIELD, "Username", room_input_, sizeof(room_input_), false);
        break;
    case ID_BROWSE_BTN:
        if (room_input_[0])
            client_.browse(room_input_);
        break;
    case ID_OPT_USER:
    case ID_LOGIN_USER:
        edit_field(ID_LOGIN_USER, "Username", login_user_, sizeof(login_user_), false);
        break;
    case ID_OPT_PASS:
    case ID_LOGIN_PASS:
        edit_field(ID_LOGIN_PASS, "Password", login_pass_, sizeof(login_pass_), true);
        break;
    case ID_OPT_SERVER:
    case ID_LOGIN_SERVER:
        edit_field(ID_LOGIN_SERVER, "Server (host or IP, blank=default)", login_server_,
                   sizeof(login_server_), false);
        break;
    case ID_LOGIN_BTN:
        if (login_user_[0])
            client_.login(login_user_, login_pass_, login_server_, 0);
        break;
    case ID_OPT_LOGOUT:
        client_.logout();
        logged_in_ = false;
        focus_id_ = ID_LOGIN_USER;
        break;
    default:
        break;
    }
}

void Ui::handle_global(const PadState &pad) noexcept
{
    std::uint32_t p = pad.pressed;
    if (logged_in_)
    {
        if (p & kPadR1)
            tab_ = (tab_ + 1) % 7;
        if (p & kPadL1)
            tab_ = (tab_ + 6) % 7;
    }
    if (p & kPadUp)
        navigate(0);
    if (p & kPadDown)
        navigate(1);
    if (p & kPadLeft)
        navigate(2);
    if (p & kPadRight)
        navigate(3);
    if (p & (kPadCross | kPadTriangle))
        activate(focus_id_);
    // In the Search tab, L2/R2 switch between open search tabs.
    if (logged_in_ && tab_ == 3)
    {
        int n = static_cast<int>(client_.search_tabs().size());
        if (n > 0)
        {
            if (p & kPadR2)
                active_search_tab_ = (active_search_tab_ + 1) % n;
            if (p & kPadL2)
                active_search_tab_ = (active_search_tab_ + n - 1) % n;
        }
    }
}

// ---- helpers ----
void Ui::draw_button(Draw &d, int id, const Rect &r, const char *label, bool primary) noexcept
{
    bool f = is_focus(id);
    std::uint32_t bg = primary ? col::accent : col::button;
    if (f)
        bg = col::button_hi;
    d.fill(r, bg);
    d.frame(r, f ? col::sel : col::border);
    std::uint32_t tc = (primary && !f) ? col::pane : col::text;
    int tw = Draw::text_width(label, 1);
    d.text(r.x + (r.w - tw) / 2, r.y + (r.h - 16) / 2, label, tc, 1);
    add_item(id, r, FK_BUTTON);
}

void Ui::draw_field(Draw &d, int id, const Rect &r, const char *text, const char *placeholder,
                    bool password) noexcept
{
    bool f = is_focus(id);
    d.fill(r, col::field);
    d.frame(r, f ? col::sel : col::border);
    char shown[256];
    if (password && text[0])
    {
        int n = static_cast<int>(std::strlen(text));
        if (n > 255)
            n = 255;
        for (int i = 0; i < n; ++i)
            shown[i] = '*';
        shown[n] = '\0';
        d.text(r.x + 7, r.y + (r.h - 16) / 2, shown, col::text, 1);
    }
    else if (text[0])
        d.text(r.x + 7, r.y + (r.h - 16) / 2, text, col::text, 1);
    else
        d.text(r.x + 7, r.y + (r.h - 16) / 2, placeholder, col::text_dim, 1);
    add_item(id, r, FK_FIELD);
}

void Ui::draw_toggle(Draw &d, int id, const Rect &r, const char *label, bool on) noexcept
{
    bool f = is_focus(id);
    d.fill(r, f ? col::button_hi : col::toolbar);
    if (f)
        d.frame(r, col::sel);
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%s [%s]", label, on ? "on" : "off");
    d.text(r.x + 8, r.y + (r.h - 16) / 2, buf, on ? col::text : col::text_dim, 1);
    add_item(id, r, FK_TOGGLE);
}

// ---- login ----
void Ui::draw_login(Draw &d) noexcept
{
    begin_items();
    d.clear(col::window);
    // Banner.
    d.fill(0, 0, kScreenW, 180, col::accent);
    d.text(90, 40, "Seeker", col::pane, 6);
    d.text(92, 148, "Soulseek for PlayStation 5", rgb(0xcf, 0xdd, 0xf2), 1);
    d.text(kScreenW - 360, 148, "beta - connect with your account", rgb(0xcf, 0xdd, 0xf2), 1);

    int cx = kScreenW / 2 - 320;
    int w = 640;
    int y = 280;
    d.text(cx, y - 40, "Log in to the Soulseek network", col::text, 2);

    d.text(cx, y + 6, "Username", col::text, 1);
    draw_field(d, ID_LOGIN_USER, Rect{cx, y + 28, w, 40}, login_user_, "your Soulseek username",
               false);
    y += 90;
    d.text(cx, y + 6, "Password", col::text, 1);
    draw_field(d, ID_LOGIN_PASS, Rect{cx, y + 28, w, 40}, login_pass_, "your Soulseek password",
               true);
    y += 90;
    d.text(cx, y + 6, "Server (optional)", col::text, 1);
    draw_field(d, ID_LOGIN_SERVER, Rect{cx, y + 28, w, 40}, login_server_,
               "blank = server.slsknet.org:2242", false);
    y += 100;
    draw_button(d, ID_LOGIN_BTN, Rect{cx, y, 200, 44}, "Log In", true);

    d.text(cx, y + 70, client_.status(), col::text_dim, 1);
    d.text(cx, y + 96, "No account yet? Create one in the Soulseek desktop client first.",
           col::text_dim, 1);

    d.text(90, kScreenH - 60,
           "D-pad: move   Cross: select / edit   Triangle: edit field   Keyboard: on-screen",
           col::text_dim, 1);
    d.text(90, kScreenH - 36,
           "Credentials are sent only to the Soulseek server. Please support the network at slsknet.org.",
           col::text_dim, 1);
    if (!find(focus_id_))
        focus_id_ = ID_LOGIN_USER;
}

// ---- toolbar ----
void Ui::draw_toolbar(Draw &d) noexcept
{
    d.fill(0, 0, kScreenW, 34, col::toolbar);
    d.hline(0, 34, kScreenW, col::border);

    // Away status chip (orange), display only.
    d.fill(8, 5, 70, 24, rgb(0xf0, 0x9a, 0x2a));
    d.frame(Rect{8, 5, 70, 24}, rgb(0xc8, 0x78, 0x10));
    d.text(20, 11, "Away", col::text, 1);

    int x = 92;
    auto tgl = [&](int id, const char *label, bool on, int w) {
        draw_toggle(d, id, Rect{x, 5, w, 24}, label, on);
        x += w + 6;
    };
    tgl(ID_TB_AVAIL, "Order by Available", order_available_, 190);
    // Fastest acts as a toggle too.
    draw_toggle(d, ID_TB_FASTEST, Rect{x, 5, 170, 24}, "Order by Fastest", order_fastest_);
    x += 176;
    tgl(ID_TB_EXPFOLD, "Expand Folders", expand_folders_, 160);
    tgl(ID_TB_EXPUSER, "Expand Users", expand_users_, 150);
    draw_button(d, ID_TB_WISHLIST, Rect{x, 5, 130, 24}, "Add to Wishlist", false);
    x += 136;
    draw_button(d, ID_TB_REENTER, Rect{x, 5, 130, 24}, "Re-enter Search", false);
    x += 136;
    draw_button(d, ID_TB_STOP, Rect{x, 5, 110, 24}, "Stop Search", false);

    d.text(kScreenW - 160, 11, "Support Soulseek", col::link, 1);
}

// ---- tab bar ----
void Ui::draw_tabbar(Draw &d) noexcept
{
    int y = 42;
    d.fill(0, y, kScreenW, 28, col::window);
    int x = 10;
    for (int i = 0; i < 7; ++i)
    {
        char label[32];
        if (i == 0)
            std::snprintf(label, sizeof(label), "Transfers [%d]",
                          static_cast<int>(client_.transfers().size()));
        else
            copy_str(label, sizeof(label), kTabs[i]);
        int w = Draw::text_width(label, 1) + 26;
        bool active = (tab_ == i);
        d.fill(x, y + 2, w, 26, active ? col::tab_active : col::tab_inactive);
        d.hline(x, y + 2, w, col::border);
        d.vline(x, y + 2, 26, col::border);
        d.vline(x + w - 1, y + 2, 26, col::border);
        if (active)
            d.fill(x + 1, y + 2, w - 2, 3, col::accent);
        d.text(x + 13, y + 9, label, active ? col::text : col::text_dim, 1);
        x += w + 3;
    }
    d.hline(0, y + 28, kScreenW, col::border);
}

// ---- search tab (primary view) ----
void Ui::sort_results() noexcept
{
    order_.clear();
    if (client_.search_tabs().empty())
        return;
    if (active_search_tab_ >= static_cast<int>(client_.search_tabs().size()))
        active_search_tab_ = 0;
    std::uint32_t token = client_.search_tabs()[active_search_tab_].token;
    auto &res = client_.results();
    for (std::size_t i = 0; i < res.size(); ++i)
    {
        if (res[i].token != token)
            continue;
        if (filter_[0] && !ci_contains(res[i].path, filter_))
            continue;
        order_.push_back(static_cast<int>(i));
    }
    if (order_available_ || order_fastest_)
    {
        g_sort_client = &client_;
        g_sort_avail = order_available_;
        g_sort_fastest = order_fastest_;
        if (order_.size() > 1)
            std::qsort(order_.data(), order_.size(), sizeof(int), result_cmp);
    }
}

void Ui::draw_search(Draw &d, const Rect &area) noexcept
{
    // Sub-tab strip.
    int y = area.y;
    const char *subs[3] = {"Manual Searches", "Wish List Searches", "Received Searches"};
    int sx = area.x;
    for (int i = 0; i < 3; ++i)
    {
        int w = Draw::text_width(subs[i], 1) + 24;
        bool on = (i == 0);
        d.fill(sx, y, w, 24, on ? col::tab_active : col::tab_inactive);
        d.frame(Rect{sx, y, w, 24}, col::border);
        d.text(sx + 12, y + 5, subs[i], on ? col::text : col::text_dim, 1);
        sx += w + 2;
    }
    y += 32;

    // Search bar.
    draw_field(d, ID_SEARCH_FIELD, Rect{area.x, y, area.w - 340, 30}, search_query_,
               "type a search and press Search", false);
    draw_button(d, ID_SEARCH_BTN, Rect{area.x + area.w - 300, y, 90, 30}, "Search", false);
    char tgt[40];
    const char *tnames[3] = {"All", "Rooms", "Buddies"};
    std::snprintf(tgt, sizeof(tgt), "Target: %s", tnames[search_target_]);
    draw_button(d, ID_SEARCH_TARGET, Rect{area.x + area.w - 200, y, 200, 30}, tgt, false);
    y += 38;

    // Open-search tabs.
    auto &tabs = client_.search_tabs();
    int tx = area.x;
    for (std::size_t i = 0; i < tabs.size(); ++i)
    {
        char lbl[160];
        std::snprintf(lbl, sizeof(lbl), "%s (%u)", tabs[i].query, tabs[i].result_count);
        int w = Draw::text_width(lbl, 1) + 28;
        bool on = (static_cast<int>(i) == active_search_tab_);
        d.fill(tx, y, w, 24, on ? col::tab_active : col::tab_inactive);
        d.frame(Rect{tx, y, w, 24}, col::border);
        d.text(tx + 8, y + 5, lbl, on ? col::text : col::text_dim, 1);
        d.text(tx + w - 16, y + 5, "x", col::text_dim, 1);
        tx += w + 3;
        if (tx > area.x + area.w - 160)
            break;
    }
    y += 30;

    // Results table.
    Rect table{area.x, y, area.w, area.y + area.h - y - 44};
    d.fill(table, col::pane);
    d.frame(table, col::border);

    // Column header.
    struct Col
    {
        const char *name;
        int x;
        int w;
    };
    int bx = table.x;
    Col cols[] = {{"User", bx + 6, 150},     {"Free", bx + 160, 44}, {"K/s", bx + 208, 54},
                  {"Folder", bx + 266, 360}, {"File", bx + 630, 560}, {"Size", bx + 1194, 90},
                  {"Attributes", bx + 1290, 200}};
    int ncol = 7;
    d.fill(table.x, table.y, table.w, 22, col::header);
    d.hline(table.x, table.y + 22, table.w, col::border);
    for (int i = 0; i < ncol; ++i)
    {
        d.text(cols[i].x, table.y + 4, cols[i].name, col::text, 1);
        if (i)
            d.vline(cols[i].x - 6, table.y, 22, col::border_lt);
    }

    sort_results();

    int row_h = 20;
    int rows_visible = (table.h - 26) / row_h;
    if (result_sel_ >= static_cast<int>(order_.size()))
        result_sel_ = order_.empty() ? 0 : static_cast<int>(order_.size()) - 1;
    if (result_sel_ < result_scroll_)
        result_scroll_ = result_sel_;
    if (result_sel_ >= result_scroll_ + rows_visible)
        result_scroll_ = result_sel_ - rows_visible + 1;

    Rect clip{table.x + 1, table.y + 23, table.w - 2, table.h - 24};
    d.set_clip(clip);
    for (int vis = 0; vis < rows_visible; ++vis)
    {
        int ri = result_scroll_ + vis;
        if (ri >= static_cast<int>(order_.size()))
            break;
        const SearchResult &r = client_.results()[order_[ri]];
        int ry = table.y + 23 + vis * row_h;
        int rowid = ID_ROW_BASE + ri;
        bool f = is_focus(rowid);
        if (f)
            d.fill(table.x + 1, ry, table.w - 2, row_h, col::sel_soft);
        else if (ri & 1)
            d.fill(table.x + 1, ry, table.w - 2, row_h, col::row_alt);

        // Split folder / file from the Windows-style path.
        const char *base = r.path;
        for (const char *p = r.path; *p; ++p)
            if (*p == '\\' || *p == '/')
                base = p + 1;
        char folder[380];
        int flen = static_cast<int>(base - r.path);
        if (flen > 0)
        {
            int cpy = flen < 379 ? flen : 379;
            std::memcpy(folder, r.path, cpy);
            folder[cpy] = '\0';
        }
        else
            folder[0] = '\0';

        char sizebuf[24];
        human_size(r.size, sizebuf, sizeof(sizebuf));
        char attr[64];
        if (r.bitrate)
            std::snprintf(attr, sizeof(attr), "%u kbps%s", r.bitrate,
                          r.duration ? "" : "");
        else
            attr[0] = '\0';

        std::uint32_t tc = col::text;
        d.text(cols[0].x, ry + 3, r.user, tc, 1);
        d.text(cols[1].x, ry + 3, r.slot_free ? "yes" : "no", r.slot_free ? col::ok : col::warn, 1);
        char kbs[16];
        std::snprintf(kbs, sizeof(kbs), "%u", r.speed / 1024);
        d.text(cols[2].x, ry + 3, kbs, tc, 1);
        d.set_clip(Rect{cols[3].x, ry, cols[3].w, row_h});
        d.text(cols[3].x, ry + 3, folder, col::text_dim, 1);
        d.set_clip(Rect{cols[4].x, ry, cols[4].w, row_h});
        d.text(cols[4].x, ry + 3, base, tc, 1);
        d.set_clip(clip);
        d.text(cols[5].x, ry + 3, sizebuf, tc, 1);
        d.text(cols[6].x, ry + 3, attr, col::text_dim, 1);

        add_item(rowid, Rect{table.x, ry, table.w, row_h}, FK_ROW);
    }
    d.reset_clip();

    if (order_.empty())
        d.text(table.x + 14, table.y + 34,
               client_.server_state() == Server::Online
                   ? "No results yet. Type a search above and press Search."
                   : "Connect first (Options tab), then search.",
               col::text_dim, 1);

    // Keep selection synced to focus for row navigation.
    if (focus_id_ >= ID_ROW_BASE && focus_id_ < ID_ROOM_BASE)
        result_sel_ = focus_id_ - ID_ROW_BASE;

    // Bottom filter bar.
    int fy = table.y + table.h + 8;
    draw_button(d, ID_FILTER_SAVE, Rect{area.x, fy, 90, 28}, "Filter Help", false);
    draw_field(d, ID_FILTER_FIELD, Rect{area.x + 100, fy, area.w - 420, 28}, filter_,
               "filter results (text in path)", false);
    draw_button(d, ID_FILTER_CLEAR, Rect{area.x + area.w - 350, fy, 80, 28}, "Clear", false);
    draw_button(d, ID_FILTER_SAVE, Rect{area.x + area.w - 262, fy, 100, 28}, "Save Filter", false);
    // Default filter checkbox.
    Rect cb{area.x + area.w - 150, fy + 5, 18, 18};
    d.fill(cb, col::field);
    d.frame(cb, is_focus(ID_FILTER_DEFAULT) ? col::sel : col::border);
    if (default_filter_)
    {
        d.text(cb.x + 3, cb.y + 1, "x", col::text, 1);
    }
    d.text(cb.x + 24, fy + 7, "Default Filter", col::text, 1);
    add_item(ID_FILTER_DEFAULT, Rect{cb.x, cb.y, 130, 18}, FK_CHECK);
}

void Ui::draw_transfers(Draw &d, const Rect &area) noexcept
{
    d.fill(area, col::pane);
    d.frame(area, col::border);
    const char *hdr[] = {"User", "File", "Status", "Progress", "Size", "Speed"};
    int xs[] = {area.x + 8, area.x + 200, area.x + 760, area.x + 900, area.x + 1200, area.x + 1320};
    d.fill(area.x, area.y, area.w, 22, col::header);
    d.hline(area.x, area.y + 22, area.w, col::border);
    for (int i = 0; i < 6; ++i)
        d.text(xs[i], area.y + 4, hdr[i], col::text, 1);

    auto &xf = client_.transfers();
    const char *states[] = {"Queued", "Connecting", "Requesting", "Transferring", "Finished",
                            "Failed"};
    for (std::size_t i = 0; i < xf.size(); ++i)
    {
        int ry = area.y + 24 + static_cast<int>(i) * 22;
        if (ry > area.y + area.h - 20)
            break;
        if (i & 1)
            d.fill(area.x + 1, ry, area.w - 2, 22, col::row_alt);
        const Transfer &t = xf[i];
        const char *base = t.path;
        for (const char *p = t.path; *p; ++p)
            if (*p == '\\' || *p == '/')
                base = p + 1;
        d.text(xs[0], ry + 3, t.user, col::text, 1);
        d.set_clip(Rect{xs[1], ry, 540, 22});
        d.text(xs[1], ry + 3, base, col::text, 1);
        d.reset_clip();
        std::uint32_t sc = t.state == Xfer::Finished ? col::ok
                            : t.state == Xfer::Failed  ? col::warn
                                                       : col::text;
        d.text(xs[2], ry + 3, states[static_cast<int>(t.state)], sc, 1);
        // Progress bar.
        Rect pb{xs[3], ry + 4, 260, 14};
        d.fill(pb, col::field);
        d.frame(pb, col::border);
        if (t.size)
        {
            int w = static_cast<int>(static_cast<double>(t.done) / static_cast<double>(t.size) *
                                     (pb.w - 2));
            if (w > 0)
                d.fill(pb.x + 1, pb.y + 1, w, pb.h - 2, col::accent);
        }
        char sz[24];
        human_size(t.size, sz, sizeof(sz));
        d.text(xs[4], ry + 3, sz, col::text, 1);
        char sp[24];
        std::snprintf(sp, sizeof(sp), "%u KB/s", t.speed_bps / 1024);
        d.text(xs[5], ry + 3, sp, col::text_dim, 1);
    }
    if (xf.empty())
        d.text(area.x + 14, area.y + 34, "No transfers. Download a file from the Search tab.",
               col::text_dim, 1);
}

void Ui::draw_rooms(Draw &d, const Rect &area) noexcept
{
    int listw = 360;
    Rect list{area.x, area.y, listw, area.h - 44};
    d.fill(list, col::pane);
    d.frame(list, col::border);
    d.fill(list.x, list.y, list.w, 22, col::header);
    d.text(list.x + 8, list.y + 4, "Rooms", col::text, 1);
    d.text(list.x + 200, list.y + 4, "Users", col::text, 1);

    auto &rooms = client_.room_list();
    int rh = 20;
    int vis = (list.h - 24) / rh;
    for (int i = 0; i < vis && i < static_cast<int>(rooms.size()); ++i)
    {
        int ry = list.y + 24 + i * rh;
        int id = ID_ROOM_BASE + i;
        bool f = is_focus(id);
        if (f)
            d.fill(list.x + 1, ry, list.w - 2, rh, col::sel_soft);
        d.text(list.x + 8, ry + 3, rooms[i].name, col::text, 1);
        char uc[16];
        std::snprintf(uc, sizeof(uc), "%u", rooms[i].users);
        d.text(list.x + 200, ry + 3, uc, col::text_dim, 1);
        add_item(id, Rect{list.x, ry, list.w, rh}, FK_ROW);
    }

    // Join field.
    int fy = area.y + area.h - 36;
    draw_field(d, ID_ROOM_FIELD, Rect{area.x, fy, 240, 28}, room_input_, "room name", false);
    draw_button(d, ID_ROOM_JOIN, Rect{area.x + 248, fy, 90, 28}, "Join", false);

    // Active room chat on the right.
    Rect chat{area.x + listw + 12, area.y, area.w - listw - 12, area.h};
    draw_chat(d, chat);
}

void Ui::draw_chat(Draw &d, const Rect &area) noexcept
{
    Rect log{area.x, area.y, area.w, area.h - 40};
    d.fill(log, col::pane);
    d.frame(log, col::border);
    char title[64];
    std::snprintf(title, sizeof(title), "Room: %s",
                  client_.active_room()[0] ? client_.active_room() : "(none joined)");
    d.fill(log.x, log.y, log.w, 22, col::header);
    d.text(log.x + 8, log.y + 4, title, col::text, 1);

    int lh = 18;
    int vis = (log.h - 28) / lh;
    int total = client_.chat_count();
    int start = total > vis ? total - vis : 0;
    d.set_clip(Rect{log.x + 1, log.y + 24, log.w - 2, log.h - 26});
    for (int i = start; i < total; ++i)
    {
        const ChatLine &c = client_.chat_line(i);
        int ry = log.y + 26 + (i - start) * lh;
        char line[360];
        if (std::strcmp(c.user, "*") == 0)
            std::snprintf(line, sizeof(line), "-- %s", c.text);
        else
            std::snprintf(line, sizeof(line), "<%s> %s", c.user, c.text);
        std::uint32_t tc = std::strcmp(c.user, "*") == 0 ? col::text_dim : col::text;
        d.text(log.x + 8, ry, line, tc, 1);
    }
    d.reset_clip();

    int fy = area.y + area.h - 34;
    draw_field(d, ID_CHAT_FIELD, Rect{area.x, fy, area.w - 100, 28}, chat_input_,
               "type a message", false);
    draw_button(d, ID_CHAT_SEND, Rect{area.x + area.w - 90, fy, 90, 28}, "Send", false);
}

void Ui::draw_browse(Draw &d, const Rect &area) noexcept
{
    d.fill(area, col::pane);
    d.frame(area, col::border);
    d.text(area.x + 12, area.y + 12, "Browse a user's shared files", col::text, 2);
    draw_field(d, ID_BROWSE_FIELD, Rect{area.x + 12, area.y + 48, 320, 30}, room_input_,
               "username", false);
    draw_button(d, ID_BROWSE_BTN, Rect{area.x + 344, area.y + 48, 120, 30}, "Browse", false);
    d.text(area.x + 12, area.y + 96,
           "Browsing sends a request to the user; the summary appears in the Chat log.",
           col::text_dim, 1);
}

void Ui::draw_users(Draw &d, const Rect &area) noexcept
{
    d.fill(area, col::pane);
    d.frame(area, col::border);
    d.text(area.x + 12, area.y + 12, "Users", col::text, 2);
    char line[160];
    std::snprintf(line, sizeof(line), "Logged in as: %s",
                  client_.username()[0] ? client_.username() : "(not logged in)");
    d.text(area.x + 12, area.y + 48, line, col::text, 1);
    d.text(area.x + 12, area.y + 74, client_.status(), col::text_dim, 1);
    d.set_clip(Rect{area.x + 12, area.y + 110, area.w - 24, area.h - 120});
    d.text(area.x + 12, area.y + 110, "Server message of the day:", col::text, 1);
    // Wrap MOTD crudely.
    const char *m = client_.motd();
    int col0 = area.x + 12;
    int x = col0, y = area.y + 134;
    char word[80];
    int wi = 0;
    for (const char *p = m;; ++p)
    {
        if (*p == ' ' || *p == '\n' || *p == '\0')
        {
            word[wi] = '\0';
            int ww = Draw::text_width(word, 1);
            if (x + ww > area.x + area.w - 20 || *p == '\n')
            {
                x = col0;
                y += 18;
            }
            d.text(x, y, word, col::text_dim, 1);
            x += ww + 8;
            wi = 0;
            if (*p == '\0' || y > area.y + area.h - 20)
                break;
        }
        else if (wi < 79)
            word[wi++] = *p;
    }
    d.reset_clip();
}

void Ui::draw_options(Draw &d, const Rect &area) noexcept
{
    d.fill(area, col::pane);
    d.frame(area, col::border);
    d.text(area.x + 16, area.y + 16, "Account & Connection", col::text, 2);

    int cx = area.x + 16;
    int y = area.y + 60;
    int w = 560;
    d.text(cx, y, "Username", col::text, 1);
    draw_field(d, ID_OPT_USER, Rect{cx + 150, y - 6, w, 32}, login_user_, "username", false);
    y += 46;
    d.text(cx, y, "Password", col::text, 1);
    draw_field(d, ID_OPT_PASS, Rect{cx + 150, y - 6, w, 32}, login_pass_, "password", true);
    y += 46;
    d.text(cx, y, "Server", col::text, 1);
    draw_field(d, ID_OPT_SERVER, Rect{cx + 150, y - 6, w, 32}, login_server_,
               "blank = server.slsknet.org:2242", false);
    y += 56;
    draw_button(d, ID_LOGIN_BTN, Rect{cx + 150, y, 160, 38}, "Connect", true);
    draw_button(d, ID_OPT_LOGOUT, Rect{cx + 324, y, 160, 38}, "Disconnect", false);
    y += 60;
    char line[200];
    std::snprintf(line, sizeof(line), "Status: %s", client_.status());
    d.text(cx, y, line, col::text_dim, 1);
    char pl[200];
    std::snprintf(pl, sizeof(pl), "Listening port: %u    Downloads save to %s",
                  client_.wait_port(), download_dir());
    d.text(cx, y + 24, pl, col::text_dim, 1);
}

void Ui::draw_statusbar(Draw &d) noexcept
{
    int y = kScreenH - 24;
    d.fill(0, y, kScreenW, 24, col::toolbar);
    d.hline(0, y, kScreenW, col::border);
    const char *st = "Offline";
    std::uint32_t c = col::text_dim;
    switch (client_.server_state())
    {
    case Server::Online:
        st = "Online";
        c = col::ok;
        break;
    case Server::Connecting:
    case Server::Resolving:
    case Server::LoggingIn:
        st = "Connecting...";
        c = col::accent;
        break;
    case Server::Failed:
        st = "Error";
        c = col::warn;
        break;
    default:
        break;
    }
    d.fill(8, y + 5, 12, 12, c);
    d.text(26, y + 4, st, col::text, 1);
    d.text(140, y + 4, client_.status(), col::text_dim, 1);
    d.text(kScreenW - 470, y + 4,
           "L1/R1: tabs   D-pad: move   Cross: select   Triangle: edit",
           col::text_dim, 1);
}

void Ui::draw_main(Draw &d) noexcept
{
    begin_items();
    d.clear(col::window);
    draw_toolbar(d);
    draw_tabbar(d);

    Rect area{12, 86, kScreenW - 24, kScreenH - 86 - 30};
    switch (tab_)
    {
    case 0:
        draw_transfers(d, area);
        break;
    case 1:
        draw_rooms(d, area);
        break;
    case 2:
        draw_chat(d, area);
        break;
    case 3:
        draw_search(d, area);
        break;
    case 4:
        draw_users(d, area);
        break;
    case 5:
        draw_browse(d, area);
        break;
    case 6:
        draw_options(d, area);
        break;
    default:
        break;
    }
    draw_statusbar(d);

    if (!find(focus_id_) && items_.size())
        focus_id_ = items_[0].id;
}

void Ui::frame(const PadState &pad) noexcept
{
    if (client_.server_state() == Server::Online && !logged_in_)
    {
        logged_in_ = true;
        tab_ = 3;
        focus_id_ = ID_SEARCH_FIELD;
    }

    if (keyboard_.is_open())
    {
        keyboard_.handle(pad);
        bool confirmed = false;
        if (keyboard_.consume_done(confirmed))
        {
            if (confirmed)
                apply_keyboard_result();
            editing_id_ = 0;
        }
    }
    else
    {
        handle_global(pad);
    }

    Draw d;
    if (!logged_in_)
        draw_login(d);
    else
        draw_main(d);

    if (keyboard_.is_open())
        keyboard_.draw(d);
}

} // namespace seeker
