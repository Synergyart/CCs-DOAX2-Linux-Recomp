#!/usr/bin/env python3
import argparse
import hashlib
import os
import struct
import sys

SECTOR_SIZE = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
PARTITION_OFFSETS = (0x0, 0x0FD90000, 0x02080000, 0x18300000)
EXPECTED_XEX_SHA256 = "c4a14853e1f7af951be34f380604113703638780b36d5e74e674fe7431992870"


def find_partition(f, iso_size):
    for base in PARTITION_OFFSETS:
        hdr_off = base + 32 * SECTOR_SIZE
        if hdr_off + SECTOR_SIZE > iso_size:
            continue
        f.seek(hdr_off)
        sec = f.read(SECTOR_SIZE)
        if len(sec) == SECTOR_SIZE and sec[:20] == MAGIC and sec[2028:2048] == MAGIC:
            root_sector, root_size = struct.unpack("<II", sec[20:28])
            return base, root_sector, root_size
    raise RuntimeError("No valid Xbox 360 XDVDFS partition found in ISO")


def parse_directory(f, base, sector, size):
    if size == 0:
        return []
    f.seek(base + sector * SECTOR_SIZE)
    data = f.read(size)
    if len(data) != size:
        raise RuntimeError(f"Short directory read at sector {sector}")
    entries = []
    stack = [0]
    visited = set()
    while stack:
        off = stack.pop()
        if off in visited or off + 14 > size:
            continue
        visited.add(off)
        left, right, ent_sector, ent_size, attr, name_len = struct.unpack_from("<HHIIBB", data, off)
        if left == 0xFFFF and right == 0xFFFF and ent_sector == 0xFFFFFFFF:
            continue
        if off + 14 + name_len > size:
            continue
        name = data[off + 14 : off + 14 + name_len].decode("latin-1")
        if name not in ("", ".", "..") and "/" not in name and "\\" not in name:
            entries.append((name, ent_sector, ent_size, attr))
        if right != 0 and right != 0xFFFF:
            stack.append(right * 4)
        if left != 0 and left != 0xFFFF:
            stack.append(left * 4)
    return entries


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            chunk = f.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def extract_iso(iso_path, out_dir, list_only=False):
    iso_real = os.path.realpath(iso_path)
    out_real = os.path.realpath(out_dir)
    iso_size = os.path.getsize(iso_real)
    total_files = 0
    total_dirs = 0
    total_bytes = 0
    xex_path = None

    with open(iso_real, "rb") as f:
        base, root_sector, root_size = find_partition(f, iso_size)
        print(f"XDVDFS partition at 0x{base:X} (root sector {root_sector}, size {root_size})")
        queue = [("", root_sector, root_size)]
        while queue:
            rel_dir, d_sec, d_sz = queue.pop(0)
            if not list_only:
                target_dir = os.path.join(out_real, rel_dir) if rel_dir else out_real
                os.makedirs(target_dir, exist_ok=True)
            for name, e_sec, e_sz, attr in parse_directory(f, base, d_sec, d_sz):
                rel = os.path.join(rel_dir, name) if rel_dir else name
                if attr & 0x10:
                    total_dirs += 1
                    queue.append((rel, e_sec, e_sz))
                    continue
                file_off = base + e_sec * SECTOR_SIZE
                if file_off + e_sz > iso_size:
                    raise RuntimeError(f"Out of bounds file {rel}: offset 0x{file_off:X}, size {e_sz}")
                total_files += 1
                total_bytes += e_sz
                if list_only:
                    print(f"  {rel} ({e_sz} bytes)")
                    continue
                dst = os.path.realpath(os.path.join(out_real, rel))
                if not (dst == out_real or dst.startswith(out_real + os.sep)):
                    raise RuntimeError(f"Refusing path outside output directory: {rel}")
                if dst == iso_real:
                    raise RuntimeError("Refusing to overwrite source ISO file")
                f.seek(file_off)
                remaining = e_sz
                with open(dst, "wb") as out:
                    while remaining > 0:
                        chunk = f.read(min(remaining, 4 * 1024 * 1024))
                        if not chunk:
                            raise RuntimeError(f"Unexpected EOF extracting {rel}")
                        out.write(chunk)
                        remaining -= len(chunk)
                if rel.lower() == "default.xex":
                    xex_path = dst

    verb = "Listed" if list_only else "Extracted"
    print(f"{verb} {total_files} files across {total_dirs} directories ({total_bytes} bytes)")
    if not list_only:
        if xex_path and os.path.isfile(xex_path):
            digest = sha256_file(xex_path)
            status = "MATCH" if digest == EXPECTED_XEX_SHA256 else "MISMATCH"
            print(f"default.xex SHA-256: {digest} ({status})")
            if status != "MATCH":
                print(f"Expected SHA-256:   {EXPECTED_XEX_SHA256}", file=sys.stderr)
        else:
            print("Warning: default.xex not found at partition root", file=sys.stderr)


def main():
    parser = argparse.ArgumentParser(description="Extract Xbox 360 XDVDFS game partition from an ISO.")
    parser.add_argument("iso", help="Path to Xbox 360 ISO image")
    parser.add_argument("out_dir", nargs="?", default="game", help="Output directory (default: game)")
    parser.add_argument("--list", action="store_true", help="List files without extracting")
    args = parser.parse_args()
    if not os.path.isfile(args.iso):
        print(f"Error: ISO not found: {args.iso}", file=sys.stderr)
        sys.exit(1)
    extract_iso(args.iso, args.out_dir, list_only=args.list)


if __name__ == "__main__":
    main()
