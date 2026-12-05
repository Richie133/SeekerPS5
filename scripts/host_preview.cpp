// SeekerPS5 - host-only UI preview harness (not part of the PS5 build).
// Renders the interface to PPM files so the layout can be inspected off-device.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "platform.hpp"
#include "slsk.hpp"
#include "ui.hpp"

namespace seeker
{
// Host stand-ins for the platform layer.
static std::uint32_t g_fb[kScreenW * kScreenH];
std::uint32_t *back_buffer() noexcept
{
    return g_fb;
}
bool platform_init() noexcept
{
    return true;
}
void platform_present() noexcept
{
}
void pad_poll(PadState &s) noexcept
{
    s = PadState{};
}
std::uint64_t now_ms() noexcept
{
    return 0;
}
void sleep_ms(std::uint32_t) noexcept
{
}
void notify(std::string_view) noexcept
{
}
const char *data_dir() noexcept
{
    return "/data/Seeker";
}
const char *download_dir() noexcept
{
    return "/data/Seeker/Downloads";
}
void log_line(const char *, ...) noexcept
{
}
} // namespace seeker

static void save_ppm(const char *name)
{
    FILE *f = std::fopen(name, "wb");
    std::fprintf(f, "P6\n%d %d\n255\n", seeker::kScreenW, seeker::kScreenH);
    for (int i = 0; i < seeker::kScreenW * seeker::kScreenH; ++i)
    {
        std::uint32_t p = seeker::g_fb[i]; // 0xAABBGGRR (R,G,B,A in memory)
        unsigned char rgb[3] = {static_cast<unsigned char>(p & 0xff),
                                static_cast<unsigned char>((p >> 8) & 0xff),
                                static_cast<unsigned char>((p >> 16) & 0xff)};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
}

int main()
{
    using namespace seeker;
    PadState pad{};

    // 1) Login screen.
    {
        SlskClient c;
        Ui ui(c);
        ui.frame(pad);
        save_ppm("preview_login.ppm");
    }

    // 2) Login screen with the on-screen keyboard open.
    {
        SlskClient c;
        Ui ui(c);
        ui.frame(pad);
        ui.debug_keyboard().open("Username", "richie", 63, false);
        ui.frame(pad);
        save_ppm("preview_keyboard.ppm");
    }

    // 3) Main - Search tab populated.
    {
        SlskClient c;
        c.debug_force_online("richie133");
        c.debug_add_search_tab("killswitch engage my curse", 1001);
        const char *users[] = {"vinyljunkie", "metalhead99", "the_archivist", "napster_ghost",
                               "slskfan"};
        for (int i = 0; i < 60; ++i)
        {
            char path[256];
            std::snprintf(path, sizeof(path),
                          "@@music\\Killswitch Engage\\As Daylight Dies\\%02d - My Curse.mp3",
                          (i % 12) + 1);
            c.debug_add_result(users[i % 5], path, 8200000ull + i * 55000, (i % 3) ? 320 : 256,
                               (i * 37 % 400) * 1024, i % 4, (i % 2) == 0, 1001);
        }
        Ui ui(c);
        ui.debug_set_logged_in(true);
        ui.debug_set_tab(3);
        ui.debug_set_text("killswitch engage my curse", nullptr);
        ui.frame(pad);
        ui.frame(pad); // second pass so result count / focus settle
        save_ppm("preview_search.ppm");
    }

    // 4) Main - Transfers tab.
    {
        SlskClient c;
        c.debug_force_online("richie133");
        c.debug_add_transfer("vinyljunkie", "@@m\\KsE\\01 - My Curse.mp3", 8200000, 8200000,
                             Xfer::Finished);
        c.debug_add_transfer("metalhead99", "@@m\\KsE\\02 - Daylight.mp3", 9400000, 3100000,
                             Xfer::Transferring);
        c.debug_add_transfer("slskfan", "@@m\\KsE\\03 - Still.mp3", 7600000, 0, Xfer::Queued);
        Ui ui(c);
        ui.debug_set_logged_in(true);
        ui.debug_set_tab(0);
        ui.frame(pad);
        save_ppm("preview_transfers.ppm");
    }

    // 5) Main - Rooms + chat.
    {
        SlskClient c;
        c.debug_force_online("richie133");
        c.debug_set_motd("Welcome to Soulseek.");
        c.debug_add_room("nicotine", 412);
        c.debug_add_room("metal", 301);
        c.debug_add_room("jazz", 188);
        c.debug_add_room("ambient", 97);
        c.debug_chat("*", "Joined nicotine");
        c.debug_chat("dj_kat", "anyone got the new release?");
        c.debug_chat("richie133", "check my shares");
        Ui ui(c);
        ui.debug_set_logged_in(true);
        ui.debug_set_tab(1);
        ui.frame(pad);
        save_ppm("preview_rooms.ppm");
    }

    // 6) Main - Options tab.
    {
        SlskClient c;
        c.debug_force_online("richie133");
        Ui ui(c);
        ui.debug_set_logged_in(true);
        ui.debug_set_tab(6);
        ui.frame(pad);
        save_ppm("preview_options.ppm");
    }

    std::printf("wrote preview_*.ppm\n");
    return 0;
}
