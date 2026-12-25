# Embedded Browser Starter (`@rmlui/visual`)

Minimal Track 2 host using `@rmlui/visual` bundled via `web/sdk.mjs` (`buildWorkbench()`).

## Build

```sh
node build.mjs --out dist
# Verify bundle matches entry + manifest:
node build.mjs --out dist --check
```

`buildWorkbench()` bundles from an `rmlui_visual` source checkout (with `web/src/visual/visual.ts` and `web/node_modules` installed). Set `RMLUI_VISUAL_SDK=/path/to/rmlui_visual` if building outside this repo.

## Verify Contract

```sh
python ../../tools/contracts/verify_host.py --host . --manifest manifest.json --web-adapter workbench.tsx
```

TypeScript declarations (`index.d.ts`) and the standalone verifier (`tools/verify_host.py`) are also installed under `<sdk>/share/rmlui_visual/`.
