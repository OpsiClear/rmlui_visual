export interface ViewerAppearanceStorageScopeInput {
  path: string;
  messageSource: "websocket" | "file_playback";
  server: string | null;
  playbackPath: string | null;
  defaultServer?: string | null;
}

/**
 * Create a stable per-viewer scope string for persisted appearance
 * preferences.
 *
 * Only the active server matters for websocket viewers. File playback viewers
 * are scoped by playback path instead.
 */
export function createViewerAppearanceStorageScope(
  input: ViewerAppearanceStorageScopeInput,
): string {
  const normalizedServer = input.server && input.server.length > 0
    ? input.server
    : input.defaultServer && input.defaultServer.length > 0
    ? input.defaultServer
    : null;
  const normalizedPlaybackPath = input.playbackPath &&
      input.playbackPath.length > 0
    ? input.playbackPath
    : null;

  return JSON.stringify({
    path: input.path,
    server: input.messageSource === "websocket" ? normalizedServer : null,
    playbackPath: input.messageSource === "file_playback"
      ? normalizedPlaybackPath
      : null,
  });
}
