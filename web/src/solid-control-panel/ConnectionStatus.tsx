import {
  createEffect,
  createMemo,
  createSignal,
  onCleanup,
  Show,
} from "solid-js";
import { useControlPanelServerState } from "../apps/hooks/index.ts";
import { useViewer } from "../context/ViewerContext.tsx";
import { TYPOGRAPHY } from "../solid-components/StyleConstants.ts";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";
import { useNotifications } from "../stores/NotificationProvider.tsx";
import {
  type ConnectionDisplay,
  deriveConnectionDisplay,
  DISCONNECT_NOTIFICATION_ID,
} from "./connectionStatus.ts";

export function ConnectionStatus() {
  const viewer = useViewer();
  const controlPanelState = useControlPanelServerState();
  const debug = useUiDebugLabel();
  const notifications = useNotifications();

  // Persistent across renders: once a session is established we treat any
  // subsequent disconnect as a lost connection ("Reconnecting…") rather
  // than an initial connect ("Connecting…").
  const [hasEverConnected, setHasEverConnected] = createSignal(false);

  const connected = () => viewer.websocketConnected();
  const sceneLabel = () => controlPanelState()?.label ?? "";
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

  // Track the connect/disconnect lifecycle so we can:
  //   - set `hasEverConnected` after the first successful connect
  //   - raise a persistent toast when an established session drops
  //   - dismiss the toast as soon as the session is restored
  createEffect((prevConnected: boolean | undefined) => {
    const isConnected = connected();
    if (isConnected) {
      setHasEverConnected(true);
      if (prevConnected === false) {
        // Reconnect: dismiss any "Disconnected" toast that may still be up.
        notifications.hide(DISCONNECT_NOTIFICATION_ID);
      }
    } else if (prevConnected === true) {
      // Established session dropped — show a persistent notification.
      const url = serverUrl();
      notifications.show({
        id: DISCONNECT_NOTIFICATION_ID,
        title: "Disconnected",
        message: url
          ? `Server ${url} is not reachable; reconnecting...`
          : "Server is not reachable; reconnecting...",
        color: "red",
        withCloseButton: true,
        loading: true,
        autoClose: false,
      });
    }
    return isConnected;
  }, undefined);

  onCleanup(() => {
    // Avoid leaking a stale toast if the viewer tears down mid-disconnect.
    notifications.hide(DISCONNECT_NOTIFICATION_ID);
  });

  const tooltipText = () =>
    debug.appendClientSuffix(
      display().phase === "connected" ? "Connected" : "Disconnected",
    );

  return (
    <HoverTooltip text={tooltipText()}>
      <div
        style={{
          display: "flex",
          "align-items": "center",
          gap: "var(--viser-spacing-sm)",
        }}
      >
        <div
          style={{
            display: "flex",
            "align-items": "center",
            "justify-content": "center",
            width: "14px",
            height: "14px",
            "flex-shrink": "0",
          }}
        >
          <Show when={display().showGreenDot}>
            <div
              style={{
                width: "6px",
                height: "6px",
                "border-radius": "50%",
                background: "var(--vscode-testing-iconPassed, #89d185)",
              }}
            />
          </Show>
          <Show when={display().showRedDot}>
            {
              /*
               * The pulsing animation is defined as a vanilla-extract
               * global keyframe + class (`viser-connection-pulse`) in
               * `App.css.ts` — see the comment there for the rationale.
               * Keeping the keyframes out of the JSX prevents a leaked
               * inline `<style>` element from being injected on every
               * mount and avoids the historical collision with the
               * generic `@keyframes pulse` in `component-styles.css`.
               */
            }
            <div
              class="viser-connection-pulse"
              style={{
                width: "6px",
                height: "6px",
                "border-radius": "50%",
                background: "var(--vscode-errorForeground)",
              }}
            />
          </Show>
        </div>
        <span
          style={{
            "letter-spacing": TYPOGRAPHY.letterSpacingTight,
            color: "inherit",
          }}
        >
          {display().label}
        </span>
      </div>
    </HoverTooltip>
  );
}
