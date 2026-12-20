import { detectStandaloneBootConfig } from "../protocol/config/index.ts";
import { studioStandaloneDefaults } from "./standaloneConfig.ts";
import { createViewerAppearanceStorageScope } from "../theme/appearanceScope.ts";
import type { ThemeMode } from "../theme/types.ts";
import { LogCategory, logger } from "../utils/logger.ts";

export const searchParamKey = "websocket";

export const getDefaultServerFromUrl = (href = globalThis.location.href): string => {
  const locationUrl = new URL(href);
  if (locationUrl.protocol !== "http:" && locationUrl.protocol !== "https:") {
    return "ws://localhost:8080";
  }

  const token = locationUrl.searchParams.get("token");
  locationUrl.protocol = locationUrl.protocol === "https:" ? "wss:" : "ws:";
  locationUrl.search = "";
  locationUrl.hash = "";
  let server = locationUrl.toString();
  if (server.endsWith("/")) server = server.slice(0, -1);
  if (token) {
    const withToken = new URL(server);
    withToken.searchParams.set("token", token);
    server = withToken.toString();
  }
  return server;
};

function liveFallbackMode(view: Window, server: string, defaultServer: string): ThemeMode {
  const scheme = view.document.querySelector<HTMLMetaElement>("meta#rmlui-color-scheme")?.content;
  // The document can only describe the bridge that served it.
  if (scheme === "light" || scheme === "dark") {
    if (server === defaultServer || (URL.canParse(server, defaultServer) &&
      new URL(server, defaultServer).origin === new URL(defaultServer).origin)) {
      return scheme;
    }
  }
  return view.matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light";
}

export function getInitialViewerUrlState(view = window) {
  const { location, document } = view;
  const searchParams = new URLSearchParams(location.search);
  const defaultServer = getDefaultServerFromUrl(location.href);
  const initialServer = searchParams.get(searchParamKey) ?? defaultServer;
  const embeddedConfig = document.getElementById("rmlui-ui-config");
  const bootConfig = detectStandaloneBootConfig({
    defaults: studioStandaloneDefaults,
    search: location.search,
    embeddedJsonText: embeddedConfig instanceof view.HTMLScriptElement &&
        embeddedConfig.type === "application/json"
      ? embeddedConfig.textContent
      : null,
    globalConfig: (view as typeof view & { __RMLUI_UI_CONFIG__?: unknown }).__RMLUI_UI_CONFIG__,
  });
  const messageSource = bootConfig.standalone
    ? "standalone" as const
    : "websocket" as const;

  return {
    initialServer,
    messageSource,
    bootConfig,
    fallbackMode: bootConfig.standalone ? undefined : liveFallbackMode(view, initialServer, defaultServer),
    appearanceStorageScope: messageSource === "standalone"
      ? undefined
      : createViewerAppearanceStorageScope({
        path: location.pathname,
        messageSource,
        server: initialServer,
        defaultServer,
      }),
  };
}

export function reportUiConfigDiagnostics(diagnostics: readonly string[]) {
  for (const diagnostic of diagnostics) {
    logger.warn(LogCategory.HANDLER, "[UI config] " + diagnostic);
  }
}
