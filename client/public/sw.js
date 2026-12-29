// Minimal network-only service worker for PWA installability.
// IMPORTANT: Never intercept cross-origin requests (ESP32 LAN HTTP, Render API, etc.)
// so browser Insecure Content / Local Network permissions work directly on the page.
self.addEventListener("install", () => {
  self.skipWaiting();
});

self.addEventListener("activate", (event) => {
  event.waitUntil(self.clients.claim());
});

self.addEventListener("fetch", (event) => {
  if (event.request.method !== "GET") return;
  const url = new URL(event.request.url);
  if (url.origin !== self.location.origin) return;
  event.respondWith(fetch(event.request));
});
