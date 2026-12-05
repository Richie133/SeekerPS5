/*
 * SeekerPS5 - Soulseek protocol client (server + peer).
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Implements the Soulseek network protocol: server login with real accounts,
 * search, chat rooms, private messages, peer connections (direct and the
 * NAT-friendly indirect/pierce-firewall path), browsing and downloads.
 */
#pragma once

#include <cstdint>

#include "core.hpp"
#include "net.hpp"

namespace seeker
{

inline constexpr int kMaxPeers = 48;
inline constexpr int kMaxResults = 4000;
inline constexpr int kChatLines = 300;
inline constexpr int kMaxRooms = 400;
inline constexpr int kDefaultWaitPort = 2234;

enum class Server : std::uint8_t
{
    Offline,
    Resolving,
    Connecting,
    LoggingIn,
    Online,
    Failed,
};

struct SearchResult
{
    char user[64];
    char path[512];
    std::uint64_t size;
    std::uint32_t bitrate;
    std::uint32_t duration; // seconds
    std::uint32_t speed;    // uploader avg speed
    std::uint32_t queue;    // queued uploads
    std::uint8_t slot_free;
    std::uint32_t token;    // owning search token
};

enum class Xfer : std::uint8_t
{
    Queued,
    Connecting,
    Requesting,
    Transferring,
    Finished,
    Failed,
};

struct Transfer
{
    char user[64];
    char path[512];
    std::uint64_t size;
    std::uint64_t done;
    std::uint32_t token;     // transfer token (from TransferRequest)
    std::uint32_t speed_bps; // instantaneous
    Xfer state;
    std::uint8_t is_upload;
    char local[600]; // local file path once the download starts
};

struct RoomUser
{
    char name[48];
};

struct RoomInfo
{
    char name[32];
    std::uint32_t users;
};

struct ChatLine
{
    char user[48];
    char text[280];
};

// A search tab the UI shows; mirrors the SoulseekQt tabbed search view.
struct SearchTab
{
    char query[128];
    std::uint32_t token;
    std::uint32_t result_count;
    bool active;
};

class Peer; // internal

class SlskClient
{
  public:
    SlskClient() noexcept;
    ~SlskClient();

    // Starts a login with real Soulseek credentials. server_host may be a
    // hostname or dotted IP; empty uses the default Soulseek server.
    void login(const char *user, const char *pass, const char *server_host,
               std::uint16_t server_port) noexcept;
    void logout() noexcept;

    // Pump all sockets; call once per frame.
    void poll() noexcept;

    // Searches; returns the token identifying the result set.
    std::uint32_t search(const char *query) noexcept;
    void clear_search(std::uint32_t token) noexcept;

    void join_room(const char *name) noexcept;
    void leave_room(const char *name) noexcept;
    void say_room(const char *name, const char *text) noexcept;
    void request_room_list() noexcept;

    void send_private(const char *user, const char *text) noexcept;

    void browse(const char *user) noexcept;        // request shared file list
    void download(const SearchResult &result) noexcept;

    // --- read-only state for the UI ---
    Server server_state() const noexcept
    {
        return state_;
    }
    const char *motd() const noexcept
    {
        return motd_;
    }
    const char *status() const noexcept
    {
        return status_;
    }
    const char *username() const noexcept
    {
        return username_;
    }
    Vec<SearchResult> &results() noexcept
    {
        return results_;
    }
    Vec<Transfer> &transfers() noexcept
    {
        return transfers_;
    }
    Vec<RoomInfo> &room_list() noexcept
    {
        return room_list_;
    }
    Vec<SearchTab> &search_tabs() noexcept
    {
        return search_tabs_;
    }
    Vec<RoomUser> &room_users() noexcept
    {
        return room_users_;
    }

    // Active room chat (single focused room in this beta).
    const char *active_room() const noexcept
    {
        return active_room_;
    }
    int chat_count() const noexcept
    {
        return chat_count_;
    }
    const ChatLine &chat_line(int i) const noexcept
    {
        return chat_[(chat_head_ + i) % kChatLines];
    }

    std::uint16_t wait_port() const noexcept
    {
        return wait_port_;
    }

#ifdef SEEKER_DEBUG
    void debug_force_online(const char *user) noexcept;
    void debug_add_result(const char *user, const char *path, std::uint64_t size,
                          std::uint32_t bitrate, std::uint32_t speed, std::uint32_t queue,
                          bool slot_free, std::uint32_t token) noexcept;
    void debug_add_room(const char *name, std::uint32_t users) noexcept;
    void debug_add_room_user(const char *name) noexcept;
    void debug_add_search_tab(const char *query, std::uint32_t token) noexcept;
    void debug_add_transfer(const char *user, const char *path, std::uint64_t size,
                            std::uint64_t done, Xfer st) noexcept;
    void debug_chat(const char *user, const char *text) noexcept;
    void debug_set_motd(const char *text) noexcept;
#endif

  private:
    // server protocol
    void send_server(std::uint32_t code, ByteBuf &payload) noexcept;
    void pump_server() noexcept;
    void handle_server(std::uint32_t code, ByteBuf &msg) noexcept;
    void do_login_message() noexcept;

    // peers
    Peer *alloc_peer() noexcept;
    Peer *find_peer_user(const char *user, char type) noexcept;
    void dial_direct(const char *user, const Ip4 &ip, std::uint16_t port, char type,
                     std::uint32_t token) noexcept;
    void pump_peer(Peer &p) noexcept;
    void handle_peer_message(Peer &p, std::uint32_t code, ByteBuf &msg) noexcept;
    void peer_ready(Peer &p) noexcept;
    void accept_incoming() noexcept;

    void set_status(const char *text) noexcept;
    void chat_push(const char *user, const char *text) noexcept;

    Server state_ = Server::Offline;
    int server_fd_ = -1;
    std::uint64_t connect_started_ = 0;
    int listen_fd_ = -1;
    ByteBuf server_rx_;
    char username_[64] = {};
    char password_[64] = {};
    char server_host_[128] = {};
    std::uint16_t server_port_ = 2242;
    Ip4 server_ip_{};
    std::uint16_t wait_port_ = kDefaultWaitPort;
    std::uint32_t token_counter_ = 1000;
    std::uint64_t last_ping_ = 0;
    char motd_[2048] = {};
    char status_[256] = {};

    Peer *peers_ = nullptr; // array[kMaxPeers]

    Vec<SearchResult> results_;
    Vec<SearchTab> search_tabs_;
    Vec<Transfer> transfers_;
    Vec<RoomInfo> room_list_;
    Vec<RoomUser> room_users_;

    char active_room_[32] = {};
    ChatLine chat_[kChatLines];
    int chat_head_ = 0;
    int chat_count_ = 0;
};

} // namespace seeker
