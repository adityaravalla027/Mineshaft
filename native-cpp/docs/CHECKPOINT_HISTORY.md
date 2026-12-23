# Mineshaft Native checkpoint history

| Checkpoint | Date | Stable baseline | Summary | Next task |
|---|---|---|---|---|
| MSH-2026-12-21-v0.20.0 | 21 Dec 2026 | v0.20.0 | Deterministic crafting core, save-v6; Android crafting UI absent. | Block registry and natural oak resources. |
| MSH-2026-12-23-v0.21.0 | 23 Dec 2026 | v0.21.0 | Stable block registry, deterministic oak resources, break/place transactions, station gate, save-v7. | Player-facing crafting session and UI. |
| MSH-2026-12-23-v0.22.0 | 23 Dec 2026 | v0.22.0 | CraftingSession state machine, safe transfers, Recovery mode, Android overlay source, save-v8; five host profiles green. Android toolchain/device remains unverified. | Build and validate Android UI on API 35 emulator; then worldgen pipeline. |

The root `CHECKPOINT.md` is authoritative and is updated last at each milestone. Do not infer feature completion from roadmap entries alone; use `docs/AUDIT.md` and direct test/build evidence.
| MSH-2026-12-23-v0.22.1 | 23 Dec 2026 | v0.22.1 | Hardened Android EGL/GLES partial-initialization cleanup; removed NativeActivity warning diagnostics; host tests and supplemental C++ syntax check pass. Android NDK build/device remain unverified. | Build with pinned Android toolchain and validate crafting/lifecycle on API 35 emulator. |
