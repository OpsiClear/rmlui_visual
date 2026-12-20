# Structured User Errors and View States Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every user-facing failure states what happened, why or how far it reaches, and the next step, and every view shows loading, empty, partial, stale and failed as different states, on native and web, from one shared shape and one shared copy fixture.

**Architecture:** A `UserMessage` value (what, why, next, action, details) and a `ViewState` sum live in the headless C++ `model` target and, with the same field names, in web `utils/` and `workbench/`. One adapter per language turns a caught exception into a `UserMessage` from the caller's context and confines the raw text to `details`; one `describe` function per language turns a `ViewState` into text, role and action. Default copy lives in `tests/parity/view_states.json`, which both frontends assert. Two static gates, in the existing gate files, stop raw exception text from reaching user-visible fields again.

**Tech Stack:** C++17 (`core/model`, RmlUi workbench, `tests/check.hpp` cases under CTest), SolidJS + TypeScript on Deno (`web/`), CMake script gates.

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md`, section "I9 Errors and empty states with a fixed shape".

## Global Constraints

- Rules this plan closes (all `must`): state-error-message "An error states what happened, why or how far it reaches, and the next step."; state-operational-states "Working, complete, partial, stale and failed are visibly different states; a failure is never shown as an empty result."; state-empty "An empty pane says why it is empty and offers one next action."; type-error-wrap "Descriptions and error text wrap; recovery instructions are never truncated."
- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working. This plan adds no protocol field: hosts keep publishing `CollectionSnapshot.state`, `message` and `empty_action`.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering. `web/src/utils` may import only itself; `workbench`, `modules/*` and `app` may all import `utils` and `workbench`.
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet. This plan adds no number: new rules use existing `--space-*`, `--radius`, `--border-width` and `--vscode-*` variables only.
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods.
- From the design rules (`C:\Users\HEQ\Projects\design_rules\README.md`): "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`."
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits.
- The headline (`what`) never contains raw exception text. `details` may hold absolute paths and OS text: it is shown locally and never added to anything `apps/studio/src/studio_web_bridge.cpp:171-174` forwards (that code keeps replacing file alerts for web clients).
- Formatting rule, identical in both languages: each non-empty part (`what`, `why`, `next`, then `Details: <details>` when appended) is one sentence; trailing whitespace is trimmed and `.` is added unless the part already ends in `.`, `!`, `?` or `…`; sentences are joined by one space. Details come last so truncation never removes the next step.
- Out of scope (other plans own them): web connection and command-acknowledgement errors (`WebsocketServerWorker`, `ConnectionStatus`, `layer1Handler` command tracking, the operator-result toast), progress and busy indicators, agent capability text. "Waiting for connection…" keeps its current text.
- Commands. **NATIVE `<target>` `<name>`** means, from the repo root: `cmake --build build-dawn --config Release --target <target>` then `ctest --test-dir build-dawn -C Release -R "^<name>$" --output-on-failure`; pass is `100% tests passed`, fail prints `<file>: <case> failed: <message>`. (`build-dawn` is the configured full tree; headless targets also build in the CLAUDE.md `_b` tree.) **WEBVIEW `<filter>`** means, from `web/`: `deno test -A scripts/workbenchViewHarness.ts --filter "<filter>"`; pass is `ok | N passed | 0 failed`. Before each web commit also run `deno task typecheck`, `deno task lint`, `deno task check:contracts` and `deno task check:tokens` (each exits 0).

## Review Focus

1. A long raw cause (a 600-byte path or stack) in a one-line channel such as the assistant status (512 bytes). Expected: the next step is still complete; only details are cut. Pinned in Task 8.
2. A thrown value with no usable text (`null`, `undefined`, `""`, `new Error("")`, an exception whose `what()` is empty). Expected: no `Details:` part and never the words `undefined` or `null`. Pinned in Tasks 1, 2 and 7.
3. A failure followed by success (new blob hash, Retry, host state back to Ready). Expected: the failed notice disappears and the data shows; no stale alert. Pinned in Tasks 5 and 6.
4. A host that already publishes one sentence with `CollectionState::Error`. Expected: its sentence is shown as it is, with role alert, not replaced or doubled by the default copy. Pinned in Tasks 1, 2 and 3.
5. A pane 112 px wide (the width `tests/workbench_states.hpp:146` already uses). Expected: three-part text and its button wrap inside the pane; nothing is clipped. Pinned in Task 3.

---

### Task 1: C++ message and view-state model, and the parity fixture

**Files:**
- Create: `core/model/include/rmlui_visual/user_message.hpp`, `core/model/include/rmlui_visual/view_state.hpp`, `core/model/src/user_message.cpp`, `core/model/src/view_state.cpp`, `tests/parity/view_states.json`
- Modify: `core/model/CMakeLists.txt` (add both sources to `rmlui_visual_model`), `tests/parity_test.cpp:76` (new case in `run_cases`)

**Interfaces:**
- Produces (`user_message.hpp`):
```cpp
struct UserMessage {
    std::string what;      // what happened, naming the operation and object
    std::string why;       // why, or how far the failure reaches
    std::string next;      // the next step
    std::string action;    // optional ID of an action that performs the next step
    std::string details;   // raw diagnostics; never part of what
    bool operator==(const UserMessage& other) const;
};
enum class UserMessageDetails { Omit, Append };
std::string format_user_message(const UserMessage& message, UserMessageDetails details = UserMessageDetails::Omit);
// The caller's context supplies what, why, next and action; the caught text becomes details.
UserMessage user_message_from(const std::exception& error, UserMessage context);
UserMessage user_message_from(std::string_view details, UserMessage context);
```
- Produces (`view_state.hpp`, includes `collection.hpp`):
```cpp
using ViewAction = CollectionEmptyAction;   // id, label, enabled
struct ViewReady {};
struct ViewLoading { std::string text; };
struct ViewEmpty { std::string reason; std::optional<ViewAction> action; };
struct ViewPartial { std::size_t shown = 0, total = 0; std::optional<ViewAction> action; };
struct ViewStale {};
struct ViewFailed { UserMessage message; std::optional<ViewAction> action; };
using ViewState = std::variant<ViewReady, ViewLoading, ViewEmpty, ViewPartial, ViewStale, ViewFailed>;
struct ViewStateText {
    std::string_view state;   // "ready" | "loading" | "empty" | "partial" | "stale" | "failed"
    std::string text, details;
    bool alert = false, busy = false;
    std::optional<ViewAction> action;
};
std::string_view view_state_text(std::string_view view, std::string_view state);   // empty when the pair has no row
std::optional<ViewAction> view_state_action(std::string_view view, std::string_view state);
UserMessage view_failure(std::string_view view, std::string_view details = {});
std::vector<std::pair<std::string_view, std::string_view>> view_state_keys();     // every (view, state) row, failures as "failed"
ViewState view_state_from(const CollectionSnapshot& snapshot, std::string_view view);
ViewStateText describe_view_state(std::string_view view, const ViewState& state);
```
- `view_state_from`: Ready -> `ViewReady`; Loading -> `ViewLoading{message}`; Empty -> `ViewEmpty{message, empty_action}`; Error -> `ViewFailed{message.empty() ? view_failure(view) : UserMessage{message}, empty_action}`.
- `describe_view_state`: text is the state's own text or, when that is empty, the row for (view, state); Partial fills `{shown}` and `{total}`; Failed uses `format_user_message(message)` and copies `message.details`; `alert` only for Failed, `busy` only for Loading; Partial and Failed fall back to the row's action when the state carries none.

- [ ] **Step 1: Write `tests/parity/view_states.json`** (exact copy; each frontend keeps an identical table in code and asserts it against this file)

```json
{
  "messages": [
    { "message": { "what": "Could not save scene.png", "why": "Nothing was written", "next": "Choose another folder and save again", "details": "error 13" },
      "text": "Could not save scene.png. Nothing was written. Choose another folder and save again.",
      "withDetails": "Could not save scene.png. Nothing was written. Choose another folder and save again. Details: error 13." },
    { "message": { "what": "Loading stopped!", "why": "", "next": "Retry…", "details": "" },
      "text": "Loading stopped! Retry…", "withDetails": "Loading stopped! Retry…" }
  ],
  "states": [
    { "view": "table", "state": "loading", "text": "Loading rows…" },
    { "view": "table", "state": "empty", "text": "No rows yet. Rows appear here when the source publishes them." },
    { "view": "table", "state": "stale", "text": "May be out of date" },
    { "view": "jobs", "state": "loading", "text": "Loading jobs…" },
    { "view": "jobs", "state": "empty", "text": "No jobs yet. Start a task to see its progress here." },
    { "view": "collection", "state": "loading", "text": "Loading…" },
    { "view": "collection", "state": "empty", "text": "No items yet. Items appear here when the source lists them." },
    { "view": "controls", "state": "empty", "text": "No controls yet. Controls appear here when a script or the host adds them." },
    { "view": "log", "state": "empty", "text": "No log output yet. Messages appear here as tasks run." },
    { "view": "scatter", "state": "empty", "text": "No points to plot. Points appear when the source sends samples." },
    { "view": "channels", "state": "empty", "text": "No channels yet. Channels appear when the source lists them." },
    { "view": "viewport2d", "state": "empty", "text": "Nothing to show yet. Open an image to view it here." },
    { "view": "viewport2d", "state": "partial", "text": "Showing {shown} of {total} tiles. Retry to load the rest.",
      "action": { "id": "viewport2d.retryTiles", "label": "Retry" } }
  ],
  "failures": [
    { "view": "table", "what": "Could not load rows", "why": "This table has nothing to show", "next": "Reopen the view to try again" },
    { "view": "jobs", "what": "Could not load jobs", "why": "Running tasks are not listed", "next": "Reopen the view to try again" },
    { "view": "collection", "what": "Could not load items", "why": "This list has nothing to show", "next": "Reopen the view to try again" },
    { "view": "scatter", "what": "Could not load the plot data", "why": "The plot is not drawn", "next": "Retry", "action": { "id": "retry", "label": "Retry" } },
    { "view": "histogram", "what": "Could not load the histogram", "why": "The range controls still work", "next": "Retry", "action": { "id": "retry", "label": "Retry" } },
    { "view": "channels", "what": "Could not read the channel list", "why": "Channel settings are hidden", "next": "Reload the document or fix the script that sets it" },
    { "view": "viewport2d", "what": "The 2D view stopped drawing", "why": "The image and its overlays are hidden", "next": "Retry, or reload the page if it fails again",
      "action": { "id": "viewport2d.restart", "label": "Retry" } },
    { "view": "viewer", "what": "The viewer stopped", "why": "The viewport hit an error it cannot recover from", "next": "Reload to restore the session",
      "action": { "id": "viewer.reload", "label": "Reload" } },
    { "view": "filePicker", "what": "The file picker could not open", "why": "No path was chosen", "next": "Type the path in the field instead" }
  ]
}
```

- [ ] **Step 2: Write the failing case `view_states` in `tests/parity_test.cpp`** (after `table_cases`; load `repo_root / "tests/parity/view_states.json"` as the neighbours do)

```cpp
// Each "messages" row: format_user_message(message) == text and, with UserMessageDetails::Append, == withDetails.
// Each "states" and "failures" row equals view_state_text / view_state_action / view_failure, and view_state_keys()
// holds exactly the fixture's (view, state) pairs, so neither side can gain or lose a row alone.
const auto caught = user_message_from(std::runtime_error("disk offline"), {"Could not save a.png", "Nothing was written", "Save again"});
check(caught.details == "disk offline" && format_user_message(caught).find("disk offline") == std::string::npos, "raw text stays in details");
check(format_user_message(user_message_from(std::runtime_error(""), {"A", "B", "C"}), UserMessageDetails::Append) == "A. B. C.",
    "an empty cause adds no details");
CollectionSnapshot failed;
failed.state = CollectionState::Error;
failed.message = "The source is unavailable.";
const auto host = describe_view_state("table", view_state_from(failed, "table"));
check(host.alert && !host.busy && host.state == "failed" && host.text == "The source is unavailable.", "a host sentence is shown as it is");
failed.message.clear();
check(describe_view_state("jobs", view_state_from(failed, "jobs")).text ==
    "Could not load jobs. Running tasks are not listed. Reopen the view to try again.", "a default failure has three parts");
const auto partial = describe_view_state("viewport2d", ViewPartial{45, 48, {}});
check(partial.text == "Showing 45 of 48 tiles. Retry to load the rest." && partial.action &&
    partial.action->id == "viewport2d.retryTiles", "partial fills counts and offers Retry");
check(view_state_text("table", "failed").empty() && view_state_text("nowhere", "empty").empty(), "unknown pairs have no text");
```

- [ ] **Step 3: Run NATIVE `parity_test` `parity`.** Expected: the build fails because `rmlui_visual/user_message.hpp` cannot be opened.
- [ ] **Step 4: Implement the two headers and sources.** The copy table in `view_state.cpp` is a `constexpr` array of rows; nothing reads the JSON at run time.
- [ ] **Step 5: Run NATIVE `parity_test` `parity`, then `ctest --test-dir build-dawn -C Release -R "^(boundaries|code_style)$"`.** Expected: `100% tests passed` both times.
- [ ] **Step 6: Commit** `git add core/model tests/parity/view_states.json tests/parity_test.cpp && git commit -m "Add UserMessage and ViewState to the model with a parity fixture"`

### Task 2: TypeScript message and view-state model

**Files:**
- Create: `web/src/utils/userMessage.ts`, `web/src/utils/userMessage.test.ts`, `web/src/workbench/viewState.ts`
- Modify: `web/src/workbench/parityFixtures.test.ts` (new `Deno.test("shared parity: view_states.json", ...)` using `readFixture`)

**Interfaces:**
- Produces (`utils/userMessage.ts`, pure TypeScript):
```ts
export interface UserMessage { what: string; why: string; next: string; action?: string; details?: string }
export function formatUserMessage(message: UserMessage, details: "omit" | "append" = "omit"): string;
export function userMessageFrom(error: unknown, context: Omit<UserMessage, "details">): UserMessage;
```
`details` is `error.message` for an `Error` with a message, `String(error)` for any other value except `null`, `undefined` and `""`, and otherwise absent.
- Produces (`workbench/viewState.ts`, pure TypeScript; imports `CollectionState` and `CollectionEmptyAction` from `./types.ts`):
```ts
export type ViewStateView = "table" | "jobs" | "collection" | "controls" | "log" | "scatter" | "histogram" | "channels" | "viewport2d" | "viewer" | "filePicker";
export interface ViewAction { id: string; label: string; enabled?: boolean; disabledReason?: string }
export type ViewState =
  | { kind: "ready" } | { kind: "loading"; text?: string } | { kind: "empty"; reason?: string; action?: ViewAction }
  | { kind: "partial"; shown: number; total: number; action?: ViewAction } | { kind: "stale" }
  | { kind: "failed"; message: UserMessage; action?: ViewAction };
export const VIEW_STATE_KEYS: readonly (readonly [ViewStateView, ViewState["kind"]])[];
export function viewStateText(view: ViewStateView, kind: "loading" | "empty" | "partial" | "stale"): string;
export function viewStateAction(view: ViewStateView, kind: ViewState["kind"]): ViewAction | undefined;
export function viewFailure(view: ViewStateView, details?: string): UserMessage;
export function viewStateFromCollection(view: ViewStateView, collection?: { state: CollectionState; message?: string; emptyAction?: CollectionEmptyAction }): ViewState;
export function describeViewState(view: ViewStateView, state: ViewState):
  { state: ViewState["kind"]; text: string; role: "status" | "alert"; busy: boolean; action?: ViewAction; details?: string };
```
Semantics are those of Task 1 (`viewStateFromCollection(view, undefined)` is `{ kind: "ready" }`).

- [ ] **Step 1: Write the failing tests.** `userMessage.test.ts` (std assert, as `coordinateTransforms.test.ts`):

```ts
const context = { what: "Could not load rows", why: "This table has nothing to show", next: "Reopen the view to try again" };
Deno.test("userMessageFrom keeps raw text in details and out of the headline", () => {
  const message = userMessageFrom(new Error("ECONNRESET 10.0.0.4"), context);
  assertEquals(formatUserMessage(message), "Could not load rows. This table has nothing to show. Reopen the view to try again.");
  assertEquals(message.details, "ECONNRESET 10.0.0.4");
});
Deno.test("thrown values without text add no details", () => {
  for (const thrown of [null, undefined, "", new Error("")]) {
    assertEquals(userMessageFrom(thrown, context).details, undefined);
    assertEquals(formatUserMessage(userMessageFrom(thrown, context), "append").includes("Details"), false);
  }
  assertEquals(userMessageFrom(42, context).details, "42");
});
```
The parity test repeats Task 1 Step 2 against the fixture: both `messages` strings, every `states` and `failures` row, `VIEW_STATE_KEYS` equal to the fixture's pairs, and the three `describeViewState` assertions (host sentence kept with `role: "alert"`, default jobs failure, `{ kind: "partial", shown: 45, total: 48 }`).

- [ ] **Step 2: Run** `deno test --allow-read --allow-env src/utils/userMessage.test.ts src/workbench/parityFixtures.test.ts` from `web/`. Expected: FAIL, `Module not found ".../userMessage.ts"`.
- [ ] **Step 3: Implement both modules.**
- [ ] **Step 4: Run the same command, then `deno task check:contracts`.** Expected: `ok | ... | 0 failed`; the contracts task prints nothing and exits 0.
- [ ] **Step 5: Commit** `git add web/src/utils/userMessage.ts web/src/utils/userMessage.test.ts web/src/workbench/viewState.ts web/src/workbench/parityFixtures.test.ts && git commit -m "Add UserMessage and ViewState to the web model"`

### Task 3: Table and Jobs states on both frontends

**Files:**
- Modify (web): `web/src/workbench/views/TableView.tsx:185-214,867-869`, `web/src/workbench/views/JobsView.tsx:22-37`, `web/src/app/renderWorkbenchView.tsx:330-334`
- Modify (native): `core/workbench/src/view_elements.hpp`, `core/workbench/src/table_view.cpp:113-115,157-185,808-809`, `core/workbench/src/jobs_view_pane.cpp:157-158,202-204,255-262`, `core/workbench/include/rmlui_visual/{table_view.hpp,table_pane.hpp,jobs_view_pane.hpp,workbench_views_stylesheet.hpp}`
- Test: `web/src/workbench/views/workbenchViews.test.tsx` (new test; update `:661`, `:3168`), `tests/workbench_views_test.cpp` (new case; update `:288`), `tests/workbench_states.hpp:213,279`, `web/scripts/workbench_states.tsx:492,496,501`, `tests/parity/workbench_semantics.json:28`

**Interfaces:**
- Consumes: Task 1 `ViewState`, `describe_view_state`, `view_failure`; Task 2 `describeViewState`, `viewStateFromCollection`.
- Produces (additive; a default `ViewReady{}` keeps today's behaviour): `void TableView::set_state(ViewState state);` `void TableView::set_action_handler(std::function<void(std::string_view action_id)> handler);` `void TablePane::set_state(ViewState state);` (its action goes to the constructor's `on_action`) `void JobsViewPane::set_state(ViewState state);` `void JobsViewPane::set_action_handler(std::function<void(std::string_view action_id)> handler);`
- Produces (`view_elements.hpp`): `inline void show_state(Rml::Element& host, const ViewStateText& shown);` sets the text, `role` (`alert` or `status`), `data-state`, `title` (details), and at most one `button.rv-view-state-action` with `data-action`. Table and jobs both call it.
- Derivation, same precedence on both frontends. No rows: (1) rows expected or a query pending -> loading (web keeps "Waiting for connection…" when `connected === false`); (2) host Error / `ViewFailed` -> failed; (3) host Loading -> loading; (4) filter text set -> empty with the existing "No rows match this filter. Clear the filter to see all rows."; (5) otherwise empty with the host message or the default. With rows: stale (web `connected === false`, native `ViewStale`) appends ` · May be out of date` to the count line; failed appends ` · ` + `message.what`; `rows < total` is partial and leaves the count line as it is. Jobs with no entries: unpublished -> loading, Error -> failed, otherwise empty. The root of each view carries `data-state`. Web keeps its existing action button and focus handling; only text, role and `data-state` come from `describeViewState`, including the pre-snapshot fallback at `renderWorkbenchView.tsx:330-334`.
- Native sheet: `.rv-table-empty.actionable { pointer-events: auto; overflow: auto; }`; add `.rv-view-state-action` to the selector lists of the `.rv-job-heading button` rules (`:397-403`) with `margin-top: var(--space-2)` in place of `margin-left: auto`. Accessibility: the table's `/empty` control (`:808`) and the jobs `/empty` control (`:262`) take the described text, and the button is a `Button` control `<root>/empty-action` that answers `Invoke`.

- [ ] **Step 1: Write the failing web test** `Deno.test("TableView and JobsView show failed, empty, stale and loading as different states", ...)`

```tsx
// JobsView, emptyState="Error", no message
assert.equal(host.querySelector('.wb-jobs-empty [role="alert"]')?.textContent, "Could not load jobs. Running tasks are not listed. Reopen the view to try again.");
assert.equal(host.querySelector(".wb-jobs-empty")?.getAttribute("data-state"), "failed");
// JobsView, emptyState="Error", emptyMessage="The queue is offline."
assert.equal(host.querySelector('[role="alert"]')?.textContent, "The queue is offline.");
// JobsView with only an empty snapshot
assert.equal(host.querySelector('[role="status"]')?.textContent, "No jobs yet. Start a task to see its progress here.");
// TableView with tablePage(0, 1) and connected={false}
assert.match(host.querySelector(".wb-table-count")!.textContent!, / · May be out of date$/);
assert.equal(host.querySelector("[data-state]")?.getAttribute("data-state"), "stale");
```
The jobs loading text becomes `Loading jobs…` with a real ellipsis, as the table's already is (rule type-glyph-conventions): it comes from the fixture at `jobs_view_pane.cpp:158,255` and `JobsView.tsx:35`, and the two assertions at `tests/workbench_states.hpp:213` and `web/scripts/workbench_states.tsx:492` change with it. Also change `:661` to `"No rows yet. Rows appear here when the source publishes them."` and `:3168` to the jobs empty text.

- [ ] **Step 2: Write the failing native case** `{"table and jobs view states", table_and_jobs_show_view_states}` with the scaffold of `table_reveals_clipped_columns_and_distinguishes_empty_filters` (`tests/workbench_views_test.cpp:236-250`), `snapshot.rows` cleared and both totals 0

```cpp
table.set_state(ViewFailed{view_failure("table"), {}});
present();
auto& empty = parity::semantics::visible(h.body(), ".rv-table-empty");
check(empty.GetAttribute<Rml::String>("role", "") == "alert" && empty.GetAttribute<Rml::String>("data-state", "") == "failed" &&
    empty.GetInnerRML().find("Could not load rows. This table has nothing to show. Reopen the view to try again.") != std::string::npos,
    "a failed table is not shown as an empty one");
std::string invoked;
table.set_action_handler([&](std::string_view id) { invoked = id; });
table.set_state(ViewFailed{UserMessage{"The source is unavailable."}, ViewAction{"refresh", "Refresh"}});
present();
parity::semantics::visible(h.body(), ".rv-view-state-action").Click();
check(invoked == "refresh", "the failed state's one action reaches the host");
h.body().SetProperty("width", "112px");
present();
check(empty.GetScrollWidth() <= empty.GetClientWidth(), "failure text and its action wrap inside a narrow pane");
// One row and table.set_state(ViewStale{}): ".rv-table-count" ends with " · May be out of date".
// JobsViewPane updated with {"jobs", 1, {}}: ".rv-jobs-empty" reads the jobs empty text; after
// set_state(ViewFailed{view_failure("jobs"), {}}) its role is "alert" and its text is the three-part jobs failure.
```
Also change `tests/workbench_views_test.cpp:288`, `tests/workbench_states.hpp:279`, `web/scripts/workbench_states.tsx:501` and `tests/parity/workbench_semantics.json:28` to the new empty texts, and `web/scripts/workbench_states.tsx:496` to the three-part jobs failure.

- [ ] **Step 3: Run WEBVIEW `different states` and NATIVE `workbench_views_test` `workbench_views`.** Expected: web FAIL on the first assertion (`'Could not load jobs.' !== ...`); native build fails with `'set_state': is not a member of 'rmlui_visual::TableView'`.
- [ ] **Step 4: Implement.** Replace the string ladders at `TableView.tsx:207-214`, `JobsView.tsx:33-37`, `table_view.cpp:176-185` and `jobs_view_pane.cpp:202-204` with one memo or call that builds the `ViewState` and one `describe` call.
- [ ] **Step 5: Run WEBVIEW `different states`, then `deno task test` in `web/`, then NATIVE `workbench_views_test` `workbench_views`.** Expected: all pass. Where Chromium is available also run `deno task check:ui` (exits 0).
- [ ] **Step 6: Commit** the files listed above with `-m "Show table and jobs view states from the shared model"`

### Task 4: Collection and Log on web, and the shared notice

**Files:**
- Create: `web/src/workbench/views/ViewStateNotice.tsx`
- Modify: `web/src/modules/scene/CollectionView.tsx:734-741`, `web/src/workbench/views/LogView.tsx:8`, `web/src/workbench/views/workbenchViews.css`
- Test: `web/src/workbench/views/workbenchViews.test.tsx`

**Interfaces:**
- Produces: `export function ViewStateNotice(props: { view: ViewStateView; state: ViewState; onAction?: (id: string) => void; class?: string }): JSX.Element`. It renders nothing for `ready`; otherwise `<div class="workbench-view-empty workbench-view-state" data-state={kind} aria-busy={busy}>` holding `<span role={role}>{text}</span>`, at most one `<button type="button" class="workbench-view-action" data-action={id}>` (disabled per `enabled`), and `<details><summary>Details</summary><code>{details}</code></details>` only when details exist. Tasks 5 and 6 use it.
- CSS (no lengths): `.workbench-view-state { white-space: normal; overflow-wrap: anywhere; }` and `.workbench-view-state code { display: block; white-space: pre-wrap; overflow-wrap: anywhere; }`.

- [ ] **Step 1: Write the failing test** `Deno.test("CollectionView and LogView explain empty and failed states", ...)`

```tsx
// CollectionView, collection { id: "c", label: "Items", state: "Error", rows: [] }
assert.equal(host.querySelector('[role="alert"]')?.textContent, "Could not load items. This list has nothing to show. Reopen the view to try again.");
// the same collection with state: "Empty"
assert.equal(host.querySelector('[role="status"]')?.textContent, "No items yet. Items appear here when the source lists them.");
// <LogView lines={[]} />
assert.equal(host.querySelector('[data-state="empty"] [role="status"]')?.textContent, "No log output yet. Messages appear here as tasks run.");
```
- [ ] **Step 2: Run WEBVIEW `explain empty and failed`.** Expected: FAIL (`'Could not load items.' !== ...`).
- [ ] **Step 3: Implement.** `message()` becomes `describeViewState("collection", viewStateFromCollection("collection", props.collection)).text` ("No matching items." stays); the `LogView` fallback becomes `<ViewStateNotice view="log" state={{ kind: "empty" }} />`.
- [ ] **Step 4: Run WEBVIEW `explain empty and failed`, then `deno task test`.** Expected: pass.
- [ ] **Step 5: Commit** the four source files and the test with `-m "Add the shared view-state notice and use it for collections and logs"`

### Task 5: Inspector data controls and the file picker, on both frontends

**Files:**
- Modify (web): `web/src/modules/inspector/GuiDataControls.tsx:37-79,84-89,190,240-243,467,547-549,620-691`, `web/src/app/renderWorkbenchView.tsx:376`, `web/scripts/verifyStudioBrowserSmoke.ts:500`
- Modify (native): `core/inspector_model/include/rmlui_visual/document_gui_model.hpp:68`, `core/inspector_model/src/document_gui_model.cpp:431-433`, `modules/inspector/src/controls_pane.cpp:44,651-688,885,1101-1140,1169-1179,1479-1508`
- Test: `web/src/workbench/views/workbenchViews.test.tsx:1052-1070` (replace) plus one new test, `tests/inspector_pane_test.cpp:434-436,537-541`

**Interfaces:**
- Consumes: `ViewStateNotice`, `viewFailure`, `viewStateAction`, `userMessageFrom`, `formatUserMessage`; `view_state_text`, `view_failure`, `format_user_message`.
- Produces (web, file-local): `numericBlobs(cache, values, view: "scatter" | "histogram"): { at(index: number): ArrayLike<number | bigint>; failure: Accessor<UserMessage | undefined>; retry(): void }`. A rejected `getTypedArray` sets `failure = userMessageFrom(error, viewFailure(view))` and is never replaced by `[]`; the next successful fetch (new blob hash or `retry()`) clears it.
- Produces (native, additive): `bool GuiControlNode::channels_invalid = false;` set where `parse_gui_channels` returns `nullopt`; `build_structure_signature(tree, expanded, bool browse)`, whose signature also covers `channels_invalid`, an empty channel list and an empty scatter, so the hints below appear and disappear on rebuild.
- Behaviour, same on both frontends: scatter with a failure shows the failed notice (web: in place of the plot, action `retry`); with no failure and no points it shows the `scatter` empty text. Histogram failure shows the notice above the range inputs, which stay usable (web only; native reads blobs from the document). Channel list: a missing property is `[]`; an invalid value is failed (`channels`); `[]` shows the `channels` empty text. File picker: the Browse button is rendered only when a handler is registered, the path field always is, and the focus-only branch (`GuiDataControls.tsx:639-643`, `controls_pane.cpp:1483-1489`) is deleted; a handler that throws shows `format_user_message(view_failure("filePicker"))`. The controls pane's empty text is `view_state_text("controls", "empty")` on native and for both cases at `renderWorkbenchView.tsx:376`. Native hints are `gui-hint` elements with `role` `alert` or `status`.

- [ ] **Step 1: Write the failing web tests**

```tsx
Deno.test("inspector file picker offers Browse only when a handler is registered", async () => {
  // no browse prop: there is no button; typing "typed" and blurring commits ["path", "typed"]
  assert.equal(host.querySelector("button"), null);
  // browse={() => Promise.reject(new Error("portal closed"))}: click Browse, await a microtask
  assert.equal(host.querySelector('[role="alert"]')?.textContent, "The file picker could not open. No path was chosen. Type the path in the field instead.");
});
Deno.test("inspector data controls show a failed fetch as failed, never as empty, and recover", async () => {
  // GuiScatter with blobCache.getTypedArray rejecting new Error("offline")
  assert.equal(host.querySelector('[role="alert"]')?.textContent, "Could not load the plot data. The plot is not drawn. Retry.");
  assert.equal(host.querySelector("circle"), null);
  assert.equal(host.querySelector("details code")?.textContent, "offline");
  // let getTypedArray resolve, click [data-action="retry"], await: the alert is gone and circles are drawn
  // GuiScatter with resolved empty arrays: status "No points to plot. Points appear when the source sends samples."
  // GuiChannelList, channels_json "not json": alert "Could not read the channel list. Channel settings are hidden. Reload the document or fix the script that sets it."
  // GuiChannelList, channels_json "[]": status "No channels yet. Channels appear when the source lists them."
});
```
- [ ] **Step 2: Write the failing native assertions** in `data_controls_follow_streams_and_commit_through_the_inspector`: drop `browse` from the mount check at `:434-436`; replace `:537-541` with `check(!doc.GetElementById("gui-ctrl-file-browse"), "Browse is not offered without a host handler");`; after `set_file_picker_handler` and `p.settle()` query the button again, click it and keep the existing `calls == 1` and `"chosen"` checks; then `add("bad", gui_channel_list_type, {{"channels_json", std::string("oops")}})`, settle, and check that an element with `role="alert"` reads the `channels` failure text.
- [ ] **Step 3: Run WEBVIEW `inspector` and NATIVE `inspector_pane_test` `inspector_pane`.** Expected: web FAIL (`button` is not null); native FAIL `Browse is not offered without a host handler`.
- [ ] **Step 4: Implement** as described under Interfaces.
- [ ] **Step 5: Run WEBVIEW `inspector`, `deno task test`, NATIVE `inspector_pane_test` `inspector_pane`.** Expected: pass.
- [ ] **Step 6: Commit** the files listed above with `-m "Separate failed from empty in inspector data controls and drop the dead Browse button"`

### Task 6: 2D viewport failures and tile Retry, on both frontends

**Files:**
- Modify (web): `web/src/modules/viewport2d/Viewport2DRenderer.ts:624-645`, `web/src/modules/viewport2d/Viewport2DView.tsx:173-181,345-348,421-434,1320-1322,1458-1463`, `web/src/modules/viewport2d/viewport2d.css:48-60`
- Modify (native): `modules/viewport2d/include/rmlui_visual/viewport2d.hpp:70`, `modules/viewport2d/src/viewport2d_renderer.cpp:1144-1147`, `modules/viewport2d/src/viewport2d_view.cpp:202-223,316-325,371-405`
- Test: `web/src/workbench/views/workbenchViews.test.tsx`, `tests/viewport2d_test.cpp`

**Interfaces:**
- Produces (web renderer): `get tileCoverage(): { shown: number; total: number }` (`total` is `wanted.size`; a wanted tile in `missing` is not shown) and `retryFailedTiles(): void` (removes every wanted ID from `missing` and `retries`, then calls `wake()`; does nothing when none failed).
- Produces (native, additive): `struct TileCoverage { std::size_t shown = 0, total = 0; };` `TileCoverage Viewport2DRenderer::tile_coverage() const;` `void Viewport2DRenderer::retry_failed_tiles();` (erases the `missing` entries of `requested_view` and marks the renderer dirty, so the tiles are requested again without waiting for the 2/4/8 s backoff).
- Behaviour: the web `error` signal holds a `UserMessage`; `:348` and `:433` become `setError(userMessageFrom(failure, viewFailure("viewport2d")))` and the status area renders `<ViewStateNotice view="viewport2d" state={{ kind: "failed", message, action }}>`, whose action clears the error and bumps a signal that the creation effect at `:421` reads. Tile failure is `partial` built from the coverage, with Retry calling the renderer; native builds its label with `describe_view_state("viewport2d", ViewPartial{...})` and adds a `button.viewport2d-retry` (with `pointer-events: auto`) to the tile status element. When the host gives no `emptyMessage` / `empty_message` and the state has no layers and no vectors, both frontends show the `viewport2d` empty text in the existing status element; parking and input refusal stay tied to the host message alone. CSS: `.rvis-viewport2d-tile-error` gains `max-width: calc(100% - 2 * var(--space-3)); overflow-wrap: anywhere;` (the expression `.rvis-viewport2d-status` already uses).

- [ ] **Step 1: Write the failing web test** `Deno.test("Viewport2DView reports failed tiles as partial, retries them, and explains a renderer failure", ...)` on the scaffold of "Viewport2DView parks tile work at zero size..." (`:1505`, stub GL and `fetch`), with `Viewport2DRenderer.prototype` patched so `hasFailedTiles` is `true`, `tileCoverage` is `{ shown: 45, total: 48 }` and `retryFailedTiles` counts calls (restore in `finally`)

```tsx
const notice = host.querySelector(".rvis-viewport2d-tile-error")!;
assert.equal(notice.getAttribute("data-state"), "partial");
assert.equal(notice.querySelector('[role="status"]')?.textContent, "Showing 45 of 48 tiles. Retry to load the rest.");
notice.querySelector<HTMLButtonElement>("button")!.click();
assert.equal(retries, 1);
// second mount where canvas.getContext throws new Error("WebGL2 resource allocation failed")
assert.equal(host.querySelector('[role="alert"]')?.textContent, "The 2D view stopped drawing. The image and its overlays are hidden. Retry, or reload the page if it fails again.");
assert.equal(host.querySelector("details code")?.textContent, "WebGL2 resource allocation failed");
// let getContext succeed, click [data-action="viewport2d.restart"]: the alert is gone
```
- [ ] **Step 2: Write the failing native case** `{"failed_tiles_retry", failed_tiles_retry}` beside `cold_fit_bypasses_unavailable_coverage`, drawing as its `show_center` does

```cpp
std::atomic<bool> fail{true};
renderer.set_tile_callback([&](auto id, const auto& coord) -> std::optional<TileData2D> {
    if (fail && !coord.tx) throw std::runtime_error("No tile data");
    return fit_tile(id, coord);
});
// draw, wait for the job, draw
auto coverage = renderer.tile_coverage();
check(renderer.has_failed_tiles() && coverage.total > 0 && coverage.shown < coverage.total, "a failed tile is counted as not shown");
fail = false;
renderer.retry_failed_tiles();
// draw, wait for the job, draw
coverage = renderer.tile_coverage();
check(!renderer.has_failed_tiles() && coverage.shown == coverage.total, "Retry reloads the failed tile without waiting for the backoff");
```
- [ ] **Step 3: Run WEBVIEW `reports failed tiles` and NATIVE `viewport2d_test` `viewport2d`.** Expected: web FAIL (`data-state` is null); native build fails with `'tile_coverage': is not a member`.
- [ ] **Step 4: Implement** as described under Interfaces.
- [ ] **Step 5: Run WEBVIEW `Viewport2DView`, `deno task test`, NATIVE `viewport2d_test` `viewport2d`.** Expected: pass (`viewport2d` may report skipped, exit 77, without a GPU).
- [ ] **Step 6: Commit** the files listed above with `-m "Report 2D viewport failures with a next step and retry failed tiles"`

### Task 7: Runtime fallback with a real Reload button

**Files:**
- Modify: `web/src/app/ViewerRuntimeFallback.tsx`
- Test: `web/src/workbench/views/workbenchViews.test.tsx`

**Interfaces:**
- Produces: `ViewerRuntimeFallback: Component<{ error: unknown; onReload?: () => void }>`; `onReload` defaults to `() => location.reload()`. The message is `userMessageFrom(props.error, viewFailure("viewer"))`: heading `what`, paragraph `why` and `next` as two sentences, a `<button type="button" class="workbench-view-action">Reload</button>`, and the existing `<code>` block showing `details` only when present. The existing inline token styles stay.

- [ ] **Step 1: Write the failing test** `Deno.test("ViewerRuntimeFallback states what, why and next and reloads on request", ...)`

```tsx
let reloads = 0;
const { host, cleanup } = mount(() => <ViewerRuntimeFallback error={new Error("WebGL context lost")} onReload={() => reloads++} />);
assert.match(host.textContent!, /The viewer stopped/);
assert.match(host.textContent!, /The viewport hit an error it cannot recover from\. Reload to restore the session\./);
assert.equal(host.querySelector("code")?.textContent, "WebGL context lost");
host.querySelector<HTMLButtonElement>("button")!.click();
assert.equal(reloads, 1);
// error={undefined}: no <code> element and no "undefined" in host.textContent
```
- [ ] **Step 2: Run WEBVIEW `ViewerRuntimeFallback`.** Expected: FAIL (`querySelector("button")` is null).
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run WEBVIEW `ViewerRuntimeFallback`.** Expected: pass.
- [ ] **Step 5: Commit** `git add web/src/app/ViewerRuntimeFallback.tsx web/src/workbench/views/workbenchViews.test.tsx && git commit -m "Give the runtime fallback a Reload button and a structured message"`

### Task 8: Native sites that showed raw exception text

**Files:**
- Modify: `core/session/src/agent_session.cpp:626-629,718-738,871-893`, `apps/studio/src/studio_window.cpp:643`, `apps/studio/src/studio.cpp:693-697,1620-1624`
- Test: `tests/agent_test.cpp` (new case `structured failures`), `apps/studio/src/checks/check_files.cpp:49,166,740,745,750,763,890`

**Interfaces:**
- Consumes: `user_message_from`, `format_user_message`, `UserMessageDetails::Append`.
- `agent_session.cpp:628`: `state.status = agent_line(format_user_message(user_message_from(error, {"The assistant request failed", "This turn stopped; changes it already made are kept", "Send the message again"}), UserMessageDetails::Append));`
- `agent_session.cpp:883-884`: build `user_message_from(error, {tool_label(run.tool) + " failed", "The assistant was told and can try another way", "Stop the request if it keeps failing"})`. The provider payload stays the raw cause (`text = failure.details`, because the provider needs it to choose another way) and the formatted message (Append) goes to a new last parameter: `void result(bool ok, std::string text, std::string image = {}, std::string shown = {})`, where `:738` becomes `state.status = ok ? "Working" : shown.empty() ? text : agent_line(shown);` and `shown` is cleared wherever `result` replaces `text` (`:721-731`).
- `studio.cpp:695`: `studio.file_alert = format_user_message(user_message_from(result.error, {fill(translated(studio, "Could not save {file}"), {{"file", file_name(file)}}), translated(studio, "Nothing was written"), translated(studio, "Check the folder and file name, then save again")}), UserMessageDetails::Append);` `studio.cpp:1622` likewise with "Could not open {file}", "The current document is unchanged", "Open a different file, or repair this one". `file_alert` is still the exact string passed to `refuse`, so the web bridge keeps hiding it.
- `studio_window.cpp:643`: `studio.alert = format_user_message(user_message_from(error, {"Could not move the editor to a new window", "The editor stays in this window", "Try again, or keep working here"}), UserMessageDetails::Append);` No check can force this failure; Task 9's gate is what pins it.

- [ ] **Step 1: Write the failing agent case** `{"structured failures", [&] { structured_failures(driver); }}`

```cpp
Host host(driver);
auto& events = use_event_backend(host);
host.agent.register_tool({"read_disk", "Read disk", R"({"type":"object"})", false,
    [](std::string_view) -> std::string { throw std::runtime_error("disk offline"); }, {}});
host.agent.register_tool({"read_tape", "Read tape", R"({"type":"object"})", false,
    [](std::string_view) -> std::string { throw std::runtime_error(std::string(600, 'x')); }, {}});
host.agent.dispatch({"send", "Read"});
events.tool("read_disk");
host.session.tick();
check(events.last.at("ok") == false && events.last.at("text") == "disk offline", "the provider lost the cause of a failed tool");
check(host.agent.snapshot().status == "Read disk failed. The assistant was told and can try another way. "
    "Stop the request if it keeps failing. Details: disk offline.", "a failed tool showed raw text as its status");
events.tool("read_tape");
host.session.tick();
const auto& state = host.agent.snapshot();
check(state.status.size() <= 512 && state.status.find("Stop the request if it keeps failing.") != std::string::npos,
    "a long cause cut off the next step");
events.disconnected = true;
host.session.tick();
check(state.phase == "error" && state.status == "The assistant request failed. This turn stopped; changes it already "
    "made are kept. Send the message again. Details: Provider disconnected.", "a transport failure showed raw text");
```
- [ ] **Step 2: Rewrite the Studio checks to the new shape.** `:49`, `:166` and `:890`: prefix `"Could not save <name>. Nothing was written. Check the folder and file name, then save again. Details: "` (`:49` keeps `studio.alert == studio.file_alert`). `:740`: prefix `"Could not open damaged.rvis-project. The current document is unchanged. Open a different file, or repair this one. Details: Damaged project file at byte "`, still ending in `.`. `:745`: that open sentence for `newer.rvis-project` + `" Details: The project needs a newer version: " + newer + "."`. `:750`: the same for `dangling.rvis-project` + `" Details: Dangling reference: c.to."`. `:763`: the save prefix for `blocked.rvis-project` + `"Cannot write the project file: "`.
- [ ] **Step 3: Run NATIVE `agent_test` `agent` and NATIVE `rmlui_visual_studio` `studio`.** Expected: `agent_test.cpp: structured failures failed: a failed tool showed raw text as its status`; the Studio check fails on the first rewritten assertion it reaches (for example `PNG: an unapproved write replaced the new file or failed silently`).
- [ ] **Step 4: Implement the five sites.**
- [ ] **Step 5: Run both again.** Expected: `100% tests passed` (`studio` may report skipped, exit 77, without a display).
- [ ] **Step 6: Commit** the five files with `-m "Route native exception text through UserMessage"`

### Task 9: Static gates against regression

**Files:**
- Modify: `web/scripts/checkRepoContracts.ts` (new check, called in the `sourceFiles` loop at `:653-662`, which must keep each file's text), `web/scripts/checkRepoContracts.test.ts`, `cmake/CheckCodeStyle.cmake` (inside the per-file loop, after the Doxygen check), `CMakeLists.txt:85-88`
- Create: `tests/style_fixture/core/workbench/src/raw_error.cpp`

**Interfaces:**
- Produces (web): `export const RAW_ERROR_TEXT_BASELINE: Readonly<Record<string, number>>` and `export function checkRawErrorText(filename: string, source: string, baseline = RAW_ERROR_TEXT_BASELINE): string[]`.
  - Scope: paths matching `^src/(?:app|workbench|modules)/`, except `\.test\.[cm]?[jt]sx?$`. `src/utils/userMessage.ts` (the adapter), `protocol`, `theme`, `sdk` and `session` are outside it.
  - Patterns, with `CAUGHT = (?:error|failure|cause|reason|err|e|ex|exception)` and `RAW = (?:String\(\s*CAUGHT\s*\)|\bCAUGHT\.message\b)`: (1) `\bset[A-Z][A-Za-z0-9]*\([^;]{0,160}?RAW` (a setter receives raw error text); (2) `\breturn\s+RAW\s*;` (a function returns it). Logging (`console.error(String(error))`, `logger.warn(error.message)`), `diagnostics.push(...)`, `throw new Error(String(reason))` and plain assignments are not matched.
  - Count the matches per file. More than the baseline: `<file>: raw error text reaches a user-visible value (<n> sites, <allowed> allowed); use userMessageFrom`. Fewer: `<file>: raw-error baseline is <allowed> but <n> remain; lower RAW_ERROR_TEXT_BASELINE`.
  - Baseline after Tasks 6 and 7 (measured today with these patterns): `"src/app/chrome/ThemeBrowserDialog.tsx": 1`, `"src/workbench/UserDataSettings.tsx": 2`, `"src/workbench/workbenchPreferencesSync.ts": 1`.
- Produces (native), in `CheckCodeStyle.cmake`:
  - Scope: `shown` matching `^(core/(session|workbench)|modules/[^/]+|apps/[^/]+)/src/` and not `^apps/studio/src/(checks/|studio_check[.]cpp$)`.
  - Pattern: `string(REGEX MATCHALL "[a-zA-Z_][a-zA-Z0-9_.>*-]*[ \t]*=[ \t]*([a-z_][a-z0-9_]*[(])?[*]?[a-zA-Z_][a-zA-Z0-9_]*[.]what[(][)]" hits "${source}")`, then count the hits that do not match `^([a-zA-Z0-9_]+([.]|->))*error[ \t]*=`. So a variable or field named exactly `error` (`OperatorResult::error`, `JobResult::error`, `*error` out-parameters) is the diagnostic channel and may take `what()`; arguments to calls (logging, `refuse(...)`, `result(...)`) are not assignments and are not matched.
  - `set(raw_error_baseline "core/workbench/src/agent_pane.cpp=2" "core/workbench/src/preferences_editor.cpp=1" "apps/studio/src/studio_preferences.cpp=4")` (measured today; every other file is 0 after Task 8). More than allowed: `<shown>: raw exception text assigned to a user-visible field (<n> sites, <allowed> allowed); use user_message_from()`. Fewer, for a file that exists under `ROOT`: `<shown>: raw-exception baseline is <allowed> but <n> remain; lower raw_error_baseline`.

- [ ] **Step 1: Write the failing tests.** In `checkRepoContracts.test.ts`:

```ts
Deno.test("raw error text may not reach a setter or a return in UI layers", () => {
  expectErrors(checkRawErrorText("src/modules/viewport2d/V.tsx", "try { run(); } catch (failure) { setError(String(failure)); }", {}), "1 sites, 0 allowed");
  expectErrors(checkRawErrorText("src/app/F.tsx", "if (error instanceof Error) return error.message;", {}), "1 sites, 0 allowed");
  expectErrors(checkRawErrorText("src/app/F.tsx", "setIssue(\n  cause instanceof Error ? cause.message : 'x');", { "src/app/F.tsx": 1 }));
  expectErrors(checkRawErrorText("src/app/F.tsx", "console.error(String(error)); setDraft(String(value)); setError(userMessageFrom(failure, context));", {}));
  expectErrors(checkRawErrorText("src/protocol/p.ts", "setError(String(error));", {}));
  expectErrors(checkRawErrorText("src/app/F.tsx", "", { "src/app/F.tsx": 1 }), "lower RAW_ERROR_TEXT_BASELINE");
});
```
Create `tests/style_fixture/core/workbench/src/raw_error.cpp`: includes `<exception>` and `<string>`, then `void show(std::string& status, std::string& error, const std::exception& failure) { status = failure.what(); error = failure.what(); }` laid out on four lines. Register after `code_style_detect_violation` in `CMakeLists.txt`: `add_test(NAME code_style_detect_raw_error COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR}/tests/style_fixture -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckCodeStyle.cmake)` with `PASS_REGULAR_EXPRESSION "raw_error[.]cpp: raw exception text assigned to a user-visible field [(]1 sites, 0 allowed[)]"` (one site, which proves `error = failure.what()` is exempt).

- [ ] **Step 2: Run** `deno test --allow-read --allow-env scripts/checkRepoContracts.test.ts` in `web/` and, from the repo root, `cmake -S . -B build-dawn` then `ctest --test-dir build-dawn -C Release -R "^code_style" --output-on-failure`. Expected: web FAIL (`checkRawErrorText` is not exported); `code_style_detect_raw_error` FAIL (required regular expression not found).
- [ ] **Step 3: Implement both gates.**
- [ ] **Step 4: Run** the web test, `deno task check:contracts`, and the same `ctest` command; also `cmake -DROOT="$PWD" -P cmake/CheckCodeStyle.cmake` from a POSIX shell at the repo root. Expected: tests pass; the contracts task and the script print nothing and exit 0. If a count differs from a baseline above, the message names the file and the measured count: fix the site if this plan introduced it, otherwise correct the baseline to the measured value and say so in the commit message.
- [ ] **Step 5: Commit** `git add web/scripts/checkRepoContracts.ts web/scripts/checkRepoContracts.test.ts cmake/CheckCodeStyle.cmake CMakeLists.txt tests/style_fixture/core/workbench/src/raw_error.cpp && git commit -m "Gate raw exception text out of user-visible fields"`

---

## Follow-ups (not planned here)

- The baselines in Task 9 name the raw-text sites this plan leaves: 7 native (`agent_pane.cpp:770,815`, `preferences_editor.cpp:147`, `studio_preferences.cpp:235,312,320,358`) and 4 web (`ThemeBrowserDialog.tsx:153`, `UserDataSettings.tsx:101,127`, `workbenchPreferencesSync.ts:74`). Each migration lowers a baseline in the same change.
- `apps/studio/src/studio.cpp:1230` shows `sentence(result.error)` for a failed image attachment. The gate cannot see it because the raw text arrives through `JobResult::error`.
- A native file dialog for Studio and a `browse` handler for the web hosts (`renderWorkbenchView.tsx:375-378`, `StudioApp.tsx:465`), which bring the Browse button back.
