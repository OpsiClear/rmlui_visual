// Vocabulary for "is this working, stale or failed" shared by workbench and protocol.
import { COMMAND_ACK_TIMEOUT_MS } from "./waitTier.ts";

// the design rules' attention limit ("10 s keeps attention on the task") is the command acknowledgement timeout
export const ATTENTION_LIMIT_MS = COMMAND_ACK_TIMEOUT_MS;

export type CommandOutcome =
  | { status: "ok" }
  | { status: "refused"; reason: string; error: string }
  | { status: "timeout" }
  // Never sent: the transport was down when the command was issued
  | { status: "offline" }
  // Sent, but the connection dropped before an answer, so the host may or may not have applied it
  | { status: "unknown" };

export const STALE_MESSAGE = "Disconnected: showing last known state";
export const STALE_REASON = "Disconnected from the host";
