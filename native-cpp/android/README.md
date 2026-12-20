# Mineshaft Native Android client

This is a separate Android-native C++ application. It does not package the browser app or use a WebView. Android `NativeActivity` drives the C++20 runtime, EGL and OpenGL ES 3.0 renderer.

## Current playable slice (0.13.0)

- Native Android `NativeActivity`, C++20 and OpenGL ES 3.0.
- Deterministic 5×5 chunk-column generation using the native climate/biome/surface pipeline.
- Inner 3×3 render window meshed through 18³ padded neighbour snapshots and the CPU greedy mesher.
- First-person camera, touch movement (left half), camera look (right half), and jump (short tap in lower-right).
- Short tap on the right half mines the targeted block into inventory; long press places the selected hotbar item on the entered face, subject to a player-overlap check. Tap the nine-slot bottom hotbar strip to change the selected item.
- CRC32C-protected local save version 3 stores player/world seed, up to 8,192 block edits, nine inventory stacks and selected slot. Version-1 and version-2 saves remain readable. Writes use a same-directory temporary file and atomic replacement.
- Native GLES shaders and geometry; no HTML, JavaScript, browser or WebView runtime is included.

## Build

Requirements: Android SDK, NDK 27.2.12479018, CMake 3.31.6, JDK 21 and Gradle 8.11.1.

```bash
cd android
gradle wrapper --gradle-version 8.11.1
./gradlew --no-daemon assembleDebug
```

APK output: `android/app/build/outputs/apk/debug/app-debug.apk`. The GitHub Actions Android workflow builds the ARM64 and ARMv7 libraries, verifies the package and signature, and installs the APK on an API 35 emulator for the smoke workflow. Physical-device certification is separate.

## Known scope boundary

This is a playable native voxel vertical slice, not completion of the full commercial game. The generated/rendered world is a fixed 5×5/3×3 window; automatic camera-centred chunk streaming/recycling is not implemented. Movement still uses conservative heightfield step collision rather than swept collision against edited voxel shapes. Water is currently rendered in the opaque pass. 3D caves/aquifers/ores/structures, block drops, crafting/full survival, cross-chunk incremental lighting, entities/AI, networking, audio, complete HUD/menu/accessibility, Vulkan rendering, browser-save migration and physical-device performance certification remain open. The world manifest codec remains metadata only and is not yet the complete multi-file world-save transaction.
