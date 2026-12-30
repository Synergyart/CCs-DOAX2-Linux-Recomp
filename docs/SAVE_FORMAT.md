# DOAX2 save format (`ups.dat`)

The recomp stores the Xbox 360 save package unpacked, so the game data file
is a plain file:

    userdata/<profile XUID>/544307D2/00000001/ups.dat/ups.dat   (51,200 bytes)

On a real Xbox it sits inside a CON package; tools for the console must
extract and re-sign it. The recomp does not check signatures, so the file can
be edited in place. All values are big-endian. There is no checksum inside
the file.

Reverse engineered from "Dead or Alive Xtreme 2 - Save Editor" (2012, .NET),
by disassembling its `DoAX2` classes, and verified against a real save.

## Header

| Offset | Size | Field |
|---|---|---|
| 0x00 | 8 | profile XUID |
| 0x08 | ... | profile name, UTF-16BE |
| 0x70 (112) | u32 | total play time in milliseconds |

## Money

`26396 + girl * 4`: u32 per girl. Keep it at or below 9,999,999: players
report that 99,999,999 crashes the game.

Girl order (everywhere in the file): 0 Tina, 1 Kasumi, 2 Helena, 3 Lei Fang,
4 Ayane, 5 Hitomi, 6 Lisa, 7 Christie, 8 Kokoro.

## Inventories

`26436 + girl * 408`: 51 slots of 8 bytes. The game shows only slots 1-48
(indices 0-47); items placed in slots 49-51 exist in the file but never
appear in game.

| Bytes | Field |
|---|---|
| 0-1 | item ID (0xFFFF = empty) |
| 2-3 | amount / counter (e.g. State-of-the-Art Camera) |
| 4 | state: 0 none, 1 (camera, seen in saves), 2 worn swimsuit, 3 worn accessory, 4 worn item, 10-19 present wrapped by Tina, Kasumi, Helena, Lei Fang, Ayane, Hitomi, Lisa, Christie, Kokoro, Zack |
| 5 | position, unique per girl (0-47 or 1-48 in real saves; 255 for empty slots and the slot 51 entry) |
| 6-7 | wrapping paper ID (706-755), kept after the present is opened |

Slot 51 (index 50) holds a special entry (values 767-770, order 255) that is not an
item. The old editor rewrote byte 5 with the slot number and only knew
wrapping papers 706-730; opening a slot whose wrapping is above 730 failed
(the "error on Kasumi": her starting ribbon has wrapping 741). Editors should
keep every byte they do not change.

Item IDs: 0 "Nude", 1-311 swimsuits, 312-487 accessories, 488-705 items.

## Collections

Entry per item: `34000 + id * 4` (4 bytes), where `id` is the same item ID
as in inventories. The collection lists skip some IDs: swimsuits are 1-311
and accessories 312-487 in order; the 143 collectable items are 488-607,
609-625, 627 and 691-695 (list position `488 + n`, then above 625 add 65,
above 624 add 2, above 607 add 1). IDs 608 (Volleyball), 626 (film),
628-690 (the "(Variant n)" sets) and 696-705 have no collection entry.

Each girl has a 2-bit status: 00 locked, 01 known (shown as an empty star),
11 unlocked (available in the collection).

| Byte | Bits 0-1 | Bits 2-3 | Bits 4-5 | Bits 6-7 |
|---|---|---|---|---|
| entry + 3 | Tina | Kasumi | Helena | Lei Fang |
| entry + 2 | Ayane | Hitomi | Lisa | Christie |
| entry + 1 | Kokoro | | | |

Swimsuit ranges by girl: Ayane 1-36, Kokoro 37-75, Christie 76-109,
Helena 110-141, Hitomi 142-175, Kasumi 176-211, Leifang 212-244,
Lisa 245-277, Tina 278-311.

## Vacation state, minigame tickets, and schedule

`ups.dat + 26392` (`0x6718`) maps directly onto guest RAM `0x83986D98`
(13,816 bytes, loaded and saved with `memcpy`).

### Per-girl vacation records (stride 312 bytes)

| `ups.dat` offset | Guest offset from `0x83986D98` | Type | Field |
|---|---|---|---|
| `31461 + g * 312` (`0x7AE5`) | `5069 + g * 312` | u8 | Current island location (`0` Niki Beach, `1` Tranquil Beach, `2` Brilliant Jungle, `3` Bass Island, `4` Niki Marina, `5` Pool, `6` Accessory Shop, `7` Sports Shop, `8` Zack of All Trades, `11` Hotel, `13` Radio Station, `14` none) |
| `31462 + g * 312` (`0x7AE6`) | `5070 + g * 312` | u8 | Partner girl index (`0-8`, or `254`/`0xFE` for none). Must stay symmetric on both girls (`partner[a] == b` and `partner[b] == a`, with no third girl pointing to either). |
| `31469 + g * 312 + other` (`0x7AED`) | `5077 + g * 312 + other` | u8[9] | Closeness / affection toward each girl (`0-100`) |
| `31479 + g * 312` (`0x7AF7`) | `5087 + g * 312` | u8 | Current hotel ID (`0` unset, `1-3` active hotel). Must be non-zero (`1-3`) at Night so auto-Hotel entry (`sub_826D3948`) succeeds. |
| `31480 + g * 312` (`0x7AF8`) | `5088 + g * 312` | u8 | Minigame ticket and unlock bitmask: `0x01` Butt Battle (item 693), `0x02` Tug-of-War (item 692), `0x04` Beach Flags (item 691), `0x08` Water Slide (item 694), `0x10` swimsuit completion flag. Editors must preserve bit `0x10` and upper bits when updating `0x0F`. |
| `31488 + g * 312` (`0x7B00`) | `5096 + g * 312` | u64 BE | Owned watercraft bitmask (items 628-690) |

### Active vacation schedule and flags

| `ups.dat` offset | Guest offset from `0x83986D98` | Type | Field |
|---|---|---|---|
| `38951` (`0x9827`) | `12559` | s8 | Vacation time slot (`-1`/`0xFF` = no active vacation; `0-55` = `(day - 1) * 4 + time_of_day`, where `day` is `1-14` and `time_of_day` is `0` Morning, `1` Noon, `2` Evening, `3` Night) |
| `38952` (`0x9828`) | `12560` | s8 | Shadow time slot; keep equal to `ups.dat + 38951` |
| `38953` (`0x9829`) | `12561` | u8 | Active vacation character ID (`254`/`255` = none; mapped via 25-byte guest table at `0x82BE4B58`, inverse table at `0x82BE4B74`) |
| `38954` (`0x982A`) | `12562` | u8 | Last played girl ID |
| `38958..38966` (`0x982E..0x9836`) | `12566..12574` | u8[9] | Scripted event consumed flags (`1` = consumed). Matched by `sub_826CC098` against the 9-entry table at `0x82AB070C` with time slots `{0, 0, 0, 0, 0, 1, 2, 3, 0}` (Day 1 events). |
| `39010..39013` (`0x9862..0x9865`) | `12618..12621` | u8[4] | Casino table limit indices |
| `39035..39043` (`0x987B..0x9883`) | `12643..12651` | u8[9] | Equipped watercraft index per girl (`0-62`) |

### Active character ID to girl index mapping (`0x82BE4B58` / `0x82BE4B74`)

Verified from `game/default.xex` (`sub_826CA8B0` reads `0x82BE4B58[0..24]`, vacation start writes `0x82BE4B74[0..8]`):

- `0x82BE4B58[0..24]`: `{0, 0, 0, 0, 0, 1, 0, 2, 0, 0, 8, 0, 3, 4, 0, 6, 0, 0, 0, 0, 7, 5, 0, 0, 0}`
- Valid playable character IDs (`0x82BE4B74[0..8]`):
  - `1` -> `0` (Tina)
  - `5` -> `1` (Kasumi)
  - `7` -> `2` (Helena)
  - `12` -> `3` (Lei Fang)
  - `13` -> `4` (Ayane)
  - `21` -> `5` (Hitomi)
  - `15` -> `6` (Lisa)
  - `20` -> `7` (Christie)
  - `10` -> `8` (Kokoro)

### Minigame availability rules on Continue Vacation

Continue Vacation (`sub_826CE3D0`) does not re-run the girl-location scheduler
(`sub_826B9290`), so edits to `ups.dat` arrive on the Island Map / Hotel intact:

- **Pool Hopping**: Daytime, Pool (`loc 5`), always available.
- **Butt Battle**: Daytime, Pool (`loc 5`), ticket bit `0x01`, and `other_count > 0 || partner != 254`.
- **Tug-of-War**: Daytime, Pool (`loc 5`), ticket bit `0x02`, and `other_count > 0 || partner != 254`.
- **Beach Flags**: Daytime, Niki Beach (`loc 0`), Tranquil Beach (`loc 1`), or Bass Island (`loc 3` at Noon), ticket bit `0x04`, and `other_count > 0 || partner != 254`.
- **Water Slide**: Daytime, Brilliant Jungle (`loc 2`), ticket bit `0x08` (solo).
- **Beach Volleyball**: Daytime, Niki Beach (`loc 0`, plus `1, 2, 3, 5, 10`), `partner != 254`, and `other_count == 2` (exact 2 non-player/non-partner girls at that location).
- **Marine Race**: Daytime, Niki Marina (`loc 4`), and `other_count > 0 || partner != 254`.
- **Casino**: Night (`time_of_day == 3`), Hotel (`loc 11`, `hotel_id` in `1-3`), and player money `>= 100` (save presets bump to at least `10,000`).
