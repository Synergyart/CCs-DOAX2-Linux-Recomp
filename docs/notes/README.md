# Development Notes Index

This directory contains a mix of current technical notes and archived Windows/D3D12 investigation logs preserved for historical reference.

For authoritative documentation of the current Linux Vulkan port, see:
- [ARCHITECTURE.md](../../ARCHITECTURE.md): Current module layout, Vulkan runtime stack, 60 FPS hooks, launcher seam, and test architecture.
- [CHANGELOG.md](../../CHANGELOG.md): Release history and verified per-version changes.
- [docs/LINUX.md](../LINUX.md): Linux Vulkan presentation, multi-GPU selection, audio, input, and runtime behavior.
- [docs/NATIVE-RENDERER.md](../NATIVE-RENDERER.md): In-band `DXNR` markers and native renderer pipeline.
- [docs/adr/](../adr/): Architecture Decision Records (`0001` through `0004`).

## Current Reference Notes

- [music-playback.md](music-playback.md): XMP title MP3 playlist decoding (`title_playlist_player`) and the 3-address Music Volume bridge (`src/doax2_music_bridge.{h,cpp}`).

## Historical Windows / D3D12 Investigation Logs (Archived)

The documents below are archived reverse-engineering and bring-up logs from the earlier Windows/D3D12 60 FPS experiments. They reference retired `.exe`/`.dll`/`.ps1` tooling, older default CVar values, and intermediate hypotheses that have been superseded by the current Linux Vulkan implementation:

- [native60-timing-experiment.md](native60-timing-experiment.md): Native 60 Hz timing and minigame bring-up log (superseded by current Linux 60 FPS hooks and `src/doax2_native60_*.h`).
- [60hz-simulation-time-source-census.md](60hz-simulation-time-source-census.md): Bounded census of simulation time sources (`sub_8258E000`, `0x82E2DD44`).
- [60fps-architecture.md](60fps-architecture.md): Early 60 FPS frame-loop and semaphore findings.
- [60fps-title-boundary-audit.md](60fps-title-boundary-audit.md): Title render boundary and callback audit.
- [60fps-resource-ownership.md](60fps-resource-ownership.md): Early D3D12 resource ownership checkpoint.
- [60fps-live-fxaa-bank.md](60fps-live-fxaa-bank.md): Single-resource FXAA bank integration checkpoint.
- [60fps-second-frame-census.md](60fps-second-frame-census.md): D3D12 second-frame prerequisite render-target census.
- [60fps-private-second-frame.md](60fps-private-second-frame.md): Private second-frame render-target prototype notes.
- [60fps-resume-candidate-audit.md](60fps-resume-candidate-audit.md): Private R8 view validation and resume candidate audit.
- [60fps-owned-input-dependency-graph.md](60fps-owned-input-dependency-graph.md): Owned-input dependency graph and private sampler heap log.
- [60fps-live-output-mailbox.md](60fps-live-output-mailbox.md): Reconstructed midpoint presentation and output mailbox log.
