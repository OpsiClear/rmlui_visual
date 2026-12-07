import { detectStandaloneBootConfig } from "../config/index.ts";
import { searchParamKey } from "../SearchParamsUtils.tsx";
import { createViewerAppearanceStorageScope } from "../theme/appearanceScope.ts";
import {
  getEmbeddedPlaybackData,
  getEmbeddedPlaybackDefaultMode,
} from "../utils/embeddedPlayback.ts";
import { LogCategory, logger } from "../utils/logger.ts";

/**
 * Gets default WebSocket server URL based on current window location.
 */
export const getDefaultServerFromUrl = (): string => {
  if (
    globalThis.location.protocol !== "http:" &&
    globalThis.location.protocol !== "https:"
  ) {
    return "ws://localhost:8080";
  }

  const locationUrl = new URL(globalThis.location.href);
  locationUrl.protocol = locationUrl.protocol === "https:" ? "wss:" : "ws:";
  locationUrl.search = "";
  locationUrl.hash = "";
  let server = locationUrl.toString();
  if (server.endsWith("/")) server = server.slice(0, -1);
  return server;
};

export function getInitialViewerUrlState() {
  const searchParams = new URLSearchParams(globalThis.location.search);
  const playbackPath = searchParams.get("playbackPath");
  const embeddedPlaybackData = getEmbeddedPlaybackData();
  const embeddedDarkMode = getEmbeddedPlaybackDefaultMode();
  const servers = searchParams.getAll(searchParamKey);
  const initialServer = servers.length >= 1
    ? servers[0]
    : getDefaultServerFromUrl();
  const embeddedConfig = document.getElementById("rmlui-ui-config");
  const bootConfig = detectStandaloneBootConfig({
    search: globalThis.location.search,
    embeddedJsonText: embeddedConfig instanceof HTMLScriptElement &&
        embeddedConfig.type === "application/json"
      ? embeddedConfig.textContent
      : null,
    globalConfig:
      (globalThis as typeof globalThis & { __RMLUI_UI_CONFIG__?: unknown })
        .__RMLUI_UI_CONFIG__,
  });
  const messageSource = bootConfig.standalone
    ? "standalone" as const
    : playbackPath === null && embeddedPlaybackData === null
    ? "websocket" as const
    : "file_playback" as const;
  const effectivePlaybackPath = playbackPath ?? "__embedded__";

  return {
    initialServer,
    playbackPath,
    embeddedPlaybackData,
    embeddedDarkMode,
    messageSource,
    bootConfig,
    appearanceStorageScope: messageSource === "standalone"
      ? undefined
      : createViewerAppearanceStorageScope({
        path: globalThis.location.pathname,
        messageSource,
        server: initialServer,
        playbackPath: messageSource === "file_playback"
          ? effectivePlaybackPath
          : null,
        defaultServer: getDefaultServerFromUrl(),
      }),
  };
}

export function reportUiConfigDiagnostics(diagnostics: readonly string[]) {
  for (const diagnostic of diagnostics) {
    logger.warn(LogCategory.HANDLER, "[UI config] " + diagnostic);
  }
}
