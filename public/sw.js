/* Mineshaft offline app shell. Gameplay state remains in browser-local storage. */
const APP_VERSION = '0.6.24';
const CACHE_NAME = `mineshaft-app-shell-${APP_VERSION}`;
const scopePath = new URL(self.registration.scope).pathname;
const BASE_PATH = scopePath.endsWith('/') ? scopePath : `${scopePath}/`;
const APP_SHELL = [
  BASE_PATH,
  `${BASE_PATH}manifest.webmanifest`,
  `${BASE_PATH}icons/mineshaft.svg`,
  `${BASE_PATH}art/mineshaft-frontier.svg`,
];

self.addEventListener('install', event => {
  event.waitUntil((async () => {
    const cache = await caches.open(CACHE_NAME);
    await cache.addAll(APP_SHELL);
    const document = await cache.match(BASE_PATH);
    if (document) {
      const html = await document.text();
      const assetPaths = [...html.matchAll(/(?:src|href)=["']([^"']+)["']/g)]
        .map(match => match[1])
        .filter(path => path.startsWith('/') || path.startsWith('./') || path.startsWith('../'))
        .map(path => new URL(path, new URL(BASE_PATH, self.location.origin)).href)
        .filter(value => {
          const parsed = new URL(value);
          return parsed.origin === self.location.origin &&
            parsed.pathname.startsWith(`${BASE_PATH}assets/`);
        });
      if (assetPaths.length) await cache.addAll([...new Set(assetPaths)]);
    }
    await self.skipWaiting();
  })());
});

self.addEventListener('activate', event => {
  event.waitUntil((async () => {
    const keys = await caches.keys();
    await Promise.all(keys
      .filter(key => key.startsWith('mineshaft-app-shell-') && key !== CACHE_NAME)
      .map(key => caches.delete(key)));
    await self.clients.claim();
  })());
});

self.addEventListener('fetch', event => {
  const request = event.request;
  if (request.method !== 'GET') return;
  const url = new URL(request.url);
  if (url.origin !== self.location.origin || !url.pathname.startsWith(BASE_PATH)) return;

  if (request.mode === 'navigate') {
    event.respondWith((async () => {
      try {
        const response = await fetch(request);
        if (response.ok) {
          const cache = await caches.open(CACHE_NAME);
          await cache.put(BASE_PATH, response.clone());
        }
        return response;
      } catch {
        return (await caches.match(BASE_PATH)) || Response.error();
      }
    })());
    return;
  }

  const isAppAsset = url.pathname.startsWith(`${BASE_PATH}assets/`) ||
    url.pathname === `${BASE_PATH}manifest.webmanifest` ||
    url.pathname.startsWith(`${BASE_PATH}icons/`) ||
    url.pathname.startsWith(`${BASE_PATH}art/`);
  if (!isAppAsset) return;

  event.respondWith((async () => {
    const cached = await caches.match(request, { ignoreSearch: true });
    if (cached) return cached;
    try {
      const response = await fetch(request);
      if (response.ok) {
        const cache = await caches.open(CACHE_NAME);
        await cache.put(request, response.clone());
      }
      return response;
    } catch {
      return Response.error();
    }
  })());
});
