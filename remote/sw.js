// Caches the static app shell (HTML/JS/manifest/icons) so the dashboard
// opens instantly and still shows *something* offline. The live status
// data is deliberately never cached here - see the /api/ early-return
// below - a monitoring dashboard silently showing stale cached status
// would be worse than showing nothing.

const CACHE_NAME = 'nm-dashboard-v2';
const SHELL_ASSETS = [
  './',
  './index.html',
  './app.js',
  './manifest.json',
  './icon-192.png',
  './icon-512.png',
];

self.addEventListener('install', (event) => {
  event.waitUntil(
    caches.open(CACHE_NAME).then((cache) => cache.addAll(SHELL_ASSETS))
  );
  self.skipWaiting();
});

self.addEventListener('activate', (event) => {
  event.waitUntil(
    caches.keys().then((names) =>
      Promise.all(names.filter((n) => n !== CACHE_NAME).map((n) => caches.delete(n)))
    )
  );
  self.clients.claim();
});

self.addEventListener('fetch', (event) => {
  const url = new URL(event.request.url);

  // Live status data: always go to the network. Never intercept this.
  if (url.pathname.startsWith('/api/')) {
    return;
  }

  // Only handle same-origin GET requests for the shell; let anything else
  // pass through untouched.
  if (event.request.method !== 'GET' || url.origin !== self.location.origin) {
    return;
  }

  event.respondWith(
    caches.match(event.request).then((cached) => {
      const network = fetch(event.request)
        .then((response) => {
          if (response && response.ok) {
            const clone = response.clone();
            caches.open(CACHE_NAME).then((cache) => cache.put(event.request, clone));
          }
          return response;
        })
        .catch(() => cached);

      // Serve the cached shell instantly if we have it (and refresh the
      // cache in the background); otherwise wait on the network.
      return cached || network;
    })
  );
});
