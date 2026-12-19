# Mineshaft Android build

The Android app is a Capacitor wrapper around the exact Vite production bundle used by the browser version. Game logic remains in the existing `src/` modules; the APK workflow builds the web app first, then copies that generated bundle into Android.

## Build from GitHub Actions

Open the repository's **Actions** tab and run **Build Mineshaft Android APK**, or push to `engine/luanti-wasm-spike`. Download the artifact named **Mineshaft-Android-APK**. It contains `app-debug.apk`, signed with Android's debug signing key and ready to install by sideloading.

## Local build

Use Node.js 22, Java 21 and the Android SDK:

```bash
npm install
npm install --no-save --package-lock=false @capacitor/core@8.7.1 @capacitor/android@8.7.1 @capacitor/cli@8.7.1 @capacitor/assets@4.0.0
npm test
npm run build
npx cap add android
npx capacitor-assets generate --android
npx cap sync android
cd android
./gradlew assembleDebug
```

The APK is written to `android/app/build/outputs/apk/debug/app-debug.apk`.

## Runtime and save data

The app loads the game from its bundled local web assets using Capacitor's HTTPS local origin. The same HTML, CSS and JavaScript bundle is used for the website and APK. Game saves remain local to the device and are not synchronized between devices. The wrapper does not add multiplayer or a cloud-save backend.

The debug APK is appropriate for direct testing and sideloading. A Play Store release needs a separately managed upload/signing key and release build.
