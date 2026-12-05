/*
 * SeekerPS5 - Soulseek protocol client implementation.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "slsk.hpp"

#include <cstdio>
#include <cstring>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "md5.hpp"
#include "platform.hpp"

#include <errno.h>

extern "C"
{
#include "third_party/tinf.h"
}

namespace seeker
{
namespace
{
// Experimental-client version (177) per the protocol's allowance for new
// clients, with a project minor version.
constexpr std::uint32_t kMajorVersion = 160;
constexpr std::uint32_t kMinorVersion = 1;

constexpr const char *kDefaultHost = "server.slsknet.org";
constexpr std::uint16_t kDefaultPort = 2242;

// Server message codes.
enum : std::uint32_t
{
    SV_LOGIN = 1,
    SV_SETWAITPORT = 2,
    SV_GETPEERADDR = 3,
    SV_WATCHUSER = 5,
    SV_GETUSERSTATUS = 7,
    SV_SAYCHATROOM = 13,
    SV_JOINROOM = 14,
    SV_LEAVEROOM = 15,
    SV_USERJOINEDROOM = 16,
    SV_USERLEFTROOM = 17,
    SV_CONNECTTOPEER = 18,
    SV_MESSAGEUSER = 22,
    SV_MESSAGEACKED = 23,
    SV_FILESEARCH = 26,
    SV_SETSTATUS = 28,
    SV_SERVERPING = 32,
    SV_SHAREDFOLDERSFILES = 35,
    SV_ROOMLIST = 64,
};

// Peer message codes (P connection, uint32-coded).
enum : std::uint32_t
{
    PM_GETSHAREFILELIST = 4,
    PM_SHAREFILELIST = 5,
    PM_FILESEARCHRESPONSE = 9,
    PM_USERINFOREQUEST = 15,
    PM_USERINFORESPONSE = 16,
    PM_TRANSFERREQUEST = 40,
    PM_TRANSFERRESPONSE = 41,
    PM_QUEUEUPLOAD = 43,
    PM_UPLOADFAILED = 46,
    PM_UPLOADDENIED = 50,
};

enum PeerSt : int
{
    P_FREE = 0,
    P_CONNECTING,
    P_INIT_WAIT,
    P_READY,
    P_F_WAITTOK,
    P_F_DOWN,
    P_CLOSING,
};

enum Action : int
{
    ACT_NONE = 0,
    ACT_BROWSE,
    ACT_DOWNLOAD,
};

const char *basename_of(const char *path) noexcept
{
    const char *base = path;
    for (const char *p = path; *p; ++p)
        if (*p == '\\' || *p == '/')
            base = p + 1;
    return base;
}
// Inflates a zlib-compressed peer message payload (FileSearchResponse and
// SharedFileList are zlib-compressed on the wire).
bool inflate_msg(ByteBuf &msg, ByteBuf &out) noexcept
{
    unsigned in_len = static_cast<unsigned>(msg.size());
    if (in_len < 6)
        return false;
    unsigned cap = in_len * 8 + 4096;
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        out.clear();
        out.ensure(cap);
        unsigned out_len = cap;
        int rc = tinf_zlib_uncompress(out.data(), &out_len, msg.data(), in_len);
        if (rc == TINF_OK)
        {
            // ByteBuf has no resize: rebuild with the exact length.
            ByteBuf tmp;
            tmp.raw(out.data(), out_len);
            out.clear();
            out.raw(tmp.data(), tmp.size());
            return true;
        }
        // tinf reports a too-small buffer as either BUF_ERROR or DATA_ERROR,
        // so grow and retry a few times before treating it as corrupt.
        if (cap > 16u * 1024 * 1024)
            return false;
        cap *= 4;
    }
    return false;
}
} // namespace

// Intent for an outgoing peer interaction, pending address resolution/connect.
struct Intent
{
    char user[64];
    int action;
    char path[512];
    std::uint32_t token;
};

class Peer
{
  public:
    bool active = false;
    int fd = -1;
    int st = P_FREE;
    char type = 'P';
    char user[64] = {};
    std::uint32_t conn_token = 0; // pierce-firewall token
    std::uint64_t deadline = 0;
    bool outgoing = false;
    bool pierce = false;  // send PierceFirewall on connect, else PeerInit
    bool sent_init = false;
    // F-download bookkeeping
    std::uint32_t xfer_token = 0;
    int xfer_index = -1;
    std::uint64_t expected = 0;
    std::uint64_t received = 0;
    int file_fd = -1;
    bool sent_offset = false;
    std::uint64_t rate_mark = 0;
    std::uint64_t rate_bytes = 0;
    ByteBuf rx;

    void reset() noexcept
    {
        if (fd >= 0)
            net_close(fd);
        if (file_fd >= 0)
            close(file_fd);
        active = false;
        fd = -1;
        st = P_FREE;
        type = 'P';
        user[0] = '\0';
        conn_token = 0;
        deadline = 0;
        outgoing = false;
        pierce = false;
        sent_init = false;
        xfer_token = 0;
        xfer_index = -1;
        expected = received = 0;
        file_fd = -1;
        sent_offset = false;
        rate_mark = rate_bytes = 0;
        rx.clear();
    }
};

namespace
{
Vec<Intent> g_intents;

void send_all(int fd, const void *data, int len) noexcept
{
    const auto *p = static_cast<const std::uint8_t *>(data);
    int left = len;
    int guard = 0;
    while (left > 0 && guard < 4096)
    {
        int n = net_send(fd, p, left);
        if (n < 0)
            return;
        if (n == 0)
        {
            ++guard;
            sleep_ms(1);
            continue;
        }
        p += n;
        left -= n;
    }
}

// Builds a peer-message frame (uint32 size, uint32 code, payload).
void peer_frame(ByteBuf &out, std::uint32_t code, ByteBuf &payload) noexcept
{
    out.clear();
    out.u32(static_cast<std::uint32_t>(4 + payload.size()));
    out.u32(code);
    out.raw(payload.data(), payload.size());
}
} // namespace

SlskClient::SlskClient() noexcept
{
    peers_ = new Peer[kMaxPeers];
    copy_str(status_, sizeof(status_), "Not signed in to Soulseek.");
}

SlskClient::~SlskClient()
{
    logout();
    delete[] peers_;
}

void SlskClient::set_status(const char *text) noexcept
{
    copy_str(status_, sizeof(status_), text);
}

void SlskClient::chat_push(const char *user, const char *text) noexcept
{
    int idx = (chat_head_ + chat_count_) % kChatLines;
    if (chat_count_ < kChatLines)
        ++chat_count_;
    else
        chat_head_ = (chat_head_ + 1) % kChatLines;
    copy_str(chat_[idx].user, sizeof(chat_[idx].user), user);
    copy_str(chat_[idx].text, sizeof(chat_[idx].text), text);
}

void SlskClient::login(const char *user, const char *pass, const char *host,
                       std::uint16_t port) noexcept
{
    logout();
    copy_str(username_, sizeof(username_), user);
    copy_str(password_, sizeof(password_), pass);
    copy_str(server_host_, sizeof(server_host_),
             (host && host[0]) ? host : kDefaultHost);
    server_port_ = port ? port : kDefaultPort;
    results_.clear();
    search_tabs_.clear();
    transfers_.clear();
    room_list_.clear();
    g_intents.clear();

    state_ = Server::Resolving;
    set_status("Resolving server...");

    if (!net_resolve(server_host_, server_ip_))
    {
        log_line("slsk: DNS lookup for %s failed", server_host_);
        state_ = Server::Failed;
        set_status("DNS failed - set a server IP in Options.");
        return;
    }
    log_line("slsk: %s -> %u.%u.%u.%u:%u", server_host_, server_ip_.b[0], server_ip_.b[1], server_ip_.b[2],
             server_ip_.b[3], server_port_);
    server_fd_ = net_connect(server_ip_, server_port_);
    connect_started_ = now_ms();
    if (server_fd_ < 0)
    {
        log_line("slsk: connect() failed, errno %d", errno);
        state_ = Server::Failed;
        set_status("Connection failed.");
        return;
    }
    // Open our listening port for incoming peer connections.
    listen_fd_ = net_listen(wait_port_);
    state_ = Server::Connecting;
    set_status("Connecting to Soulseek...");
}

void SlskClient::logout() noexcept
{
    if (server_fd_ >= 0)
        net_close(server_fd_);
    if (listen_fd_ >= 0)
        net_close(listen_fd_);
    server_fd_ = -1;
    listen_fd_ = -1;
    server_rx_.clear();
    if (peers_)
        for (int i = 0; i < kMaxPeers; ++i)
            if (peers_[i].active)
                peers_[i].reset();
    if (state_ != Server::Failed)
        state_ = Server::Offline;
}

void SlskClient::send_server(std::uint32_t code, ByteBuf &payload) noexcept
{
    if (server_fd_ < 0)
        return;
    ByteBuf frame;
    frame.u32(static_cast<std::uint32_t>(4 + payload.size()));
    frame.u32(code);
    frame.raw(payload.data(), payload.size());
    send_all(server_fd_, frame.data(), static_cast<int>(frame.size()));
}

void SlskClient::do_login_message() noexcept
{
    char combo[160];
    std::snprintf(combo, sizeof(combo), "%s%s", username_, password_);
    char checksum[33];
    Md5::hex_of(combo, checksum);

    ByteBuf p;
    p.str(username_);
    p.str(password_);
    p.u32(kMajorVersion);
    p.str(checksum);
    p.u32(kMinorVersion);
    send_server(SV_LOGIN, p);
    state_ = Server::LoggingIn;
    set_status("Logging in...");
}

void SlskClient::poll() noexcept
{
    if (state_ == Server::Connecting)
    {
        int ready = net_connect_ready(server_fd_);
        if (ready == 0 && now_ms() - connect_started_ > 15000)
            ready = -2;
        if (ready == 1)
        {
            log_line("slsk: connected, logging in");
            do_login_message();
        }
        else if (ready < 0)
        {
            log_line("slsk: connect %s (errno %d)", ready == -2 ? "timed out" : "refused", errno);
            state_ = Server::Failed;
            set_status(ready == -2 ? "Connection timed out." : "Connection refused.");
            net_close(server_fd_);
            server_fd_ = -1;
            return;
        }
    }

    pump_server();
    accept_incoming();
    for (int i = 0; i < kMaxPeers; ++i)
        if (peers_[i].active)
            pump_peer(peers_[i]);

    // Keepalive ping once a minute.
    if (state_ == Server::Online)
    {
        std::uint64_t t = now_ms();
        if (t - last_ping_ > 60000)
        {
            ByteBuf empty;
            send_server(SV_SERVERPING, empty);
            last_ping_ = t;
        }
    }
}

void SlskClient::pump_server() noexcept
{
    if (server_fd_ < 0)
        return;
    std::uint8_t buf[8192];
    for (int iter = 0; iter < 32; ++iter)
    {
        int n = net_recv(server_fd_, buf, sizeof(buf));
        if (n == -1)
            break; // would block
        if (n <= 0)
        {
            if (n == 0 || n == -2)
            {
                set_status("Server disconnected.");
                net_close(server_fd_);
                server_fd_ = -1;
                if (state_ == Server::Online)
                    state_ = Server::Offline;
            }
            break;
        }
        server_rx_.raw(buf, static_cast<std::size_t>(n));
    }

    for (;;)
    {
        if (server_rx_.size() < 8)
            break;
        const std::uint8_t *d = server_rx_.data();
        std::uint32_t len = d[0] | (d[1] << 8) | (d[2] << 16) | (static_cast<std::uint32_t>(d[3]) << 24);
        std::size_t total = 4u + len;
        if (len < 4 || server_rx_.size() < total)
            break;
        std::uint32_t code = d[4] | (d[5] << 8) | (d[6] << 16) | (static_cast<std::uint32_t>(d[7]) << 24);
        ByteBuf msg;
        msg.raw(d + 8, len - 4);
        handle_server(code, msg);
        server_rx_.consume_front(total);
    }
}

void SlskClient::handle_server(std::uint32_t code, ByteBuf &msg) noexcept
{
    switch (code)
    {
    case SV_LOGIN:
    {
        std::uint8_t success = msg.ru8();
        if (success)
        {
            msg.rstr(motd_, sizeof(motd_));
            state_ = Server::Online;
            set_status("Connected.");
            last_ping_ = now_ms();
            // Announce our listen port, status, and (empty) shares.
            ByteBuf wp;
            wp.u32(wait_port_);
            send_server(SV_SETWAITPORT, wp);
            ByteBuf st;
            st.u32(2); // online
            send_server(SV_SETSTATUS, st);
            ByteBuf sh;
            sh.u32(0);
            sh.u32(0);
            send_server(SV_SHAREDFOLDERSFILES, sh);
            ByteBuf np;
            np.u8(1);
            send_server(71, np); // HaveNoParent
            request_room_list();
        }
        else
        {
            char reason[128];
            msg.rstr(reason, sizeof(reason));
            state_ = Server::Failed;
            char line[200];
            std::snprintf(line, sizeof(line), "Login failed: %s", reason);
            set_status(line);
        }
        break;
    }
    case SV_GETPEERADDR:
    {
        char user[64];
        msg.rstr(user, sizeof(user));
        std::uint32_t ip = msg.ru32();
        std::uint32_t port = msg.ru32();
        if (port == 0 || ip == 0)
            break;
        Ip4 addr = net_ip_from_slsk(ip);
        // Dial directly for any pending intent targeting this user.
        for (std::size_t i = 0; i < g_intents.size(); ++i)
            if (std::strcmp(g_intents[i].user, user) == 0)
            {
                dial_direct(user, addr, static_cast<std::uint16_t>(port), 'P', 0);
                break;
            }
        break;
    }
    case SV_CONNECTTOPEER:
    {
        char user[64];
        char type[8];
        msg.rstr(user, sizeof(user));
        msg.rstr(type, sizeof(type));
        std::uint32_t ip = msg.ru32();
        std::uint32_t port = msg.ru32();
        std::uint32_t token = msg.ru32();
        if (port == 0)
            break;
        Ip4 addr = net_ip_from_slsk(ip);
        dial_direct(user, addr, static_cast<std::uint16_t>(port), type[0] ? type[0] : 'P', token);
        break;
    }
    case SV_SAYCHATROOM:
    {
        char room[32], user[64], text[280];
        msg.rstr(room, sizeof(room));
        msg.rstr(user, sizeof(user));
        msg.rstr(text, sizeof(text));
        if (std::strcmp(room, active_room_) == 0)
            chat_push(user, text);
        break;
    }
    case SV_JOINROOM:
    {
        char room[32];
        msg.rstr(room, sizeof(room));
        copy_str(active_room_, sizeof(active_room_), room);
        room_users_.clear();
        std::uint32_t nu = msg.ru32();
        for (std::uint32_t i = 0; i < nu && msg.remaining(); ++i)
        {
            char u[48];
            msg.rstr(u, sizeof(u));
            if (room_users_.size() < 2000)
            {
                RoomUser &ru = room_users_.push_blank();
                copy_str(ru.name, sizeof(ru.name), u);
            }
        }
        char line[64];
        std::snprintf(line, sizeof(line), "Joined %s", room);
        chat_push("*", line);
        break;
    }
    case SV_USERJOINEDROOM:
    {
        char room[32], user[64];
        msg.rstr(room, sizeof(room));
        msg.rstr(user, sizeof(user));
        if (std::strcmp(room, active_room_) == 0)
        {
            char line[96];
            std::snprintf(line, sizeof(line), "%s joined the room", user);
            chat_push("*", line);
            if (room_users_.size() < 2000)
            {
                RoomUser &ru = room_users_.push_blank();
                copy_str(ru.name, sizeof(ru.name), user);
            }
        }
        break;
    }
    case SV_USERLEFTROOM:
    {
        char room[32], user[64];
        msg.rstr(room, sizeof(room));
        msg.rstr(user, sizeof(user));
        if (std::strcmp(room, active_room_) == 0)
        {
            char line[96];
            std::snprintf(line, sizeof(line), "%s left the room", user);
            chat_push("*", line);
            for (std::size_t i = 0; i < room_users_.size(); ++i)
                if (std::strcmp(room_users_[i].name, user) == 0)
                {
                    room_users_.remove_at(i);
                    break;
                }
        }
        break;
    }
    case SV_MESSAGEUSER:
    {
        std::uint32_t id = msg.ru32();
        msg.ru32(); // timestamp
        char user[64], text[280];
        msg.rstr(user, sizeof(user));
        msg.rstr(text, sizeof(text));
        char line[360];
        std::snprintf(line, sizeof(line), "[PM] %s: %s", user, text);
        chat_push("PM", line);
        ByteBuf ack;
        ack.u32(id);
        send_server(SV_MESSAGEACKED, ack);
        break;
    }
    case SV_ROOMLIST:
    {
        std::uint32_t n = msg.ru32();
        room_list_.clear();
        std::uint32_t cap = n > kMaxRooms ? kMaxRooms : n;
        for (std::uint32_t i = 0; i < n; ++i)
        {
            char name[32];
            msg.rstr(name, sizeof(name));
            if (i < cap)
            {
                RoomInfo &r = room_list_.push_blank();
                copy_str(r.name, sizeof(r.name), name);
            }
        }
        std::uint32_t nc = msg.ru32();
        for (std::uint32_t i = 0; i < nc; ++i)
        {
            std::uint32_t users = msg.ru32();
            if (i < room_list_.size())
                room_list_[i].users = users;
        }
        break;
    }
    default:
        break;
    }
}

Peer *SlskClient::alloc_peer() noexcept
{
    for (int i = 0; i < kMaxPeers; ++i)
        if (!peers_[i].active)
        {
            peers_[i].reset();
            peers_[i].active = true;
            return &peers_[i];
        }
    return nullptr;
}

Peer *SlskClient::find_peer_user(const char *user, char type) noexcept
{
    for (int i = 0; i < kMaxPeers; ++i)
        if (peers_[i].active && peers_[i].type == type && std::strcmp(peers_[i].user, user) == 0)
            return &peers_[i];
    return nullptr;
}

void SlskClient::dial_direct(const char *user, const Ip4 &ip, std::uint16_t port, char type,
                             std::uint32_t token) noexcept
{
    Peer *p = alloc_peer();
    if (!p)
        return;
    p->fd = net_connect(ip, port);
    if (p->fd < 0)
    {
        p->reset();
        return;
    }
    copy_str(p->user, sizeof(p->user), user);
    p->type = type;
    p->outgoing = true;
    p->pierce = (token != 0);
    p->conn_token = token;
    p->st = P_CONNECTING;
    p->deadline = now_ms() + 15000;
}

void SlskClient::accept_incoming() noexcept
{
    if (listen_fd_ < 0)
        return;
    for (int i = 0; i < 8; ++i)
    {
        int fd = net_accept(listen_fd_);
        if (fd < 0)
            break;
        Peer *p = alloc_peer();
        if (!p)
        {
            net_close(fd);
            continue;
        }
        p->fd = fd;
        p->outgoing = false;
        p->st = P_INIT_WAIT;
        p->deadline = now_ms() + 30000;
    }
}

void SlskClient::peer_ready(Peer &p) noexcept
{
    p.st = P_READY;
    // Flush any pending intents for this user.
    for (std::size_t i = 0; i < g_intents.size();)
    {
        if (std::strcmp(g_intents[i].user, p.user) == 0)
        {
            ByteBuf payload, frame;
            if (g_intents[i].action == ACT_BROWSE)
            {
                peer_frame(frame, PM_GETSHAREFILELIST, payload);
                send_all(p.fd, frame.data(), static_cast<int>(frame.size()));
            }
            else if (g_intents[i].action == ACT_DOWNLOAD)
            {
                payload.str(g_intents[i].path);
                peer_frame(frame, PM_QUEUEUPLOAD, payload);
                send_all(p.fd, frame.data(), static_cast<int>(frame.size()));
                for (std::size_t t = 0; t < transfers_.size(); ++t)
                    if (std::strcmp(transfers_[t].user, p.user) == 0 &&
                        std::strcmp(transfers_[t].path, g_intents[i].path) == 0)
                        transfers_[t].state = Xfer::Requesting;
            }
            g_intents.remove_at(i);
        }
        else
            ++i;
    }
}

void SlskClient::pump_peer(Peer &p) noexcept
{
    std::uint64_t t = now_ms();
    if (p.st == P_CONNECTING)
    {
        int r = net_connect_ready(p.fd);
        if (r == 1)
        {
            // Send the appropriate init handshake.
            ByteBuf init;
            if (p.pierce)
            {
                ByteBuf b;
                b.u32(static_cast<std::uint32_t>(1 + 4));
                b.u8(0); // PierceFirewall
                b.u32(p.conn_token);
                send_all(p.fd, b.data(), static_cast<int>(b.size()));
            }
            else
            {
                ByteBuf body;
                body.str(username_);
                char ts[2] = {p.type, 0};
                body.str(ts);
                body.u32(0);
                ByteBuf b;
                b.u32(static_cast<std::uint32_t>(1 + body.size()));
                b.u8(1); // PeerInit
                b.raw(body.data(), body.size());
                send_all(p.fd, b.data(), static_cast<int>(b.size()));
            }
            p.sent_init = true;
            if (p.type == 'F')
                p.st = P_F_WAITTOK;
            else
            {
                peer_ready(p);
            }
        }
        else if (r < 0 || t > p.deadline)
        {
            p.reset();
            return;
        }
        return;
    }

    if (t > p.deadline)
    {
        if (p.st == P_F_DOWN && p.xfer_index >= 0 && p.xfer_index < static_cast<int>(transfers_.size()))
            transfers_[p.xfer_index].state = Xfer::Failed;
        p.reset();
        return;
    }

    // Read available bytes.
    std::uint8_t buf[16384];
    for (int iter = 0; iter < 8; ++iter)
    {
        int n = net_recv(p.fd, buf, sizeof(buf));
        if (n == -1)
            break;
        if (n <= 0)
        {
            if (n == 0 || n == -2)
            {
                if (p.st == P_F_DOWN && p.xfer_index >= 0 &&
                    p.xfer_index < static_cast<int>(transfers_.size()) &&
                    transfers_[p.xfer_index].state != Xfer::Finished)
                    transfers_[p.xfer_index].state =
                        (p.expected && p.received >= p.expected) ? Xfer::Finished : Xfer::Failed;
                p.reset();
            }
            return;
        }
        p.deadline = t + 60000; // idle timeout
        if (p.st == P_F_DOWN)
        {
            // Raw file bytes.
            if (p.file_fd >= 0)
            {
                write(p.file_fd, buf, static_cast<std::size_t>(n));
                p.received += static_cast<std::uint64_t>(n);
                p.rate_bytes += static_cast<std::uint64_t>(n);
            }
            if (p.xfer_index >= 0 && p.xfer_index < static_cast<int>(transfers_.size()))
            {
                Transfer &x = transfers_[p.xfer_index];
                x.done = p.received;
                if (t - p.rate_mark >= 1000)
                {
                    x.speed_bps = static_cast<std::uint32_t>(p.rate_bytes * 1000 / (t - p.rate_mark));
                    p.rate_bytes = 0;
                    p.rate_mark = t;
                }
                if (p.expected && p.received >= p.expected)
                {
                    x.state = Xfer::Finished;
                    x.done = p.expected;
                    p.reset();
                    return;
                }
            }
            continue;
        }
        p.rx.raw(buf, static_cast<std::size_t>(n));
    }

    // Parse framed messages for init-wait / ready / F-token states.
    for (;;)
    {
        if (p.st == P_INIT_WAIT)
        {
            if (p.rx.size() < 5)
                break;
            const std::uint8_t *d = p.rx.data();
            std::uint32_t len = d[0] | (d[1] << 8) | (d[2] << 16) | (static_cast<std::uint32_t>(d[3]) << 24);
            std::size_t total = 4u + len;
            if (len < 1 || p.rx.size() < total)
                break;
            std::uint8_t icode = d[4];
            ByteBuf body;
            body.raw(d + 5, len - 1);
            if (icode == 1) // PeerInit
            {
                char user[64], type[8];
                body.rstr(user, sizeof(user));
                body.rstr(type, sizeof(type));
                copy_str(p.user, sizeof(p.user), user);
                p.type = type[0] ? type[0] : 'P';
                p.rx.consume_front(total);
                if (p.type == 'F')
                    p.st = P_F_WAITTOK;
                else
                    peer_ready(p);
                continue;
            }
            // PierceFirewall: the token tells us which request it answers.
            std::uint32_t tok = body.ru32();
            p.rx.consume_front(total);
            bool matched = false;
            for (std::size_t i = 0; i < g_intents.size(); ++i)
                if (g_intents[i].token == tok)
                {
                    copy_str(p.user, sizeof(p.user), g_intents[i].user);
                    matched = true;
                    break;
                }
            p.type = 'P';
            if (matched)
                peer_ready(p);
            else
                p.st = P_READY;
            continue;
        }
        if (p.st == P_F_WAITTOK)
        {
            if (p.rx.size() < 4)
                break;
            ByteBuf tmp;
            tmp.raw(p.rx.data(), 4);
            std::uint32_t tok = tmp.ru32();
            p.rx.consume_front(4);
            // Match a transfer by token.
            p.xfer_token = tok;
            p.xfer_index = -1;
            for (std::size_t i = 0; i < transfers_.size(); ++i)
                if (transfers_[i].token == tok && !transfers_[i].is_upload)
                {
                    p.xfer_index = static_cast<int>(i);
                    p.expected = transfers_[i].size;
                    transfers_[i].state = Xfer::Transferring;
                    break;
                }
            // Open output file and send FileOffset = 0.
            const char *dir = download_dir();
            const char *name = (p.xfer_index >= 0)
                                   ? basename_of(transfers_[p.xfer_index].path)
                                   : "download.bin";
            char outpath[600];
            std::snprintf(outpath, sizeof(outpath), "%s/%s", dir, name);
            if (p.xfer_index >= 0)
                copy_str(transfers_[p.xfer_index].local, sizeof(transfers_[p.xfer_index].local), outpath);
            p.file_fd = open(outpath, O_WRONLY | O_CREAT | O_TRUNC, 0666);
            ByteBuf off;
            off.u64(0);
            send_all(p.fd, off.data(), static_cast<int>(off.size()));
            p.sent_offset = true;
            p.st = P_F_DOWN;
            p.rate_mark = now_ms();
            // Any leftover bytes are file data.
            if (p.rx.size())
            {
                if (p.file_fd >= 0)
                    write(p.file_fd, p.rx.data(), p.rx.size());
                p.received += p.rx.size();
                p.rx.clear();
            }
            break;
        }
        // P_READY: normal peer messages.
        if (p.rx.size() < 8)
            break;
        const std::uint8_t *d = p.rx.data();
        std::uint32_t len = d[0] | (d[1] << 8) | (d[2] << 16) | (static_cast<std::uint32_t>(d[3]) << 24);
        std::size_t total = 4u + len;
        if (len < 4 || p.rx.size() < total)
            break;
        std::uint32_t code = d[4] | (d[5] << 8) | (d[6] << 16) | (static_cast<std::uint32_t>(d[7]) << 24);
        ByteBuf m;
        m.raw(d + 8, len - 4);
        handle_peer_message(p, code, m);
        p.rx.consume_front(total);
    }
}

void SlskClient::handle_peer_message(Peer &p, std::uint32_t code, ByteBuf &raw) noexcept
{
    ByteBuf inflated;
    bool compressed = (code == PM_FILESEARCHRESPONSE || code == PM_SHAREFILELIST);
    if (compressed && !inflate_msg(raw, inflated))
        return;
    ByteBuf &msg = compressed ? inflated : raw;
    msg.rewind();
    switch (code)
    {
    case PM_FILESEARCHRESPONSE:
    {
        char user[64];
        msg.rstr(user, sizeof(user));
        std::uint32_t token = msg.ru32();
        std::uint32_t count = msg.ru32();
        std::uint32_t added = 0;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            msg.ru8(); // code 1
            char path[512];
            msg.rstr(path, sizeof(path));
            std::uint64_t size = msg.ru64();
            char ext[16];
            msg.rstr(ext, sizeof(ext));
            std::uint32_t nattr = msg.ru32();
            std::uint32_t bitrate = 0, duration = 0;
            for (std::uint32_t a = 0; a < nattr; ++a)
            {
                std::uint32_t ac = msg.ru32();
                std::uint32_t av = msg.ru32();
                if (ac == 0)
                    bitrate = av;
                else if (ac == 1)
                    duration = av;
            }
            if (results_.size() < kMaxResults)
            {
                SearchResult &r = results_.push_blank();
                copy_str(r.user, sizeof(r.user), user);
                copy_str(r.path, sizeof(r.path), path);
                r.size = size;
                r.bitrate = bitrate;
                r.duration = duration;
                r.token = token;
                ++added;
            }
        }
        std::uint8_t slot = msg.ru8();
        std::uint32_t speed = msg.ru32();
        std::uint32_t queued = msg.ru32();
        // Back-fill uploader stats on the rows we just added.
        for (std::size_t i = results_.size(); i-- > 0 && added;)
        {
            if (results_[i].token != token)
                break;
            results_[i].slot_free = slot;
            results_[i].speed = speed;
            results_[i].queue = queued;
            --added;
        }
        for (std::size_t s = 0; s < search_tabs_.size(); ++s)
            if (search_tabs_[s].token == token)
            {
                search_tabs_[s].result_count += count;
                break;
            }
        break;
    }
    case PM_SHAREFILELIST:
    {
        // Browsing result; summarise into the chat/log for this beta.
        std::uint32_t folders = msg.ru32();
        char line[160];
        std::snprintf(line, sizeof(line), "%s shares %u folders", p.user, folders);
        chat_push("*", line);
        break;
    }
    case PM_TRANSFERREQUEST:
    {
        std::uint32_t dir = msg.ru32();
        std::uint32_t token = msg.ru32();
        char path[512];
        msg.rstr(path, sizeof(path));
        std::uint64_t size = 0;
        if (dir == 1)
            size = msg.ru64();
        // Peer is ready to upload to us: accept.
        for (std::size_t i = 0; i < transfers_.size(); ++i)
            if (std::strcmp(transfers_[i].user, p.user) == 0 &&
                std::strcmp(transfers_[i].path, path) == 0)
            {
                transfers_[i].token = token;
                transfers_[i].size = size;
                transfers_[i].state = Xfer::Transferring;
                break;
            }
        ByteBuf resp, frame;
        resp.u32(token);
        resp.u8(1); // allowed
        peer_frame(frame, PM_TRANSFERRESPONSE, resp);
        send_all(p.fd, frame.data(), static_cast<int>(frame.size()));
        break;
    }
    case PM_UPLOADDENIED:
    case PM_UPLOADFAILED:
    {
        char path[512];
        msg.rstr(path, sizeof(path));
        for (std::size_t i = 0; i < transfers_.size(); ++i)
            if (std::strcmp(transfers_[i].user, p.user) == 0 &&
                std::strcmp(transfers_[i].path, path) == 0)
                transfers_[i].state = Xfer::Failed;
        break;
    }
    default:
        break;
    }
}

std::uint32_t SlskClient::search(const char *query) noexcept
{
    std::uint32_t token = ++token_counter_;
    SearchTab &tab = search_tabs_.push_blank();
    copy_str(tab.query, sizeof(tab.query), query);
    tab.token = token;
    tab.active = true;
    if (state_ == Server::Online)
    {
        ByteBuf p;
        p.u32(token);
        p.str(query);
        send_server(SV_FILESEARCH, p);
    }
    return token;
}

void SlskClient::clear_search(std::uint32_t token) noexcept
{
    for (std::size_t i = results_.size(); i-- > 0;)
        if (results_[i].token == token)
            results_.remove_at(i);
    for (std::size_t i = 0; i < search_tabs_.size(); ++i)
        if (search_tabs_[i].token == token)
        {
            search_tabs_.remove_at(i);
            break;
        }
}

void SlskClient::join_room(const char *name) noexcept
{
    copy_str(active_room_, sizeof(active_room_), name);
    chat_head_ = 0;
    chat_count_ = 0;
    room_users_.clear();
    if (state_ != Server::Online)
        return;
    ByteBuf p;
    p.str(name);
    p.u32(0); // private = false
    send_server(SV_JOINROOM, p);
}

void SlskClient::leave_room(const char *name) noexcept
{
    if (state_ != Server::Online)
        return;
    ByteBuf p;
    p.str(name);
    send_server(SV_LEAVEROOM, p);
    active_room_[0] = '\0';
}

void SlskClient::say_room(const char *name, const char *text) noexcept
{
    if (state_ != Server::Online || !name[0])
        return;
    ByteBuf p;
    p.str(name);
    p.str(text);
    send_server(SV_SAYCHATROOM, p);
}

void SlskClient::request_room_list() noexcept
{
    ByteBuf empty;
    send_server(SV_ROOMLIST, empty);
}

void SlskClient::send_private(const char *user, const char *text) noexcept
{
    if (state_ != Server::Online)
        return;
    ByteBuf p;
    p.str(user);
    p.str(text);
    send_server(SV_MESSAGEUSER, p);
}

void SlskClient::browse(const char *user) noexcept
{
    Intent &it = g_intents.push_blank();
    copy_str(it.user, sizeof(it.user), user);
    it.action = ACT_BROWSE;
    // Resolve + indirect request.
    ByteBuf a;
    a.str(user);
    send_server(SV_GETPEERADDR, a);
    ByteBuf c;
    std::uint32_t tok = ++token_counter_;
    it.token = tok;
    c.u32(tok);
    c.str(user);
    c.str("P");
    send_server(SV_CONNECTTOPEER, c);
}

#ifdef SEEKER_DEBUG
void SlskClient::debug_force_online(const char *user) noexcept
{
    state_ = Server::Online;
    copy_str(username_, sizeof(username_), user);
    set_status("Connected.");
}
void SlskClient::debug_add_result(const char *user, const char *path, std::uint64_t size,
                                  std::uint32_t bitrate, std::uint32_t speed, std::uint32_t queue,
                                  bool slot_free, std::uint32_t token) noexcept
{
    SearchResult &r = results_.push_blank();
    copy_str(r.user, sizeof(r.user), user);
    copy_str(r.path, sizeof(r.path), path);
    r.size = size;
    r.bitrate = bitrate;
    r.speed = speed;
    r.queue = queue;
    r.slot_free = slot_free ? 1 : 0;
    r.token = token;
}
void SlskClient::debug_add_room_user(const char *name) noexcept
{
    RoomUser &ru = room_users_.push_blank();
    copy_str(ru.name, sizeof(ru.name), name);
}
void SlskClient::debug_add_room(const char *name, std::uint32_t users) noexcept
{
    RoomInfo &r = room_list_.push_blank();
    copy_str(r.name, sizeof(r.name), name);
    r.users = users;
}
void SlskClient::debug_add_search_tab(const char *query, std::uint32_t token) noexcept
{
    SearchTab &t = search_tabs_.push_blank();
    copy_str(t.query, sizeof(t.query), query);
    t.token = token;
    t.active = true;
    t.result_count = 0;
}
void SlskClient::debug_add_transfer(const char *user, const char *path, std::uint64_t size,
                                    std::uint64_t done, Xfer st) noexcept
{
    Transfer &x = transfers_.push_blank();
    copy_str(x.user, sizeof(x.user), user);
    copy_str(x.path, sizeof(x.path), path);
    x.size = size;
    x.done = done;
    x.state = st;
    x.speed_bps = st == Xfer::Transferring ? 220 * 1024 : 0;
}
void SlskClient::debug_chat(const char *user, const char *text) noexcept
{
    chat_push(user, text);
}
void SlskClient::debug_set_motd(const char *text) noexcept
{
    copy_str(motd_, sizeof(motd_), text);
    copy_str(active_room_, sizeof(active_room_), "nicotine");
}
#endif

void SlskClient::download(const SearchResult &r) noexcept
{
    Transfer &x = transfers_.push_blank();
    copy_str(x.user, sizeof(x.user), r.user);
    copy_str(x.path, sizeof(x.path), r.path);
    x.size = r.size;
    x.state = Xfer::Queued;
    x.is_upload = 0;

    Intent &it = g_intents.push_blank();
    copy_str(it.user, sizeof(it.user), r.user);
    it.action = ACT_DOWNLOAD;
    copy_str(it.path, sizeof(it.path), r.path);

    // Ask for the peer's address and also request an indirect connection.
    ByteBuf a;
    a.str(r.user);
    send_server(SV_GETPEERADDR, a);
    ByteBuf c;
    std::uint32_t tok = ++token_counter_;
    it.token = tok;
    c.u32(tok);
    c.str(r.user);
    c.str("P");
    send_server(SV_CONNECTTOPEER, c);
    set_status("Download queued.");
}

} // namespace seeker
