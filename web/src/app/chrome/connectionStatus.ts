/**
 * Connection-status helpers (no UI dependencies).
 *
 * The status bar in `ConnectionStatus.tsx` needs to distinguish between
 *  - the very first connection attempt ("Connecting…")
 *  - an established session ("<scene label> | Connected" — or just
 *    "Connected" when no scene label is set)
 *  - a lost session that is now reconnecting ("Reconnecting…")
 *
 * The third state is important because users were previously shown the
 * same "Connecting…" label as the initial connect, with no notification
 * surfacing the disconnect. This module owns the small piece of pure
 * logic that maps `(connected, hasEverConnected, label)` to a state
 * descriptor so the component side stays focused on rendering and the
 * mapping can be unit-tested in isolation.
 */

import { t } from "../../workbench/locale.ts";

/** High-level lifecycle of the websocket connection from the UI's POV. */
export type ConnectionPhase = "connecting" | "connected" | "reconnecting";

/** Inputs to {@link deriveConnectionDisplay}. */
export interface ConnectionDisplayInput {
  /** Current value of `viewer.websocketConnected()`. */
  connected: boolean;
  /**
   * True once the websocket has reached the connected state at least once
   * during the lifetime of the viewer page. Used to tell "first connect"
   * from "lost session".
   */
  hasEverConnected: boolean;
  /**
   * Optional human-readable scene label from the control panel. When
   * present, the connected-state label becomes `"<label> | Connected"`
   * to match the historical UX. Empty string falls back to the bare label.
   */
  label?: string;
  /**
   * Server URL that the viewer is currently pointed at. Used in the
   * connecting / reconnecting labels so users can tell what the viewer
   * is reaching for.
   */
  serverUrl?: string;
}

/** Output shape consumed by `ConnectionStatus.tsx`. */
export interface ConnectionDisplay {
  phase: ConnectionPhase;
  /** Text to render next to the status dot. */
  label: string;
  /** Whether to render the red pulsing "trying to connect" dot. */
  showRedDot: boolean;
  /** Whether to render the steady green "connected" dot. */
  showGreenDot: boolean;
}

export function sanitizeDisplayServerUrl(raw?: string): string | undefined {
  if (!raw || raw.length === 0) return raw;
  const isAbsolute = URL.canParse(raw);
  const base = isAbsolute ? undefined : (globalThis.location?.href ?? "http://localhost");
  if (!isAbsolute && !URL.canParse(raw, base)) return raw;
  const parsed = isAbsolute ? new URL(raw) : new URL(raw, base);
  const hadCreds = parsed.username !== "" || parsed.password !== "";
  const hadToken = parsed.searchParams.has("token");
  if (!hadCreds && !hadToken) return raw;
  parsed.username = "";
  parsed.password = "";
  parsed.searchParams.delete("token");
  return isAbsolute ? parsed.toString() : `${parsed.pathname}${parsed.search}${parsed.hash}`;
}

/**
 * Derive the visible label + dot styling for the connection status row.
 * Pure function — safe to call inside memos or unit tests.
 */
export function deriveConnectionDisplay(
  input: ConnectionDisplayInput,
): ConnectionDisplay {
  const { connected, hasEverConnected, label, serverUrl } = input;
  const safeServerUrl = sanitizeDisplayServerUrl(serverUrl);
  if (connected) {
    return {
      phase: "connected",
      label: label && label.length > 0 ? t("{label} | Connected", { label }) : t("Connected"),
      showRedDot: false,
      showGreenDot: true,
    };
  }

  const target = safeServerUrl && safeServerUrl.length > 0
    ? t("Reconnecting to {server}...", { server: safeServerUrl })
    : t("Reconnecting...");
  const initial = safeServerUrl && safeServerUrl.length > 0
    ? t("Connecting to {server}...", { server: safeServerUrl })
    : t("Connecting...");

  return {
    phase: hasEverConnected ? "reconnecting" : "connecting",
    label: hasEverConnected ? target : initial,
    showRedDot: true,
    showGreenDot: false,
  };
}

/** Stable id for the persistent disconnect notification. */
export const DISCONNECT_NOTIFICATION_ID = "rvis-connection-lost";
