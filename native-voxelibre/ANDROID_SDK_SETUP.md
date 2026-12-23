# Android SDK setup

The build uses the Android SDK preinstalled on the GitHub-hosted Ubuntu runner at `/usr/local/lib/android/sdk`. The workflow installs platform 36, build-tools 36.0.0, NDK 30.0.16248370 and CMake 3.31.6 through the runner's `sdkmanager`, avoiding deprecated SDK setup commands.
