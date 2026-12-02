export interface EmbeddedPlaybackConfig {
  darkMode?: boolean;
}

export interface EmbeddedPlaybackGlobals {
  __VISER_EMBED_DATA__?: unknown;
  __VISER_EMBED_CONFIG__?: unknown;
}

export function getEmbeddedPlaybackData(
  source: EmbeddedPlaybackGlobals = globalThis as EmbeddedPlaybackGlobals,
): string | null {
  return typeof source.__VISER_EMBED_DATA__ === "string"
    ? source.__VISER_EMBED_DATA__
    : null;
}

export function getEmbeddedPlaybackDefaultMode(
  source: EmbeddedPlaybackGlobals = globalThis as EmbeddedPlaybackGlobals,
): "light" | "dark" | null {
  const config = source.__VISER_EMBED_CONFIG__;
  if (!config || typeof config !== "object") return null;

  const darkMode = (config as EmbeddedPlaybackConfig).darkMode;
  if (typeof darkMode !== "boolean") return null;
  return darkMode ? "dark" : "light";
}
