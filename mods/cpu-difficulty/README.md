# CPU Difficulty

Official example gameplay mod for CC's DOAX2 Linux Recomp. It adjusts CPU AI reaction speed, decision delays, and aggressiveness across all 6 player-vs-CPU minigames without affecting the human player or your volleyball partner.

## Difficulty Levels

- **Chill (default)**: Gives the player more breathing room. Opponents react more slowly, take longer between decisions, and play less aggressively while still keeping rallies and races active.
- **Normal**: Exact untouched vanilla DOAX2 difficulty. Every modified AI table and live match slot is restored byte-for-byte to its original retail values.
- **Hard**: Faster CPU reactions, shorter cooldowns, tighter timing, and stronger offense.

## Supported Minigames

All 6 player-vs-CPU minigames are supported and can be toggled individually:

- **Beach Volleyball**: Adjusts opposing team AI profile and difficulty level (`0x82B1CD58` and `0x83947C70`) while isolating the human player and the human team's AI partner so your teammate is never weakened.
- **Marine Race (Jet Ski)**: Tunes CPU speed/acceleration tables, collision stun recovery, rubber-banding bands, and active racer speed/acceleration slots (`1..3`, never human slot `0`).
- **Pool Hopping**: Tunes CPU hop wait frames (`wmin`/`wmax`), speed divisor (safely clamped `>= 100`), and double-hop probability.
- **Tug of War**: Tunes CPU reaction percentage, cooldown windows, and button-mash burst counts.
- **Butt Battle**: Tunes CPU counter rate, cooldown frames, and follow-up strike rates.
- **Beach Flags**: Tunes CPU start delay, sprint mash cadence, dive threshold, and per-mash speed gain across all 5 opponent tiers.

Solo activities (Water Slide, Hopping/Photo sessions) and Casino table games (Poker, Blackjack, Roulette, Slots) have no reaction-based CPU opponent and are left completely untouched.

## Controls and Options

- **Launcher**: Open the **MODS** page, enable `CPU Difficulty`, and click **OPTIONS...** to choose the default difficulty (`Chill`, `Normal`, `Hard`) and toggle each minigame on or off.
- **In-Game Overlay (`F8`)**: Press `F8` to open Mod Controls and open the **Script Controls** tab to switch difficulty or toggle individual minigames live without restarting.

## How It Works (Modder Reference)

Files in `mods/cpu-difficulty/`:

- `mod.toml`: Declares `lua_script = true` and registers one choice option (`difficulty`) plus 6 per-minigame boolean toggles (`volleyball`, `jetski`, `pool_hopping`, `tug_of_war`, `butt_battle`, `beach_flags`).
- `scripts/cpu_difficulty.lua`: Demonstrates safe runtime tuning through the sandboxed `doax2.memory`, `doax2.options`, and `doax2.ui` APIs:
  - **Vanilla snapshotting and hot-reload safety**: On first frame after guest memory is ready, `try_capture_vanilla_snapshot()` captures the original retail AI tables. If the script is hot-reloaded mid-session while modified values are already in memory, sentinel checks detect the modified state and fall back to the verified XEX retail baseline so **Normal** always restores exact vanilla values.
  - **Per-minigame toggling**: Disabling a minigame checkbox writes its captured vanilla values back to guest RAM immediately while keeping other enabled minigames on the chosen difficulty.
  - **Human and partner isolation**: In Beach Volleyball, `tick_volleyball_live()` detects the human team (`0x833B8520` / `0x839528FC`), assigns custom profile slot `0` (Chill) or `9` (Hard) exclusively to opposing team slots, and shifts an AI partner away from slot `0`/`9` if needed so only opponents use the modified profile. In Marine Race, live speed scaling only writes racer indices `1..3` (`0x834C12A0`), leaving human racer `0` untouched.
