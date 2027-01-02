# Third-party notices

DOAX2 Recomp is built on the ReXGlue SDK and the libraries it bundles. Each
component keeps its own license. The full license texts are in the SDK checkout
(`sdk/rexglue-sdk/LICENSE` and the license file in each
`sdk/rexglue-sdk/thirdparty/<component>/` folder) and in the source archive
attached to every release.

## Not included

Dead or Alive Xtreme 2 and all of its code, data, audio, video and trademarks
belong to their respective owners (Koei Tecmo / Team NINJA). No game code,
data, audio or video is in this repository or in its releases; you must
provide your own copy of the game. The launcher embeds Dead or Alive character
backgrounds (`resources/launcher/backgrounds/*.jpg`) and beach previews
(`resources/launcher/preview_{morning,evening,night}.jpg`), whose characters
and artwork belong to Koei Tecmo and are not licensed under this project's
license. The game logo at the top of the README
(`resources/readme/doax2-logo.png`) also belongs to Koei Tecmo and is not
licensed under this project's license. This project is not affiliated with or
endorsed by Koei Tecmo or Microsoft.

## Upstream DOAX2 Recomp

- **DOAX2 Recomp** (upstream static recompilation port of Dead or Alive Xtreme 2),
  BSD 3-Clause, Copyright (c) 2026, DOAX2 Recomp contributors. This Linux-only
  port builds upon the upstream port's 60 FPS hooks, native marker architecture,
  and save-format reverse engineering while retaining the upstream BSD 3-Clause
  notice in `LICENSE`.

## ReXGlue SDK

- **ReXGlue SDK** v0.10.0 (`sdk/rexglue-sdk`, git submodule of
  https://github.com/rexglue/rexglue-sdk), BSD 3-Clause, Copyright (c) 2026
  Tom Clay. Portions derived from the **Xenia** project, BSD 3-Clause,
  Copyright (c) 2022 Ben Vanik and Xenia project contributors.
  This project's changes to the SDK are in
  `patches/rexglue-sdk/0001-doax2-linux-runtime.patch` (same license).

## Components in the Linux runtime (`librexruntime.so`, `librexgpu-xenos.so`, `doax2`)

| Component | License |
|---|---|
| FFmpeg (libavcodec / libavutil, audio decoding; built without `--enable-gpl`) | LGPL 2.1 or later |
| libmspack | LGPL 2.1 |
| SDL 3 | zlib |
| {fmt} | MIT |
| spdlog | MIT |
| toml++ | MIT |
| SIMDe | MIT |
| xxHash | BSD 2-Clause |
| aes_128 | MIT |
| tiny-AES-c | Unlicense (public domain) |
| crypto (TinySHA1, DES, RC4, Rijndael, SHA-256) | see `thirdparty/crypto` (DES: see `thirdparty/crypto/des/LICENSE`) |
| Dear ImGui | MIT |
| stb_image | MIT or public domain |
| o1heap | MIT |
| disruptorplus | MIT |
| Vulkan Headers | Apache 2.0 / MIT |
| Vulkan Memory Allocator | MIT |
| Vulkan Loader | Apache 2.0 |
| SPIR-V Headers | MIT (Khronos) |
| SPIR-V Tools | Apache 2.0 |
| glslang | BSD 3-Clause and others (see its LICENSE.txt) |
| Tracy (profiling builds only) | BSD 3-Clause |
| RenderDoc in-app API header | MIT |
| Lua 5.4.7 (vendored in `thirdparty/lua-5.4/`, Copyright (C) 1994-2024 Lua.org, PUC-Rio) | MIT |

## Dynamically linked Linux system libraries (`CCs-DOAX2-Linux-Recomp-Launcher`, `doax2`)

The native Linux binaries dynamically link standard system libraries provided by
the host Linux distribution (not bundled in this repository):

| Component | License |
|---|---|
| GTK 3, GDK-Pixbuf, Pango, GLib | LGPL 2.1 or later |
| Cairo | LGPL 2.1 or MPL 1.1 |
| SDL 3 | zlib |
| Vulkan ICD Loader (`libvulkan.so.1`) | Apache 2.0 |

## Build-time tools and upstream SDK thirdparty components

These components are present in the upstream `sdk/rexglue-sdk/thirdparty/`
submodule (used only at codegen/build time or unused on Linux):

| Component | License |
|---|---|
| PowerPC disassembler (`thirdparty/disasm`, from GNU binutils), used by the `rexglue` code generator | GPL 2.0 or later |
| CLI11 | BSD 3-Clause |
| inja | MIT |
| Catch2 | Boost Software License 1.0 |
| utfcpp | Boost Software License 1.0 |
| DXBC checksum (`thirdparty/dxbc`) | see `thirdparty/dxbc` |
| DirectX Shader Compiler headers (`thirdparty/dxc`) | University of Illinois / LLVM |
| MoltenVK (`thirdparty/moltenvk`, macOS only) | Apache 2.0 |

## LGPL source availability

FFmpeg and libmspack are linked into `librexruntime.so`. The complete
corresponding source, including the SDK submodule, its third-party submodules,
and this project's Linux patch, is provided with each release so the runtime
can be rebuilt and relinked with modified versions of these libraries.

This table was compiled from the license files in the SDK checkout; the
license files themselves are authoritative.
