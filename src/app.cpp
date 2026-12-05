/*
 * SeekerPS5 - application entry point.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Seeker is an unofficial, AI-assisted Soulseek client for PS5 homebrew.
 * It connects to the real Soulseek network with your own account. Please
 * support the Soulseek network and the client authors at slsknet.org.
 */
#include "platform.hpp"
#include "slsk.hpp"
#include "ui.hpp"

namespace seeker
{
[[noreturn]] void run_app() noexcept
{
    if (!platform_init())
    {
        log_line("platform_init failed - stopping");
        notify("Seeker couldn't start its display. Details: /data/Seeker/log.txt");
        for (;;)
            sleep_ms(1000);
    }
    log_line("display ready");
    notify("Seeker - Soulseek for PS5 (beta). Support the network at slsknet.org.");

    // Heap objects, not function-local statics: those would import the
    // system's __cxa_guard_* (tools/check_imports.py refuses that mix).
    SlskClient &client = *new SlskClient();
    Ui &ui = *new Ui(client);
    log_line("first frame");

    PadState pad;
    std::uint64_t frame_target = 1000 / 30; // ~30 fps cap
    for (;;)
    {
        std::uint64_t start = now_ms();
        pad_poll(pad);
        client.poll();
        ui.frame(pad);
        platform_present();

        std::uint64_t elapsed = now_ms() - start;
        if (elapsed < frame_target)
            sleep_ms(static_cast<std::uint32_t>(frame_target - elapsed));
    }
}
} // namespace seeker

int main()
{
    seeker::run_app();
    return 0;
}
