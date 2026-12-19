# MAATI 0.6.23 — deployment handoff

## Release contents

This folder is the complete, versioned MAATI 0.6.23 source tree. It includes the HTML entry point, Vite configuration, package manifest, all gameplay/runtime modules, styles, PWA manifest, service worker, icons, tests, and engineering notes. The gameplay engine JavaScript was not modified for the 0.6.23 UI/PWA pass.

## Verified locally

- `npm test`: 173 passed, 0 failed, 1 skipped because the real `three` package is not installed in this offline environment.
- Test-only world and chunk-meshing smoke checks pass. They do not exercise GPU rendering.
- All JavaScript and module files pass `node --check`.
- `sha256sum -c SHA256SUMS` verifies the source snapshot.

## Release blockers

- `npm run build` cannot run here because Vite is not installed.
- A fresh dependency install could not complete because the container cannot resolve `registry.npmjs.org`; there is no usable local npm package cache.
- The actual Three.js renderer, shader compilation, browser startup and Android touch controls have not been verified in a real browser.
- The Vercel production alias still points at an earlier deployment. The Vercel project currently has no connected Git repository, and the local source has not been uploaded as a deployment.

## Exact production handoff

1. Put the contents of this source folder in a Git repository (the repository root must contain `package.json` and `index.html`).
2. Connect that repository to the existing Vercel project `maati-and-monsoon`; do not create a replacement project or redeploy the old deployment.
3. Set the project framework to **Vite**, Node.js to **22.x**, install command to `npm install --no-audit --no-fund`, build command to `npm test && npm run build`, and output directory to `dist`.
4. Deploy a Preview first. Confirm the tests and Vite build complete successfully, then open the preview in a browser and verify WebGL rendering, mining/placing, save/load, the HUD, and touch controls.
5. Only after those checks pass, promote that exact preview deployment to Production and verify `https://maati-and-monsoon.vercel.app` points to it.

Do not mark the release as production-ready until the actual Three.js integration test and browser/WebGL checks pass. Browser-local saves remain device/browser-origin data; offline shell support is not cloud save synchronization.