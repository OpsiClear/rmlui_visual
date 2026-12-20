# Web Operational Truth Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The web frontend always shows whether the host connection and each command are working, refused, stale or dead, and every failure says what happened, how far it reaches and what to do next.

**Architecture:** Two shared mechanisms replace per-view guesses. One `ConnectionState` with a terminal `failed` phase flows worker → producer → `ViewerContext`; the status bar, the toast, `live` and `stale` all derive from it. One pending-command registry in `protocol/` gives every state-changing command a `requestId`, settles it `ok | refused | timeout | offline`, and feeds one notifier. The bridge gains additive replies and a capability list, so old peers keep working.

**Tech Stack:** SolidJS + TypeScript on Deno (`deno test`, Vite + happy-dom view harness), MessagePack Layer 1 protocol, C++17 `web_bridge` (nlohmann JSON), CTest.

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md` — "I2 Truthful connection and command state (web)"

## Global Constraints

- Rules closed (both `must`): `state-operational-states` "Working, complete, partial, stale and failed are visibly different states; a failure is never shown as an empty result." and `state-error-message` "An error states what happened, why or how far it reaches, and the next step."
- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering. In that table `protocol` may import `workbench` but not `session`, `app` or `modules/*`; `workbench` may import neither `protocol` nor `session`.
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet. This plan adds no token; every new length is an existing `--space-*` / `--size-*` variable.
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods. Wire `reason` strings follow their neighbours in `web_bridge.cpp` (a sentence with a period, like `"Nothing to undo."`).
- From the design rules (`C:\Users\HEQ\Projects\design_rules\README.md`): "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`."
- The one new number is the 10 s limit, from the rules' "about 0.1 s feels instantaneous, 1 s keeps the user's flow of thought, and 10 s keeps attention on the task". It is defined once, as `ATTENTION_LIMIT_MS`; the response-tiers plan later makes it an alias of its long threshold.
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits.
- Web commands run from `web/`. Plain tests: `deno test --allow-read --allow-env <file>`, pass is `ok | N passed | 0 failed`. View tests (`workbenchViews.test.tsx`, `ChromeDomChecks.tsx`) run only through `deno test -A scripts/workbenchViewHarness.ts --filter "<name>"`.
- `protocol/connectionState.ts` and `protocol/pendingCommands.ts` import nothing from `solid-js`.
- Test blocks below give each test's name and its assertions; the setup named in the leading comment follows the neighbouring tests in the same file.

## Verified against the code (differs from the audit notes)

- Unknown job progress never reaches the browser: `web_bridge.cpp:720` sends a non-finite fraction as `0.0` and `layer1Messages.ts:436-439` rejects a non-finite one, so the `: 0` branch at `JobsView.tsx:79-84` is unreachable from a live host. Showing unknown progress needs a model field hosts can set, so it is owned by `2026-12-19-response-tiers.md` (Tasks 6 and 8), as is the cue for a pending table query (its Task 3). This plan touches neither.
- The worker can tell two terminal causes apart: close code 1002 (`WebsocketServerWorker.ts:376-381`) and an unparsable server URL (`:294-321`, also never retried). A refused handshake (`http_ws_server.cpp:941-973`) reaches the browser as close 1006, the same as a network drop, and the bridge echoes any offered subprotocol, so "rejected" and "version mismatch" cannot be told apart and are not modelled.
- The bridge never answers a job command or an action invoke (`web_bridge.cpp:1586-1595`, `:1729-1731`), at `HEAD` or in the working tree. A new browser must learn from the host which kinds are acknowledged (Task 1 `commandAcks`), or it would report every such command to an older host as unanswered.

## Review Focus

1. The host answers after the 10 s limit (a slow operator): the timeout notice is replaced or withdrawn, never left beside a second notice. Tests: Task 4 and Task 5, step 1.
2. A host built before this change (no `commandAcks`): job commands and actions are still delivered, without a `requestId` and without a false "no answer". Test: Task 4 step 1.
3. A standalone page, or a live page before its first session: no "disconnected" notice and no stale banner. Tests: Task 4 step 1 (an action before a session), Task 6 step 1; a sender without a registry is pinned by the existing test at `layer1Handler.test.ts:1130-1145`.
4. The user closes the disconnect toast while retries continue: the next retry does not bring it back; a terminal failure does. Test: Task 3 step 1.
5. The same command is refused many times (held Ctrl+Z, a slider dragged against a locked object): one notice is replaced, not stacked. Test: Task 5 step 1.

---

### Task 1: Bridge acknowledges job commands and actions and advertises it

**Files:**
- Modify: `core/web_bridge/src/web_bridge.cpp:1285-1291` (`pack`), `:1574-1578` (editor guard), `:1586-1595` (action invoke), `:1729-1731` (job command)
- Modify: `tests/parity/protocol_cases.json`, `README.md:3893-3897`
- Test: `tests/web_bridge_test.cpp` (`test_operator_result_acks` `:1141-1200`, `test_layer1_views_and_tiles` `:2107-2115`)

**Interfaces (wire, all optional):**
- `WorkbenchJobCommandMessage.requestId` and `WorkbenchActionInvokeMessage.requestId`: when non-empty (`read_request_id`), only the sender gets one `WorkbenchOperatorResultMessage` through the existing `send_operator_result`, with `created` empty. Without it both branches behave exactly as today, including rethrowing.
  - Job: `id` is the `command` string; `done: true` once `host.on_job_command` returns; no handler → `done: false, reason: "No job handler."`; the handler throws → `done: false, error: e.what()`.
  - Action: `id` is the action id; `done` is the result of `host.actions->invoke`; when false, `reason` is `host.actions->status(id, context).disabled_reason`, or `"Action is unavailable."` when that is empty; no registry → `"No action registry."`; `allow_action` rejects → `"Action is not allowed."`; a throw → `error: e.what()`. The reply is sent after the existing `layout_changed` block.
  - Editor guard: both types join undo/redo and operator invoke in the `"The active editor changed."` reply.
- Handshake envelope: in `pack`, when `replay` is set, add `"commandAcks": ["action", "job"]` beside `replayBroadcast`.

- [ ] **Step 1: Write the failing tests**

```cpp
// test_operator_result_acks, new case 4. Before the bridge is built: actions "test.run" (++runs) and "test.refuse" (status
// ActionStatus{true, false, false, "Select an object first."}); host.on_job_command throws std::runtime_error("Job is gone") for job_id "gone"
const auto ack = [&](Json request) {
    ws.send_message(std::move(request));
    return message(ws.batch(false, true), "WorkbenchOperatorResultMessage");
};
const auto job = [](const char* id, const char* request) {
    return Json{{"type", "WorkbenchJobCommandMessage"}, {"viewId", "tasks"}, {"jobId", id}, {"command", "cancel"}, {"requestId", request}};
};
const auto ack_job = ack(job("build", "r-job"));
check(ack_job.at("requestId") == "r-job" && ack_job.at("id") == "cancel" && ack_job.at("done") == true, "job command ack mismatch");
check(ack(job("gone", "r-gone")).at("error") == "Job is gone", "job failure ack mismatch");
check(ack({{"type", "WorkbenchActionInvokeMessage"}, {"id", "test.run"}, {"requestId", "r-run"}}).at("done") == true && runs == 1,
    "action ack mismatch");
const auto refused = ack({{"type", "WorkbenchActionInvokeMessage"}, {"id", "test.refuse"}, {"requestId", "r-no"}});
check(refused.at("done") == false && refused.at("reason") == "Select an object first.", "action refusal ack mismatch");
// test_layer1_views_and_tiles, after the check at :2114
check(initial.at("commandAcks") == Json::array({"action", "job"}), "handshake lists acknowledged command kinds");
```

- [ ] **Step 2: Build and see them fail** — from the repo root: `cmake -S . -B _b -DRMLUI_VISUAL_BUILD_WORKBENCH=OFF -DRMLUI_VISUAL_BUILD_WEB_BRIDGE=ON -DRMLUI_VISUAL_BUILD_TESTS=ON`, `cmake --build _b --config Release --target web_bridge_test`, `ctest --test-dir _b -C Release --output-on-failure -R "^web_bridge$"`. Expected: FAIL (`job command ack mismatch`, or a wait for a reply that never comes).
- [ ] **Step 3: Implement the wire contract above.** The job command without a `requestId` at `:2143` must still produce no reply.
- [ ] **Step 4: Update the fixture and README.** In `tests/parity/protocol_cases.json` insert two outbound cases before `WorkbenchTableInteractionMessage` (the web test compares the last four outbound entries, so those stay last): `{ "type": "WorkbenchActionInvokeMessage", "id": "workbench.action.togglePanel", "requestId": "req-action" }` and `{ "type": "WorkbenchJobCommandMessage", "viewId": "tasks", "jobId": "build", "command": "cancel", "requestId": "req-job" }`. In `README.md` after `:3895-3897`, state the two additions (the optional `requestId` replies and `commandAcks`) in two sentences.
- [ ] **Step 5: Run and see them pass** — `cmake --build _b --config Release --target web_bridge_test parity_test`, `ctest --test-dir _b -C Release --output-on-failure -R "^(web_bridge|parity)$"` → `100% tests passed, 0 tests failed out of 2`. From `web/`: `deno test --allow-read --allow-env src/workbench/parityFixtures.test.ts src/sdk/client.test.ts` → `0 failed` (the web checks ignore keys they do not list, so the new fields pass before Task 4 types them).
- [ ] **Step 6: Commit** — `git add core/web_bridge/src/web_bridge.cpp tests/web_bridge_test.cpp tests/parity/protocol_cases.json README.md`; `Acknowledge job and action commands`

---

### Task 2: One connection state from worker to viewer

**Files:**
- Create: `web/src/protocol/connectionState.ts`, `web/src/protocol/connectionState.test.ts`
- Modify: `web/src/protocol/transport/websocketWorkerTypes.ts`, `WebsocketServerWorker.ts:294-321,363-398,480-485`, `websocketProducer.ts:96-104`, `web/src/protocol/index.ts`, `web/src/session/ViewerContext.tsx:66-67,130`, `web/src/app/WebsocketBridge.tsx:58-71`
- Modify (call sites of the removed setter): `web/src/app/HostIsolationChecks.tsx:74`, `web/src/app/chrome/ChromeDomChecks.tsx:107,624,632,635,656`, `web/src/session/ViewerContext.test.tsx:120,249,253`
- Test: `web/src/protocol/transport/WebsocketServerWorker.test.ts`, `websocketProducer.test.ts`

**Interfaces:**

```ts
// protocol/connectionState.ts
export type ConnectionFailureReason = "protocol-error" | "invalid-url";
export interface ConnectionRetry { attempt: number; delayMs: number } // attempt: 1-based number of the retry now scheduled
export type ConnectionState =
  | { phase: "connecting"; retry?: ConnectionRetry; closeCode?: number }
  | { phase: "connected" }
  | { phase: "reconnecting"; retry: ConnectionRetry; closeCode?: number }
  | { phase: "failed"; reason: ConnectionFailureReason; established: boolean; closeCode?: number; detail?: string };
export type ConnectionEvent =
  | { type: "reset" }
  | { type: "connected"; commandAcks?: readonly string[] }
  | { type: "closed"; closeCode?: number; closeReason?: string; retry?: ConnectionRetry; failure?: ConnectionFailureReason };
export const initialConnectionState: ConnectionState = { phase: "connecting" };
export function reduceConnection(state: ConnectionState, event: ConnectionEvent): ConnectionState;
```

- Reducer: `reset` → initial. `connected` → `{ phase: "connected" }`. `closed` with `failure` → `failed`; `established` is true when the state was `connected`, `reconnecting`, or `failed` with `established`; `detail` is a non-empty `closeReason`. `closed` with `retry` → `reconnecting` when established, else `connecting` with the retry. `closed` with neither (worker teardown) → the same state object. Absent values are omitted, not `undefined`.
- Worker: the `closed` message gains `retry?` and `failure?`, exactly one of them whenever `server !== null`. Code 1002 → `failure: "protocol-error"`; the constructor `catch` → `failure: "invalid-url"`; otherwise `retry: { attempt, delayMs }`, where `delayMs` is the existing `Math.min(1000 * 2 ** reconnectAttempt, 15000)` and `attempt` is a separate counter of closes since the last `onopen` or server change (`reconnectAttempt` stays capped at 5). The `connected` message gains `commandAcks?: string[]`, set only when the envelope carries an array of strings.
- Producer: `WebsocketProducerParams.onConnectionEvent: (event: ConnectionEvent) => void` replaces `setWebsocketConnected`. It forwards `connected` (with `commandAcks` when present) and `closed` (the worker's fields), and emits `{ type: "reset" }` on cleanup. The 1002 `logger.error` line stays.
- `ViewerContextValue`: adds `connection: Accessor<ConnectionState>` and `dispatchConnection(event: ConnectionEvent): void` (applies `reduceConnection`). `websocketConnected` stays, now `connection().phase === "connected"`. `setWebsocketConnected` is removed.
- `WebsocketBridge.tsx` keeps today's order inside one `batch`: session flags first (any event but `connected` deactivates; `connected` reactivates when `sessionEstablished`), then `viewer.dispatchConnection(event)`.

- [ ] **Step 1: Write the failing tests**

```ts
// connectionState.test.ts — "reduceConnection keeps a scheduled retry and a terminal failure apart"; retry = { attempt: 1, delayMs: 1000 }
let state = reduceConnection(initialConnectionState, { type: "closed", closeCode: 1006, retry });
assertEquals(state, { phase: "connecting", retry, closeCode: 1006 });
state = reduceConnection(reduceConnection(state, { type: "connected" }), { type: "closed", closeCode: 1006, closeReason: "", retry });
assertEquals(state, { phase: "reconnecting", retry, closeCode: 1006 });
state = reduceConnection(state, { type: "closed", closeCode: 1002, closeReason: "Invalid frame", failure: "protocol-error" });
assertEquals(state, { phase: "failed", reason: "protocol-error", established: true, closeCode: 1002, detail: "Invalid frame" });
assertStrictEquals(reduceConnection(state, { type: "closed" }), state);
assertEquals(reduceConnection(state, { type: "reset" }), initialConnectionState);

// WebsocketServerWorker.test.ts — "worker reports each retry it schedules and a terminal failure without one", in withWorkerHarness
dispatch({ type: "set_server", server: "http://[" });
assertEquals(outgoing.at(-1)?.data, { type: "closed", closeCode: 1006, closeReason: "Invalid server URL", failure: "invalid-url" });
assertEquals(pendingTimers(), 0);
dispatch({ type: "set_server", server: "ws://first" });
sockets()[0].onclose?.({ code: 1006, reason: "" } as CloseEvent);
assertEquals(outgoing.at(-1)?.data, { type: "closed", closeCode: 1006, closeReason: "", retry: { attempt: 1, delayMs: 1000 } });
runNextTimer();
sockets()[1].onclose?.({ code: 1006, reason: "" } as CloseEvent);
assertEquals(outgoing.at(-1)?.data, { type: "closed", closeCode: 1006, closeReason: "", retry: { attempt: 2, delayMs: 2000 } });
```

Also: the exact `closed` payload asserted in the existing worker test at `:206-212` gains `failure: "protocol-error"`. In `websocketProducer.test.ts` the harness collects `events: ConnectionEvent[]`; each `connectedStates` assertion becomes the same sequence of `event.type` (`true` → `"connected"`, `false` → `"closed"`), and the first test ends with `assertEquals(h.events.at(-1), { type: "reset" })` after `h.dispose()`.

- [ ] **Step 2: Run and see them fail** — `deno test --allow-read --allow-env src/protocol/connectionState.test.ts src/protocol/transport/` → FAIL, `connectionState.ts` not found.
- [ ] **Step 3: Implement.** At the nine call sites, `setWebsocketConnected(true)` becomes `dispatchConnection({ type: "connected" })` and `(false)` becomes `dispatchConnection({ type: "closed", closeCode: 1006, retry: { attempt: 1, delayMs: 1000 } })`.
- [ ] **Step 4: Run and see them pass** — the Step 2 command, `deno test --allow-read --allow-env src/session/ViewerContext.test.tsx`, `deno task typecheck`, `deno test -A scripts/workbenchViewHarness.ts --filter "lost connection"` → `0 failed`, no type errors.
- [ ] **Step 5: Commit** — `git add` the files listed above; `Model the connection as one state with a terminal failed phase`

---

### Task 3: Status label and three-part connection toast

**Files:**
- Modify: `web/src/app/chrome/connectionStatus.ts`, `web/src/app/chrome/ConnectionStatus.tsx:18-77`
- Modify: `web/src/session/stores/NotificationProvider.tsx` (`Notification`), `web/src/app/chrome/NotificationContainer.tsx:125-127`, `web/src/workbench/workbenchChrome.css` (after `.workbench-toast-message`)
- Test: `web/src/app/chrome/ConnectionStatus.test.tsx`, `web/src/app/chrome/ChromeDomChecks.tsx`

**Interfaces:**
- Produces: `Notification.details?: string` (Tasks 5 and 7 use it), rendered below the message as `<details class="workbench-toast-details"><summary>Details</summary><pre>{details}</pre></details>`; the sheet rule uses only `var(--space-2)`, `var(--font-small)`, `white-space: pre-wrap` and `overflow-wrap: anywhere`.

```ts
// connectionStatus.ts — ConnectionPhase and the connected / hasEverConnected inputs are removed
export interface ConnectionDisplayInput { state: ConnectionState; label?: string; serverUrl?: string }
export interface ConnectionDisplay { phase: ConnectionState["phase"]; label: string; showRedDot: boolean; showGreenDot: boolean }
export interface ConnectionNotice { title: string; message: string; details?: string; loading: boolean; reload: boolean }
export function connectionNotice(state: ConnectionState, serverUrl?: string): ConnectionNotice | undefined;
```

- Labels: `connected` and `connecting` without a retry are unchanged; `connecting` with a retry → `Connecting to ${url}... (retry ${attempt})`; `reconnecting` → `Reconnecting to ${url}... (retry ${attempt})` (no URL: `Reconnecting... (retry N)`); `failed` → `Not connected: protocol error` or `Not connected: invalid server address`. `showRedDot` (the pulse) is true only for `connecting` and `reconnecting`; `failed` has both flags false, which leaves the steady error-coloured base dot (`workbenchChrome.css:1124-1133`).
- `connectionNotice` returns `undefined` for `connected` and `connecting`. `url` is `sanitizeDisplayServerUrl(serverUrl) ?? "the server"`; `s` is `Math.round(retry.delayMs / 1000)`.

| State | title | message | details | loading | reload |
|---|---|---|---|---|---|
| `reconnecting` | `Disconnected` | `Lost the connection to ${url}. Views show the last known state and commands are not sent. Retry ${attempt} starts in ${s} s; reload to reconnect now.` | none | true | true |
| `failed`, `protocol-error` | `Connection failed` | `${url} closed the connection with a protocol error, so retrying has stopped. Views show the last known state and commands are not sent. Reload the page; if it fails again, the page and the host are probably different versions.` | `WebSocket close ${closeCode}`, plus `: ${detail}` when set | false | true |
| `failed`, `invalid-url` | `Connection failed` | `"${url}" is not a valid server address, so no connection was attempted. Correct the address in Server Settings.` | none | false | false |

- `ConnectionStatus.tsx`: one effect over `connectionNotice(viewer.connection(), viewer.serverUrl())`. No notice → `notifications.hide(DISCONNECT_NOTIFICATION_ID)`. A notice in a new phase → `notifications.show`; a changed notice in the same phase → `notifications.update`, which does not re-show a toast the user closed. Payload: `color: "red"`, `withCloseButton: true`, `autoClose: false`, the notice's `title`, `message`, `loading`, `details`, and `action: { label: "Reload", onClick: () => globalThis.location.reload() }` when `reload`. The local `hasEverConnected` signal goes.

- [ ] **Step 1: Write the failing tests**

`ConnectionStatus.test.tsx`: rewrite the existing `deriveConnectionDisplay` cases to the new input (never connected → `{ phase: "connecting" }`; connected → `{ phase: "connected" }`; lost → `{ phase: "reconnecting", retry: { attempt: 1, delayMs: 1000 } }`, whose labels gain ` (retry 1)`), then add:

```tsx
// ConnectionStatus.test.tsx — "only a scheduled retry says reconnecting; a failure is steady, named and has a next step"
const failedState = { phase: "failed", reason: "protocol-error", established: true, closeCode: 1002, detail: "Invalid frame" } as const;
const display = deriveConnectionDisplay({ state: failedState, serverUrl: "ws://x/" });
assertEquals([display.label, display.showRedDot, display.showGreenDot], ["Not connected: protocol error", false, false]);
assertEquals(connectionNotice({ phase: "connecting", retry: { attempt: 3, delayMs: 8000 } }), undefined);
assertEquals(connectionNotice({ phase: "reconnecting", retry: { attempt: 2, delayMs: 4000 } }, "ws://x/?token=s"), {
  title: "Disconnected", loading: true, reload: true,
  message: "Lost the connection to ws://x/. Views show the last known state and commands are not sent. " +
    "Retry 2 starts in 4 s; reload to reconnect now.",
});
const failed = connectionNotice(failedState, "ws://x/")!;
assertEquals([failed.title, failed.loading, failed.reload, failed.details], ["Connection failed", false, true, "WebSocket close 1002: Invalid frame"]);
assertEquals(/reconnecting|retry \d/i.test(failed.message), false);

// ChromeDomChecks.tsx — "A closed disconnect toast stays closed across retries and returns for a terminal failure", in mountChrome();
// drop(n) dispatches { type: "closed", closeCode: 1006, retry: { attempt: n, delayMs: 1000 * n } }; toast() is notifications.notifications[0]
viewer.dispatchConnection({ type: "connected" });
drop(1);
assert.match(toast().message, /Retry 1 starts in 1 s/);
assert.equal(toast().action?.label, "Reload");
drop(2);
assert.match(toast().message, /Retry 2 starts in 2 s/);
button("Close notification").click();
drop(3);
assert.equal(notifications.notifications.length, 0);
viewer.dispatchConnection({ type: "closed", closeCode: 1002, closeReason: "Invalid frame", failure: "protocol-error" });
assert.deepEqual([toast().title, toast().loading], ["Connection failed", false]);
assert.equal(document.querySelector(".workbench-toast details summary")?.textContent, "Details");
assert.equal(document.querySelector(".workbench-toast details pre")?.textContent, "WebSocket close 1002: Invalid frame");
viewer.dispatchConnection({ type: "connected" });
assert.equal(notifications.notifications.length, 0);
```

- [ ] **Step 2: Run and see them fail** — `deno test --allow-read --allow-env src/app/chrome/ConnectionStatus.test.tsx` → FAIL, `connectionNotice` is not exported.
- [ ] **Step 3: Implement `deriveConnectionDisplay`, `connectionNotice`, the `details` field and the `ConnectionStatus.tsx` effect as specified**
- [ ] **Step 4: Run and see them pass** — the Step 2 command, `deno test -A scripts/workbenchViewHarness.ts --filter "connection"`, `deno task check:tokens` → `0 failed`, no token violations.
- [ ] **Step 5: Commit** — `git add` the files listed above; `Three-part connection toast that never claims a retry it has not scheduled`

---

### Task 4: Pending-command registry and sender integration

**Files:**
- Create: `web/src/workbench/operationalState.ts`, `web/src/protocol/pendingCommands.ts`, `web/src/protocol/pendingCommands.test.ts`
- Modify: `web/src/protocol/layer1Messages.ts:249-253,325-327,635-670`, `web/src/protocol/layer1Handler.ts:122-131,298-303,429-474,564-575,605-607`, `web/src/protocol/index.ts`, `web/src/workbench/types.ts:555-560`, `web/src/session/ViewerContext.tsx:181-184`, `web/src/app/WebsocketBridge.tsx`
- Test: `web/src/protocol/layer1Handler.test.ts`

**Interfaces:**

```ts
// workbench/operationalState.ts — vocabulary both workbench and protocol may import
// chosen: the design rules' attention limit ("10 s keeps attention on the task")
export const ATTENTION_LIMIT_MS = 10_000;
export type CommandOutcome =
  | { status: "ok" } | { status: "refused"; reason: string; error: string } | { status: "timeout" } | { status: "offline" };
export const STALE_MESSAGE = "Disconnected: showing last known state";
export const STALE_REASON = "Disconnected from the host";

// protocol/pendingCommands.ts
export type CommandKind = "operator" | "undoRedo" | "job" | "action";
export interface CommandInfo { kind: CommandKind; id: string; label: string }
export interface CommandReport { command: CommandInfo; outcome: CommandOutcome; late: boolean }
export interface PendingCommands {
  track(command: CommandInfo, send: (requestId?: string) => unknown): Promise<CommandOutcome>;
  offline(command: CommandInfo): Promise<CommandOutcome>;
  resolve(result: { requestId?: string; done: boolean; reason: string; error: string }): boolean;
  disconnect(): void;
  setAcknowledgedKinds(kinds: readonly string[]): void;
  subscribe(listener: (report: CommandReport) => void): () => void;
  size(): number;
}
export function createPendingCommands(options?: {
  timeoutMs?: number; setTimeoutFn?: typeof setTimeout; clearTimeoutFn?: typeof clearTimeout;
}): PendingCommands;
export function humanizeCommandId(id: string): string; // "scene.set_property", "doc.setProperty" -> "Set property"
```

- Registry semantics: request ids are `web-1`, `web-2`, … `operator` and `undoRedo` always get one (bridges answer them since `d233597`). `job` and `action` get one only after `setAcknowledgedKinds` listed them; until then `send(undefined)` is called and the outcome is `ok` once sent. A `send` result of `false` or `undefined` → `offline`, no timer. A reply → `ok` when `done`, else `refused`. No reply within `timeoutMs` (default `ATTENTION_LIMIT_MS`) → `timeout`; the last 32 timed-out ids are kept so a later reply is reported once more with `late: true`. `disconnect()` settles everything pending as `offline` (direct replies never enter resume history), forgets late ids and clears the acknowledged kinds. Every settlement, `ok` included, reaches subscribers exactly once. `resolve` returns false for an id it does not know.
- Sender: `createLayer1Sender(sendMessage, options?: { pending?: PendingCommands; labelOf?: (kind: CommandKind, id: string, job?: JobCommand) => string | undefined })`.
  - `invokeOperator`, `undoRedo` and `invokeAction` keep their parameters and return values (callers compare `!== false`); with `pending` they are tracked and carry the `requestId` the registry hands out.
  - `sendJobCommand(command): Promise<CommandOutcome>`; a job's `CommandInfo.id` is `` `${viewId}/${jobId}/${command}` ``.
  - New: `offlineJobCommand(command: JobCommand)` and `offlineAction(id: string)`, both `Promise<CommandOutcome>`, report a command that was never sent.
  - Label: `labelOf(...)`, else `` `${humanizeCommandId(job.command)} ${job.jobId}` `` for a job, else `humanizeCommandId(id)`.
  - Without `options.pending` the wire messages are exactly today's, and the three promise-returning methods resolve `ok` / `offline` from the send result alone, with no report.
- `WorkbenchViewInteractions.sendJobCommand: (command: JobCommand) => Promise<CommandOutcome>`; in `createLayer1ViewInteractions` it is `enabled() ? sender.sendJobCommand(command) : sender.offlineJobCommand(command)`.
- `bindLayer1Workbench` (`:564-575`): a non-built-in action invoked while `!canSend()` calls `sender.offlineAction(id)` only when `state.sessionEstablished`, so a page that never had a host stays silent.
- `Layer1HandlerDeps.pendingCommands?: PendingCommands`: the `WorkbenchOperatorResultMessage` case returns when `pendingCommands.resolve(msg)` is true; otherwise today's `onOperatorResult` and diagnostic run.
- `layer1Messages.ts`: `requestId?: string` on both message types and `requestId: optional(string)` in both `outboundChecks`.
- `ViewerContextValue.pendingCommands: PendingCommands`, always created; the sender gets `{ pending, labelOf }` only when `messageSource === "websocket"`. `labelOf` gives `humanizeCommandId(job.command)` plus the job entry's label for a job, else `accessibleIconName(workbenchStore.describeAction(id)?.definition.title ?? "") || undefined`.
- `WebsocketBridge.tsx`: passes `pendingCommands: viewer.pendingCommands` to the handler; `setLayer1Transport(null)` also calls `viewer.pendingCommands.disconnect()`; a `connected` event calls `setAcknowledgedKinds(event.commandAcks ?? [])`. The worker's `send_failed` needs no new path: the socket is not open, so the `closed` event settles the command as `offline`.

- [ ] **Step 1: Write the failing tests**

```ts
// pendingCommands.test.ts — timers are fakes passed as setTimeoutFn / clearTimeoutFn (timerDelays, pendingTimers(), fireTimers());
// send records the id it is given in `ids` and returns true; reports collects what subscribe delivers
// "a tracked command settles ok, refused, offline or timeout exactly once"; undo = { kind: "undoRedo", id: "undo", label: "Undo" }
const ok = pending.track(undo, send);
assertEquals([ids[0], timerDelays[0]], ["web-1", ATTENTION_LIMIT_MS]);
assertEquals(pending.resolve({ requestId: "web-1", done: true, reason: "", error: "" }), true);
assertEquals(await ok, { status: "ok" });
const refused = pending.track(undo, send);
pending.resolve({ requestId: ids[1], done: false, reason: "Nothing to undo.", error: "" });
assertEquals(await refused, { status: "refused", reason: "Nothing to undo.", error: "" });
assertEquals(await pending.track(undo, () => undefined), { status: "offline" });
const dropped = pending.track(undo, send);
pending.disconnect();
assertEquals(await dropped, { status: "offline" });
const slow = pending.track(undo, send);
fireTimers();
assertEquals(await slow, { status: "timeout" });
assertEquals(pending.resolve({ requestId: ids.at(-1), done: true, reason: "", error: "" }), true); // the late answer
assertEquals(reports.map((report) => report.outcome.status), ["ok", "refused", "offline", "offline", "timeout", "ok"]);
assertEquals(reports.map((report) => report.late), [false, false, false, false, false, true]);
assertEquals([pending.size(), pendingTimers(), pending.resolve({ requestId: "x", done: true, reason: "", error: "" })], [0, 0, false]);
// "an old host gets job commands without a requestId or a timer"; cancel = { kind: "job", id: "tasks/build/cancel", label: "Cancel Build" }
assertEquals(await pending.track(cancel, send), { status: "ok" });
assertEquals([ids[0], pendingTimers()], [undefined, 0]);
pending.setAcknowledgedKinds(["action", "job"]);
void pending.track(cancel, send);
assertEquals([typeof ids[1], pendingTimers()], ["string", 1]);
assertEquals(["scene.set_property", "doc.setProperty", "undo"].map(humanizeCommandId), ["Set property", "Set property", "Undo"]);

// layer1Handler.test.ts — "the sender tags state-changing commands and never drops one silently";
// sender = createLayer1Sender((msg) => online ? sent.push(msg) : undefined, { pending }); job = { viewId: "tasks", jobId: "build", command: "cancel" }
sender.invokeOperator("object.rename", { id: "a" });
sender.undoRedo("undo");
sender.invokeAction("studio.test");
assertEquals(sent.map((msg) => typeof msg.requestId), ["string", "string", "undefined"]);
assertEquals(await sender.sendJobCommand(job), { status: "ok" });
assertEquals(sent[3], { ...job, type: "WorkbenchJobCommandMessage" });
online = false;
assertEquals(await sender.sendJobCommand(job), { status: "offline" });
assertEquals(await sender.offlineAction("studio.test"), { status: "offline" });
assert(!isLayer1Message({ ...job, type: "WorkbenchJobCommandMessage", requestId: 3 }));
// "an action invoked while disconnected is reported offline, but only once a session exists"; bindLayer1Workbench over a sender with
// { pending }, connected = () => false and a registered non-built-in action "studio.test"; statuses collects reported outcome statuses
store.invokeAction("studio.test");
state.sessionEstablished = true;
store.invokeAction("studio.test");
await Promise.resolve();
assertEquals(statuses, ["offline"]);
// "a matched operator result settles its command and skips the legacy path", in testBridge; `id` is the requestId handed to send
void pending.track({ kind: "operator", id: "doc.setProperty", label: "Set property" }, (requestId) => { id = requestId!; return true; });
handleLayer1Message({ type: "WorkbenchOperatorResultMessage", requestId: id, id: "doc.setProperty", done: false, reason: "Invalid target",
  error: "", created: [] }, { ...bridge, pendingCommands: pending });
assertEquals([bridge.operatorResults.length, pending.size()], [0, 0]);
```

- [ ] **Step 2: Run and see them fail** — `deno test --allow-read --allow-env src/protocol/pendingCommands.test.ts src/protocol/layer1Handler.test.ts` → FAIL, `pendingCommands.ts` not found.
- [ ] **Step 3: Implement the interfaces above**
- [ ] **Step 4: Run and see them pass** — the Step 2 command plus `src/workbench/parityFixtures.test.ts`, then `deno task typecheck` and `deno task check:contracts` → `0 failed`, no boundary errors. The existing tests at `layer1Handler.test.ts:1130-1145` (a sender without a registry) and `:1702-1711` (a result without a `requestId`) must still pass unchanged.
- [ ] **Step 5: Commit** — `git add` the files listed above; `Acknowledge every state-changing command through one pending registry`

---

### Task 5: One notifier for command outcomes

**Files:**
- Create: `web/src/app/operationalNotices.ts`, `web/src/app/operationalNotices.test.ts`
- Modify: `web/src/app/WebsocketBridge.tsx:28-38`

**Interfaces:**
- Consumes: `PendingCommands`, `CommandReport`, `CommandInfo`, `humanizeCommandId`, `ATTENTION_LIMIT_MS` (Task 4); `Notification.details` (Task 3).

```ts
// app/operationalNotices.ts
export function commandNotificationId(command: CommandInfo): string; // `command:${kind}:${id}`
export function commandNotification(report: CommandReport): Omit<Notification, "createdAt"> | undefined; // undefined for ok
export function attachCommandNotifier(pending: PendingCommands, notifications: Pick<NotificationContextValue, "show" | "hide">): () => void;
```

- Every notice has `title: command.label`, `withCloseButton: true`, `loading: false`. The notifier shows the notice for a non-ok report and hides the command's id for an ok one, late or not.

| Outcome | color | autoClose | message | details |
|---|---|---|---|---|
| `refused`, `error` empty, `reason` set | `yellow` | `ATTENTION_LIMIT_MS` | `${reason}` (a `.` is appended unless it ends in `.`, `!` or `?`) + ` Nothing was changed. Adjust and try again.` | none |
| `refused`, `error` set | `red` | `false` | `The host could not complete this command, so nothing was changed. Try again; if it keeps failing, open Details and report it.` | `error` |
| `refused`, both empty | `red` | `false` | `The host refused this command without a reason, so nothing was changed. Try again.` | none |
| `timeout` | `red` | `false` | `No answer from the host after 10 s. It may still be working; this notice is replaced when it answers. If nothing changes, check the connection and try again.` (the number is `ATTENTION_LIMIT_MS / 1000`) | none |
| `offline` | `red` | `false` | `Not sent: the host is disconnected, so nothing was changed. Try again once the connection is back.` | none |

- `WebsocketBridge.tsx`: `onCleanup(attachCommandNotifier(viewer.pendingCommands, notifications))`. `onOperatorResult` (a result the registry did not match) shows `commandNotification` for `{ command: { kind: "operator", id: msg.id, label: humanizeCommandId(msg.id) }, outcome: { status: "refused", reason: msg.reason, error: msg.error }, late: false }` under today's condition. The `op-${id}-${Date.now()}` toast is deleted.

- [ ] **Step 1: Write the failing tests**

```ts
// operationalNotices.test.ts — command = { kind: "operator", id: "doc.setProperty", label: "Set property" };
// notice(outcome) = commandNotification({ command, outcome, late: false })!
// "a command notice is titled by its label and keeps exception text out of the headline"
const failed = notice({ status: "refused", reason: "", error: "std::bad_variant_access" });
assertEquals([failed.title, failed.details, failed.color, failed.autoClose], ["Set property", "std::bad_variant_access", "red", false]);
assertEquals(failed.message.includes("bad_variant"), false);
const refused = notice({ status: "refused", reason: "Nothing to undo", error: "" });
assertEquals([refused.message, refused.color, refused.autoClose],
  ["Nothing to undo. Nothing was changed. Adjust and try again.", "yellow", ATTENTION_LIMIT_MS]);
assertEquals([notice({ status: "timeout" }).autoClose, notice({ status: "offline" }).autoClose], [false, false]);
assertEquals(notice({ status: "offline" }).id, "command:operator:doc.setProperty");
assertEquals(commandNotification({ command, outcome: { status: "ok" }, late: false }), undefined);
// "repeated refusals replace one notice, and a late answer withdraws the timeout" — a registry with fake timers and
// attachCommandNotifier(pending, { show, hide }) recording calls: the command is tracked and refused twice ("Locked."),
// tracked a third time, the timer fires, and that request is then answered done: true
const id = "command:operator:doc.setProperty";
assertEquals(calls, [`show ${id}`, `show ${id}`, `show ${id}`, `hide ${id}`]);
```

- [ ] **Step 2: Run and see them fail** — `deno test --allow-read --allow-env src/app/operationalNotices.test.ts` → FAIL, module not found.
- [ ] **Step 3: Implement the interfaces above**
- [ ] **Step 4: Run and see them pass** — the Step 2 command, `deno task typecheck`, `deno task check:contracts` → `0 failed`, clean gates.
- [ ] **Step 5: Commit** — `git add web/src/app/operationalNotices.ts web/src/app/operationalNotices.test.ts web/src/app/WebsocketBridge.tsx`; `One three-part notifier for refused, unanswered and unsent commands`

---

### Task 6: Stale views say so and stop accepting commands

**Files:**
- Create: `web/src/workbench/views/StaleBanner.tsx`
- Modify: `web/src/protocol/layer1Handler.ts:79-120,584-607`, `web/src/session/ViewerContext.tsx`, `web/src/app/renderWorkbenchView.tsx:283-409`, `web/src/workbench/views/JobsView.tsx:85-147`, `web/src/workbench/views/TableView.tsx:606-607`, `web/src/workbench/views/viewControls.css`
- Modify: `web/src/app/chrome/TopPanel.tsx:170`, `web/src/app/chrome/quickPickHost.ts:308`, `web/src/modules/viewport/viewportTools.ts:71`, `web/src/modules/viewport/DocumentSceneLayer.tsx:45`, `web/src/modules/viewport/Viewer3DViewport.tsx:53`
- Test: `web/src/workbench/views/workbenchViews.test.tsx`, `web/src/protocol/layer1Handler.test.ts`

**Interfaces:**
- Consumes: `CommandOutcome`, `STALE_MESSAGE`, `STALE_REASON` (Task 4).
- `layer1Handler.ts`: `sessionEstablished` becomes signal-backed behind the same getter/setter (as `hasDocument` is), and two exported functions hold the only formulas:

```ts
export const layer1Live = (state: Layer1BridgeState, connected: () => boolean) => connected() && state.hasLayer1Session();
export const layer1Stale = (state: Layer1BridgeState, connected: () => boolean) => state.sessionEstablished && !layer1Live(state, connected);
```

- `createLayer1ViewInteractions` builds `enabled` from `layer1Live` and also returns `stale: () => layer1Stale(state, connected)`. `ViewerContextValue` adds `live: Accessor<boolean>` and `stale: Accessor<boolean>`; the three duplicated `websocketConnected() && layer1SessionActive()` expressions become `viewer.live()`.
- `StaleBanner(props: { when: boolean })` renders, when set, `<div class="workbench-stale-banner" role="status"><WorkbenchIcon name="warning" />{STALE_MESSAGE}</div>`. Rules in `viewControls.css`: `flex: none`, `min-height: var(--size-row)`, `padding: 0 var(--space-3)`, `gap: var(--space-2)`, `font-size: var(--font-small)`, `color: var(--vscode-notificationsWarningIcon-foreground)`, `border-bottom: var(--border-width) solid var(--vscode-panel-border)`; plus `.workbench-editor-view:has(> .workbench-stale-banner) { display: flex; flex-direction: column; }` so a view hosted in an editor tab keeps its height.
- `createWorkbenchViewRenderer` renders `<StaleBanner when={stale() && hostBound()} />` once, before its `<Switch>`: `stale` is `!standalone && !!live?.stale()`; `hostBound` is true for the table, jobs, `inspector.controls`, collection and property-panel branches and false for the assistant, timeline, 2D viewport and log branches. It passes `disabledReason={stale() ? STALE_REASON : undefined}` to `JobsView`.
- `JobsView` props: `disabledReason?: string`; `sendJobCommand: (command: JobCommand) => Promise<CommandOutcome> | void`. The 5000 ms timer is deleted. `submitted` holds from the click until the returned promise settles (a `void` return counts as `ok`) or the job's state key changes. After `ok`, the detail text is `` `${commandLabels[command]} requested` `` until the state key changes. With `disabledReason`, the command button has `aria-disabled="true"`, `title` and `aria-description` equal to the reason, and a click sends nothing.
- `TableView` action buttons: `title` and `aria-description` are `STALE_REASON` when `props.connected === false`, else the action's own `disabledReason`.
- 3D scene: the guards at `DocumentSceneLayer.tsx:45` and `Viewer3DViewport.tsx:53` become `viewer.layer1SessionActive() || viewer.stale()`, so the last scene stays while stale; gizmo and selection stay gated on `layer1SessionActive()`. No unit harness renders these components; `deno task typecheck` and the accessor test cover them.

- [ ] **Step 1: Write the failing tests**

```tsx
// layer1Handler.test.ts — "live and stale derive from one session state", in testBridge with its own `connected` signal, initially false
const flags = () => [layer1Live(bridge.state, connected), layer1Stale(bridge.state, connected)];
assertEquals(flags(), [false, false]);
bridge.handle(config);
setConnected(true);
assertEquals(flags(), [true, false]);
setConnected(false);
assertEquals(flags(), [false, true]);
bridge.reset();
assertEquals(flags(), [false, false]);

// workbenchViews.test.tsx — "JobsView holds a command until the host answers, never on a timer"; runningJob = { id: "build", label: "Build",
// phase: "Running", error: "", fraction: 0.4, running: true, finished: false, cancelled: false, cancellable: true };
// mount <JobsView snapshot={{ viewId: "tasks", revision: 1, entries: [runningJob] }} sendJobCommand={() => { ++sends; return answer.promise; }} />
const answer = Promise.withResolvers<CommandOutcome>();
const cancel = host.querySelector("button")!;
cancel.click();
cancel.click();
assert.deepEqual([sends, cancel.getAttribute("aria-busy")], [1, "true"]);
answer.resolve({ status: "ok" });
await answer.promise;
await Promise.resolve();
assert.equal(cancel.getAttribute("aria-busy"), null);
assert.equal(host.querySelector(".wb-job-detail span")?.textContent, "Cancel requested");
```

Test `"host-bound views show a stale banner and explain disabled commands, but only after a session"`: build `store`, `bridge`, `sender`, `live` and a `jobs` view `queue` bound to `worker` as the test at `:3026-3053` does, with `connected` initially false and `store.setJobs({ worker: { viewId: "worker", revision: 1, entries: [runningJob] } })`; mount `renderView("queue")`. Assert in order: no `.workbench-stale-banner`; after `bridge.setLayer1Active(true); bridge.sessionEstablished = true; setConnected(true)` still none; after `setConnected(false)` its text is `"Disconnected: showing last known state"`, the `.wb-job-action` button has `aria-disabled="true"` with `title` and `aria-description` `"Disconnected from the host"`, clicking it sends nothing, and the progress bar still has `aria-valuenow="40"`; after `setConnected(true)` the banner is gone. In the existing `JobsView` tests, wrap `events.push(...)` in braces so the callback returns `void`.

- [ ] **Step 2: Run and see them fail** — `deno test -A scripts/workbenchViewHarness.ts --filter "host answers"` → FAIL at `"Cancel requested"` (the promise is ignored today).
- [ ] **Step 3: Implement the interfaces above**
- [ ] **Step 4: Run and see them pass** — `deno test -A scripts/workbenchViewHarness.ts --filter "Jobs"`, `... --filter "stale banner"`, `deno test --allow-read --allow-env src/protocol/layer1Handler.test.ts`, `deno task check:tokens`, `deno task check:contracts`, `deno task typecheck` → `0 failed`, clean gates.
- [ ] **Step 5: Commit** — `git add` the files listed above; `Mark host-bound views stale and keep the last known scene while disconnected`

---

### Task 7: A UI config that cannot be read raises a warning

**Files:**
- Modify: `web/src/protocol/config/uiConfigLoader.ts:290-333,336-358`, `web/src/protocol/layer1Handler.ts:122-131,181-186`, `web/src/app/operationalNotices.ts`, `web/src/app/StudioApp.tsx:110,118,144-176,287`, `web/src/app/WebsocketBridge.tsx`
- Test: `web/src/protocol/config/uiConfigLoader.test.ts:632-636,650-666`, `web/src/app/operationalNotices.test.ts`

**Interfaces:**
- `uiConfigLoader.ts`: `export interface UiConfigFallback { source: string; detail: string; usingDefaults: boolean }`.
  - `StandaloneBootConfig.fallback?`: set by `detectStandaloneBootConfig` when the embedded script or the page global yields no config; `source` is `"The embedded UI config"` or `"The page's UI config"`, `detail` is the parse diagnostic, `usingDefaults: false`.
  - `loadStandaloneUiConfig` returns `{ config, diagnostics, fallback? }`: in its `catch` (`:354-357`), `{ source: "UI config " + (boot.configUrl ?? boot.defaults.configUrl), detail: String(error), usingDefaults: true }`; otherwise `boot.fallback`. Diagnostics are unchanged.
- `Layer1HandlerDeps.onConfigError?: (detail: string) => void`, called at `:183-186` when a `WorkbenchConfigMessage` yields no config, with `error` or `"Invalid UI config"`.
- `operationalNotices.ts`: `export function uiConfigNotification(fallback: UiConfigFallback): Omit<Notification, "createdAt">` → `id: "ui-config-fallback"`, `title: "UI config not applied"`, `color: "yellow"`, `autoClose: false`, `withCloseButton: true`, `loading: false`, `details: fallback.detail`; `message` is `` `${source} could not be read, so the built-in default layout is in use. Fix the config, then reload.` `` when `usingDefaults`, else `` `${source} could not be read and was ignored. Fix the config, then reload.` ``.
- Wiring: `Root` holds the fallback in a signal (initially `boot.fallback`, replaced by the loader's result) and passes it through `ViewerRoot` to `ViewerContents`, which shows `uiConfigNotification` in an effect (that component is inside `NotificationProvider`; `Root` is not). `WebsocketBridge.tsx` sets `onConfigError: (detail) => notifications.show(uiConfigNotification({ source: "The host's UI config", detail, usingDefaults: false }))`.

- [ ] **Step 1: Write the failing tests**

```ts
// uiConfigLoader.test.ts — in the test at :650, also destructure `fallback` from the loader result
assertEquals([fallback?.source, fallback?.usingDefaults], ["UI config http://[", true]);
assert((fallback?.detail.length ?? 0) > 0);
// beside the invalid-embedded-JSON assertion at :632-636
assertEquals(detectStandaloneBootConfig({ defaults, search: "", embeddedJsonText: "invalid" }).fallback,
  { source: "The embedded UI config", detail: "Invalid JSON in the rmlui-ui-config script", usingDefaults: false });

// operationalNotices.test.ts — "a config fallback names the config, says defaults are in use and keeps the diagnostic in details"
const entry = uiConfigNotification({ source: "UI config /custom.json", detail: "Error: HTTP 404", usingDefaults: true });
assertEquals([entry.title, entry.color, entry.autoClose, entry.details], ["UI config not applied", "yellow", false, "Error: HTTP 404"]);
assertEquals(entry.message, "UI config /custom.json could not be read, so the built-in default layout is in use. Fix the config, then reload.");
```

- [ ] **Step 2: Run and see them fail** — `deno test --allow-read --allow-env src/protocol/config/uiConfigLoader.test.ts src/app/operationalNotices.test.ts` → FAIL, `fallback` is `undefined` and `uiConfigNotification` is not exported.
- [ ] **Step 3: Implement the interfaces above**
- [ ] **Step 4: Run and see them pass, then run every gate** — the Step 2 command; from `web/`: `deno task test`, `deno task typecheck`, `deno task lint`, `deno task check:contracts`, `deno task check:tokens`, `deno task build`; from the repo root: `cmake --build _b --config Release`, `ctest --test-dir _b -C Release --output-on-failure`; with the Python SDK built as `README.md:4049-4054` describes: `uv run pytest bindings/python/tests/test_python_sdk.py -v`. Expected: every command exits 0; `deno task test` prints `0 failed` twice (plain run, then the view harness); CTest prints `100% tests passed`.
- [ ] **Step 5: Commit** — `git add` the files listed above; `Warn when a UI config cannot be read instead of silently using defaults`
