export interface ViewerAppearanceStorageScopeInput {
  path: string;
  messageSource: "websocket" | "standalone";
  server: string | null;
  defaultServer?: string | null;
}

/**
 * Create a stable per-viewer scope string for persisted appearance
 * preferences.
 */
export function createViewerAppearanceStorageScope(
  input: ViewerAppearanceStorageScopeInput,
): string {
  let normalizedServer = input.server && input.server.length > 0
    ? input.server
    : input.defaultServer && input.defaultServer.length > 0
    ? input.defaultServer
    : null;

  // Workspace identity must survive reconnects with a fresh connection token.
  const baseUrl = globalThis.location?.href ?? "http://localhost";
  if (normalizedServer && URL.canParse(normalizedServer, baseUrl)) {
    const url = new URL(normalizedServer, baseUrl);
    if (url.searchParams.has("token") || url.username || url.password) {
      url.searchParams.delete("token");
      url.username = "";
      url.password = "";
      normalizedServer = url.toString().replace(/\/$/, "");
    }
  }

  return JSON.stringify({
    path: input.path,
    server: input.messageSource === "websocket" ? normalizedServer : null,
  });
}
