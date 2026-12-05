# Seeker — Soulseek for PS5

**Seeker** is an unofficial, native **Soulseek** client for jailbroken PlayStation 5
(homebrew). It logs in to the real Soulseek network with **your own Soulseek
account**, reproduces the classic **SoulseekQt** interface 1:1, and adds a
built‑in **on‑screen keyboard** so every field is usable with a DualSense — no
mouse or USB keyboard required.

> **Beta.** This is an early community port. Login, search, chat rooms, private
> messages, browsing and queuing downloads work; peer transfers depend on the
> other user being connectable. Expect rough edges and please report issues.

Title ID: **PPSA99477** · License: **GPL‑3.0‑or‑later**

<p align="center"><img src="sce_sys/icon0.png" width="160" alt="Seeker icon"></p>

---

## Features

- **Real Soulseek accounts** — enter your existing username/password; Seeker
  performs the full Soulseek login handshake (MD5 credential checksum) against
  `server.slsknet.org:2242`.
- **1:1 SoulseekQt interface** — the same toolbar (Away, Order by Available /
  Fastest, Expand Folders / Users, Add to Wishlist, Re‑enter / Stop Search),
  the same tabs (**Transfers, Rooms, Chat, Search, Users, Browse, Options**),
  the search sub‑tabs, the results table (User · Free · K/s · Folder · File ·
  Size · Attributes) and the bottom filter bar.
- **Custom on‑screen keyboard** — a controller‑driven virtual keyboard (QWERTY,
  shift, symbols) for login, search, chat and options.
- **Search** across the network with per‑search tabs and result filtering.
- **Chat rooms & private messages**, room list with user counts.
- **Browse** another user's shared files.
- **Downloads** queue to `/download0/Seeker/` on internal storage.
- **Native app**, built on `ps5-payload-dev/sdk` via the
  `ps5-native-app-boilerplate` — CPU‑rendered, no GPU/Sony SDK required.

## Install (jailbroken PS5)

1. Download **`PPSA99477.zip`** from the [latest release](../../releases) and
   extract it.
2. Copy the extracted **`PPSA99477/`** folder to **`/data/homebrew/`** (e.g. over
   FTP) so that `eboot.bin` ends up at `/data/homebrew/PPSA99477/eboot.bin`
   (not one folder deeper).
3. A loader such as **ShadowMountPlus** picks it up and adds **Seeker** to the
   home screen. Launch it.

Seeker needs network access and an active Soulseek account. It does **not**
share any files from your console; it connects as a download‑only client.

## Controls

| Input | Action |
|------|--------|
| **L1 / R1** | Switch main tab |
| **D‑pad** | Move focus between controls / rows |
| **Cross** | Select / activate / download a result |
| **Triangle** | Edit the focused text field (opens the keyboard) |
| **L2 / R2** | Cycle open search tabs |
| On‑screen keyboard | Cross = type, Square = delete, Triangle = shift, R1 = space, Options = done, Circle = cancel |

## First run

1. On the login screen, enter your Soulseek **Username** and **Password**
   (optionally a custom server). Don't have an account? Create one in the
   official Soulseek desktop client first — Seeker can't register new accounts.
2. Press **Log In**. Once the status bar shows **Online**, the SoulseekQt
   window appears on the **Search** tab.
3. Type a query, press **Search**, then **Cross** on a result to queue a
   download. Watch progress on the **Transfers** tab.

If login fails with a DNS error, set a server **IP** directly in **Options**.

Downloads are saved to **`/data/Seeker/Downloads`**. If Seeker ever fails to
start, it writes what happened to **`/data/Seeker/log.txt`** — attach that file
when you report the problem.

## What's new in 01.002.000

- **Login and search now work on a PS5.** Connections were treated as open
  before the network handshake had finished, so the login was sent too early
  and dropped. Seeker now waits until the connection is really open.
- Connection failures are written to `/data/Seeker/log.txt` with the system
  error code, and the server connection times out after 15 s.

## What's new in 01.001.000

- **Launch fixes:** "Can't start the game or app" is fixed. The eboot is now laid
  out the way the console loader expects (16 KiB-aligned read-only segment,
  flexible libc heap). No C++ runtime calls go to system modules any more.
- The build now **checks every import** against the modules a native title may
  load, so an eboot the console would refuse can no longer be published.
- Start-up steps are logged to `/data/Seeker/log.txt`, and a notification points
  there if the display can't open.
- Downloads go to `/data/Seeker/Downloads` (`/download0` is not mounted for
  every loader).
- Sockets fall back to `SO_NBIO` where `fcntl` is refused.
- **Soulseek fixes:** search results and shared-file lists are now
  decompressed (zlib), so searches actually show results. Stalled peers time
  out. Firewall-pierced connections are matched to their request. The client
  tells the server it has no distributed parent.

## Build from source

Linux or WSL with Clang/LLD 18:

```bash
sudo apt install clang-18 lld-18 clang-format-18 clang-tidy-18 \
  cmake make pkg-config python3 python3-pip python3-venv curl wget unzip
make            # fetches ps5-payload SDK + zlib, builds the libc shim and app
```

The deployable title is written to `dist/PPSA99477/`. Package it for release as
a zip of that folder (`PPSA99477.zip`). Deploy to a running console over FTP
with `make deploy PS5_HOST=<ip>`.

The on‑screen font is generated from a monospace TTF by `scripts/gen_font.py`
into `src/font8x16.h` (committed, so the PS5 build needs no Pillow).

### Project layout

```
src/app.cpp        entry point + main loop
src/ui.*           SoulseekQt-style interface
src/keyboard.*     custom on-screen keyboard
src/slsk.*         Soulseek protocol (server + peer)
src/net.*          non-blocking sockets + DNS-over-UDP
src/gfx.*          CPU 2D drawing
src/platform.*     VideoOut framebuffer, pad input, timing
src/core.hpp       containers + byte buffer   src/md5.hpp  login checksum
```

## Credits & please support the devs

- **Seeker is an unofficial, AI‑assisted homebrew port.** It is not affiliated
  with or endorsed by the Soulseek project or Sony.
- The Soulseek network is run and maintained by its creators — **please support
  it at [slsknet.org](https://www.slsknet.org/)** and consider donating. Seeker
  only connects as a client.
- Protocol reference: the community **Nicotine+** Soulseek protocol
  documentation.
- zlib decompression: **tinf** by Jørgen Ibsen (zlib licence).
- Built on **ps5‑payload‑dev/sdk** and the **ps5‑native‑app‑boilerplate**
  (BlackBearReloaded, GPL‑3.0‑or‑later); runs under loaders like
  **ShadowMountPlus**.

Respect copyright: only download files you are legally permitted to.

## License

GPL‑3.0‑or‑later. See [LICENSE](LICENSE).

PlayStation and PS5 are trademarks of Sony Interactive Entertainment. This
project is independent and is not affiliated with or endorsed by Sony.
