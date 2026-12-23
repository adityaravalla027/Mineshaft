# Mineshaft Native — authentic screenshot evidence

**Current source line:** 0.22.1  
**Capture source:** Android API 35 emulator running the compiled Mineshaft Native C++ `NativeActivity` APK.  
**Policy:** Screenshots used as implementation evidence must be captured from the running native app. Concept art, ImageGen output, browser screenshots and manually composited mockups are not accepted as gameplay proof.

## Capture procedure

The `native-android-0.22.1` Android workflow builds the APK, installs it on an API 35 emulator and captures PNGs with `adb exec-out screencap -p`. It uploads the files in the `Mineshaft-Native-0.22.1-Gameplay-Audit` Actions artifact. The workflow is configured for these checkpoints:

| Capture | What the image can verify | Additional runtime evidence |
|---|---|---|
| `01-native-voxel-spawn.png` | Native voxel world and initial HUD after launch | Renderer-ready log and foreground NativeActivity check |
| `02-wooden-pickaxe-selected.png` | Hotbar selection state | Input action recorded by the emulator script |
| `03-after-held-mining.png` | Real frame after a held mining input | The audit log separately reports whether a block-break event completed; a frame alone does not prove a successful break |
| `04-after-placement-hold.png` | Real frame after the placement input | The audit log separately reports whether placement completed |
| `05-after-jump.png` | Real frame after the jump input | Native client remains foregrounded |
| `06-save-restore.png` | Client frame after force-stop and relaunch | Save header v8 is checked before and after relaunch; renderer-ready log is checked |
| `07-player-crafting-open.png` | Native player 2×2 crafting overlay after tapping the top-right control | Workflow closes the modal and checks the NativeActivity remains foregrounded; actual recipe craft still requires a resource fixture |

## Evidence status

No v0.22.1 emulator PNGs are available yet. This workspace does not contain the Android SDK/NDK, Gradle runtime or an Android emulator, and the `native-android-0.22.1` branch has not yet been synchronized to the GitHub repository. Therefore this document does not claim that an APK build, emulator run or screenshot capture has succeeded. The six filenames above are workflow outputs that will exist only after the corresponding CI run creates them.

The screenshots are intended to show actual native-client development states. They do not, by themselves, establish full Minecraft gameplay parity, successful world save durability under power loss, physical-device performance or features that are not implemented. Each reported gameplay feature must also have code ownership and a passing test or explicit runtime log check.


## New v0.22.0 crafting and world-resource evidence boundary

The v0.22.0 block registry, oak resource generation, mining transactions and crafting-table station gate are host-core features. The Android crafting overlay and inventory-to-grid interaction are now implemented in source, but the rendering/touch integration has not been built or verified on a device. No genuine screenshot is currently available to demonstrate tree harvesting, a placed table or crafting. Add captures only after an APK runs on the emulator and the relevant state/event is verified independently.


## v0.22.0 crafting UI evidence boundary

The Android NativeActivity source now contains a crafting overlay, but it has not been compiled or executed on Android in this environment. No screenshot is available yet. After a successful APK build and emulator run, add authentic captures for: (1) player 2×2 crafting grid open, (2) 3×3 grid opened while targeting a placed crafting table, (3) ingredients transferred with output preview visible, (4) successful craft with inventory output, and (5) stale-station recovery preserving grid items. Capture each with `adb exec-out screencap -p` and pair with logs and a save-v8 before/after check. Do not use generated images or browser captures as proof.


## v0.22.1 renderer startup evidence boundary

The current source hardens cleanup after partial EGL/GLES startup failure. No emulator has been run in this workspace, so there is no evidence yet for retry behavior after a real EGL failure. This must be tested on API 35 with a controlled renderer-init failure followed by a valid window-init retry, in addition to the normal successful launch capture.
