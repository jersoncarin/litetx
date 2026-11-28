import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import pkg from './package.json';

export default defineConfig({
  base: process.env.VITE_BASE || '/',
  plugins: [react()],
  /* The WebUI version shown in the page comes from package.json "version" */
  define: {
    __APP_VERSION__: JSON.stringify(pkg.version),
  },
  server: {
    port: 5173,
    host: true,
  },
});
