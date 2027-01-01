# Slot Machine Odds

Increases the odds of hitting winning combinations and top jackpots (3-Girl and 777) across all 9 Casino slot machines in DOAX2, with live `F8` controls and instant vanilla restore.

## Features

- **4 Odds Presets** (configure in Launcher `OPTIONS...` or live in-game via `F8` -> `Script Controls`):
  - **Boosted** (default): ~42% jackpot/win rate on every spin.
  - **Lucky**: ~70% win rate on every spin.
  - **Jackpot Fever**: ~95% win rate on every spin.
  - **Vanilla**: Restores the exact original game tables immediately.
- **4 Jackpot Focus Modes**:
  - **Top Jackpots (3-Girl & 777)** (default): Heavily favors each machine's Tier 1 and Tier 2 jackpots while keeping occasional smaller wins.
  - **Top Jackpot Only (Tier 1)**: Focuses all winning spins onto Combo #0 (3x Girl on 8 of 9 machines, 200x Top Jackpot on Lei Fang).
  - **Second Jackpot Only (Tier 2)**: Focuses all winning spins onto Combo #1 (Green 777 on Helena, 3x Lei Fang on Lei Fang, Mermaid Kasumi on Kasumi, Bass on Tina, Mt. Fuji on Kokoro, Lion on Hitomi).
  - **All Positive Wins**: Boosts every positive-payout combination across the paytable.
- **Suppress Penalty Spins** (default: enabled): Zeroes out negative-payout penalty combos (such as Zack and Bomb penalties on Ayane, Kokoro, Christie, and Tina) while a non-Vanilla preset is active.
- **Non-Destructive & Fully Reversible**: Snapshots the original in-memory tables on load and restores every byte automatically when switching back to `Vanilla`, reloading via `F8`, or exiting the game (`on_unload()`).

## Supported Slot Machines

| Slot Index | Girl Machine | Tier 1 Jackpot (Combo #0) | Tier 2 Jackpot (Combo #1) | Notes |
| --- | --- | --- | --- | --- |
| 0 | Ayane | 300x (3x Ayane) | 200x | Has penalty combo (suppressed when enabled) |
| 1 | Kokoro | 300x (3x Kokoro) | 200x (Mt. Fuji) | Has Bomb penalty combos |
| 2 | Lisa | 400x (3x Lisa) | 300x | No penalties |
| 3 | Christie | 1000x (3x Christie) | 500x | High-roller machine (requires 1.5M chips) |
| 4 | Lei Fang | 200x | 150x (3x Lei Fang) | Default center machine; no penalties |
| 5 | Helena | 700x (3x Helena) | 500x (Green 777) | No penalties |
| 6 | Hitomi | 200x (3x Hitomi) | 100x (Lion) | No penalties |
| 7 | Tina | 300x (3x Tina) | 200x (Bass) | Has Zack penalty combos |
| 8 | Kasumi | 200x (3x Kasumi) | 100x (Mermaid Kasumi) | No penalties |

## How It Works (Modder Reference)

- DOAX2 runs a 2-stage slot machine RNG in writable `.data` tables referenced via `0x82D69168` (9 weight/percentage tables of 9 entries + sentinel `39321`) and `0x82D69144` (9 paytables of 9 entries + sentinel `153`).
- Stage 1 picks candidate combo `c` (`0..8`) proportionally to `weight[c]`.
- Stage 2 accepts the spin as a win using `fixed_pct[c]` (`1..100%`) whenever `fixed_pct[c] > 0`, preserving all native reel-spin, stop, reach, audio, and payout animations with zero core binary modifications.
- The script reads the live pointer tables, verifies both table sentinels before writing, snapshots all `9 x 9` vanilla `{weight, fixed_pct}` records, and restores them on `Vanilla` or `on_unload()`.
