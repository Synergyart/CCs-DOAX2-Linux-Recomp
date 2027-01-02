# mods/

Drop each Dead or Alive Xtreme 2 mod into its own subfolder here (`mods/<mod-name>/`) with a `mod.toml` manifest inside it, then enable and order your mods from the **MOD MANAGER** menu in `CCs-DOAX2-Linux-Recomp-Launcher`.

Core game files in `game/` and the recompiled runtime are never modified on disk: turning a mod off (or enabling **SAFE MODE**) restores vanilla behavior immediately.

See [docs/ModManager.md](../docs/ModManager.md) for the full player guide, `mod.toml` schema, asset override rules, Post-FX shaders, and Lua 5.4 scripting API.

## Bundled Example Mods

Four official example mods are included in this repository to show how camera, gameplay, Casino, and 3D-projected HUD mods work:

- [volleyball-camera-views/](volleyball-camera-views/README.md): Selectable live-match Beach Volleyball cameras (`Back View`, `In-Game View`, `Top View` with `Behind Court` and `Broadcast Side` styles, plus `F6` quick-cycle and camera-relative controls).
- [cpu-difficulty/](cpu-difficulty/README.md): Configurable CPU AI difficulty (`Chill`, `Normal`, `Hard`) across all 6 player-vs-CPU minigames with per-minigame toggles and human/partner isolation.
- [slot-machine-odds/](slot-machine-odds/README.md): Adjustable winning and jackpot odds (`Boosted`, `Lucky`, `Jackpot Fever`, `Vanilla`) and jackpot focus modes (`3-Girl` and `777`) across all 9 Casino slot machines with optional penalty suppression and automatic vanilla restore.
- [pool-hopping-prompts/](pool-hopping-prompts/README.md): Floating 3D-projected Xbox 360 button badges (`A`/`B`/`X`/`Y` with `TAP`/`HOLD` pills and water-gap promotion) directly above upcoming Pool Hopping pads.

All other subfolders you place inside `mods/` are ignored by git so your personal mods are never committed. Never commit copyrighted game assets or extracted archive files.
