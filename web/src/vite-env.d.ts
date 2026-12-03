/// <reference types="vite/client" />
/// <reference types="solid-js" />

// CSS imports
declare module "*.css" {
  const content: string;
  export default content;
}

// Injected by Vite's `define` (see vite.config.mts). Unique per production
// build so the entry chunk content always differs and the content-hash
// filename in `index.html` changes — preventing cached-bundle shadowing.
declare const __VISER_BUILD_ID__: string;

// EyeDropper API — Chromium-only, not yet in standard TS DOM lib.
// https://developer.mozilla.org/en-US/docs/Web/API/EyeDropper_API
interface EyeDropperResult {
  sRGBHex: string;
}

interface EyeDropper {
  open(options?: { signal?: AbortSignal }): Promise<EyeDropperResult>;
}

declare const EyeDropper: {
  prototype: EyeDropper;
  new (): EyeDropper;
} | undefined;

// File System Access API — Chromium-only, types match
// @types/wicg-file-system-access. The DOM lib does not yet declare
// `showSaveFilePicker` so we declare the minimal slice we use.
interface ViserFilePickerAcceptType {
  description?: string;
  accept?: Record<string, string | string[]>;
}

interface ViserSaveFilePickerOptions {
  suggestedName?: string;
  types?: ViserFilePickerAcceptType[];
  excludeAcceptAllOption?: boolean;
}

interface ViserFileSystemWritableFileStream {
  write(
    data: Blob | BufferSource | string,
  ): Promise<void>;
  close(): Promise<void>;
}

interface ViserFileSystemFileHandle {
  createWritable(): Promise<ViserFileSystemWritableFileStream>;
}

declare function showSaveFilePicker(
  options?: ViserSaveFilePickerOptions,
): Promise<ViserFileSystemFileHandle>;
