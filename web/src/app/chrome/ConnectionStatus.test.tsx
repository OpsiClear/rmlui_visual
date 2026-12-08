import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  type ConnectionDisplay,
  deriveConnectionDisplay,
  DISCONNECT_NOTIFICATION_ID,
} from "./connectionStatus.ts";

/**
 * Tests for the label-derivation helper that powers
 * `ConnectionStatus.tsx`. The full component plumbs a viewer context, a
 * notification provider, and the control-panel composed app together —
 * heavier than what makes sense to exercise from a Deno unit test. The
 * helper carries the actual behaviour the U2.3 audit was about: the
 * three lifecycle phases ("Connecting", "Connected", "Reconnecting")
 * derived from `(connected, hasEverConnected)` and the human-readable
 * label that goes with each phase.
 */

function assertDisplay(
  actual: ConnectionDisplay,
  expected: ConnectionDisplay,
) {
  assertEquals(actual.phase, expected.phase);
  assertEquals(actual.label, expected.label);
  assertEquals(actual.showRedDot, expected.showRedDot);
  assertEquals(actual.showGreenDot, expected.showGreenDot);
}

Deno.test(
  "deriveConnectionDisplay returns Connecting state on the first attempt",
  () => {
    const display = deriveConnectionDisplay({
      connected: false,
      hasEverConnected: false,
      serverUrl: "ws://localhost:8080",
    });
    assertDisplay(display, {
      phase: "connecting",
      label: "Connecting to ws://localhost:8080...",
      showRedDot: true,
      showGreenDot: false,
    });
  },
);

Deno.test(
  "deriveConnectionDisplay falls back to 'Connecting...' when no server URL is known",
  () => {
    const display = deriveConnectionDisplay({
      connected: false,
      hasEverConnected: false,
    });
    assertDisplay(display, {
      phase: "connecting",
      label: "Connecting...",
      showRedDot: true,
      showGreenDot: false,
    });
  },
);

Deno.test(
  "deriveConnectionDisplay returns Connected state after the first connect",
  () => {
    const display = deriveConnectionDisplay({
      connected: true,
      hasEverConnected: true,
      label: "Scene A",
    });
    assertDisplay(display, {
      phase: "connected",
      label: "Scene A | Connected",
      showRedDot: false,
      showGreenDot: true,
    });
  },
);

Deno.test(
  "deriveConnectionDisplay omits the scene name when no label is set",
  () => {
    const display = deriveConnectionDisplay({
      connected: true,
      hasEverConnected: true,
      label: "",
    });
    assertDisplay(display, {
      phase: "connected",
      label: "Connected",
      showRedDot: false,
      showGreenDot: true,
    });
  },
);

Deno.test(
  "deriveConnectionDisplay shows Reconnecting after a lost session",
  () => {
    const display = deriveConnectionDisplay({
      connected: false,
      hasEverConnected: true,
      serverUrl: "ws://example.test/socket",
    });
    assertDisplay(display, {
      phase: "reconnecting",
      label: "Reconnecting to ws://example.test/socket...",
      showRedDot: true,
      showGreenDot: false,
    });
  },
);

Deno.test(
  "deriveConnectionDisplay distinguishes Reconnecting from Connecting solely by hasEverConnected",
  () => {
    const initial = deriveConnectionDisplay({
      connected: false,
      hasEverConnected: false,
      serverUrl: "ws://x/",
    });
    const lost = deriveConnectionDisplay({
      connected: false,
      hasEverConnected: true,
      serverUrl: "ws://x/",
    });

    assertEquals(initial.phase, "connecting");
    assertEquals(lost.phase, "reconnecting");
    assertEquals(initial.label, "Connecting to ws://x/...");
    assertEquals(lost.label, "Reconnecting to ws://x/...");
    // Both render the red pulsing dot.
    assertEquals(initial.showRedDot, true);
    assertEquals(lost.showRedDot, true);
  },
);

Deno.test(
  "DISCONNECT_NOTIFICATION_ID is stable so reconnects can dismiss the toast",
  () => {
    assertEquals(typeof DISCONNECT_NOTIFICATION_ID, "string");
    assertEquals(DISCONNECT_NOTIFICATION_ID.length > 0, true);
    // The ID is used both to show and to hide; making it a constant
    // protects against drift between the two call sites in the component.
    assertEquals(DISCONNECT_NOTIFICATION_ID, "viser-connection-lost");
  },
);
