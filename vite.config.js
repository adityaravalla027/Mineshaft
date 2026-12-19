import { defineConfig } from 'vite';

const isGitHubPages = process.env.GITHUB_PAGES === 'true';

export default defineConfig({
  // GitHub Pages project sites are hosted below /Mineshaft/.
  // Keep normal local development and non-Pages deployments at the domain root.
  base: isGitHubPages ? '/Mineshaft/' : '/',
  server: { host: '0.0.0.0' },
  preview: { host: '0.0.0.0' },
  build: { target: 'es2022', sourcemap: false, chunkSizeWarningLimit: 900 },
});
