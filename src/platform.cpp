/*
 * SeekerPS5 - platform layer implementation.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The VideoOut bring-up (direct memory, tiled framebuffer, flip) follows the
 * CPU-rendering technique from ps5-native-app-boilerplate (GPL-3.0-or-later,
 * BlackBearReloaded). Here it drives an interactive, double-buffered loop.
 */
#include "platform.hpp"

#include <cstddef>
#include <cstring>

extern "C"
{
    std::size_t sceKernelGetDirectMemorySize();
    int sceKernelAllocateDirectMemory(std::int64_t search_start, std::int64_t search_end,
                                      std::size_t length, std::size_t alignment, int memory_type,
                                      std::int64_t *physical_address);
    int sceKernelMapDirectMemory(void **address, std::size_t length, int protection, int flags,
                                 std::int64_t physical_address, std::size_t alignment);
    int sceKernelSendNotificationRequest(std::uint32_t device, void *request, std::size_t size,
                                         int blocking);
    int sceKernelUsleep(std::uint32_t microseconds);
    int sceKernelClockGettime(int clock_id, void *timespec_out);
    int sceSystemServiceHideSplashScreen();

    int sceVideoOutOpen(std::int32_t user_id, std::int32_t bus_type, std::int32_t index,
                        const void *param);
    int sceVideoOutSetFlipRate(std::int32_t handle, std::int32_t rate);
    int sceVideoOutSubmitFlip(std::int32_t handle, std::int32_t buffer_index,
                              std::uint32_t flip_mode, std::int64_t flip_argument);
    int sceVideoOutWaitVblank(std::int32_t handle);
    void sceVideoOutSetBufferAttribute2(void *attribute, std::uint64_t pixel_format,
                                        std::uint32_t tiling_mode, std::uint32_t width,
                                        std::uint32_t height, std::uint64_t option,
                                        std::uint32_t dcc_control, std::uint64_t dcc_clear_color);
    int sceVideoOutRegisterBuffers2(std::int32_t handle, std::int32_t set_index,
                                    std::int32_t buffer_index_start, void *buffers,
                                    std::int32_t buffer_count, void *attribute, std::int32_t category,
                                    void *option);

    struct SceUserServiceInitializeParams
    {
        std::int32_t priority;
    };
    int sceUserServiceInitialize(const SceUserServiceInitializeParams *params);
    int sceUserServiceGetInitialUser(std::int32_t *user_id);
    int sceUserServiceGetForegroundUser(std::int32_t *user_id);

    int scePadInit();
    int scePadOpen(std::int32_t user_id, std::int32_t type, std::int32_t index, const void *param);
    int scePadReadState(std::int32_t handle, void *data);
}

namespace seeker
{
namespace
{
constexpr std::size_t kFrameBytes = 0x1000000; // 16 MiB per buffer
constexpr std::size_t kMemoryBytes = kFrameBytes * 2;
constexpr std::size_t kMemoryAlign = 0x200000;
constexpr int kMemoryTypeWcGarlic = 3;
constexpr int kMapProtection = 0x33;
constexpr std::uint64_t kPixelFormatRgba8Srgb = UINT64_C(0x8000000022000000);

struct VideoBuffer
{
    void *data;
    void *metadata;
    void *reserved0;
    void *reserved1;
};

std::int32_t g_video = -1;
std::int32_t g_pad = -1;
std::uint8_t *g_tiled[2] = {nullptr, nullptr};
int g_active = 0;
std::uint32_t *g_back = nullptr;
std::uint32_t g_prev_buttons = 0;

std::uint8_t g_notification[0xc30];

// GPU tiling address for a 1920-wide RGBA8 surface (from the boilerplate).
std::size_t tiled_offset(unsigned x, unsigned y) noexcept
{
    const std::uint32_t offset = ((y << 4) & 0x70U) ^ ((y << 5) & 0xf00U) ^ ((y << 9) & 0x1000U) ^
                                 ((y << 8) & 0x4000U) ^ ((x << 2) & 0xcU) ^ ((x << 5) & 0x380U) ^
                                 ((x << 4) & 0x400U) ^ ((x << 6) & 0x800U) ^ ((x << 9) & 0xa000U);
    const std::uint32_t blocks_per_row = (kScreenW + 127U) >> 7;
    const std::uint32_t block_index = (y >> 7) * blocks_per_row + (x >> 7);
    return (static_cast<std::size_t>(block_index) << 16) + offset;
}

void flush_range(void *address, std::size_t length) noexcept
{
    auto *at = static_cast<std::uint8_t *>(address);
    const auto *end = at + length;
    for (; at < end; at += 64)
        __asm__ volatile("clflush (%0)" : : "r"(at) : "memory");
    __asm__ volatile("mfence" ::: "memory");
}
} // namespace

bool platform_init() noexcept
{
    SceUserServiceInitializeParams params{};
    params.priority = 700;
    sceUserServiceInitialize(&params);

    std::int32_t user_id = -1;
    if (sceUserServiceGetInitialUser(&user_id) < 0 || user_id < 0)
        sceUserServiceGetForegroundUser(&user_id);

    scePadInit();
    g_pad = scePadOpen(user_id, 0, 0, nullptr);

    sceSystemServiceHideSplashScreen();
    g_video = sceVideoOutOpen(0xff, 0, 0, nullptr);
    if (g_video < 0)
        return false;

    const std::size_t pool = sceKernelGetDirectMemorySize();
    if (pool < kMemoryBytes)
        return false;

    std::int64_t physical = 0;
    if (sceKernelAllocateDirectMemory(0, static_cast<std::int64_t>(pool), kMemoryBytes,
                                      kMemoryAlign, kMemoryTypeWcGarlic, &physical) < 0)
        return false;

    void *mapped = nullptr;
    if (sceKernelMapDirectMemory(&mapped, kMemoryBytes, kMapProtection, 0, physical, kMemoryAlign) <
        0)
        return false;

    g_tiled[0] = static_cast<std::uint8_t *>(mapped);
    g_tiled[1] = g_tiled[0] + kFrameBytes;
    std::memset(mapped, 0, kMemoryBytes);
    flush_range(mapped, kMemoryBytes);

    g_back = static_cast<std::uint32_t *>(::operator new(kScreenW * kScreenH * sizeof(std::uint32_t)));
    std::memset(g_back, 0, kScreenW * kScreenH * sizeof(std::uint32_t));

    VideoBuffer buffers[2] = {
        {g_tiled[0], nullptr, nullptr, nullptr},
        {g_tiled[1], nullptr, nullptr, nullptr},
    };
    std::uint8_t attribute[80] = {};
    sceVideoOutSetFlipRate(g_video, 0);
    sceVideoOutSetBufferAttribute2(attribute, kPixelFormatRgba8Srgb, 0, kScreenW, kScreenH, 0, 0, 0);
    if (sceVideoOutRegisterBuffers2(g_video, 0, 0, buffers, 2, attribute, 0, nullptr) < 0)
        return false;
    return true;
}

std::uint32_t *back_buffer() noexcept
{
    return g_back;
}

void platform_present() noexcept
{
    std::uint8_t *dst = g_tiled[g_active];
    // Blit the linear back buffer into the GPU-tiled display buffer.
    for (unsigned y = 0; y < static_cast<unsigned>(kScreenH); ++y)
    {
        const std::uint32_t *row = g_back + static_cast<std::size_t>(y) * kScreenW;
        for (unsigned x = 0; x < static_cast<unsigned>(kScreenW); ++x)
            *reinterpret_cast<std::uint32_t *>(dst + tiled_offset(x, y)) = row[x];
    }
    flush_range(dst, kFrameBytes);
    sceVideoOutSubmitFlip(g_video, g_active, 1, 0);
    sceVideoOutWaitVblank(g_video);
    g_active ^= 1;
}

void pad_poll(PadState &state) noexcept
{
    std::uint8_t buf[256];
    std::memset(buf, 0, sizeof(buf));
    std::uint32_t buttons = 0;
    int lx = 0, ly = 0, rx = 0, ry = 0;
    if (g_pad >= 0 && scePadReadState(g_pad, buf) == 0)
    {
        std::memcpy(&buttons, buf + 0, 4);
        lx = static_cast<int>(buf[4]) - 128;
        ly = static_cast<int>(buf[5]) - 128;
        rx = static_cast<int>(buf[6]) - 128;
        ry = static_cast<int>(buf[7]) - 128;
    }
    state.pressed = buttons & ~g_prev_buttons;
    state.released = ~buttons & g_prev_buttons;
    state.buttons = buttons;
    state.lx = lx;
    state.ly = ly;
    state.rx = rx;
    state.ry = ry;
    g_prev_buttons = buttons;
}

std::uint64_t now_ms() noexcept
{
    // CLOCK_MONOTONIC == 4 on this platform.
    struct Timespec
    {
        std::int64_t sec;
        std::int64_t nsec;
    } ts{};
    if (sceKernelClockGettime(4, &ts) != 0)
        return 0;
    return static_cast<std::uint64_t>(ts.sec) * 1000u + static_cast<std::uint64_t>(ts.nsec) / 1000000u;
}

void sleep_ms(std::uint32_t ms) noexcept
{
    sceKernelUsleep(ms * 1000u);
}

void notify(std::string_view message) noexcept
{
    std::memset(g_notification, 0, sizeof(g_notification));
    std::size_t cap = sizeof(g_notification) - 45 - 1;
    std::size_t n = message.size() < cap ? message.size() : cap;
    std::memcpy(g_notification + 45, message.data(), n);
    sceKernelSendNotificationRequest(0, g_notification, sizeof(g_notification), 0);
}

} // namespace seeker
