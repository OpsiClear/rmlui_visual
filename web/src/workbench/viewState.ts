import { formatUserMessage, type UserMessage } from "../utils/userMessage.ts";
import { longWaitMessage, type WaitTier } from "./waitTier.ts";
import type { CollectionEmptyAction, CollectionState } from "./types.ts";

// The explicit state of a data view. A failure is never shown as an empty result.
// Mirrors core/model view_state.hpp; tests/parity/view_states.json holds both copies to the same text.
export type ViewStateView =
  | "table" | "jobs" | "collection" | "controls" | "log" | "scatter" | "histogram"
  | "channels" | "viewport2d" | "viewer" | "filePicker";

export interface ViewAction {
  id: string;
  label: string;
  enabled?: boolean;
  disabledReason?: string;
}

export type ViewState =
  | { kind: "ready" }
  | { kind: "loading"; text?: string; wait?: WaitTier; query?: boolean }
  | { kind: "empty"; reason?: string; action?: ViewAction }
  | { kind: "partial"; shown: number; total: number; action?: ViewAction }
  | { kind: "stale" }
  | { kind: "failed"; message: UserMessage; action?: ViewAction };

interface StateRow {
  view: ViewStateView;
  state: "loading" | "empty" | "partial" | "stale";
  text: string;
  action?: ViewAction;
}

interface FailureRow {
  view: ViewStateView;
  what: string;
  why: string;
  next: string;
  action?: ViewAction;
}

const STATE_ROWS: readonly StateRow[] = [
  { view: "table", state: "loading", text: "Loading rows…" },
  { view: "table", state: "empty", text: "No rows yet. Rows appear here when the source publishes them." },
  { view: "table", state: "stale", text: "May be out of date" },
  { view: "jobs", state: "loading", text: "Loading jobs…" },
  { view: "jobs", state: "empty", text: "No jobs yet. Start a task to see its progress here." },
  { view: "collection", state: "loading", text: "Loading…" },
  { view: "collection", state: "empty", text: "No items yet. Items appear here when the source lists them." },
  { view: "controls", state: "empty", text: "No controls yet. Controls appear here when a script or the host adds them." },
  { view: "log", state: "empty", text: "No log output yet. Messages appear here as tasks run." },
  { view: "scatter", state: "empty", text: "No points to plot. Points appear when the source sends samples." },
  { view: "channels", state: "empty", text: "No channels yet. Channels appear when the source lists them." },
  { view: "viewport2d", state: "loading", text: "Loading image…" },
  { view: "viewport2d", state: "empty", text: "Nothing to show yet. Images appear here when the host adds a layer." },
  {
    view: "viewport2d", state: "partial", text: "Showing {shown} of {total} tiles. Retry to load the rest.",
    action: { id: "viewport2d.retryTiles", label: "Retry" },
  },
];

const FAILURE_ROWS: readonly FailureRow[] = [
  { view: "table", what: "Could not load rows", why: "This table has nothing to show", next: "Reopen the view to try again" },
  { view: "jobs", what: "Could not load jobs", why: "Running tasks are not listed", next: "Reopen the view to try again" },
  { view: "collection", what: "Could not load items", why: "This list has nothing to show", next: "Reopen the view to try again" },
  {
    view: "scatter", what: "Could not load the plot data", why: "The plot is not drawn", next: "Retry",
    action: { id: "retry", label: "Retry" },
  },
  {
    view: "histogram", what: "Could not load the histogram", why: "The range controls still work", next: "Retry",
    action: { id: "retry", label: "Retry" },
  },
  {
    view: "channels", what: "Could not read the channel list", why: "Channel settings are hidden",
    next: "Reload the document or fix the script that sets it",
  },
  {
    view: "viewport2d", what: "The 2D view stopped drawing", why: "The image and its overlays are hidden",
    next: "Retry, or reload the page if it fails again", action: { id: "viewport2d.restart", label: "Retry" },
  },
  {
    view: "viewer", what: "The viewer stopped", why: "The viewport hit an error it cannot recover from",
    next: "Reload to restore the session", action: { id: "viewer.reload", label: "Reload" },
  },
  {
    view: "filePicker", what: "The file picker could not open", why: "No path was chosen",
    next: "Type the path in the field instead",
  },
];

// The copy for a view with no row of its own, so no state but ready ever shows blank text.
const DEFAULT_LOADING = "Loading…";
const DEFAULT_EMPTY = "Nothing to show yet. Content appears here when the source sends it.";
const DEFAULT_PARTIAL = "Showing {shown} of {total}. The rest could not be loaded.";
const DEFAULT_STALE = "May be out of date";
const DEFAULT_FAILURE = {
  what: "Could not load this view", why: "Nothing is shown here", next: "Reopen the view to try again",
};

// What a view calls its content in the long-wait message; a view with no entry is "content".
const LONG_WAIT_NOUN: Record<string, string> = {
  table: "rows", jobs: "jobs", collection: "items", viewport2d: "the image",
};
// A first load has no filter or sort to change, so only a view's own query offers that remedy.
const QUERY_REMEDY = "Change the filter or sort to try again.";
const FIRST_LOAD_REMEDY = "Check the connection, or keep waiting.";

export const VIEW_STATE_KEYS: readonly (readonly [ViewStateView, ViewState["kind"]])[] = [
  ...STATE_ROWS.map((row) => [row.view, row.state] as const),
  ...FAILURE_ROWS.map((row) => [row.view, "failed"] as const),
];

function copyAction(action: ViewAction | undefined): ViewAction | undefined {
  return action && { ...action, enabled: true };
}

export function viewStateText(view: ViewStateView, kind: "loading" | "empty" | "partial" | "stale"): string {
  return STATE_ROWS.find((row) => row.view === view && row.state === kind)?.text ?? "";
}

export function viewStateAction(view: ViewStateView, kind: ViewState["kind"]): ViewAction | undefined {
  if (kind === "failed") return copyAction(FAILURE_ROWS.find((row) => row.view === view)?.action);
  return copyAction(STATE_ROWS.find((row) => row.view === view && row.state === kind)?.action);
}

export function viewFailure(view: ViewStateView, details?: string): UserMessage {
  const row = FAILURE_ROWS.find((candidate) => candidate.view === view);
  const { what, why, next } = row ?? DEFAULT_FAILURE;
  const message: UserMessage = { what, why, next };
  if (row?.action) message.action = row.action.id;
  if (details) message.details = details;
  return message;
}

export function viewStateFromCollection(
  view: ViewStateView,
  collection?: { state: CollectionState; message?: string; emptyAction?: CollectionEmptyAction },
): ViewState {
  if (!collection) return { kind: "ready" };
  const action: ViewAction | undefined = collection.emptyAction && { ...collection.emptyAction };
  switch (collection.state) {
    case "Loading":
      return { kind: "loading", text: collection.message };
    case "Empty":
      return { kind: "empty", reason: collection.message, action };
    case "Error":
      return {
        kind: "failed",
        message: collection.message ? { what: collection.message, why: "", next: "" } : viewFailure(view),
        action,
      };
    default:
      return { kind: "ready" };
  }
}

// Same set as the C++ trim, which is narrower than String.trim.
const hostSpace = /^[ \t\r\n]+|[ \t\r\n]+$/g;

function fillCounts(text: string, shown: number, total: number): string {
  return text.replace("{shown}", () => String(shown)).replace("{total}", () => String(total));
}

export function describeViewState(view: ViewStateView, state: ViewState):
  { state: ViewState["kind"]; text: string; role: "status" | "alert"; busy: boolean; action?: ViewAction; details?: string } {
  const ownOrRow = (own: string | undefined, kind: "loading" | "empty" | "partial" | "stale", fallback: string) =>
    own || viewStateText(view, kind) || fallback;
  switch (state.kind) {
    case "ready":
      return { state: "ready", text: "", role: "status", busy: false };
    case "loading": {
      // A host's own sentence is shown as it is; otherwise the text follows the wait: blank until it is long enough
      // to label, the plain loading copy, then the message that offers a way out.
      const wait = state.wait ?? "short";
      let text = ownOrRow(state.text, "loading", DEFAULT_LOADING);
      if (!state.text) {
        if (wait === "instant" || wait === "brief") text = "";
        else if (wait === "long") {
          const noun = LONG_WAIT_NOUN[view] ?? "content";
          text = longWaitMessage(noun, state.query && view === "table" ? QUERY_REMEDY : FIRST_LOAD_REMEDY);
        }
      }
      return { state: "loading", text, role: "status", busy: true };
    }
    case "empty":
      return {
        state: "empty", text: ownOrRow(state.reason, "empty", DEFAULT_EMPTY), role: "status", busy: false,
        action: state.action,
      };
    case "partial":
      return {
        state: "partial", text: fillCounts(ownOrRow(undefined, "partial", DEFAULT_PARTIAL), state.shown, state.total),
        role: "status", busy: false, action: state.action ?? viewStateAction(view, "partial"),
      };
    case "stale":
      return { state: "stale", text: ownOrRow(undefined, "stale", DEFAULT_STALE), role: "status", busy: false };
    case "failed": {
      // A failure whose why and next are empty is a sentence its source supplied whole (product code
      // always composes all three parts). It is shown trimmed with no period added, since appending
      // to host text could corrupt a path or code at its end.
      let message = state.message;
      if (message.what.replace(hostSpace, "") === "" && message.why === "" && message.next === "") {
        message = viewFailure(view, message.details);
      }
      const text = message.why === "" && message.next === ""
        ? message.what.replace(hostSpace, "")
        : formatUserMessage(message);
      return {
        state: "failed", text, role: "alert", busy: false, action: state.action ?? viewStateAction(view, "failed"),
        ...(message.details ? { details: message.details } : {}),
      };
    }
  }
}

// The two texts of a first load that is shown through WaitStatus: the plain label and the long-wait message.
export function firstLoadLabels(view: ViewStateView): { label: string; longLabel: string } {
  return {
    label: describeViewState(view, { kind: "loading", wait: "short" }).text,
    longLabel: describeViewState(view, { kind: "loading", wait: "long" }).text,
  };
}
