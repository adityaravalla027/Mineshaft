# Mineshaft Web UI audit — v0.6.24

**Base:** `main` at browser release v0.6.23  
**Working branch:** `web-v0.6.24-touch-layout`  
**Scope:** responsive touch-control placement only.

## Change

The v0.6.23 stylesheet ends with a coarse-pointer rule that resets the action cluster to two columns after the landscape rule declares three columns. Because the later rule wins in the cascade, landscape devices receive the portrait arrangement.

The v0.6.24 stylesheet keeps two columns in portrait, restores three columns in landscape, and tightens control dimensions on landscape viewports no taller than 520 CSS pixels. The movement pad and action cluster remain 82 CSS pixels above the bottom safe-area boundary so they do not collide with the hotbar.

## Compatibility audit

- `index.html` continues to load `/src/main.js`; that module imports `./style.css`.
- All static selector IDs referenced by `src/main.js` and `src/ui/hud.js` exist in `index.html`.
- `#enter-world` is created by the existing start-overlay code in `src/main.js`; it is intentionally not duplicated in static HTML.
- Gameplay JavaScript files are unchanged.
- `index.html` is unchanged because its element contract already satisfies the current JavaScript.

## Verification status

- Source-level DOM selector audit: PASS.
- CSS cascade review: PASS; the landscape-specific rules now occur after the shared coarse-pointer rule.
- Node test suite and production Vite build: NOT RUN in this session because a complete local checkout/dependency installation was unavailable.
- Browser/device visual validation: PENDING.
- Service worker source: unchanged to preserve the no-JavaScript-change boundary; its cache-version bump and offline upgrade lifecycle require a later dedicated JavaScript change.
- Deployment: NOT performed.

This update is a responsive UI correction, not a gameplay feature completion or a commercial-release claim.
