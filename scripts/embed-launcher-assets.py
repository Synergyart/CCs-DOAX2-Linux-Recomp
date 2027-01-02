#!/usr/bin/env python3
import os
import pathlib
import sys


def read_version(version_path: pathlib.Path) -> str:
    if not version_path.is_file():
        raise SystemExit(f"error: VERSION file not found: {version_path}")
    lines = [line.strip() for line in version_path.read_text(encoding="utf-8").splitlines() if line.strip()]
    if not lines:
        raise SystemExit(f"error: VERSION file is empty: {version_path}")
    text = lines[0]
    return text if text.startswith("v") else "v" + text


def write_byte_array(out, symbol: str, data: bytes) -> None:
    out.write(f"inline constexpr std::uint8_t {symbol}[{len(data)}] = {{\n")
    for offset in range(0, len(data), 24):
        chunk = data[offset : offset + 24]
        out.write("  " + ",".join(f"0x{byte:02x}" for byte in chunk) + ",\n")
    out.write("};\n\n")


def main() -> int:
    if len(sys.argv) < 3:
        sys.stderr.write(
            "Usage: embed-launcher-assets.py <output_header> <resources_launcher_dir> [version_file]\n"
        )
        return 2

    output_path = pathlib.Path(sys.argv[1])
    resources_dir = pathlib.Path(sys.argv[2])
    version_path = (
        pathlib.Path(sys.argv[3])
        if len(sys.argv) >= 4
        else resources_dir.parent.parent / "VERSION"
    )

    version_str = read_version(version_path)
    asset_specs = [
        ("kAssetIconPng", "icon.png"),
        ("kAssetBgTinaJpg", "backgrounds/tina.jpg"),
        ("kAssetBgKasumiJpg", "backgrounds/kasumi.jpg"),
        ("kAssetBgHelenaJpg", "backgrounds/helena.jpg"),
        ("kAssetBgLeifangJpg", "backgrounds/leifang.jpg"),
        ("kAssetBgAyaneJpg", "backgrounds/ayane.jpg"),
        ("kAssetBgHitomiJpg", "backgrounds/hitomi.jpg"),
        ("kAssetBgLisaJpg", "backgrounds/lisa.jpg"),
        ("kAssetBgChristieJpg", "backgrounds/christie.jpg"),
        ("kAssetBgKokoroJpg", "backgrounds/kokoro.jpg"),
        ("kAssetPreviewMorningJpg", "preview_morning.jpg"),
        ("kAssetPreviewEveningJpg", "preview_evening.jpg"),
        ("kAssetPreviewNightJpg", "preview_night.jpg"),
        ("kAssetControllerPng", "controller.png"),
        ("kAssetPhotoSupersampleJpg", "photo_supersample_example.jpg"),
        ("kAssetPhotoFxaaJpg", "photo_fxaa_example.jpg"),
    ]
    assets = [(symbol, (resources_dir / filename).read_bytes()) for symbol, filename in asset_specs]

    output_path.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = output_path.with_suffix(output_path.suffix + ".tmp")
    with tmp_path.open("w", encoding="utf-8", newline="\n") as out:
        out.write("#pragma once\n")
        out.write("#include <cstddef>\n")
        out.write("#include <cstdint>\n\n")
        out.write("namespace doax2_launcher_assets {\n\n")
        escaped_ver = version_str.replace("\\", "\\\\").replace('"', '\\"')
        out.write(f'inline constexpr const char* kVersion = "{escaped_ver}";\n\n')
        for symbol, payload in assets:
            write_byte_array(out, symbol, payload)
        out.write("}\n")
    os.replace(tmp_path, output_path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
