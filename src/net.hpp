/*
 * SeekerPS5 - non-blocking TCP sockets and a small DNS resolver.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <cstdint>

namespace seeker
{

struct Ip4
{
    std::uint8_t b[4];
    bool valid() const noexcept
    {
        return b[0] | b[1] | b[2] | b[3];
    }
};

// Resolves a hostname to an IPv4 address via DNS over UDP (public resolvers).
// Blocking with an internal timeout; returns false on failure.
bool net_resolve(const char *host, Ip4 &out) noexcept;

// Parses "a.b.c.d"; returns false if not a dotted quad.
bool net_parse_ip(const char *text, Ip4 &out) noexcept;

// Converts a Soulseek-packed IP integer (little-endian decoded) to octets.
Ip4 net_ip_from_slsk(std::uint32_t value) noexcept;

// Starts a non-blocking connect; returns the socket fd, or -1 on error.
int net_connect(const Ip4 &ip, std::uint16_t port) noexcept;

// Opens a non-blocking listening socket bound to port; returns fd or -1.
int net_listen(std::uint16_t port) noexcept;

// Accepts a pending connection; returns fd or -1 if none.
int net_accept(int listen_fd) noexcept;

// Non-blocking send; returns bytes written (>=0) or -1 on fatal error.
int net_send(int fd, const void *data, int len) noexcept;

// Non-blocking recv; returns bytes (>0), 0 on clean close, -1 on would-block,
// -2 on fatal error.
int net_recv(int fd, void *data, int len) noexcept;

// True once a non-blocking connect has finished successfully.
int net_connect_ready(int fd) noexcept; // 1 ready, 0 pending, -1 failed

void net_close(int fd) noexcept;

} // namespace seeker
