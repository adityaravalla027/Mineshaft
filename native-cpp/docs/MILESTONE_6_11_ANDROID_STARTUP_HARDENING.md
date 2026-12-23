# M6.11 — Android renderer startup hardening

**Version:** 0.22.1  
**Scope:** C++ Android NativeActivity renderer lifecycle only.

## Problem

The previous `create_display` implementation could return `false` after acquiring an EGL display, selecting a config, creating a surface/context, or failing to compile/link the GLES program while leaving some handles populated. The main loop used `display != EGL_NO_DISPLAY` as its render readiness condition. A partial failure could therefore leave the client with a half-initialized renderer and prevent a later `APP_CMD_INIT_WINDOW` from retrying.

## Change

- Forward-declare and reuse `destroy_display` as the single cleanup path.
- Track whether `eglInitialize` actually succeeded; if it fails, discard the acquired display handle without calling terminate on an uninitialized display.
- On EGL display initialization failure, reset state before returning.
- On ES3 config selection failure, tear down/reset state before returning.
- On EGL window/context creation or make-current failure, tear down/reset state before returning.
- On GLES program creation failure, tear down/reset state before returning.
- Include the NativeWindow API explicitly instead of depending on transitive Android headers.
- Remove signed-index warnings in matrix multiplication and make CRC input-byte conversion explicit.
- Bump Android versionCode to 23 and project version to 0.22.1. Save format remains v8; no serialized schema changed.

## Validation

- Host Clang C++20 syntax-only compile of `android_main.cpp` with temporary minimal Android/EGL/GLES API declarations: PASS, zero warnings. This is a syntax check only; it does not validate real NDK headers, ABI, linker symbols or Android packaging.
- GCC Debug host build: PASS.
- CTest: 3/3 targets PASS.
- Direct offline checks: baseline 246/246, crafting 84/84, world features 56/56.
- Headless smoke: PASS, reports version 0.22.1 after version update (must be rerun after final metadata update).
- Android Gradle/NDK build, APK, API 35 emulator and physical device: NOT RUN.

## Acceptance boundary

This milestone improves failure cleanup and retry readiness; it does not claim successful Android compilation or prove runtime retry behavior. The next task remains the pinned Android SDK/NDK/Gradle build and real API 35 lifecycle/crafting validation.
