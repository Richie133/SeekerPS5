/*
 * SeekerPS5 - socket + DNS implementation.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "net.hpp"

#include <cstring>

#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace seeker
{
namespace
{
void set_nonblock(int fd) noexcept
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0)
        return;
    // Some firmware refuses fcntl on sockets from native titles; SO_NBIO works there.
    int on = 1;
    setsockopt(fd, SOL_SOCKET, 0x1200 /* SO_NBIO */, &on, sizeof on);
}

sockaddr_in make_addr(const Ip4 &ip, std::uint16_t port) noexcept
{
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = static_cast<std::uint16_t>((port << 8) | (port >> 8)); // htons
    std::memcpy(&a.sin_addr, ip.b, 4);
    return a;
}

// Public resolvers to try in order.
const Ip4 kResolvers[] = {{{8, 8, 8, 8}}, {{1, 1, 1, 1}}, {{9, 9, 9, 9}}};

bool dns_query_one(const Ip4 &resolver, const char *host, Ip4 &out) noexcept
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return false;

    std::uint8_t pkt[512];
    int n = 0;
    std::uint16_t id = 0x5e5e;
    pkt[n++] = static_cast<std::uint8_t>(id >> 8);
    pkt[n++] = static_cast<std::uint8_t>(id & 0xff);
    pkt[n++] = 0x01; // recursion desired
    pkt[n++] = 0x00;
    pkt[n++] = 0x00;
    pkt[n++] = 0x01; // QDCOUNT=1
    pkt[n++] = 0x00;
    pkt[n++] = 0x00;
    pkt[n++] = 0x00;
    pkt[n++] = 0x00;
    pkt[n++] = 0x00;
    pkt[n++] = 0x00;
    // QNAME
    const char *p = host;
    while (*p)
    {
        const char *dot = p;
        while (*dot && *dot != '.')
            ++dot;
        int label = static_cast<int>(dot - p);
        if (label <= 0 || label > 63 || n + label + 1 > 500)
        {
            net_close(fd);
            return false;
        }
        pkt[n++] = static_cast<std::uint8_t>(label);
        std::memcpy(pkt + n, p, label);
        n += label;
        p = (*dot == '.') ? dot + 1 : dot;
    }
    pkt[n++] = 0x00;       // root
    pkt[n++] = 0x00;       // QTYPE A
    pkt[n++] = 0x01;
    pkt[n++] = 0x00;       // QCLASS IN
    pkt[n++] = 0x01;

    sockaddr_in server = make_addr(resolver, 53);
    if (sendto(fd, pkt, n, 0, reinterpret_cast<sockaddr *>(&server), sizeof(server)) < 0)
    {
        net_close(fd);
        return false;
    }

    timeval tv{};
    tv.tv_sec = 3;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    std::uint8_t resp[512];
    long got = recv(fd, resp, sizeof(resp), 0);
    net_close(fd);
    if (got < 12)
        return false;

    int qd = (resp[4] << 8) | resp[5];
    int an = (resp[6] << 8) | resp[7];
    if (an <= 0)
        return false;

    int pos = 12;
    // Skip question section.
    for (int q = 0; q < qd; ++q)
    {
        while (pos < got && resp[pos] != 0)
        {
            if ((resp[pos] & 0xc0) == 0xc0)
            {
                pos += 2;
                break;
            }
            pos += resp[pos] + 1;
        }
        if (pos < got && resp[pos] == 0)
            pos += 1;
        pos += 4; // QTYPE + QCLASS
    }
    // Answers.
    for (int a = 0; a < an && pos + 12 <= got; ++a)
    {
        if ((resp[pos] & 0xc0) == 0xc0)
            pos += 2;
        else
        {
            while (pos < got && resp[pos] != 0)
                pos += resp[pos] + 1;
            pos += 1;
        }
        if (pos + 10 > got)
            return false;
        int type = (resp[pos] << 8) | resp[pos + 1];
        int rdlen = (resp[pos + 8] << 8) | resp[pos + 9];
        pos += 10;
        if (type == 1 && rdlen == 4 && pos + 4 <= got)
        {
            out.b[0] = resp[pos];
            out.b[1] = resp[pos + 1];
            out.b[2] = resp[pos + 2];
            out.b[3] = resp[pos + 3];
            return true;
        }
        pos += rdlen;
    }
    return false;
}
} // namespace

bool net_parse_ip(const char *text, Ip4 &out) noexcept
{
    int parts[4];
    int idx = 0;
    int val = -1;
    for (const char *p = text;; ++p)
    {
        if (*p >= '0' && *p <= '9')
        {
            if (val < 0)
                val = 0;
            val = val * 10 + (*p - '0');
            if (val > 255)
                return false;
        }
        else if (*p == '.' || *p == '\0')
        {
            if (val < 0 || idx >= 4)
                return false;
            parts[idx++] = val;
            val = -1;
            if (*p == '\0')
                break;
        }
        else
            return false;
    }
    if (idx != 4)
        return false;
    for (int i = 0; i < 4; ++i)
        out.b[i] = static_cast<std::uint8_t>(parts[i]);
    return true;
}

bool net_resolve(const char *host, Ip4 &out) noexcept
{
    if (net_parse_ip(host, out))
        return true;
    for (const Ip4 &r : kResolvers)
        if (dns_query_one(r, host, out))
            return true;
    return false;
}

Ip4 net_ip_from_slsk(std::uint32_t value) noexcept
{
    Ip4 ip;
    ip.b[0] = static_cast<std::uint8_t>(value >> 24);
    ip.b[1] = static_cast<std::uint8_t>(value >> 16);
    ip.b[2] = static_cast<std::uint8_t>(value >> 8);
    ip.b[3] = static_cast<std::uint8_t>(value);
    return ip;
}

int net_connect(const Ip4 &ip, std::uint16_t port) noexcept
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    set_nonblock(fd);
    sockaddr_in a = make_addr(ip, port);
    int rc = connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof(a));
    if (rc < 0 && errno != EINPROGRESS && errno != EWOULDBLOCK)
    {
        net_close(fd);
        return -1;
    }
    return fd;
}

int net_listen(std::uint16_t port) noexcept
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    set_nonblock(fd);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = static_cast<std::uint16_t>((port << 8) | (port >> 8));
    a.sin_addr.s_addr = 0; // INADDR_ANY
    if (bind(fd, reinterpret_cast<sockaddr *>(&a), sizeof(a)) < 0)
    {
        net_close(fd);
        return -1;
    }
    if (listen(fd, 8) < 0)
    {
        net_close(fd);
        return -1;
    }
    return fd;
}

int net_accept(int listen_fd) noexcept
{
    int fd = accept(listen_fd, nullptr, nullptr);
    if (fd < 0)
        return -1;
    set_nonblock(fd);
    return fd;
}

int net_send(int fd, const void *data, int len) noexcept
{
    long n = send(fd, data, static_cast<std::size_t>(len), 0);
    if (n >= 0)
        return static_cast<int>(n);
    if (errno == EWOULDBLOCK || errno == EAGAIN || errno == EINTR || errno == ENOTCONN)
        return 0; // ENOTCONN: handshake still finishing; the caller's deadline applies
    return -1;
}

int net_recv(int fd, void *data, int len) noexcept
{
    long n = recv(fd, data, static_cast<std::size_t>(len), 0);
    if (n > 0)
        return static_cast<int>(n);
    if (n == 0)
        return 0;
    if (errno == EWOULDBLOCK || errno == EAGAIN || errno == EINTR)
        return -1;
    return -2;
}

int net_connect_ready(int fd) noexcept
{
    // A non-blocking connect is finished when the socket turns writable.
    // SO_ERROR alone is not enough: on the PS5 (FreeBSD) kernel it reads 0
    // while the handshake is still in flight, and sending then fails with
    // ENOTCONN ("Send failed").
    pollfd p{};
    p.fd = fd;
    p.events = POLLOUT;
    int pr = poll(&p, 1, 0);
    if (pr == 0)
        return 0;
    int err = 0;
    socklen_t len = sizeof(err);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err != 0 && err != EINPROGRESS &&
        err != EALREADY)
        return -1;
    sockaddr_in peer{};
    socklen_t plen = sizeof(peer);
    if (getpeername(fd, reinterpret_cast<sockaddr *>(&peer), &plen) == 0)
        return 1;
    // Writable (or poll unavailable) but not connected: refused if poll said
    // it was done, otherwise still pending.
    if (pr > 0 && (p.revents & (POLLERR | POLLHUP | POLLOUT)))
        return errno == ENOTCONN ? -1 : 0;
    return 0;
}

void net_close(int fd) noexcept
{
    if (fd >= 0)
        close(fd);
}

} // namespace seeker
