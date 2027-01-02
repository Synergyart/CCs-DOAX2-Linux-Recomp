CC's DOAX2 Linux Recomp v1.1.3 - native Linux x86_64 port of Dead or Alive Xtreme 2 (Xbox 360)

This package does NOT include the game. You need your own copy of
Dead or Alive Xtreme 2 for the Xbox 360 (retail disc, title ID 544307D2).

1. Extract your Xbox 360 disc (for example with scripts/extract-iso.py from
   the source repository) into "extracted game files here" (or "game"), so
   that default.xex sits directly inside it.
2. Run "./CCs-DOAX2-Linux-Recomp-Launcher" (navigable by mouse, keyboard, or
   SDL3 gamepad), choose 30 FPS or 60 FPS, and press PLAY DOAX2 (or LAUNCH
   DOAX2). The main screen reads your active vacation save read-only to display
   character portraits, dynamic per-girl backgrounds, and Morning/Evening/Night
   beach previews:
   - GRAPHICS SETTINGS: resolution, fullscreen, resolution scale, Vulkan
     (Native) or Vulkan (Emulated) renderer, GPU selector, MSAA mode,
     character shadows, FXAA, texture filtering, and Guest V-Sync.
   - SETTINGS: Continuous Music Playback, Winnings Multiplier, FPS overlay,
     diagnostic logging, and the logs folder.
   - PHOTO SETTINGS: Save Photos to PC (full-resolution PNGs of your in-game
     photos in the "photos" folder), Photo FXAA, and 1.5x Supersampled Photos.
   - INPUT CONTROLS: keyboard keys and player 1 controller buttons (SDL3).
   - SAVE EDITOR: money, inventories, collections, play time, and the
     VACATION tab (vacation day/time, minigame tickets, and 8 Force Minigame
     Available presets). Nothing is written until you press SAVE; BACKUP
     SAVE... copies your saves to a folder you choose and INFORMATION
     explains every button.
   - MOD MANAGER: drop per-mod subfolders into "mods/" (with a mod.toml
     inside), toggle mods ON/OFF, set #1 top-wins load order, switch profiles,
     use SAFE MODE to bypass all mods, configure per-mod OPTIONS...,
     browse/extract vanilla archive entries, or generate starter mod templates.
     Four official example mods are included in "mods/":
     "volleyball-camera-views", "cpu-difficulty", "slot-machine-odds", and
     "pool-hopping-prompts".
   Press ? next to an option for an explanation; changes are saved
   automatically in config/launcher.ini.
3. Saves are stored in the "userdata" folder next to the launcher, and photos
   saved to PC in the "photos" folder. Every time the launcher opens it copies
   "userdata" to "save-backup", replacing the previous backup.

Requirements: 64-bit x86_64 Linux (AVX2 CPU), a Vulkan 1.3+ graphics card with
current drivers (NVIDIA proprietary, AMD Mesa RADV, or Intel Mesa ANV), GTK 3,
Cairo, Pango, SDL3, and PipeWire/PulseAudio/ALSA.

Controls: Xbox, PlayStation, Switch, and standard Linux controllers work; the
bottom face button (Xbox A, PlayStation Cross, Switch B) confirms. The
keyboard works as a controller too: Enter = Start, Space = A,
Backspace = B, W A S D = left stick, arrow keys = D-pad. Change keys and
controller buttons on the launcher's INPUT CONTROLS page. Press F8 in-game to
open Mod Controls when mods are enabled.

Network: neither the game nor the launcher uses the internet or your local
network. Every guest network call is blocked by default, and no port is opened.

Reporting problems: include the newest file(s) from out/game/logs
(doax2_<number>.log). Never share game files.

Not affiliated with or endorsed by Koei Tecmo, Team NINJA or Microsoft.
The character backgrounds and beach previews shown in the launcher belong to
Koei Tecmo.
License: LICENSE (port code, BSD 3-Clause) and THIRD-PARTY-NOTICES.md.
Source code: https://github.com/Synergyart/CCs-DOAX2-Linux-Recomp
