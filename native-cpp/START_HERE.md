# Mineshaft Native — start here

Read `CHECKPOINT.md` first. Current host-core checkpoint: **v0.22.1**.

- Primary project: C++20 Android NativeActivity / GLES 3.0.
- Browser JavaScript/Three.js Mineshaft is separate and must remain untouched.
- Current milestone: player-facing crafting session and source-level Android crafting overlay with startup-failure cleanup; save-v8.
- Host matrix: GCC Debug, GCC Release, GCC ASan/UBSan, Clang Debug and Clang Release all pass 3/3 CTest targets (246 baseline + 84 crafting + 56 world-feature checks each).
- Android SDK/NDK build, emulator, physical device and genuine screenshots are still NOT RUN.
- Next task: run the pinned Android SDK/NDK/Gradle build, resolve real toolchain errors, then verify the crafting flow on an API 35 emulator. A host-side Android API stub syntax pass is supplemental only, not an NDK build.

See `docs/AUDIT.md`, `docs/ROADMAP.md`, `docs/MILESTONE_6_10_CRAFTING_SESSION_UI.md` and `docs/SCREENSHOT_EVIDENCE.md`.
