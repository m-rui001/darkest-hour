import { defineConfig } from 'vite';

export default defineConfig({
  base: '/',
  server: {
    port: 5173,
    proxy: {
      '/api': { target: 'http://127.0.0.1:8787', changeOrigin: true },
      '/assets': { target: 'http://127.0.0.1:8787', changeOrigin: true },
    },
  },
  // assetsDir 用 static 而不是默认的 assets：/assets/ 在契约里由 C++ 服务器映射到项目根的 assets，
  // 若构建产物也放在 /assets/ 会互相覆盖。
  build: { outDir: 'dist', emptyOutDir: true, target: 'es2022', chunkSizeWarningLimit: 2000, assetsDir: 'static' },
});
