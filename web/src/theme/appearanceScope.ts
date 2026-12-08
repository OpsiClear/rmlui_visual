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
  const normalizedServer = input.server && input.server.length > 0
    ? input.server
    : input.defaultServer && input.defaultServer.length > 0
    ? input.defaultServer
    : null;

  return JSON.stringify({
    path: input.path,
    server: input.messageSource === "websocket" ? normalizedServer : null,
  });
}
