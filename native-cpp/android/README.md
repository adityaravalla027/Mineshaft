# Mineshaft Native Android client

This is a separate Android-native C++ application. It does not package the browser app or use a WebView. Android `NativeActivity` drives a C++20 runtime, EGL and OpenGL ES 3.0 renderer, and the deterministic terrain sampler already present in the native engine.

## Current playable slice (0.11.0)

- Native Android `NativeActivity`, C++20 and OpenGL ES 3.0.
- Procedural biome-colored heightfield terrain sampled by the native deterministic terrain generator.
- First-person camera, touch movement pad (left half), touch-look (right half), and jump (tap lower-right).
- Fixed, frame-clamped movement update with jumping and conservative heightfield step collision.
- CRC32C-protected player/world-seed save file, written to a temporary file then renamed; autosaves every 15 seconds and on lifecycle pause/stop.
- GLES shaders and terrain vertices are native C++; no HTML, JavaScript, browser or WebView runtime is included.

## Build

Requirements: Android SDK, NDK 27.2.12479018, CMake 3.31.6, JDK 21 and Gradle wrapper 8.11.1.

```bash
cd android
gradle wrapper --gradle-version 8.11.1
./gradlew --no-daemon assembleDebug
```

APK output: `android/app/build/outputs/apk/debug/app-debug.apk`.

## Known scope boundary

This is the first installable native client slice, not completion of the full commercial game. Full voxel block editing and collision, caves/structures, complete 3D density generation, cross-chunk lighting, the Vulkan backend, ECS/AI, inventory/crafting/survival, networking, audio, menus/accessibility, migration from browser saves, and device/performance certification remain later milestones. The existing CPU core remains the canonical data layer; Android currently calls its deterministic terrain sampler directly. The Vulkan renderer and complete world transaction system are not claimed as implemented.