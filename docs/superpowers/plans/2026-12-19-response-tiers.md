# Response Tiers Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every wait in both frontends shows the indicator its duration calls for, long jobs carry an honest ETA and an indeterminate state, and every command's duration is recorded so the Feedback measure has real input.

**Architecture:** The rule's thresholds live once in `tests/parity/response_tiers.json` and are mirrored by a header-only helper in `model` and a module in `web/src/workbench`; each turns "pending since" into a tier, with a delayed onset and a minimum display. Views render from the tier and stop owning ad-hoc timers. `JobEntry` gains three optional fields end to end, and each command dispatcher writes into a bounded ring that a debug command exports.

**Tech Stack:** C++17 (`model`, `workbench`/RmlUi, `web_bridge`, Studio), SolidJS + Deno (`web/`), nlohmann/json fixtures, pytest (Python SDK passthrough).

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md`, section "I11 Indicators matched to the wait"

**Order:** this plan runs after `2026-12-19-web-operational-truth.md` (spec, "Order and shared files"). That plan's Task 6 makes the web `JobsView` command lock follow the command's outcome and removes its 5 s timer; its Task 4 defines `ATTENTION_LIMIT_MS`. This plan owns unknown job progress (Tasks 6 and 8) and the pending table-query cue (Task 3); the connection plan touches neither.

## Global Constraints

- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working. New `JobEntry` members go at the end, because tests and hosts initialise it positionally.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering.
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet. (`tokens.json` holds lengths only, so the durations of this plan live in the fixture and the two helpers, not in a sheet.)
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods.
- From the design rules: "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`."
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits.
- Rules closed: `time-response-tiers` (must) "Match the indicator to the wait: under 100 ms none; 0.1-1 s a subtle busy cue; 1-10 s determinate progress or a labelled skeleton; over 10 s a background task with an ETA and cancel."; `time-command-speed` (should) "Routine commands complete within 400 ms."; designed to the proposed `time-indicator-delay` "Busy indicators appear only after a short delay and then stay for a minimum time, so they never flicker."
- Values: brief 100 ms, short 1000 ms, long 10000 ms (a tier starts at `elapsed >=` its threshold, so a timer set for a threshold lands in the new tier); indicator delay = brief threshold; minimum display 500 ms (chosen); command budget 400 ms; command acknowledgement timeout = long threshold; frame budget = 1000 / 60 ms (`display.refresh_hz` of the rules' default profile).
- No wall-clock assertion and no sleep in any test (`tests/cost.hpp`: "Cost cases compare two sizes, never absolute times"). Every time-dependent test drives an injected clock.
- New user-facing copy in this plan is provisional: the error-wording plan owns final wording. Existing labels keep their exact text.
- Out of scope: connection state and command acknowledgement on web (`WebsocketServerWorker`, `ConnectionStatus`, `layer1Handler` command tracking), error wording, drag frame-time optimisation.

## Review Focus

- A wait that settles and restarts inside the minimum display (typing in the table filter): the cue stays up without a gap and without restarting its delay. Pinned in Task 2.
- Timers that fire late (background tab, machine sleep): the tier follows elapsed time, so one late tick lands directly on "long". Pinned in Tasks 1 and 2.
- Mixed versions and malformed optional fields: an old host's job snapshot renders as before, an old web peer still accepts a new host's snapshot, and `etaSeconds` that is NaN or negative drops the ETA, not the snapshot. Pinned in Task 6.
- Progress that goes backwards, stalls or jumps to 1: the ETA disappears; it is never negative, zero or stale. Pinned in Tasks 7 and 8.
- A view unmounted or hidden mid-wait (tab switch, editor close): its timers are cleared and nothing updates after disposal. Pinned in Task 2.

## Files and names

| New file | Holds |
|---|---|
| `tests/parity/response_tiers.json` | thresholds, tier cases, indicator cases, long message, ETA cases and labels |
| `core/model/include/rmlui_visual/wait_tier.hpp` | constants, `WaitTier`, `wait_tier`, `indicator_tier`, `next_indicator_change_ms`, `long_wait_message`, `WaitIndicator` |
| `core/model/include/rmlui_visual/job_eta.hpp` | `JobEtaEstimator`, `eta_label` |
| `core/model/include/rmlui_visual/interaction_timings.hpp`, `core/model/src/interaction_timings.cpp` | `InteractionTimings` |
| `web/src/workbench/waitTier.ts`, `waitClock.ts`, `jobEta.ts`, `interactionTimings.ts` | the same four pieces for web |
| `web/src/workbench/ui/WaitStatus.tsx` | `WaitClockContext`, `createWaitIndicator`, `WaitStatus` |
| `web/src/utils/downloadText.ts` | `downloadText` |

Constants this plan leaves alone, and why: timeline `SEEK_FENCE_TIMEOUT_MS` 800 and the two 1200 ms optimism windows (`timelineBarHelpers.ts:21-23`) bound echo suppression, not a visible wait; the 67 ms seek throttle (`createTimelineBarSharedState.ts:301`) is a send rate; the 5000 ms socket timeout and reconnect backoff (`WebsocketServerWorker.ts:334,384`) belong to the connection plan; the operator toast 5000 ms (`WebsocketBridge.tsx:37`) and Studio `toast_seconds = 6` (`studio_chrome.cpp:16`) are reading time for a message; the tile retry backoff (`Viewport2DRenderer.ts:634`, `viewport2d_renderer.cpp:573`) and the SDK `timeoutMs` default (`sdk/client.ts:221`) are transport policy.

Build directories: `build-headless` (headless + web bridge + tests; CLAUDE.md's `_b` line configures the same) and `build-dawn` (workbench, modules, Studio). Web commands run from `web/`.

---

### Task 1: Shared thresholds and tier logic

**Files:**
- Create: `tests/parity/response_tiers.json`, `core/model/include/rmlui_visual/wait_tier.hpp`, `web/src/workbench/waitTier.ts`
- Test: `tests/parity_test.cpp` (new case after `viewport2d_cases`, line 356), `web/src/workbench/parityFixtures.test.ts`

**Interfaces:**
- Produces (C++): `inline constexpr double wait_brief_ms = 100, wait_short_ms = 1000, wait_long_ms = 10000, indicator_delay_ms = wait_brief_ms, indicator_min_visible_ms = 500, command_budget_ms = 400, command_ack_timeout_ms = wait_long_ms, display_refresh_hz = 60, frame_budget_ms = 1000 / display_refresh_hz;` `enum class WaitTier { Instant, Brief, Short, Long };` `using MonotonicMs = std::function<double()>;` (empty: `std::chrono::steady_clock`) `constexpr WaitTier wait_tier(double elapsed_ms);` `std::optional<WaitTier> indicator_tier(double pending_since_ms, std::optional<double> settled_at_ms, double now_ms);` `double next_indicator_change_ms(double pending_since_ms, std::optional<double> settled_at_ms, double now_ms);` (infinity when none) `std::string long_wait_message(std::string_view noun, std::string_view remedy);` `class WaitIndicator { public: explicit WaitIndicator(MonotonicMs clock = {}); void set_pending(bool pending); bool pending() const; std::optional<WaitTier> shown() const; double next_change_seconds() const; double now_ms() const; };`
- Produces (TS): `WAIT_BRIEF_MS`, `WAIT_SHORT_MS`, `WAIT_LONG_MS`, `INDICATOR_DELAY_MS`, `INDICATOR_MIN_VISIBLE_MS`, `COMMAND_BUDGET_MS`, `COMMAND_ACK_TIMEOUT_MS`, `DISPLAY_REFRESH_HZ`, `FRAME_BUDGET_MS`; `type WaitTier = "instant" | "brief" | "short" | "long"`; `type ShownTier = Exclude<WaitTier, "instant">`; `waitTier(elapsedMs: number): WaitTier`; `indicatorTier(pendingSinceMs: number, settledAtMs: number | undefined, nowMs: number): ShownTier | undefined`; `nextIndicatorChangeMs(...same): number`; `longWaitMessage(noun: string, remedy: string): string`.

- [ ] **Step 1: Write the fixture**

```json
{
  "thresholdsMs": { "brief": 100, "short": 1000, "long": 10000 },
  "indicator": { "delayMs": 100, "minVisibleMs": 500 },
  "commandBudgetMs": 400, "commandAckTimeoutMs": 10000, "displayRefreshHz": 60, "chosen": { "indicator.minVisibleMs": "long enough to read as one state, not a flash" },
  "tierCases": [[-5, "instant"], [0, "instant"], [99, "instant"], [100, "brief"], [999, "brief"], [1000, "short"], [9999, "short"], [10000, "long"], [86400000, "long"]],
  "indicatorCases": [
    { "name": "settles before the delay: never shown", "since": 0, "settled": 60, "now": 70, "tier": null, "nextMs": null },
    { "name": "pending under the delay", "since": 0, "settled": null, "now": 40, "tier": null, "nextMs": 60 },
    { "name": "pending in brief", "since": 0, "settled": null, "now": 250, "tier": "brief", "nextMs": 750 },
    { "name": "pending in short", "since": 0, "settled": null, "now": 4000, "tier": "short", "nextMs": 6000 },
    { "name": "one late tick lands on long", "since": 0, "settled": null, "now": 15000, "tier": "long", "nextMs": null },
    { "name": "held for the minimum after a quick settle", "since": 0, "settled": 150, "now": 400, "tier": "brief", "nextMs": 200 },
    { "name": "released once the minimum has passed", "since": 0, "settled": 150, "now": 600, "tier": null, "nextMs": null },
    { "name": "no hold after a long display", "since": 0, "settled": 3000, "now": 3001, "tier": null, "nextMs": null }
  ],
  "longMessage": { "noun": "rows", "remedy": "Change the filter or sort to try again.",
    "text": "Still loading rows. The host has not answered for 10 seconds. Change the filter or sort to try again." }
}
```

- [ ] **Step 2: Write the failing tests.** Web, in `parityFixtures.test.ts`:

```ts
Deno.test("shared parity: response_tiers.json", () => {
  const f = readFixture("response_tiers.json");
  assertEquals([WAIT_BRIEF_MS, WAIT_SHORT_MS, WAIT_LONG_MS], [f.thresholdsMs.brief, f.thresholdsMs.short, f.thresholdsMs.long]);
  assertEquals([INDICATOR_DELAY_MS, INDICATOR_MIN_VISIBLE_MS], [f.indicator.delayMs, f.indicator.minVisibleMs]);
  assertEquals([COMMAND_BUDGET_MS, COMMAND_ACK_TIMEOUT_MS, DISPLAY_REFRESH_HZ], [f.commandBudgetMs, f.commandAckTimeoutMs, f.displayRefreshHz]);
  for (const [elapsed, tier] of f.tierCases) assertEquals(waitTier(elapsed), tier);
  for (const c of f.indicatorCases) {
    assertEquals(indicatorTier(c.since, c.settled ?? undefined, c.now) ?? null, c.tier, c.name);
    const next = nextIndicatorChangeMs(c.since, c.settled ?? undefined, c.now);
    assertEquals(Number.isFinite(next) ? next : null, c.nextMs, c.name);
  }
  assertEquals(longWaitMessage(f.longMessage.noun, f.longMessage.remedy), f.longMessage.text);
  assertEquals(waitTier(NaN), "instant");
  assertEquals(indicatorTier(500, undefined, 100), undefined); assert(nextIndicatorChangeMs(500, undefined, 100) > 0); // the clock stepped backwards
});
```

C++, case `{"response_tiers", ...}` in `parity_test.cpp`: the same assertions against `wait_tier.hpp` (tier names map `Instant..Long` to `"instant".."long"`, `nextMs: null` means `std::isinf`), plus `wait_tier(std::nan("")) == WaitTier::Instant`, plus a `WaitIndicator` driven by `double now`: `set_pending(true)` at 0, `set_pending(false)` at 150, `set_pending(true)` at 400 gives `shown() == Brief` at 400 and `Short` at 1000 (the wait continued from 0), then `set_pending(false)` gives `!shown()`.

- [ ] **Step 3: Run and see them fail.** `deno test --allow-read --allow-env --filter "response_tiers" src/workbench/parityFixtures.test.ts` fails with a missing `waitTier.ts` import; `cmake --build build-headless --config Release --target parity_test` fails on `rmlui_visual/wait_tier.hpp`.
- [ ] **Step 4: Implement both helpers.** Next to each constant write what it depends on: the three thresholds cite `time-response-tiers`; `indicator_min_visible_ms` carries `// chosen: long enough to read as one state, not a flash`. Hold rule: a wait first shown at `since + delay` and settled before `since + delay + min_visible` keeps the tier it had when it settled until that instant; a wait that settles before the delay is never shown. `WaitIndicator::set_pending(true)` while `shown()` still holds keeps the original start. `long_wait_message` is `"Still loading {noun}. The host has not answered for {wait_long_ms / 1000} seconds. {remedy}"`.
- [ ] **Step 5: Run and see them pass.** The Deno command prints `ok | 1 passed`; `ctest --test-dir build-headless -C Release -R "^parity$" --output-on-failure` prints `100% tests passed`.
- [ ] **Step 6: Commit** `Shared wait tiers and indicator timing for native and web`

### Task 2: Web wait primitives

**Files:**
- Create: `web/src/workbench/waitClock.ts`, `web/src/workbench/ui/WaitStatus.tsx`
- Modify: `web/src/workbench/workbenchChrome.css` (after the `.workbench-toast-spinner` block, lines 1778-1798)
- Test: `web/src/workbench/views/workbenchViews.test.tsx`

**Interfaces:**
- Consumes: Task 1 TS exports.
- Produces: `interface WaitClock { now(): number; setTimeout(run: () => void, ms: number): number; clearTimeout(id: number): void }`; `systemWaitClock: WaitClock` (`performance.now`, `globalThis.setTimeout`); `createManualWaitClock(): WaitClock & { advance(ms: number): void; jump(ms: number): void; pending(): number }` (`advance` runs each due timer at its due time; `jump` moves time first and then runs the due timers, which all see the final time; `pending` counts armed timers); `WaitClockContext` (Solid context, default `systemWaitClock`); `createWaitIndicator(pending: Accessor<boolean>): Accessor<ShownTier | undefined>`; `WaitStatus(props: { pending: boolean; label: string; longLabel: string }): JSX.Element`; CSS class `workbench-busy-bar`.

- [ ] **Step 1: Write the failing test**

```tsx
Deno.test("WaitStatus shows nothing, a cue, a label, then the long message, and never flickers", () => {
  const clock = createManualWaitClock();
  const [pending, setPending] = createSignal(true);
  const { host, cleanup } = mount(() => (
    <WaitClockContext.Provider value={clock}>
      <WaitStatus pending={pending()} label="Loading rows…" longLabel="LONG" />
    </WaitClockContext.Provider>
  ));
  const bar = () => host.querySelector(".workbench-busy-bar");
  clock.advance(99);   assert.equal(bar(), null);
  clock.advance(1);    assert.ok(bar()); assert.equal(host.textContent, "");
  clock.advance(900);  assert.equal(host.textContent, "Loading rows…");
  clock.advance(9000); assert.equal(host.textContent, "LONG");
  setPending(false);   assert.equal(bar(), null);            // shown 9.9 s: no hold
  setPending(true); clock.advance(150); setPending(false);   // shown for 50 ms
  clock.advance(449);  assert.ok(bar());                     // held to delay + 500 ms
  setPending(true); clock.advance(500);                      // restarted inside the hold: the same wait
  assert.ok(bar()); assert.equal(host.textContent, "Loading rows…");
  setPending(false);   assert.equal(bar(), null);
  setPending(true); clock.jump(15000);                       // one late tick, as in a throttled tab
  assert.equal(host.textContent, "LONG");
  setPending(false); setPending(true); assert.equal(clock.pending(), 1);
  cleanup();           assert.equal(clock.pending(), 0);     // disposal clears the timer
});
```

- [ ] **Step 2: Run and see it fail.** `deno test -A --filter "WaitStatus" scripts/workbenchViewHarness.ts` fails to bundle on the missing imports.
- [ ] **Step 3: Implement.** `createWaitIndicator` keeps `since` and `settled`, reads the clock from `WaitClockContext`, schedules one timer for `nextIndicatorChangeMs` and clears it in `onCleanup`. `WaitStatus` renders nothing while the tier is undefined; otherwise `<span class="workbench-busy-bar" aria-hidden="true" />` followed by no text at `brief`, `label` at `short`, `longLabel` at `long`. The caller's element keeps `role="status"`. `.workbench-busy-bar` is a `var(--space-1)` high strip in `var(--vscode-progressBar-background)` with a one-third-wide segment; the segment slides only inside the same reduced-motion guard as the toast spinner and is centred and still otherwise. Its duration is one literal `1.2s` commented `/* chosen */`.
- [ ] **Step 4: Run and see it pass.** The same command prints `ok | 1 passed`; `deno task check:tokens` prints no violation.
- [ ] **Step 5: Commit** `Wait clock, tiered wait status and shared busy bar`

### Task 3: Pending table query, both frontends

**Files:**
- Modify: `web/src/workbench/views/TableView.tsx` (`count` memo near 185-198, `loading`/`emptyMessage` 207-214, toolbar 705), `web/src/workbench/views/workbenchViews.css`
- Modify: `core/workbench/include/rmlui_visual/table_view.hpp`, `core/workbench/src/table_view.cpp` (`describe_count` 158, `describe_empty` 176, `change_query` 187, `update` 208, `layout` 464, constructor 737), `core/workbench/include/rmlui_visual/workbench_views_stylesheet.hpp`
- Test: `web/src/workbench/views/workbenchViews.test.tsx`, `tests/workbench_views_test.cpp`

**Interfaces:**
- Consumes: Tasks 1 and 2.
- Produces: `TableView(Rml::Element& parent, Interaction on_interaction, MonotonicMs clock = {});` (additive default); CSS classes `wb-table-busy` (web, with `workbench-busy-bar`) and `rv-busy-bar` with modifier `visible` (native).

Behaviour, identical on both sides. The wait is pending while a query is unanswered or rows are expected but absent, and the view is connected. Under 100 ms nothing changes. From 100 ms a busy bar sits on the toolbar's bottom edge (absolute, so nothing moves). From 1 s the count text reads `Loading rows…`, and so does the empty state when there are no rows. From 10 s both read `long_wait_message("rows", "Change the filter or sort to try again.")`. Before 1 s the empty state of a pending table is blank. `aria-busy` stays immediate. A host-supplied `emptyMessage` and the disconnected text `Waiting for connection…` are shown as today, with no tiering. The pending query is never dropped by the timeout: rows that arrive late still apply.

- [ ] **Step 1: Write the failing web test**

```tsx
Deno.test("TableView matches the pending-query indicator to the wait", () => {
  const clock = createManualWaitClock();
  const [page, setPage] = createSignal(tablePage(0, 1));
  const { host, cleanup } = mount(() => (
    <WaitClockContext.Provider value={clock}><TableView snapshot={page()} interactTable={() => {}} /></WaitClockContext.Provider>
  ));
  try {
    tableViewport(host);
    const count = () => host.querySelector(".wb-table-count")!.textContent;
    const idle = count();
    host.querySelector<HTMLButtonElement>(".wb-table-sort")!.click();
    clock.advance(99);   assert.equal(host.querySelector(".wb-table-busy"), null);
    clock.advance(1);    assert.ok(host.querySelector(".wb-table-busy")); assert.equal(count(), idle);
    clock.advance(900);  assert.equal(count(), "Loading rows…");
    clock.advance(9000); assert.equal(count(), longWaitMessage("rows", "Change the filter or sort to try again."));
    assert.equal(host.querySelector('[role="grid"]')!.getAttribute("aria-busy"), "true");
    setPage({ ...tablePage(0, 2), query: { ...tablePage(0, 2).query, sortColumn: "name" } });
    assert.equal(host.querySelector(".wb-table-busy"), null); assert.equal(count(), idle);
  } finally { cleanup(); }
});
```

Also update the two existing assertions of an immediate `Loading rows…` (lines 362 and 638): mount those tests inside a `WaitClockContext.Provider` with a manual clock and call `clock.advance(WAIT_SHORT_MS)` before the assertion.

- [ ] **Step 2: Write the failing native test** `table_matches_the_pending_query_indicator_to_the_wait`, registered as `{"table wait tiers", ...}` after `"table navigation and empty results"`: build the 1000-row snapshot of `table_renders_the_window_and_dispatches_interactions` with `TableView table(h.body(), [](auto...) {}, [&] { return now; })`, click the `Name` header, then with `at(ms)` = `now = ms; table.layout(); h.context().Update();` check: `at(99)` no `.rv-busy-bar.visible`; `at(100)` it exists and the `.rv-table-count` text is unchanged; `at(1000)` the count is `"Loading rows…"`; `at(10000)` it equals `long_wait_message("rows", "Change the filter or sort to try again.")`; after `update()` with the sorted query and `revision + 1` the bar is hidden and the count is the idle text.
- [ ] **Step 3: Run and see both fail.** Web: `deno test -A --filter "pending-query indicator" scripts/workbenchViewHarness.ts` fails at the first `.wb-table-busy` assertion. Native: `cmake --build build-dawn --config Release --target workbench_views_test` fails on the three-argument constructor.
- [ ] **Step 4: Implement.** Web: `const wait = createWaitIndicator(() => (loading() || props.emptyState === "Loading") && props.connected !== false && !stalePage())`; `count` and `emptyMessage` read `wait()`. Native: `Impl` owns a `WaitIndicator`; one `refresh_wait()` sets pending, toggles `visible`, calls `describe_count()` and `describe_empty()`, and when `next_change_seconds()` is finite calls `root->GetContext()->RequestNextUpdate(it)` so the host loop wakes; call it from `update()`, `layout()` and `change_query()`. Add one sentence to the `TableView` header comment: time-dependent states advance in `update()` and `layout()`.
- [ ] **Step 5: Run and see both pass.** Web command prints `ok`; `ctest --test-dir build-dawn -C Release -R "^workbench_views$" --output-on-failure` prints `100% tests passed`. Then `deno test -A scripts/workbenchViewHarness.ts` (all DOM tests) passes.
- [ ] **Step 6: Commit** `Tiered wait indicator for pending table queries`

### Task 4: Web: remaining waits and ad-hoc constants

**Files:**
- Modify: `web/src/workbench/views/JobsView.tsx:22-37,90-100`, `web/src/workbench/views/DialogModal.tsx:30-37`, `web/src/app/chrome/Assistant.tsx:436-452,617`, `web/src/modules/viewport2d/Viewport2DView.tsx:179-182,1458`, `web/src/modules/viewport2d/Viewport2DRenderer.ts:115`, `web/src/app/renderWorkbenchView.tsx:330-333`, `web/src/modules/scene/CollectionView.tsx:733-739`, `web/scripts/workbench_states.tsx:484-494`
- Test: `web/src/workbench/views/workbenchViews.test.tsx`

**Interfaces:** Consumes Tasks 1 and 2. Produces no new names.

Changes, one rule each:
- The `DialogModal` command lock (5000) and the assistant's no-response timer (10000) become `createWaitIndicator` over the existing pending signal; reaching `"long"` while still pending runs the existing release or failure code. This moves the dialog lock from 5 s to `COMMAND_ACK_TIMEOUT_MS`. The `JobsView` lock has no timer left to convert (it follows the command outcome since the connection plan); in `web/src/workbench/operationalState.ts` replace the literal with `export const ATTENTION_LIMIT_MS = COMMAND_ACK_TIMEOUT_MS;` so one number remains. If that file does not exist because the connection plan has not been run, leave `JobsView`'s 5 s lock as it is. A locked button and the assistant status row show the busy bar from `"brief"`; the assistant status reads `Sending…` at `"short"`. The status row (`Assistant.tsx:614`) is also rendered while the send indicator is shown.
- First-load labels (the jobs loading text, the table fallback `Loading rows…`, the collection `Loading…`) and the viewport's `Loading image…` render through `WaitStatus` with their existing text as `label` and `longWaitMessage(noun, "Check the connection, or keep waiting.")` as `longLabel` (nouns `jobs`, `rows`, `items`, `the image`).
- `coverageTimeoutMs = WAIT_LONG_MS` with the comment `// the longest a first frame is held: the long tier`.
- `workbench_states.tsx`: mount the jobs probe inside `WaitClockContext.Provider` with a manual clock advanced by `WAIT_SHORT_MS`, so `"loading jobs"` still reads its loading text.

- [ ] **Step 1: Write the failing tests** (each mounts inside `WaitClockContext.Provider value={clock}`):
  - `"the command attention limit is the long threshold"` (plain test beside `waitTier`'s): `assertEquals(ATTENTION_LIMIT_MS, fixture.commandAckTimeoutMs)`.
  - `"JobsView delays its loading label"`: `emptyState="Loading"`, no entries: text is `""` at 999 ms and the loading text at 1000 ms (`Loading jobs…` once the structured-errors plan has landed, `Loading jobs...` before); `aria-busy="true"` throughout.
  - `"DialogModal reports no answer at the long threshold"`: answer the dialog; no `.wb-dialog-error` at 9999 ms; present at 10000 ms.
  - `"Assistant shows a sending cue, then the no-response error"`: set up as the test at line 2729 with `phase: "idle"` and `send` returning `true`; submit; `.workbench-busy-bar` exists at 100 ms; the status row reads `Sending…` at 1000 ms; at 10000 ms the error reads `No response from the workbench. Check the connection and try again.` and the draft is restored.
- [ ] **Step 2: Run and see them fail.** `deno test -A --filter "long threshold" scripts/workbenchViewHarness.ts` fails at the dialog's 10000 ms assertion (the old timer ignores the injected clock); `--filter "delays its loading label"` and `--filter "sending cue"` fail on the immediate label and the missing cue.
- [ ] **Step 3: Implement** the changes above. The two WebGL sites get no new DOM test: `WaitStatus` is covered in Task 2 and the view only passes `loading()` through.
- [ ] **Step 4: Run and see them pass.** `deno test -A scripts/workbenchViewHarness.ts` prints `ok`; `deno task typecheck` and `deno task check:contracts` print no error; `deno task check:ui` (needs a Chromium binary; it runs `workbench_states.tsx`) prints `Chromium workbench UI parity passed`. If it reports a screenshot difference in a loading state, stop and show the image: baselines are not regenerated without review.
- [ ] **Step 5: Commit** `Render waits from shared tiers and retire ad-hoc timeouts`

### Task 5: Native: remaining waits and ad-hoc constants

**Files:**
- Modify: `core/workbench/include/rmlui_visual/jobs_view_pane.hpp`, `core/workbench/src/jobs_view_pane.cpp:142-176,227`, `core/workbench/src/dialog_overlay.cpp:146`, `modules/viewport2d/src/viewport2d_renderer.cpp:289`, `modules/viewport2d/src/viewport2d_view.cpp:371-388`
- Test: `tests/workbench_views_test.cpp`

**Interfaces:**
- Consumes: Task 1 C++ exports.
- Produces: `JobsViewPane(Rml::Element& parent, Command on_command, MonotonicMs clock = {});` (additive default).

- [ ] **Step 1: Write the failing test** `jobs_release_an_unanswered_command_at_the_long_threshold`, registered as `{"jobs command lock", ...}` after `"jobs and dialog"`. Build `JobsViewPane jobs(h.body(), [&](auto, auto, auto) { ++sent; }, [&] { return now; })` in the harness of the `"jobs and dialog"` case, publish `JobsSnapshot{"tasks", 1, {{"build", "Build", "Working", "", 0.4, true}}}` and click `.rv-job button`. Then: with `now = 9999` and `jobs.update(snapshot)` the button still has the `disabled` attribute (`"the command stays locked under 10 s"`); with `now = 10000` and another `update` it has none (`"the command unlocks at 10 s"`); a second click gives `sent == 2`.

- [ ] **Step 2: Run and see it fail.** `cmake --build build-dawn --config Release --target workbench_views_test` fails on the three-argument constructor.
- [ ] **Step 3: Implement.** `PendingCommand::at` becomes a `double` read from the injected clock and expires at `command_ack_timeout_ms`; `dialog_overlay.cpp:146` compares against `command_ack_timeout_ms`; `FirstFit::deadline` uses `wait_long_ms`; `update_tile_status()` drives a `WaitIndicator` from `renderer->loading()`, shows `Loading tiles...` only from `Short`, and calls `RequestNextUpdate(next_change_seconds())`. The dialog and the two viewport sites read time internally and have no test seam; do not add a wall-clock test for them. Native first-load labels (`Loading jobs...` in the constructor, the collection status) stay immediate: an in-process host publishes before the first presented frame, so no wait exists to indicate.
- [ ] **Step 4: Run and see it pass.** `ctest --test-dir build-dawn -C Release -R "^(workbench_views|viewport2d)$" --output-on-failure` prints `100% tests passed`.
- [ ] **Step 5: Commit** `Shared wait thresholds for command locks and tile loading`

### Task 6: Job model fields end to end

**Files:**
- Modify: `core/model/include/rmlui_visual/jobs_view.hpp:9-16`, `core/web_bridge/src/web_bridge.cpp:716-724`, `web/src/protocol/layer1Messages.ts:436-439`, `web/src/workbench/types.ts:358-368`, `tests/parity/protocol_cases.json:119`, `README.md` (the paragraph at line 3248 that introduces `JobsSnapshot`)
- Test: `tests/web_bridge_test.cpp:2082-2115`, `web/src/workbench/parityFixtures.test.ts`, `bindings/python/tests/test_python_sdk.py::test_remote_layer1_view_state`

**Interfaces:**
- Produces (C++, appended after `finished`): `std::optional<double> eta_seconds; bool indeterminate = false; bool retryable = false;`
- Produces (wire, all optional): `etaSeconds: number`, `indeterminate: boolean`, `retryable: boolean`; job command string `"retry"` (the command field is already a free string, `layer1Messages.ts:663`).
- Produces (TS `JobEntry`): `fraction?: number; indeterminate?: boolean; etaSeconds?: number; retryable?: boolean`.

Wire rules. The bridge always sends a finite, clamped `fraction` (0 when the job is indeterminate), because deployed web peers require it (`fraction: number` in a `shape`). It adds `indeterminate: true` when `job.indeterminate` or the fraction is not finite; `etaSeconds` only for a running, unfinished job whose value is finite and not negative; `retryable: true` only when set. The web validator accepts an absent `fraction` (it means indeterminate) and any JavaScript number for `etaSeconds`; views ignore a value that is not finite or is negative. `specs/protocol.json` lists message type names only, so no spec or codegen change exists to make; `uv run tools/contracts/generate.py --check` must stay clean.

- [ ] **Step 1: Replace the fixture line** with a snapshot of three entries: `build` (`fraction` 0.5, running, `etaSeconds` 42), `scan` (running, no `fraction`, `indeterminate` true), `export` (`error` "Destination is read-only", finished, `fraction` 0.25, `retryable` true); `viewId` "tasks" and `revision` 1 unchanged.
- [ ] **Step 2: Write the failing tests.**
  - Web: `"job snapshots stay compatible in both directions"`: the fixture message passes `isLayer1InboundMessage`; so does an entry with only today's nine fields; so does `etaSeconds: NaN`; `etaSeconds: "soon"` and `indeterminate: 1` are rejected.
  - C++ (`web_bridge_test.cpp`): append entries `timed` (0.25, running, `eta_seconds = 42`), `unknown` (0.7, running, `indeterminate = true`), `failed` (error set, not running, `retryable = true`, `eta_seconds = 9`), `bad` (0.5, running, `eta_seconds = NaN`). Change the existing `entries.size() == 4` to 8 and add: `entries[0]` contains none of the three new keys; `entries[1]` (NaN fraction) has `fraction == 0` and `indeterminate == true`; `entries[4].at("etaSeconds") == 42`; `entries[5]` has `fraction == 0` and `indeterminate == true`; `entries[6]` has `retryable == true` and no `etaSeconds`; `entries[7]` has no `etaSeconds`.
  - Python: after `state = client.view_state()`: `entries = state["jobs"]["tasks"]["entries"]`; `assert entries[0]["etaSeconds"] == 42`; `assert "fraction" not in entries[1] and entries[1]["indeterminate"] is True`; `assert entries[2]["retryable"] is True`.
- [ ] **Step 3: Run and see them fail.** `deno test --allow-read --allow-env src/workbench/parityFixtures.test.ts` fails with `isLayer1InboundMessage rejected JobsSnapshotMessage`; `cmake --build build-headless --config Release --target web_bridge_test` fails on `eta_seconds`. The Python assertions already pass once the fixture changes (the SDK stores the message as a dictionary, `_backend.py:835`); they pin that.
- [ ] **Step 4: Implement** the model fields, `jobs_json`, the validator and the type, and document the three fields and the `retry` command in the README paragraph. `JobsView.tsx` is the only reader of the job fraction; keep it compiling by treating an absent fraction as not finite (its rendering changes in Task 8).
- [ ] **Step 5: Run and see them pass.** The Deno command prints `ok`; `ctest --test-dir build-headless -C Release -R "^(web_bridge|parity)$" --output-on-failure` prints `100% tests passed`; `uv run pytest bindings/python/tests/test_python_sdk.py -k remote_layer1_view_state -v` prints `1 passed` (in the environment where the package is installed, README line 4049); `deno test --allow-read --allow-env src/sdk/client.test.ts` prints `ok`.
- [ ] **Step 6: Commit** `Optional ETA, indeterminate and retryable job fields`

### Task 7: ETA estimate

**Files:**
- Create: `core/model/include/rmlui_visual/job_eta.hpp`, `web/src/workbench/jobEta.ts`
- Modify: `tests/parity/response_tiers.json`
- Test: `tests/parity_test.cpp` (same case as Task 1), `web/src/workbench/parityFixtures.test.ts`

**Interfaces:**
- Produces (C++): `inline constexpr int eta_min_samples = 3;` (`// chosen: two intervals, so one burst cannot set the rate`) `inline constexpr double eta_min_window_ms = wait_short_ms;` `class JobEtaEstimator { public: void observe(double fraction, double now_ms); std::optional<double> seconds_remaining(double now_ms) const; };` `std::string eta_label(double seconds);`
- Produces (TS): `ETA_MIN_SAMPLES`, `ETA_MIN_WINDOW_MS`, `createJobEtaEstimator(): { observe(fraction: number, nowMs: number): void; secondsRemaining(nowMs: number): number | undefined }`, `etaLabel(seconds: number): string`.

- [ ] **Step 1: Add to the fixture**

```json
"etaCases": [
  { "name": "two samples: nothing", "samples": [[0, 0], [1500, 0.3]], "now": 1500, "seconds": null },
  { "name": "three samples inside one second: nothing", "samples": [[0, 0], [400, 0.1], [800, 0.2]], "now": 800, "seconds": null },
  { "name": "steady rate", "samples": [[0, 0], [1000, 0.25], [2000, 0.5]], "now": 2000, "seconds": 2 },
  { "name": "counts down between samples", "samples": [[0, 0], [1000, 0.25], [2000, 0.5]], "now": 3000, "seconds": 1 },
  { "name": "stalled past the estimate: nothing", "samples": [[0, 0], [1000, 0.25], [2000, 0.5]], "now": 4000, "seconds": null },
  { "name": "progress went backwards: restart", "samples": [[0, 0.5], [1000, 0.6], [2000, 0.2], [3000, 0.3]], "now": 3000, "seconds": null },
  { "name": "a repeated fraction is not a sample", "samples": [[0, 0], [600, 0.1], [1200, 0.1], [1800, 0.1]], "now": 1800, "seconds": null },
  { "name": "complete: nothing", "samples": [[0, 0], [1000, 0.5], [2000, 1]], "now": 2000, "seconds": null }
],
"etaLabels": [[3, "A few seconds left"], [12, "About 15 s left"], [59, "About 1 min left"], [61, "About 2 min left"], [3599, "About 1 h left"], [7201, "About 3 h left"], [-1, ""]]
```

and `"eta.minSamples": "two intervals, so one burst cannot set the rate"` under `chosen`.

- [ ] **Step 2: Write the failing tests** in both parity tests: for each case feed `samples` to a new estimator and compare `seconds_remaining(now)` with `seconds` (null means no value); compare `eta_label` with each pair; `observe(NaN, t)` changes nothing; `eta_label(NaN)` is empty.
- [ ] **Step 3: Run and see them fail** with the two commands of Task 1 Step 3 (missing `jobEta.ts`, missing `job_eta.hpp`).
- [ ] **Step 4: Implement.** Keep the first sample, the latest sample and a count. A non-finite fraction is ignored; a lower fraction restarts with that sample; an equal one is ignored; a higher one replaces the latest and counts. There is an estimate only when the count is at least 3, the latest is at least `eta_min_window_ms` after the first, and the latest fraction is below 1; it is `(1 - f_last) / rate - (now - t_last)` with `rate = (f_last - f_first) / (t_last - t_first)`, and a result at or below zero is no estimate. Label: not finite or negative gives `""`; under 5 gives `A few seconds left`; `r = ceil(s / 5) * 5` under 60 gives `About {r} s left`; `m = ceil(s / 60)` under 60 gives `About {m} min left`; otherwise `About {ceil(s / 3600)} h left`.
- [ ] **Step 5: Run and see them pass** with the two commands of Task 1 Step 5.
- [ ] **Step 6: Commit** `Job ETA estimate from the observed progress rate`

### Task 8: Jobs views: indeterminate bar, ETA text and Retry

Unknown job progress is owned by this plan alone: the connection-state plan leaves job progress untouched. The accessibility plan's Task 9 gives the progress bar an `aria-valuetext` of phase and percent; for an indeterminate job the value text is the phase alone.

**Files:**
- Modify: `web/src/workbench/views/JobsView.tsx:60-171`, `web/src/workbench/views/workbenchViews.css:514-526`, `core/workbench/src/jobs_view_pane.cpp:45-140,165-219,250-289`, `core/workbench/include/rmlui_visual/workbench_views_stylesheet.hpp:414-435`, `tests/parity/workbench_semantics.json:20-29`, `tests/workbench_semantics.hpp:161-225`, `web/scripts/workbench_semantics.tsx:135-190`
- Test: `web/src/workbench/views/workbenchViews.test.tsx`, `tests/workbench_views_test.cpp`

**Interfaces:** Consumes Tasks 1, 2, 5 (clock parameter), 6 and 7. Produces data attribute `data-indeterminate` on `.wb-job-progress`, class `indeterminate` on `.rv-job-progress`, and a second row button with command `retry`.

Behaviour, identical on both sides:
- A running job is indeterminate when `indeterminate` is set or its fraction is absent or not finite. Its bar uses the busy-bar segment, has no `aria-valuenow` (native: no `AccessibleRange`), shows no percent, and its live label is `"{label}: {detail}"`. A queued job hides the bar as today; a terminal indeterminate job hides the bar and the percent.
- A running determinate job appends an ETA to the percent text as `"{percent}% · {eta_label}"` and to the live label as `", {eta_label}"`. The seconds come from the host's `etaSeconds` when finite and not negative, otherwise from one `JobEtaEstimator` per row fed on every snapshot. With no estimate nothing is appended.
- While any job is running the view re-evaluates every `wait_short_ms` (web: one `WaitClock` timer owned by `JobsView`; native: `RequestNextUpdate(1)` and the unchanged-revision path of `update()` refreshes ETA text), so a stalled job loses its ETA.
- A failed, stopped job with `retryable` shows `Retry` before `Dismiss` (`aria-label` `"Retry {label}"`), sending command `retry` under the same lock as the other commands.

- [ ] **Step 1: Write the failing web test** `"JobsView draws unknown progress as indeterminate, shows an ETA only when it has one, and offers Retry"` with a manual clock in `WaitClockContext`:
  - entries `scan` (running, `indeterminate: true`, `fraction: 0`) and `bare` (running, no `fraction`): each `[role="progressbar"]` has no `aria-valuenow`, `.wb-job-progress[data-indeterminate]` exists, the detail text contains no `%`.
  - `timed` (0.5, running, `etaSeconds: 90`): the second detail span is `50% · About 2 min left`; with `etaSeconds: NaN` it is `50%`.
  - `slow` published at 0, 1000 and 2000 ms with fractions 0, 0.01, 0.02: `1%` after the second, `2% · About 2 min left` after the third; `clock.advance(200000)` with no snapshot gives `2%`.
  - `export` (error set, finished, `retryable: true`): button texts are `["Retry", "Dismiss"]` and clicking Retry sends `{ viewId: "tasks", jobId: "export", command: "retry" }`; without `retryable` the only button is `Dismiss`.
- [ ] **Step 2: Write the failing native test** `jobs_show_unknown_progress_eta_and_retry` (registered as `{"jobs progress, ETA and retry", ...}`) with `JobsViewPane jobs(h.body(), record, [&] { return now; })` and the same situations: `.rv-job-progress.indeterminate` without `aria-valuenow` and an empty `.rv-job-percent`; `50% · About 2 min left`; the three-sample estimate and its disappearance at `now = 202000` after `update()` with the unchanged snapshot; a `[data-command="retry"]` button whose click records `export:retry`. Add to `workbench_semantics.json` under `job`: `"indeterminate": { "phase": "Scanning", "live": "Index: Scanning" }` and `"eta": { "fraction": 0.5, "etaSeconds": 90, "phase": "Writing", "percentText": "50% · About 2 min left", "live": "Index: Writing, 50%, About 2 min left" }`, and assert both blocks in the two `jobs()` harness functions.
- [ ] **Step 3: Run and see them fail.** `deno test -A --filter "unknown progress" scripts/workbenchViewHarness.ts` fails on `aria-valuenow="0"`; `cmake --build build-dawn --config Release --target workbench_views_test` then `ctest --test-dir build-dawn -C Release -R "^workbench_views$" --output-on-failure` prints `workbench_views_test: jobs progress, ETA and retry failed: ...`.
- [ ] **Step 4: Implement** the four behaviours. Web removes the `: 0` fallback at `JobsView.tsx:79-84`. Native keeps one command button slot and adds a separate retry button so the "never turn Cancel into Dismiss" guard at line 61 is untouched.
- [ ] **Step 5: Run and see them pass.** The Deno command prints `ok`, ctest prints `100% tests passed`, and `deno task check:ui` prints `Chromium workbench UI parity passed` (it runs the web `jobs()` semantics).
- [ ] **Step 6: Commit** `Indeterminate progress, ETA and Retry in the jobs views`

### Task 9: Interaction timing recorder and dispatcher hooks

**Files:**
- Create: `core/model/include/rmlui_visual/interaction_timings.hpp`, `core/model/src/interaction_timings.cpp`, `web/src/workbench/interactionTimings.ts`, `tests/interaction_timings_test.cpp`, `web/src/workbench/interactionTimings.test.ts`
- Modify: `core/model/CMakeLists.txt` (source list), `core/model/include/rmlui_visual/actions.hpp:98,105`, `core/model/src/actions.cpp:97-107`, `tests/CMakeLists.txt` (after line 23, same three lines as `table_test`, test name `interaction_timings`), `web/src/workbench/workbenchActions.ts:38-42,219-234`

**Interfaces:**
- Produces (C++): `inline constexpr std::size_t interaction_timing_capacity = 4096;` (`// chosen: hours of commands in about 64 KiB`) `struct InteractionEvent { double ms = 0, budget_ms = 0; };` `class InteractionTimings { public: explicit InteractionTimings(MonotonicMs clock = {}, std::size_t capacity = interaction_timing_capacity); std::uint64_t command_started(); void command_finished(std::uint64_t token); void frame_presented(); void sample(double ms, double budget_ms); std::vector<InteractionEvent> events() const; std::string json() const; void clear(); };` and `void ActionRegistry::record_timings(InteractionTimings* timings);`
- Produces (TS): `INTERACTION_TIMING_CAPACITY = 4096`; `interface InteractionEvent { ms: number; budget_ms: number }`; `createInteractionTimings(options?: { now?: () => number; frame?: ((done: () => void) => void) | null; capacity?: number }): { command<T>(run: () => T): T; sample(ms: number, budgetMs: number): void; events(): InteractionEvent[]; json(): string; clear(): void }`; `interactionTimings` (the page's ring; default `frame` is `requestAnimationFrame` when it exists); `createWorkbenchActions` option `timings?`.

Semantics. A command sample has budget 400 and is written when the handler returns or throws; it stays open until the first presented frame, which rewrites it to invocation-to-frame and closes it. A later frame changes nothing. A refused command records nothing. The ring keeps the newest `capacity` samples; a frame for an evicted sample writes nothing. `json()` is a list of `{"ms":…,"budget_ms":…}` oldest first, numbers in shortest round-trip form, `[]` when empty.

- [ ] **Step 1: Write the failing tests.** Web:

```ts
Deno.test("command timing runs to the first frame and the ring stays bounded", () => {
  let now = 0;
  const frames: (() => void)[] = [];
  const t = createInteractionTimings({ now: () => now, frame: (done) => frames.push(done), capacity: 3 });
  assertEquals(t.command(() => { now = 30; return "ok"; }), "ok");
  assertEquals(t.events(), [{ ms: 30, budget_ms: 400 }]);
  now = 48; frames.shift()!();
  assertEquals(t.events(), [{ ms: 48, budget_ms: 400 }]);
  assertThrows(() => t.command(() => { now = 60; throw new Error("x"); }));
  assertEquals(t.events()[1], { ms: 12, budget_ms: 400 });
  t.sample(12.5, FRAME_BUDGET_MS); t.sample(20, FRAME_BUDGET_MS);
  assertEquals(t.events().map((e) => e.ms), [12, 12.5, 20]);
  assertEquals(JSON.parse(t.json()), t.events());
  t.clear(); assertEquals(t.json(), "[]");
});
```

C++ (`interaction_timings_test.cpp`, `run_cases` style): the same sequence through `ActionRegistry` with `actions.record_timings(&timings)`, a handler that advances `now` by 30, `now += 18; timings.frame_presented()` gives 48, a second `frame_presented()` 100 ms later leaves 48, a throwing handler still records 12, `!actions.invoke("missing")` records nothing, capacity 3 evicts the oldest, and after `clear(); sample(5, 100)` `json() == R"([{"ms":5,"budget_ms":100}])"`.

- [ ] **Step 2: Run and see them fail.** `deno test --allow-read --allow-env src/workbench/interactionTimings.test.ts` fails on the missing module; `cmake --build build-headless --config Release --target interaction_timings_test` fails on the missing header.
- [ ] **Step 3: Implement.** `ActionRegistry::invoke(id, context)` brackets `binding->invoke(context)` with a scope guard so a throw still finishes the sample. `invokeAction` wraps `binding.invoke?.(ctx)` and the listener loop in `(options.timings ?? interactionTimings).command(...)`. For a host-owned action this times dispatch to the first frame, not the host's reply; the connection plan can add reply samples through `sample(ms, COMMAND_BUDGET_MS)`.
- [ ] **Step 4: Run and see them pass.** Deno prints `ok | 1 passed`; `ctest --test-dir build-headless -C Release -R "^interaction_timings$" --output-on-failure` prints `100% tests passed`.
- [ ] **Step 5: Commit** `Bounded interaction timing ring on both command dispatchers`

### Task 10: Export Interaction Timings, frame hook and drag samples

**Files:**
- Create: `web/src/utils/downloadText.ts`
- Modify: `web/src/app/chrome/TopPanel.tsx` (beside the `local.chrome.developer` registration, lines 75-78), `web/src/modules/viewport2d/Viewport2DView.tsx:289-292`, `apps/studio/src/studio_host.hpp` (member beside `actions`), `apps/studio/src/studio.cpp` (`draw_frame` 1356-1519, a new action beside `save_image_action` 905), `README.md` (a short "Interaction timings" paragraph)
- Test: `web/src/app/chrome/ChromeDomChecks.tsx`, `apps/studio/src/checks/check_files.cpp`

**Interfaces:**
- Consumes: Task 9.
- Produces: `downloadText(name: string, text: string, type = "application/json"): void`; web action `local.developer.exportInteractionTimings`; Studio `inline constexpr auto export_timings_action = "developer.exportInteractionTimings";` beside `save_image_action` (`studio_host.hpp:55`); both titled `Export Interaction Timings`; default file name `interaction-timings.json`.

- [ ] **Step 1: Write the failing web test** `"Export Interaction Timings downloads the recorded samples"` (set up as the Developer Settings test at line 114): stub `URL.createObjectURL` to capture the `Blob` and `HTMLAnchorElement.prototype.click` to capture `download`; call `interactionTimings.clear()`, then `store.invokeAction("local.chrome.developer")`; `assert.ok(store.invokeAction("local.developer.exportInteractionTimings"))`; the captured name is `interaction-timings.json`; `JSON.parse(await blob.text())` is a non-empty array whose every element has a finite `ms >= 0` and `budget_ms === 400`. Restore both stubs in `finally`.
- [ ] **Step 2: Write the failing Studio check** in `check_files.cpp`, following the PNG check at lines 17-40: invoke `add_object_operator` and `"edit.undo"`, `draw_once(studio)`, `run_from_palette(studio, U"Export Interaction Timings")`, expect the prompt query `interaction-timings.json`, accept it, read the file, and check that it starts with `[{"ms":`, contains `"budget_ms":400` at least twice, and that `studio.timings.events().size() >= 2`. No assertion on a duration.
- [ ] **Step 3: Run and see them fail.** `deno test -A --filter "Export Interaction Timings" scripts/workbenchViewHarness.ts` fails because the action is unknown; `cmake --build build-dawn --config Release --target rmlui_visual_studio` then `ctest --test-dir build-dawn -C Release -R "^studio$" --output-on-failure` fails with the palette finding no such command (a `Skipped` result, return code 77, means the check did not run on this machine and proves nothing).
- [ ] **Step 4: Implement.** Web: register the action inside the same `showControls()` block as Developer Settings, with category `Developer` and `placements: []` (palette only); it calls `downloadText("interaction-timings.json", interactionTimings.json())`. In `draw()`, when `panningState()` is true or a wheel zoom arrived since the last draw, call `interactionTimings.sample(performance.now() - start, FRAME_BUDGET_MS)` around `paint()`. Studio: `StudioHost` owns `InteractionTimings timings` built from `options.clock` (`studio_host.hpp:138`, seconds; multiply by 1000), like `chrome(options.clock)` at `studio.cpp:1257`; `actions.record_timings(&timings)`; `timings.frame_presented()` after `gpu.end_frame()`; while a mouse button is held (`glfwGetMouseButton`), `timings.sample(frame_ms, frame_budget_ms)` for that `draw_frame`. The action asks for a path with `path_question(..., "interaction-timings.json", ".json")` and writes `timings.json()` with `save_file_atomically`, then `report_saved`.
- [ ] **Step 5: Run and see them pass**, then score one export by hand. `tools/measure.py` cannot read a bare list or a layout without items (`KeyError: 'items'`, then `ZeroDivisionError` in `rhythm`), so merge the list into a layout first, from `C:\Users\HEQ\Projects\design_rules`. Expected: a line `Feedback  <share>  <k> of <n> on time; 95% interval <lo>-<hi>`. Only that line is meaningful; the other principles describe `tidy.json`.

```bash
uv run python -c "import json,sys; d=json.load(open(sys.argv[1])); d['events']=json.load(open(sys.argv[2])); json.dump(d,open(sys.argv[3],'w'))" examples/tidy.json <path>/interaction-timings.json <scratch>/feedback-layout.json
uv run tools/measure.py <scratch>/feedback-layout.json
```

- [ ] **Step 6: Commit** `feat: Export Interaction Timings command in Studio and web`

### Task 11: Gates

- [ ] **Step 1:** From `web/`: `deno task check:tokens`, `deno task check:contracts`, `deno task typecheck`, `deno task lint`, `deno task test`, `deno task build`. Each exits 0.
- [ ] **Step 2:** `cmake --build build-headless --config Release` then `ctest --test-dir build-headless -C Release --output-on-failure`; the same for `build-dawn`. Both print `100% tests passed`, including `boundaries`, `code_style` and `design_tokens_literals`.
- [ ] **Step 3:** `uv run tools/contracts/generate.py --check` and `uv run tools/design_tokens/generate.py --check` report no drift.
- [ ] **Step 4:** Search for leftovers: `rg -n "5000|10000|10_000|seconds\((5|10)\)" web/src/workbench/views web/src/app/chrome/Assistant.tsx web/src/modules/viewport2d core/workbench/src modules/viewport2d/src` returns no wait timeout: every hit is either listed under "Files and names" or is not a duration.
