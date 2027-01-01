# Network access

DOAX2 Recomp blocks all guest network access by default. The game never opens a
socket, never binds a port, and never performs DNS or HTTP requests. The native
Linux launcher is also completely offline and makes zero network requests.

## Background

The original Xbox 360 game links Microsoft's Xbox networking library (System
Link / Xbox Live). At startup it:

1. initializes guest networking (`XNetStartup`, `WSAStartup`),
2. creates a UDP socket using the Xbox VDP protocol (protocol 254), and
3. binds it to `0.0.0.0`, UDP port 1000 (the standard Xbox 360 System Link port).

The game code that does this is `sub_82525AF0`, called from `sub_8252A9F8`.
There is no working online play on PC (Xbox Live for Xbox 360 is shut down)
and the game never connects anywhere, but without blocking, ReXGlue would pass
step 3 to Linux POSIX sockets and open UDP port 1000.

## What is blocked

The block lives in `sdk/rexglue-sdk/src/kernel/xam/xam_net.cpp`, shipped in
`patches/rexglue-sdk/0001-doax2-linux-runtime.patch`, controlled by one CVar:

| Setting | Default | Meaning |
| --- | --- | --- |
| `guest_network` | `false` | `true` lets guest socket calls reach the host POSIX network stack |

With `guest_network=false`, guest calls return before reaching host sockets,
failing with `WSAENETDOWN` (`10050`) just like a console with no network cable:

| Guest function (`NetDll_...`) | Behaviour while blocked |
| --- | --- |
| `WSAStartup` | succeeds with placeholder data; no host networking initialized |
| `socket` | fails; no host socket is ever created |
| `bind`, `connect`, `listen`, `accept` | fail |
| `send`, `sendto`, `WSASendTo` | fail; nothing is sent |
| `recv`, `recvfrom`, `WSARecvFrom` | fail; nothing is received |
| `select`, `setsockopt`, `ioctlsocket`, `shutdown` | fail |
| `XNetGetTitleXnAddr` | reports no address (`XNET_GET_XNADDR_NONE`) |

These never used the network even with `guest_network=true`:

| Guest function | Behaviour |
| --- | --- |
| `XNetDnsLookup` | always returns not found; no lookup is made |
| `XNetQosServiceLookup` / `XNetQosListen` | no results / failure |
| `XNetGetEthernetLinkStatus` | link down |
| `XHttp*`, `Upnp*` | empty stubs |
| `inet_addr` | converts text locally |

`closesocket` is left intact because no host socket is ever opened.

The runtime logs each blocked function once:

```text
[krnl] Network call NetDll_WSAStartup_entry answered without Winsock (guest_network is off)
[krnl] Network call NetDll_socket_entry blocked (guest_network is off)
```

A normal play session logs only those two lines and continues cleanly.

## Local communication

- **Profiler**: Release builds do not enable the Tracy profiler client (which
  would otherwise open a local TCP port).
- **Launcher**: `CCs-DOAX2-Linux-Recomp-Launcher` starts `out/game/doax2`, monitors its
  exit via GLib child watch, edits local `config/launcher.ini`, `config/mods.toml`,
  `config/active_mods.toml`, and `ups.dat` saves, discovers local mod folders under
  `mods/`, and can open local folders via `xdg-open`. It links no HTTP client
  library and makes zero network connections (including inside the Mod Manager).
- **Local IPC**: Normal desktop IPC stays local: Vulkan to the GPU driver,
  X11/Wayland display server, PipeWire/PulseAudio/ALSA audio, evdev/hidraw
  input, and filesystem access to game, save, photo, and log folders.

## Turning networking back on (development only)

Use this only for local development (for example, System Link experiments).

### For one run

```bash
./out/game/doax2 --guest_network=true
```

Verify whether UDP port 1000 is open on Linux with:

```bash
ss -ulpn | grep doax2
```

With default settings (`guest_network=false`), `ss -ulpn` shows zero sockets
for `doax2`.

### As the default in a build

Change the default in `sdk/rexglue-sdk/src/kernel/xam/xam_net.cpp`:

```cpp
REXCVAR_DEFINE_BOOL(guest_network, false, "Net", ...);
```

Then regenerate `patches/rexglue-sdk/0001-doax2-linux-runtime.patch` (see
[BUILDING.md](BUILDING.md)) and rebuild the SDK and game. Keep
`guest_network=false` in public releases, and bind test sockets to `127.0.0.1`
rather than `0.0.0.0` whenever possible.
