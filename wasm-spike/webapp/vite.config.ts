import { defineConfig } from 'vite'
import { svelte } from '@sveltejs/vite-plugin-svelte'
import tailwindcss from '@tailwindcss/vite'
import { VitePWA } from 'vite-plugin-pwa'

// https://vite.dev/config/
export default defineConfig({
  // Only set when testing through a tunnel (e.g. localtunnel/cloudflared) for
  // HTTPS, which iOS Safari requires to register the service worker -- Vite's
  // preview server otherwise rejects unrecognized Host headers by default.
  preview: {
    allowedHosts: process.env.VITE_ALLOWED_HOST ? [process.env.VITE_ALLOWED_HOST] : undefined,
  },
  plugins: [
    svelte(),
    tailwindcss(),
    VitePWA({
      registerType: 'autoUpdate',
      // rockbox.wasm/.data are large and content-stable per build; precache
      // them like everything else so a repeat visit is served from the
      // service worker cache instead of re-fetching ~13MB over the network.
      workbox: {
        globPatterns: ['**/*.{js,css,html,svg,png,ico,wasm,data}'],
        maximumFileSizeToCacheInBytes: 32 * 1024 * 1024,
      },
      manifest: {
        name: 'Rockbox',
        short_name: 'Rockbox',
        description: 'Rockbox running in the browser via WebAssembly',
        start_url: '.',
        display: 'standalone',
        background_color: '#0b0c0d',
        theme_color: '#0b0c0d',
        icons: [
          { src: 'icon-192.png', sizes: '192x192', type: 'image/png' },
          { src: 'icon-512.png', sizes: '512x512', type: 'image/png' },
        ],
      },
    }),
  ],
})
