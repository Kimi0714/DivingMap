/**
 * @file vite.config.ts
 * @brief Vite configuration: React plugin, dev-server port, and the /api proxy to the C++ backend.
 */

import react from "@vitejs/plugin-react";
import { defineConfig, loadEnv } from "vite";

/**
 * @brief Builds the Vite configuration for the given mode.
 *
 * @param env.mode Vite mode (for example "development" or "production"); passed to loadEnv.
 * @returns The config: the React plugin, the dev server on port 5173, and a proxy that forwards /api to the
 * backend.
 */
export default defineConfig(({ mode }) => {
  // When the backend is not at the default address (for example when two copies run side by side for
  // comparison), set the BACKEND_URL environment variable. loadEnv also picks up variables from the process
  // environment whose names start with the given prefix.
  const backend =
    loadEnv(mode, ".", "BACKEND_").BACKEND_URL ?? "http://localhost:8080";

  return {
    plugins: [react()],
    server: {
      port: 5173,
      // During development, forward /api to the C++ backend so that frontend code only writes relative paths.
      proxy: {
        "/api": backend,
      },
    },
  };
});
