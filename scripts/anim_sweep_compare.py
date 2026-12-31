"""Compare two Niki Marina intro jet-rate scans produced with
--doax2_native60_counter_scan=true --doax2_native60_anim_sweep=true.

Parses "DOAX2 native60 jet rate ADDRESS v0 d1 d2" lines from game logs
(or plain 4-column "ADDRESS v0 d1 d2" files) and reports words that start
and end near the same values in both runs but advance earlier at 60 FPS.

usage: python3 scripts/anim_sweep_compare.py doax2_60.log doax2_30.log
"""
import collections
import os
import re
import sys

LOGS = os.path.join(os.path.dirname(__file__), '..', 'out', 'game', 'logs')
LOG_LINE_RE = re.compile(
    r'DOAX2 native60 jet rate ([0-9A-Fa-f]{8})\s+(\S+)\s+(\S+)\s+(\S+)'
)
PLAIN_LINE_RE = re.compile(r'^\s*([0-9A-Fa-f]{8})\s+(\S+)\s+(\S+)\s+(\S+)\s*$')


def load(name):
    path = name if os.path.exists(name) else os.path.join(LOGS, name)
    data = {}
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = LOG_LINE_RE.search(line) or PLAIN_LINE_RE.match(line)
            if not m:
                continue
            a, v0, d1, d2 = m.groups()
            data[int(a, 16)] = (float(v0), float(d1), float(d2))
    return data


def main():
    if len(sys.argv) != 3:
        sys.exit('usage: python3 scripts/anim_sweep_compare.py <60_log> <30_log>')
    a, b = load(sys.argv[1]), load(sys.argv[2])
    rows = []
    for k in set(a) & set(b):
        v0a, d1a, d2a = a[k]
        v0b, d1b, d2b = b[k]
        ta, tb = d1a + d2a, d1b + d2b
        if not (0.05 < abs(ta) < 1e4 and 0.05 < abs(tb) < 1e4):
            continue
        if abs(v0a - v0b) > 0.08 * max(1, abs(v0b)):
            continue  # different start
        if abs(ta - tb) > 0.25 * max(abs(ta), abs(tb)):
            continue  # different total change
        if abs(d1a) + abs(d2a) > 1.3 * abs(ta) or abs(d1b) + abs(d2b) > 1.3 * abs(tb):
            continue  # not monotonic
        early = d1a / ta - d1b / tb  # fraction done by snapshot 2, 60 minus 30
        if early > 0.35:
            rows.append((early, k, a[k], b[k]))
    rows.sort(key=lambda r: r[1])
    pages = collections.Counter(r[1] >> 16 for r in rows)
    print(f'{len(rows)} early words; by 64 KB page:')
    print(' '.join(f'{p << 16:08X}:{n}' for p, n in sorted(pages.items())))
    for early, k, ra, rb in rows[:400]:
        print(f'{k:08X} early {early:.2f}  60: {ra[0]:.4g} {ra[1]:+.4g} {ra[2]:+.4g}'
              f'  30: {rb[0]:.4g} {rb[1]:+.4g} {rb[2]:+.4g}')


if __name__ == '__main__':
    main()
