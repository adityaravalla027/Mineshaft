/* Mineshaft offline app shell. Gameplay state remains in the browser's local save store. */
const APP_VERSION = '0.6.26';
const CACHE_NAME = `mineshaft-app-shell-${APP_VERSION}`;
const APP_SHELL = [
  './',
  './manifest.webmanifest',
  './icons/mineshaft.svg',
  './textures/mineshaft-atlas.svg',
  './textures/items.svg',
  './textures/texture-pack.json',
];

self.addEventListener('install', event => {
  event.waitUntil((async () => {
    const cache = await caches.open(CACHE_NAME);
    await cache.addAll(APP_SHELL);
    const document = await cache.match('./');
    if (document) {
      const html = await document.text();
      const assetPaths = [...html.matchAll(/(?:src|href)=["']([^"']+)["']/g)]
        .map(match => match[1])
        .filter(path => path.startsWith('/') || path.startsWith('./'))
        .map(path => new URL(path, self.location.origin).href)
        .filter(url => {
          const parsed = new URL(url);
          return parsed.origin === self.location.origin && parsed.pathname.startsWith('/assets/');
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
      .filter(key => (key.startsWith('mineshaft-app-shell-') || key.startsWith('maati-app-shell-')) && key !== CACHE_NAME)
      .map(key => caches.delete(key)));
    await self.clients.claim();
  })());
});

self.addEventListener('fetch', event => {
  const request = event.request;
  if (request.method !== 'GET') return;
  const url = new URL(request.url);
  if (url.origin !== self.location.origin) return;

  if (request.mode === 'navigate') {
    event.respondWith((async () => {
      try {
        const response = await fetch(request);
        if (response.ok) {
          const cache = await caches.open(CACHE_NAME);
          await cache.put('./', response.clone());
        }
        return response;
      } catch {
        return (await caches.match('./')) || Response.error();
      }
    })());
    return;
  }

  const isAppAsset = url.pathname.startsWith('/assets/') ||
    url.pathname === '/manifest.webmanifest' ||
    url.pathname.startsWith('/icons/') ||
    url.pathname.startsWith('/textures/');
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
