import { detectStandaloneBootConfig } from "../protocol/config/index.ts";
import { searchParamKey } from "./SearchParamsUtils.tsx";
import { createViewerAppearanceStorageScope } from "../theme/appearanceScope.ts";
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
    : "websocket" as const;

  return {
    initialServer,
    messageSource,
    bootConfig,
    appearanceStorageScope: messageSource === "standalone"
      ? undefined
      : createViewerAppearanceStorageScope({
        path: globalThis.location.pathname,
        messageSource,
        server: initialServer,
        defaultServer: getDefaultServerFromUrl(),
      }),
  };
}

export function reportUiConfigDiagnostics(diagnostics: readonly string[]) {
  for (const diagnostic of diagnostics) {
    logger.warn(LogCategory.HANDLER, "[UI config] " + diagnostic);
  }
}
