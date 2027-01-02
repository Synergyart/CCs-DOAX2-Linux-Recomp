<p align="center">
  <img src="resources/readme/doax2-logo.png" alt="Dead or Alive Xtreme 2" width="560">
</p>

# CC's DOAX2 Linux Recomp

A native Linux x86_64 port of **Dead or Alive Xtreme 2** (Xbox 360), built with
the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) static recompiler and
Vulkan. The game's PowerPC code is translated ahead of time into C++ and runs
natively on Linux at 30 FPS or at a locked native 60 FPS with original game
speed.

> **This repository and its releases do not contain the game.** No game code,
> data, audio or video is included. You need your own copy of Dead or Alive
> Xtreme 2 for the Xbox 360. Please do not share or link to game files in
> issues or pull requests. The launcher embeds Dead or Alive character
> backgrounds and beach previews, whose characters and artwork belong to Koei
> Tecmo and are not covered by this project's license. The logo at the top of
> this page is the game's logo; it also belongs to Koei Tecmo and is not
> covered by this project's license.
>
> Not affiliated with or endorsed by Koei Tecmo, Team NINJA or Microsoft.
> All trademarks belong to their respective owners.

Current version: **1.1.3** (see [CHANGELOG.md](CHANGELOG.md)).

## Supported game version

Only the retail disc version is supported:

| | |
|---|---|
| Title ID | `544307D2` |
| Media ID | `21B9628E` |
| `default.xex` version | `3` (base version `3`), XEX2 |
| `default.xex` SHA-256 | `c4a14853e1f7af951be34f380604113703638780b36d5e74e674fe7431992870` |

Title updates are not supported.

## Quick start (Linux)

See [docs/BUILDING.md](docs/BUILDING.md) for full package requirements and
[docs/LINUX.md](docs/LINUX.md) for Vulkan, multi-GPU, audio, and desktop notes.

### Automatic install (recommended)

```bash
git clone --recurse-submodules https://github.com/Synergyart/CCs-DOAX2-Linux-Recomp.git
cd CCs-DOAX2-Linux-Recomp
./install.sh "path/to/Dead or Alive Xtreme 2.iso"
```

`install.sh` checks required Linux build dependencies and runs SDK setup, ISO
extraction, code generation, configuration, compilation, host tests, and the
launcher automatically. If `game/default.xex` (or `extracted game files here/default.xex`)
is already extracted, run `./install.sh` without an ISO argument (see
`./install.sh --help` for options).

### Manual step-by-step install

```bash
git clone --recurse-submodules https://github.com/Synergyart/CCs-DOAX2-Linux-Recomp.git
cd CCs-DOAX2-Linux-Recomp
./scripts/setup-sdk.sh
./scripts/extract-iso.py "path/to/Dead or Alive Xtreme 2.iso" game
./scripts/generate-code.sh
./scripts/configure-game.sh
./scripts/build-game.sh
ctest --test-dir out/game --output-on-failure
./CCs-DOAX2-Linux-Recomp-Launcher
```

1. Extract your Xbox 360 disc into `game/` (or `extracted game files here/`) so
   `default.xex` sits directly inside it. `scripts/extract-iso.py` extracts the
   game partition directly from XISO, XGD2, or XGD3 `.iso` images without
   modifying the source image.
2. Run `./CCs-DOAX2-Linux-Recomp-Launcher` (navigable by mouse, keyboard, or
   SDL3 gamepad), choose **30 FPS** or **60 FPS**, and press **PLAY DOAX2**
   (or **LAUNCH DOAX2**). The main screen reads your active vacation save
   read-only to display `spr.afs` character portraits, dynamic per-girl
   backgrounds, and Morning/Evening/Night beach previews, and provides six
   configuration screens:
   - **GRAPHICS SETTINGS**: Resolution, fullscreen, resolution scale, renderer,
     GPU selector, MSAA mode, character shadows, FXAA, texture filtering, and
     Guest V-Sync.
   - **SETTINGS**: Continuous Music Playback, Winnings Multiplier, FPS overlay,
     diagnostic logging, and the logs folder.
   - **PHOTO SETTINGS**: Save Photos to PC (full-resolution PNGs in `photos/`),
     Photo FXAA, and 1.5x Supersampled Photos.
   - **INPUT CONTROLS**: Keyboard bindings (two keys per controller input) and
     player 1 SDL3 controller remapping.
   - **SAVE EDITOR**: Built-in editor for `ups.dat` (see [Save editor](#save-editor)).
   - **MOD MANAGER**: Enable, disable, and reorder mods in `mods/`, switch
     profiles, toggle Safe Mode or the Texture Dumper, configure per-mod
     options, inspect conflicts, browse/extract vanilla archive entries, and
     scaffold starter mod templates (see [Mod manager](#mod-manager)).

Saves are written to `userdata/` next to the launcher. Every time the launcher
opens, it backs up `userdata/` to `save-backup/`, replacing the previous backup.

### Save editor

**Save Editor** opens the save the recomp uses (or another `ups.dat` via
**Choose File...**). It edits each girl's money and inventory, collections,
total play time, and the **VACATION** tab (per-girl minigame tickets and
Unlock All Tickets, vacation day 1-14 and time of day, and 8-preset Force
Minigame Available). Nothing is written until you press **Save**, and
**Backup Save...** copies your saves to a folder you choose. **Information**
explains every control. The file format (derived from reverse engineering the
classic 2012 DOAX2 save editor format) is documented in
[docs/SAVE_FORMAT.md](docs/SAVE_FORMAT.md).

### Mod manager

Open **MOD MANAGER** from the launcher's main screen to manage non-destructive mods
stored in `mods/` next to the launcher. Drop each mod into its own subfolder
(`mods/<mod-name>/mod.toml`), toggle mods on or off, set `#1` top-wins load
order, switch saved profiles, browse/extract vanilla AFS entries, generate
starter templates in **Creator Tools**, or enable **Safe Mode** to launch with
exact stock behavior.

Four official example mods are bundled in `mods/` (disabled by default):
- [Volleyball Camera Views](mods/volleyball-camera-views/README.md): Adds
  **Back View**, **In-Game View**, and **Top View** (`Behind Court` or
  `Broadcast Side`) with `F6` quick-cycle and camera-relative movement.
- [CPU Difficulty](mods/cpu-difficulty/README.md): Adds **Chill**, **Normal**,
  and **Hard** CPU difficulty scaling across 6 player-vs-CPU minigames.
- [Slot Machine Odds](mods/slot-machine-odds/README.md): Adds configurable
  odds presets (`Boosted`, `Lucky`, `Jackpot Fever`, `Vanilla`) and jackpot
  focus modes (`3-Girl` and `777`) across all 9 Casino slot machines.
- [Pool Hopping Button Prompts](mods/pool-hopping-prompts/README.md): Draws
  floating 3D-projected Xbox 360 button badges (`A`/`B`/`X`/`Y` + `TAP`/`HOLD`)
  directly above upcoming Pool Hopping pads.

See [docs/ModManager.md](docs/ModManager.md) for the complete player and
mod-creator guide (Virtual AFS, HD texture dumping and replacement, Post-FX
compute shaders, declarative TOML patches, sandboxed Lua 5.4 scripting with
3D-projected HUD overlays, and security model).

## Renderers

Choose the renderer under **Renderer** on the launcher's **Graphics Settings**
page.

| Renderer | Use it for |
|---|---|
| **Vulkan (Native)** | Default and recommended. Draws the game's render passes directly on Vulkan, writes screen copies straight into destination textures, uses a dedicated present queue (`GuestOutputSyncPool`) with timeline semaphores, strict FIFO VSync, and async occlusion queries (`OcclusionQueryRing`). |
| **Vulkan (Emulated)** | Original Xbox 360 EDRAM emulation path over Vulkan. Use it as a fallback if something renders incorrectly on Vulkan (Native). |

See [docs/NATIVE-RENDERER.md](docs/NATIVE-RENDERER.md) for architecture details
and runtime CVars.

## Controls

Xbox, PlayStation, Nintendo Switch, and standard Linux evdev/hidraw controllers
work via SDL3. The game reads face buttons by position, so the bottom face
button (Xbox A, PlayStation Cross, Switch B) confirms.

The keyboard also works alongside a connected controller:

| Controller | Default key |
| --- | --- |
| Start / Back | Enter / Tab |
| A / B / X / Y | Space / Backspace / F / R |
| LB / RB / LT / RT | Q / E / Z / C |
| Left stick (click) | W A S D (V) |
| Right stick (click) | I J K L (H) |
| D-pad | Arrow keys |

Customize bindings and reset to defaults on the launcher's **INPUT CONTROLS** page.
When mods are enabled, press `F8` in-game to open the **Mod Controls** overlay.

## Network access

Both `doax2` and `CCs-DOAX2-Linux-Recomp-Launcher` stay completely offline by
default. Every Xbox 360 guest network call is blocked in the runtime
(`guest_network=false`), so the game never opens a socket or listening port,
and the Linux launcher makes zero network requests. See
[docs/NETWORK.md](docs/NETWORK.md) for details and how developers can re-enable
guest sockets locally.

## System requirements

- **OS**: 64-bit x86_64 Linux (tested on CachyOS / Arch Linux)
- **CPU**: x86_64 with AVX2 (AVX-512 is not required); 6-core desktop CPU or better recommended for 60 FPS
- **GPU**: Vulkan 1.3+ capable GPU with current drivers:
  - NVIDIA: proprietary driver (`nvidia-utils` + Open Kernel Module for RTX 50-series)
  - AMD: Mesa RADV (`vulkan-radeon`)
  - Intel: Mesa ANV (`vulkan-intel`)
- **Memory**: 8 GB minimum, 16 GB recommended
- **Storage**: About 7 GB free (extracted disc is ~6.2 GB)
- **Desktop libraries**: GTK 3, Cairo, Pango, SDL3, PipeWire / PulseAudio / ALSA, Vulkan loader

### Tested system

| Component | Configuration |
|---|---|
| **OS / Kernel** | CachyOS x86_64 (Linux 7.4) |
| **CPU** | AMD Ryzen 7 5700X3D (8 cores / 16 threads) |
| **GPU** | NVIDIA GeForce RTX 5090 (32 GB, NVIDIA proprietary driver 620.85.02, Vulkan 1.4) |
| **Memory** | 64 GB RAM |
| **Display / Audio** | X11 (4K 60 Hz primary display), PipeWire 48 kHz |
| **Verified results** | Locked 60.0 FPS in Vulkan (Native) across 4K fullscreen / up to 4x internal resolution (5120x2880) in shops, menus, and beach volleyball |

## Documentation & architecture

- [ARCHITECTURE.md](ARCHITECTURE.md): End-to-end system map across SDK, Vulkan renderer, 60 FPS hooks, launcher seam, and test architecture
- [CONTRIBUTING.md](CONTRIBUTING.md): Linux-only contribution scope, bug reporting, AI-disclosure policy, and PR verification checklist
- [GLOSSARY.md](GLOSSARY.md): Authoritative domain and architecture vocabulary
- [docs/BUILDING.md](docs/BUILDING.md): Complete Linux dependency and build instructions
- [docs/LINUX.md](docs/LINUX.md): Multi-GPU selection, presentation pacing, audio, input, and troubleshooting
- [docs/ModManager.md](docs/ModManager.md): Complete player and mod-creator guide (Virtual AFS, HD textures, Post-FX shaders, TOML patches, sandboxed Lua 5.4 + 3D-projected HUD API, `F8` overlay, and security model)
- [docs/NATIVE-RENDERER.md](docs/NATIVE-RENDERER.md): In-band `DXNR` markers, Vulkan screen copies, and performance architecture
- [docs/NETWORK.md](docs/NETWORK.md): Guest socket blocking and local-only IPC model
- [docs/SAVE_FORMAT.md](docs/SAVE_FORMAT.md): Binary layout of `ups.dat`
- [docs/adr/](docs/adr/): Architecture Decision Records (`0001` through `0004`)
- [CHANGELOG.md](CHANGELOG.md): Release history

## Repository layout

| Path | Contents |
|---|---|
| `src/` | Game runtime (`main.cpp`, `doax2_app.h`, `doax2_60fps.cpp`, `doax2_native60_*.h` timing/minigame headers, `doax2_d3d_trace.cpp`, Mod Manager runtime `doax2_mod_*` / `doax2_virtual_afs` / `doax2_afs_catalog`, shared `spr.afs` portrait decoder `doax2_girl_icons.{h,cpp}`, plus extracted subsystems for photos, money, music bridge, FMV skip, gimbal fix, census, and paths) |
| `src/launcher/` | Modular native Linux launcher: GUI-free `doax2_launcher_core` static library (host, config, save core, mod core, AFS catalog, `spr.afs` portrait decoder) and GTK3/Cairo/SDL3 `doax2_public_launcher` (Xbox 360 era glass UI, gamepad/keyboard navigation, Save Editor, Mod Manager) |
| `thirdparty/lua-5.4/` | Vendored Lua 5.4.7 static C library used by the sandboxed mod script host |
| `resources/launcher/` | Launcher art (`backgrounds/*.jpg` for all 9 girls, `preview_{morning,evening,night}.jpg`, Aqua orb `icon.png`, controller diagram, and photo examples) embedded at build time |
| `resources/readme/` | Game logo shown at the top of this page |
| `config/`, `doax2_manifest.toml` | ReXGlue code generation manifest (function boundaries, fibers) |
| `patches/rexglue-sdk/` | Unified Linux patch (`0001-doax2-linux-runtime.patch`) on top of ReXGlue SDK v0.10.0 |
| `sdk/rexglue-sdk/` | ReXGlue SDK v0.10.0 (git submodule) |
| `install.sh` | Automatic one-command Linux installer (SDK setup, ISO extraction, codegen, build, CTest, and launcher startup) |
| `scripts/` | Linux setup, ISO extraction, codegen, build, asset embedding, personal-data scan, and analysis helpers |
| `tests/`, `tools/` | Host-side CTests (13 targets) and `stfs_extract` utility |
| `docs/`, `GLOSSARY.md` | Build, Linux runtime, Mod Manager, renderer, network, release, save format, ADRs (`docs/adr/`), glossary, and development notes (`docs/notes/`) |
| `.agents/skills/verify-doax2/` | Project-local end-to-end verification skill, helper scripts, and feature map |
| `mods/` | User mods folder (gitignored except `mods/README.md` and the four official example mods `volleyball-camera-views/`, `cpu-difficulty/`, `slot-machine-odds/`, and `pool-hopping-prompts/`) |
| `game/` | Your extracted game files go here (ignored by git) |

## Credits & upstream

Huge thanks to **hibikifukui22** and the upstream DOAX2 Recomp contributors for
creating the original Dead or Alive Xtreme 2 static recompilation project, 60
FPS timing research, native renderer markers, and save editor foundation.

This repository is a dedicated **Linux-only** port. **Looking for Windows?**
Please visit the original upstream repository:
[https://github.com/hibikifukui22/Dead-or-Alive-Xtreme-2-Recompilation](https://github.com/hibikifukui22/Dead-or-Alive-Xtreme-2-Recompilation).

Thanks also to Tom Clay and contributors for the
[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) and to Ben Vanik and the
Xenia contributors.

## License

The port's own code is BSD 3-Clause (see [LICENSE](LICENSE)); it covers only
material owned by the project's contributors and grants no rights to the
game. Third-party components keep their own licenses, listed in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
