// 性能测量专用配置（构建产物写到 dist_t8，不碰 dist，不和其他 agent 抢）。
//   npx vite build   --config vite.perf.config.ts
//   npx vite preview --config vite.perf.config.ts
// 然后：node ../tools/perf_map.mjs --url http://localhost:5298
import { defineConfig } from 'vite';

export default defineConfig({
  base: '/',
  server: {
    port: 5198,
    strictPort: true,
    proxy: {
      '/api': { target: 'http://127.0.0.1:8798', changeOrigin: true },
      '/assets': { target: 'http://127.0.0.1:8798', changeOrigin: true },
    },
  },
  preview: {
    port: 5298,
    strictPort: true,
    proxy: {
      '/api': { target: 'http://127.0.0.1:8798', changeOrigin: true },
      '/assets': { target: 'http://127.0.0.1:8798', changeOrigin: true },
    },
  },
  build: { outDir: 'dist_t8', emptyOutDir: true, target: 'es2022', chunkSizeWarningLimit: 4000, assetsDir: 'static' },
});
