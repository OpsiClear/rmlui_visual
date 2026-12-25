import { defineConfig, Plugin } from "vite";
import solid from "vite-plugin-solid";
import viteCompression from "vite-plugin-compression";
import { visualizer } from "rollup-plugin-visualizer";

import browserslistToEsbuild from "browserslist-to-esbuild";

const shouldGenerateCompressedAssets =
  Deno.env.get("RMLUI_VISUAL_BUILD_COMPRESS") === "1";
const shouldGenerateBundleAnalysis =
  Deno.env.get("RMLUI_VISUAL_BUILD_ANALYZE") === "1";

// A fixed ID gives reproducible entry hashes; otherwise bust the cache per build.
const buildId = Deno.env.get("RMLUI_VISUAL_BUILD_ID") ?? `${Date.now()}`;

const fontDirectory = "../examples/notes/resources";

// Plugin to suppress expected WASM module warnings from vite resolve plugin
function suppressWasmWarnings(): Plugin {
  return {
    name: "suppress-wasm-warnings",
    enforce: "pre",
    buildStart() {
      // Intercept console.warn to filter WASM-related warnings
      const originalWarn = console.warn;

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
    __RMLUI_VISUAL_BUILD_ID__: JSON.stringify(buildId),
  },
  plugins: [
    suppressWasmWarnings(),
    solid(),
    {
      name: "workbench-font",
      apply: "build",
      // Ship the notices for the color data, font and linked text-engine runtime.
      transformIndexHtml: {
        order: "pre",
        handler: () => [
          {
            tag: "link",
            attrs: {
              rel: "preload",
              as: "font",
              type: "font/ttf",
              crossorigin: "anonymous",
              href: `${fontDirectory}/IBMPlexSans-Regular.ttf`,
            },
          },
          ...Object.entries({
            "Microsoft VS Code color registry and built-in color themes (MIT)": "../third_party/vscode/LICENSE.txt",
            "IBM Plex Sans": `${fontDirectory}/IBMPlexSans-OFL.txt`,
            "HarfBuzz": "/licenses/harfbuzz/COPYING.txt",
            "SheenBidi": "/licenses/sheenbidi/LICENSE.txt",
            "FreeType": "/licenses/freetype/NOTICE.txt",
            "FreeType License": "/licenses/freetype/FTL.TXT",
            "utf8proc": "/licenses/utf8proc/LICENSE.txt",
            "Zig and WASI runtime": "/licenses/zig/LICENSES.txt",
          }).map(([title, href]) => ({
            tag: "link",
            attrs: { rel: "license", type: "text/plain", title, href },
          })),
        ],
      },
    },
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
    ],
  },
  server: {
    port: 3000,
    fs: { allow: [".", fontDirectory] },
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
    // Keep short license notices readable as text files, not base64 data URLs.
    assetsInlineLimit: (file) => file.endsWith("LICENSE.txt") ? false : undefined,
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
          ],
          // UI component libraries
          "ui": ["@kobalte/core"],
          // MessagePack binary codec
          "msgpack": ["@msgpack/msgpack"],
          // Core framework and utilities
          "vendor": ["solid-js", "solid-js/web", "solid-js/store"],
        },
        assetFileNames: "assets/[name]-[hash][extname]",
      },
    },
  },
});
