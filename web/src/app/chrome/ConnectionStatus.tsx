import { createEffect, createMemo, createSignal, on, onCleanup } from "solid-js";
import { useViewer } from "../../session/ViewerContext.tsx";
import HoverTooltip from "../../workbench/ui/HoverTooltip.tsx";
import { language, t } from "../../workbench/locale.ts";
import { useUiDebugLabel } from "../../session/uiDebugLabel.ts";
import { useNotifications } from "../../session/stores/NotificationProvider.tsx";
import {
  type ConnectionDisplay,
  deriveConnectionDisplay,
  DISCONNECT_NOTIFICATION_ID,
  sanitizeDisplayServerUrl,
} from "./connectionStatus.ts";

export function ConnectionStatus() {
  const viewer = useViewer();
  const debug = useUiDebugLabel();
  const notifications = useNotifications();

  // Persistent across renders: once a session is established we treat any
  // subsequent disconnect as a lost connection ("Reconnecting…") rather
  // than an initial connect ("Connecting…").
  const [hasEverConnected, setHasEverConnected] = createSignal(false);

  const connected = () => viewer.websocketConnected();
  const sceneLabel = () => viewer.workbenchStore.titleBar().title;
  const serverUrl = () => viewer.serverUrl();

  // Reactive view-model produced by the pure helper.
  const display = createMemo<ConnectionDisplay>(() =>
    deriveConnectionDisplay({
      connected: connected(),
      hasEverConnected: hasEverConnected(),
      label: sceneLabel(),
      serverUrl: serverUrl(),
    })
  );

  const disconnected = () => {
    const url = sanitizeDisplayServerUrl(serverUrl());
    return {
      id: DISCONNECT_NOTIFICATION_ID,
      title: t("Disconnected"),
      message: url
        ? t("Server {server} is not reachable; reconnecting...", { server: url })
        : t("Server is not reachable; reconnecting..."),
      color: "red" as const,
      withCloseButton: true,
      loading: true,
      autoClose: false as const,
    };
  };
  // A dismissed or absent notice stays that way: update only changes an existing entry.
  createEffect(on(language, () => notifications.update(disconnected()), { defer: true }));

  // Track the connect/disconnect lifecycle so we can:
  //   - set `hasEverConnected` after the first successful connect
  //   - raise a persistent toast when an established session drops
  //   - dismiss the toast as soon as the session is restored
  createEffect((prev: { connected: boolean; server: string | undefined } | undefined) => {
    const isConnected = connected();
    const server = serverUrl();
    if (prev && prev.server !== server) {
      setHasEverConnected(false);
      notifications.hide(DISCONNECT_NOTIFICATION_ID);
      if (isConnected) setHasEverConnected(true);
      return { connected: isConnected, server };
    }
    if (isConnected) {
      setHasEverConnected(true);
      if (prev?.connected === false) {
        // Reconnect: dismiss any "Disconnected" toast that may still be up.
        notifications.hide(DISCONNECT_NOTIFICATION_ID);
      }
    } else if (prev?.connected === true) {
      // Established session dropped — show a persistent notification.
      notifications.show(disconnected());
    }
    return { connected: isConnected, server };
  }, undefined);

  onCleanup(() => {
    // Avoid leaking a stale toast if the viewer tears down mid-disconnect.
    notifications.hide(DISCONNECT_NOTIFICATION_ID);
  });

  return (
    <HoverTooltip text={debug.appendClientSuffix(display().label)} popup>
      <span class="workbench-status-item workbench-connection" role="status" aria-label={display().label}>
        <span
          aria-hidden="true"
          class="workbench-connection-dot"
          classList={{
            connected: display().showGreenDot,
            "rvis-connection-pulse": display().showRedDot,
          }}
        />
        <span class="workbench-connection-label">{display().label}</span>
      </span>
    </HoverTooltip>
  );
}
