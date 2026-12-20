/// <reference types="vite/client" />
/// <reference types="solid-js" />

// Injected by Vite's `define` (see vite.config.mts).
declare const __RMLUI_VISUAL_BUILD_ID__: string;

// The DOM library declares the file handle but not the save picker.
declare function showSaveFilePicker(options?: {
  suggestedName?: string;
  types?: { accept?: Record<string, string | string[]> }[];
}): Promise<FileSystemFileHandle>;
