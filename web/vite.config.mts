import { defineConfig, Plugin } from "vite";
import solid from "vite-plugin-solid";
import { vanillaExtractPlugin } from "@vanilla-extract/vite-plugin";
import viteCompression from "vite-plugin-compression";
import { visualizer } from "rollup-plugin-visualizer";

import viteTsconfigPaths from "vite-tsconfig-paths";
import svgrPlugin from "vite-plugin-svgr";
import browserslistToEsbuild from "browserslist-to-esbuild";

const shouldGenerateCompressedAssets = Deno.env.get("VISER_BUILD_COMPRESS") ===
  "1";
const shouldGenerateBundleAnalysis = Deno.env.get("VISER_BUILD_ANALYZE") ===
  "1";

// Inject a unique build ID so the entry chunk's content changes on every
// production build. This guarantees a different content-hash filename and
// avoids browsers serving a stale cached bundle when an earlier build
// happened to land on the same hash.
const VISER_BUILD_ID = Deno.env.get("VISER_BUILD_ID") ?? `${Date.now()}`;

// Plugin to suppress expected WASM module warnings from vite resolve plugin
function suppressWasmWarnings(): Plugin {
  return {
    name: "suppress-wasm-warnings",
    enforce: "pre",
    buildStart() {
      // Intercept console.warn to filter WASM-related warnings
      const originalWarn = console.warn;
      const originalError = console.error;

      console.warn = (...args: unknown[]) => {
        const msg = String(args[0] || "");
        // Suppress expected warnings from WASM modules compiled with emscripten
        if (
          msg.includes("import.meta.url") ||
          msg.includes("externalized for browser compatibility") ||
          msg.includes('Module "module"') ||
          msg.includes("new URL")
        ) {
          return;
        }
        originalWarn.apply(console, args);
      };
    },
  };
}

// https://vitejs.dev/config/
export default defineConfig({
  define: {
    __VISER_BUILD_ID__: JSON.stringify(VISER_BUILD_ID),
  },
  plugins: [
    suppressWasmWarnings(),
    solid(),
    viteTsconfigPaths(),
    svgrPlugin(),
    vanillaExtractPlugin(),
    ...(shouldGenerateCompressedAssets
      ? [
        // Generate gzip compressed files when explicitly requested.
        viteCompression({
          algorithm: "gzip",
          ext: ".gz",
          threshold: 10240, // Only compress files larger than 10KB
          deleteOriginFile: false,
        }),
        // Generate brotli compressed files (better compression than gzip).
        viteCompression({
          algorithm: "brotliCompress",
          ext: ".br",
          threshold: 10240,
          deleteOriginFile: false,
        }),
      ]
      : []),
    ...(shouldGenerateBundleAnalysis
      ? [
        // Bundle analyzer - generates stats.html when explicitly requested.
        visualizer({
          filename: "build/stats.html",
          open: false,
          gzipSize: true,
          brotliSize: true,
        }) as Plugin,
      ]
      : []),
  ],
  // Pre-bundle dependencies for faster dev server startup
  optimizeDeps: {
    include: [
      "solid-js",
      "solid-js/web",
      "solid-js/store",
      "three",
      "three-stdlib",
      "camera-controls",
      "@kobalte/core",
      "lucide-solid",
      "immer",
      "uuid",
    ],
  },
  server: {
    port: 3000,
    hmr: { port: 1025 },
    watch: {
      // Ignore Windows reserved device names that may be accidentally created
      ignored: ["**/nul", "**/NUL", "**/con", "**/CON", "**/aux", "**/AUX"],
    },
  },
  worker: {
    format: "es",
    rollupOptions: {
      output: {
        // Generate source maps for workers to aid debugging
        // Note: Chrome DevTools may show harmless blob URL errors for workers
        // when DevTools is open - these can be safely ignored
        sourcemap: true,
      },
    },
  },
  build: {
    outDir: "build",
    target: browserslistToEsbuild(),
    // Disable source maps in production to reduce build size
    // Enable during debugging or use error tracking service
    sourcemap: false,
    // Set chunk size warning limit to 1000 KB
    // Three.js is legitimately large and already isolated in its own chunk
    chunkSizeWarningLimit: 1000,
    rollupOptions: {
      // Exclude Windows reserved device names from the build
      external: (id) => {
        const basename = id.split(/[/\\]/).pop() || "";
        return /^(nul|con|aux|prn|com\d|lpt\d)$/i.test(basename);
      },
      output: {
        manualChunks: {
          // Three.js and related 3D libraries
          "three": [
            "three",
            "three-stdlib",
            "camera-controls",
            "troika-three-text",
          ],
          // UI component libraries
          "ui": ["@kobalte/core", "lucide-solid"],
          // Plotting and visualization libraries
          "plotting": ["uplot"],
          // Core framework and utilities
          "vendor": ["solid-js", "immer", "uuid"],
        },
        // Enable CSS code splitting for better caching
        assetFileNames: (assetInfo) => {
          if (assetInfo.name?.endsWith(".css")) {
            return "assets/[name]-[hash][extname]";
          }
          return "assets/[name]-[hash][extname]";
        },
      },
    },
  },
});
