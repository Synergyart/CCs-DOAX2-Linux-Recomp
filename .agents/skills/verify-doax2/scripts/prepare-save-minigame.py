#!/usr/bin/env python3
import argparse
import os
import pathlib
import stat
import struct
import sys
import tempfile

SAVE_SIZE = 51200
VALIDATOR_FLAG_OFFSETS = (87, 89, 93, 97, 101)
VALIDATOR_MAGIC_OFFSET = 108
VALIDATOR_MAGIC_VALUE = 50104

GIRL_COUNT = 9
GIRL_STRIDE = 312
NO_GIRL = 254

MONEY_OFFSET = 26396
CASINO_MIN_MONEY = 10000
LOCATION_OFFSET = 31461
PARTNER_OFFSET = 31462
HOTEL_OFFSET = 31479
TICKETS_OFFSET = 31480
TIME_SLOT_OFFSET = 38951
SHADOW_TIME_SLOT_OFFSET = 38952
ACTIVE_CHAR_OFFSET = 38953
LAST_GIRL_OFFSET = 38954
EVENT_FLAGS_OFFSET = 38958
EVENT_FLAGS_COUNT = 9

TICKET_BUTT_BATTLE = 0x01
TICKET_TUG_OF_WAR = 0x02
TICKET_BEACH_FLAGS = 0x04
TICKET_WATER_SLIDE = 0x08
TICKET_ALL_MASK = 0x0F

CHAR_TO_GIRL = (
    0, 0, 0, 0, 0,
    1, 0, 2, 0, 0,
    8, 0, 3, 4, 0,
    6, 0, 0, 0, 0,
    7, 5, 0, 0, 0,
)

GIRL_TO_CHAR = (1, 5, 7, 12, 13, 21, 15, 20, 10)

GIRL_NAMES = (
    "Tina",
    "Kasumi",
    "Helena",
    "Lei Fang",
    "Ayane",
    "Hitomi",
    "Lisa",
    "Christie",
    "Kokoro",
)

TOD_NAMES = ("Morning", "Noon", "Evening", "Night")

LOCATION_NAMES = {
    0: "Niki Beach",
    1: "Tranquil Beach",
    2: "Brilliant Jungle",
    3: "Bass Island",
    4: "Niki Marina",
    5: "Pool",
    11: "Hotel",
}

PRESETS = (
    "tug_of_war",
    "butt_battle",
    "pool_hopping",
    "water_slide",
    "beach_flags",
    "volleyball",
    "jet_ski",
    "casino",
    "unlock_tickets",
)


def is_within(path, root):
    try:
        return os.path.commonpath([str(path), str(root)]) == str(root)
    except ValueError:
        return False


def refuse_live_userdata(raw_path, allow_in_place):
    if allow_in_place:
        return
    repo_root = pathlib.Path(__file__).resolve().parents[4]
    live_roots = {
        pathlib.Path(os.path.normpath(str(repo_root / "userdata"))),
        (repo_root / "userdata").resolve(),
    }
    candidate = pathlib.Path(raw_path)
    abs_candidate = candidate if candidate.is_absolute() else (pathlib.Path.cwd() / candidate)
    norm_candidate = pathlib.Path(os.path.normpath(str(abs_candidate)))
    resolved_candidate = candidate.resolve()
    for live_root in live_roots:
        if is_within(norm_candidate, live_root) or is_within(resolved_candidate, live_root):
            raise ValueError(
                f"Refusing to modify save inside live userdata directory: {raw_path} "
                "(pass --allow-in-place to override)"
            )


def validate_ups_dat(buf):
    if len(buf) != SAVE_SIZE:
        raise ValueError(f"Invalid ups.dat size: {len(buf)} bytes (expected {SAVE_SIZE})")
    for off in VALIDATOR_FLAG_OFFSETS:
        if buf[off] not in (0, 1):
            raise ValueError(f"Invalid ups.dat header flag at offset {off}: {buf[off]}")
    magic = struct.unpack_from(">I", buf, VALIDATOR_MAGIC_OFFSET)[0]
    if magic != VALIDATOR_MAGIC_VALUE:
        raise ValueError(
            f"Invalid ups.dat header value at offset {VALIDATOR_MAGIC_OFFSET}: "
            f"{magic} (expected {VALIDATOR_MAGIC_VALUE})"
        )


def read_vacation_state(buf):
    time_slot = struct.unpack_from("b", buf, TIME_SLOT_OFFSET)[0]
    if time_slot < 0 or time_slot > 55:
        raise ValueError(f"No active vacation in ups.dat (time_slot={time_slot})")
    active_char = buf[ACTIVE_CHAR_OFFSET]
    if active_char in (254, 255) or active_char >= len(CHAR_TO_GIRL):
        raise ValueError(f"No valid active vacation girl in ups.dat (char_id={active_char})")
    player = CHAR_TO_GIRL[active_char]
    if player < 0 or player >= GIRL_COUNT or GIRL_TO_CHAR[player] != active_char:
        raise ValueError(f"No valid active vacation girl in ups.dat (char_id={active_char})")
    return time_slot, player


def read_partner(buf, girl):
    partner = buf[PARTNER_OFFSET + girl * GIRL_STRIDE]
    if partner < GIRL_COUNT and partner != girl:
        return partner
    return NO_GIRL


def set_symmetric_partner(buf, girl_a, girl_b):
    for g in range(GIRL_COUNT):
        if g == girl_a or g == girl_b:
            continue
        off = PARTNER_OFFSET + g * GIRL_STRIDE
        if buf[off] == girl_a or (girl_b != NO_GIRL and buf[off] == girl_b):
            buf[off] = NO_GIRL
    if girl_b == NO_GIRL:
        buf[PARTNER_OFFSET + girl_a * GIRL_STRIDE] = NO_GIRL
    else:
        buf[PARTNER_OFFSET + girl_a * GIRL_STRIDE] = girl_b
        buf[PARTNER_OFFSET + girl_b * GIRL_STRIDE] = girl_a


def unlock_girl_tickets(buf, girl):
    off = TICKETS_OFFSET + girl * GIRL_STRIDE
    buf[off] = (buf[off] & ~TICKET_ALL_MASK) | ((buf[off] | TICKET_ALL_MASK) & TICKET_ALL_MASK)


def unlock_all_tickets(buf):
    for g in range(GIRL_COUNT):
        unlock_girl_tickets(buf, g)


def set_time_slot(buf, day, tod):
    slot = (day - 1) * 4 + tod
    struct.pack_into("b", buf, TIME_SLOT_OFFSET, slot)
    struct.pack_into("b", buf, SHADOW_TIME_SLOT_OFFSET, slot)
    for i in range(EVENT_FLAGS_COUNT):
        buf[EVENT_FLAGS_OFFSET + i] = 1
    return slot


def ensure_other_girls(buf, player, partner, loc, min_count, max_count):
    others = [g for g in range(GIRL_COUNT) if g != player and g != partner]
    at_loc = [g for g in others if buf[LOCATION_OFFSET + g * GIRL_STRIDE] == loc]
    if len(at_loc) < min_count:
        for g in others:
            if g not in at_loc:
                buf[LOCATION_OFFSET + g * GIRL_STRIDE] = loc
                at_loc.append(g)
                if len(at_loc) >= min_count:
                    break
    if max_count is not None and len(at_loc) > max_count:
        fallback_loc = 1 if loc == 0 else 0
        for g in at_loc[max_count:]:
            buf[LOCATION_OFFSET + g * GIRL_STRIDE] = fallback_loc
        at_loc = at_loc[:max_count]
    return at_loc


def apply_preset(buf, preset):
    time_slot, player = read_vacation_state(buf)
    cur_day = (time_slot // 4) + 1
    cur_tod = time_slot % 4
    safe_day = min(max(cur_day, 2), 13)

    if preset == "unlock_tickets":
        unlock_all_tickets(buf)
        partner = read_partner(buf, player)
        tickets = buf[TICKETS_OFFSET + player * GIRL_STRIDE]
        partner_label = GIRL_NAMES[partner] if partner != NO_GIRL else "none"
        return (
            f"Prepared ups.dat for {preset}: location=unchanged "
            f"day={cur_day} {TOD_NAMES[cur_tod]} player={GIRL_NAMES[player]} "
            f"partner={partner_label} opponents=unchanged tickets=0x{tickets:02X}"
        )

    unlock_girl_tickets(buf, player)

    partner = read_partner(buf, player)
    if preset == "volleyball":
        if partner == NO_GIRL:
            partner = next(
                (
                    g
                    for g in range(GIRL_COUNT)
                    if g != player and buf[LOCATION_OFFSET + g * GIRL_STRIDE] != 0
                ),
                None,
            )
            if partner is None:
                partner = next(g for g in range(GIRL_COUNT) if g != player)
        set_symmetric_partner(buf, player, partner)
    else:
        set_symmetric_partner(buf, player, partner)

    if preset == "casino":
        set_time_slot(buf, safe_day, 3)
        hotel_off = HOTEL_OFFSET + player * GIRL_STRIDE
        if buf[hotel_off] == 0 or buf[hotel_off] > 3:
            buf[hotel_off] = 1
        hotel_id = buf[hotel_off]
        money_off = MONEY_OFFSET + player * 4
        money = struct.unpack_from(">I", buf, money_off)[0]
        if money < CASINO_MIN_MONEY:
            money = CASINO_MIN_MONEY
            struct.pack_into(">I", buf, money_off, money)
        tickets = buf[TICKETS_OFFSET + player * GIRL_STRIDE]
        partner_label = GIRL_NAMES[partner] if partner != NO_GIRL else "none"
        return (
            f"Prepared ups.dat for {preset}: location={LOCATION_NAMES[11]} (11) "
            f"day={safe_day} {TOD_NAMES[3]} player={GIRL_NAMES[player]} "
            f"partner={partner_label} opponents=none hotel={hotel_id} "
            f"money={money} tickets=0x{tickets:02X}"
        )

    daytime_specs = {
        "tug_of_war": (5, 1, None),
        "butt_battle": (5, 1, None),
        "pool_hopping": (5, 1, None),
        "water_slide": (2, 0, None),
        "beach_flags": (0, 1, None),
        "volleyball": (0, 2, 2),
        "jet_ski": (4, 1, None),
    }
    target_loc, min_others, max_others = daytime_specs[preset]
    set_time_slot(buf, safe_day, 1)
    opponents = ensure_other_girls(buf, player, partner, target_loc, min_others, max_others)
    tickets = buf[TICKETS_OFFSET + player * GIRL_STRIDE]
    partner_label = GIRL_NAMES[partner] if partner != NO_GIRL else "none"
    opp_label = ",".join(GIRL_NAMES[g] for g in opponents) if opponents else "none"
    return (
        f"Prepared ups.dat for {preset}: location={LOCATION_NAMES[target_loc]} ({target_loc}) "
        f"day={safe_day} {TOD_NAMES[1]} player={GIRL_NAMES[player]} "
        f"partner={partner_label} opponents={opp_label} tickets=0x{tickets:02X}"
    )


def write_atomic(target, buf, mode):
    fd, tmp_path = tempfile.mkstemp(prefix=".ups.dat.", suffix=".tmp", dir=str(target.parent))
    try:
        with os.fdopen(fd, "wb") as out:
            out.write(buf)
            out.flush()
            os.fsync(out.fileno())
        os.chmod(tmp_path, mode)
        os.replace(tmp_path, target)
    except Exception:
        try:
            os.unlink(tmp_path)
        except OSError:
            pass
        raise


def main(argv):
    parser = argparse.ArgumentParser(
        description="Prepare a scratch DOAX2 ups.dat save for minigame verification."
    )
    parser.add_argument("ups_dat_path", help="Path to scratch ups.dat file")
    parser.add_argument("preset", choices=PRESETS, help="Minigame preset to prepare")
    parser.add_argument(
        "--allow-in-place",
        action="store_true",
        help="Allow modifying a save inside the repository userdata directory",
    )
    args = parser.parse_args(argv)

    try:
        refuse_live_userdata(args.ups_dat_path, args.allow_in_place)
        target = pathlib.Path(args.ups_dat_path).resolve()
        if not target.is_file():
            raise ValueError(f"Save file not found: {args.ups_dat_path}")
        orig_mode = stat.S_IMODE(target.stat().st_mode)
        buf = bytearray(target.read_bytes())
        validate_ups_dat(buf)
        status = apply_preset(buf, args.preset)
        write_atomic(target, buf, orig_mode)
    except Exception as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1

    print(status)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
