# Mineshaft — open-source voxel game base

This is the native Android game distribution built on complete open-source projects, not the earlier hand-built Mineshaft Native prototype.

Mineshaft uses two pinned upstream projects as its actual game source:

- **Luanti 5.18.1** — the C++ voxel engine and its maintained Android application.
- **VoxeLibre** — a Minecraft-inspired survival sandbox game that runs on Luanti.

The pinned commits are recorded in \`UPSTREAMS.lock.json\`. \`scripts/bootstrap_upstreams.py\` fetches the complete upstream repositories and verifies those exact commits before building. The upstream source trees are not forked into hand-written replacements.

## What the base game includes

VoxeLibre provides procedural block worlds, survival and creative play, mining, ores, crafting, tools, hostile creatures, hunger, farming, hundreds of blocks and items, structures, minecarts, redstone-style machinery, and multiplayer support through Luanti. See the upstream README, legal notice, and credits for full details.

The Android package is built from Luanti's maintained Android project. \`scripts/prepare_android.py\` bundles the full VoxeLibre game folder into first-run assets, applies the Mineshaft app identity, installs the original launcher icon, and retains upstream notices and attribution. It changes only the disposable CI/local checkout; pinned source commits remain unchanged.

## Pinned upstream source

- Engine: [luanti-org/luanti](https://github.com/luanti-org/luanti), release tag \`5.18.1\`, commit \`d4692a50d06084b2ad422a8c6b050693563225af\`.
- Game: [VoxeLibre/VoxeLibre](https://github.com/VoxeLibre/VoxeLibre), commit \`4492ce6ff8d856daa4567abe2ea689f4e7a39842\`.

The upstream game describes itself as beta, fully playable, and not yet feature-complete. Mineshaft must not claim exact parity with proprietary Minecraft.

## Android identity

The Android application ID is \`io.github.adityaravalla027.mineshaft\`, allowing Mineshaft to be installed alongside the standalone Luanti app. The upstream Java namespace remains \`net.minetest.minetest\` because Luanti's Android JNI integration resolves classes in that namespace; the packaging script changes the application ID and all provider authorities without moving or renaming upstream Java classes.

The launcher icon is the original Mineshaft pixel-art pickaxe asset at \`assets/mineshaft-launcher.png\`. User game files are stored in the app-specific \`Mineshaft\` directory.

## Android build and verification

The workflow is \`.github/workflows/mineshaft-open-source-android.yml\`. It fetches and verifies both complete upstream source trees, installs the pinned Android toolchain, prepares the full VoxeLibre asset bundle, builds arm64-v8a and x86_64 APKs, checks signatures and nested game/licensing assets, then installs and launches the x86_64 build on an API 35 Android emulator. The smoke test checks first-run extraction, essential game files, the native game activity, a non-empty screen capture, and fatal launch errors.

Local build prerequisites: JDK 17, Android SDK platform 36, build-tools 36.0.0, NDK 30.0.16248370, CMake 3.31.6, Gradle wrapper from upstream, Python 3, Git, and gettext.

\`\`\`bash
git clone https://github.com/adityaravalla027/Mineshaft.git
cd Mineshaft
git checkout mineshaft-open-source-voxelibre
python3 native-voxelibre/scripts/bootstrap_upstreams.py
python3 native-voxelibre/scripts/prepare_android.py
cd native-voxelibre/vendor/luanti/android
./gradlew --no-daemon assembleDebug
\`\`\`

## Licensing and credits

Luanti is LGPL-2.1-or-later. VoxeLibre code is GPL-3.0-or-later. VoxeLibre media has individual free licenses, with CC BY-SA 3.0 as the general default unless a specific file or mod states otherwise. Keep \`LEGAL.md\`, \`CREDITS.md\`, all per-mod README/license files, and all asset attributions. See \`OPEN_SOURCE_NOTICES.md\` and the upstream legal files before redistributing.

## Project boundary

This is a separate native Android project. The existing browser JavaScript/Three.js Mineshaft game is not merged, modified, or redeployed by this work.
