# Reversible Actions and Durable View State Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every command that discards something the user arranged runs at once and can be undone, view state survives unmount, reload and restart, and one shared inventory records how each command is made safe.

**Architecture:** Layout and chrome resets get dedicated undo commands, not the generic `edit.undo`: `UndoStack` (`core/operators/include/rmlui_visual/operators.hpp`) records document `Change`s, drives `modified()` and the save prompt, and is cleared when the document is replaced, and on web document undo runs on the host while layout is client state. Each reset captures a snapshot, runs, and posts one notification whose button is the undo command, which also stays in the palette. Web shares one `UndoOffers` object in the workbench store; native uses the existing `notify(..., action)` entry action, now also shown on the toast. View state moves out of component signals into a per-view memory in the workbench store (web, `localStorage` beside preferences) and a `studio.layout` file beside `studio.preferences` (native). `tests/parity/action_safety.json` is the per-command side table both frontends test against; the public action-descriptor types do not change.

**Tech Stack:** SolidJS + Deno tests (`Deno.test`, `assertEquals`, happy-dom harness), C++17 (RmlUi workbench, Studio `--check` harness, `tests/check.hpp` `run_cases`), nlohmann/json (already linked into Studio), CMake/CTest.

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md`, section "I8 Reversible actions and durable view state".

## Global Constraints

- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working. This plan adds no protocol field.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering. (`workbench` may not import `session`, so the store never imports `NotificationProvider`.)
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet. This plan adds no sheet rule.
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods.
- From the design rules (`C:\Users\HEQ\Projects\design_rules\README.md`): "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`."
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits.
- Rules closed: state-undo-over-confirm ("Reversible actions run immediately with undo. Confirmation is reserved for irreversible loss and names what will be lost."), state-persistence ("Filters, queries, scroll position, collapsed groups and manual layout survive theme changes and refreshes."), state-action-labels ("Buttons name their action (Discard changes), not OK or Yes."). Out of scope: node graph undo, document-level undo, connection or error wording.
- No new timing or size number. Web undo toasts use `autoClose: 6000`, which is Studio's `toast_seconds = 6` (`apps/studio/src/studio_chrome.cpp:16`); snapshots are bounded by the existing history limit of 100 (`studio_chrome.cpp:15`, `NotificationProvider.tsx:133`); the layout file reuses the 1 MiB `file_limit` of `studio_preferences.cpp`.
- Names and copy, exact. The toast button label is the undo command's title on both frontends.

| Reset | Notice | Web undo command | Native undo command |
|---|---|---|---|
| Reset Layout | `Layout reset` | `workbench.action.undoLayoutReset` "Undo Layout Reset" | `studio.ui.undo-layout-reset` "Undo Layout Reset" |
| Clear All Notifications | `Notifications cleared` | `local.notifications.restore` "Undo Clear Notifications" | `studio.ui.restore-notifications` "Undo Clear Notifications" |
| Theme override reset (all three button labels) | `Theme override cleared` | `local.theme.restoreOverride` "Undo Reset Theme Override" | none: native has no pasted theme |
| Replace user profiles | `User profiles replaced. Restore is available until you close the app` | none: web import is already a reviewed, verb-labelled confirmation | `studio.ui.restore-settings` "Restore Previous Settings" |

- **WEB** (from `web/`): `deno test --allow-read --allow-env <files>`; DOM checks: `deno test -A scripts/workbenchViewHarness.ts`. Pass is `ok | N passed | 0 failed`. A missing export fails type checking first (`TS2305 ... has no exported member`, `TS2339 Property ... does not exist`).
- **STUDIO** (repo root; needs a tree configured with `RMLUI_VISUAL_BUILD_STUDIO`, `_DAWN`, `_MODULES`, `_TESTS` ON, such as the existing `build-dawn/`): `cmake --build build-dawn --config Release --target rmlui_visual_studio` then `ctest --test-dir build-dawn -C Release -R "^studio$" --output-on-failure`. Pass is `100% tests passed, 0 tests failed out of 1`. Fail prints the first failed `check` message. `***Skipped` (exit 77, no GPU) is not a pass. An undeclared new symbol fails the build step first.

## Review Focus

1. A tab is opened or closed between Reset Layout and its undo: undo restores the arrangement, never resurrects the closed tab and never drops the new one (Task 1 Step 1, Task 3 Step 1).
2. Clear All is pressed twice before undoing: the first batch is still restored (Task 2 Step 1, Task 3 Step 1).
3. Do Not Disturb is on, so no toast appears: the undo stays reachable from the notification entry and the palette (Task 1 Step 1, Task 3 Step 1).
4. Stored state is corrupt, refused by the browser, or names a tab that no longer exists: defaults are used, nothing throws, and native says so (Task 6 Step 1, Task 8 Steps 1 and 4).
5. Stored view state belongs to another document or scope: it is ignored, not applied to the wrong tree (Task 6 Step 1).

---

### Task 1: Web undo offers and undoable Reset Layout

**Files:**
- Create: `web/src/workbench/undoOffers.ts`, `web/src/workbench/undoOffers.test.ts`
- Modify: `web/src/workbench/editorGroups.ts` (after `resetEditorGroups`, line 666), `web/src/workbench/editorController.ts` (returned object, near `resetEditorLayout`, line 512), `web/src/workbench/workbenchStore.ts:327-334` and `:873`, `web/src/app/chrome/NotificationContainer.tsx:152`
- Test: `web/src/workbench/editorGroups.test.ts`, `web/src/workbench/workbenchStore.test.ts`, `web/src/app/chrome/ChromeDomChecks.tsx`

**Interfaces:**
- Produces (spread into the store's returned API; Tasks 2 and 9 use them):

```ts
export interface UndoOffer { id: string; title: string; message: string; serial: number } // id is the undo command's id
export interface UndoOffers {
  offerUndo(id: string, title: string, message: string, restore: () => void): void; // replaces a pending offer with the same id
  takeUndo(id: string): boolean;            // runs restore once and clears it; false when nothing is pending
  withdrawUndo(id: string): void;
  canUndo(id: string): boolean;             // reactive
  pendingUndos(): readonly UndoOffer[];     // reactive, in offer order; serial counts offers from 1
}
export function createUndoOffers(reactive: { createSignal: typeof createSignal }): UndoOffers;
// editorGroups.ts
export function restoreEditorArrangement(current: EditorGroupsState, saved: EditorGroupsState): EditorGroupsState;
// editorController.ts, added to the returned object
editorModel: () => EditorGroupsState;
restoreEditorArrangement: (saved: EditorGroupsState) => void; // change((state) => restoreEditorArrangement(state, saved))
```

- [ ] **Step 1: Write the failing tests.** `undoOffers.test.ts`, "an undo offer runs once, a newer offer replaces it, and withdrawal drops it" (inside `createRoot`): offer id `a` twice with different callbacks; assert `pendingUndos()` is one entry with `serial === 2`, `[takeUndo("a"), takeUndo("a"), canUndo("a")]` is `[true, false, false]` and only the second callback ran; offer `b`, `withdrawUndo("b")`, assert `canUndo("b") === false` and `pendingUndos().length === 0`.

`editorGroups.test.ts`, "undoing a group reset restores the split and keeps tabs opened or closed since". Build `split` with this file's helpers: left group (active) `[A, B]`, right group `[C]`, right locked. `merged = resetEditorGroups(split)`; close `B` and open `D` in `merged` to get `later`; close `C` in `merged` to get `withoutC`. With `restored = restoreEditorArrangement(later, split)`, assert the groups' tab ids are `[["A", "D"], ["C"]]`, the right group is still locked, `restored.activeGroupId === split.activeGroupId`, and `restoreEditorArrangement(withoutC, split)` has one group (an emptied group collapses).

`workbenchStore.test.ts`, "Reset Layout runs at once, offers Undo Layout Reset, and undo restores docks and editor groups". Arrange as the test at line 436 does (move a view, split the editor), then:

```ts
const before = workbench.serializeLayout(), groups = workbench.editorLeaves().length;
workbench.invokeAction("workbench.action.resetLayout");
assertEquals(workbench.pendingUndos().map((o) => [o.id, o.title, o.message]),
  [["workbench.action.undoLayoutReset", "Undo Layout Reset", "Layout reset"]]);
workbench.invokeAction("workbench.action.undoLayoutReset");
assertEquals([workbench.serializeLayout(), workbench.editorLeaves().length], [before, groups]);
assertEquals(workbench.canUndo("workbench.action.undoLayoutReset"), false);
workbench.invokeAction("workbench.action.resetLayout");
workbench.invokeAction("workbench.action.resetLayout"); // already default: no second offer, the first stays
assertEquals(workbench.pendingUndos().map((o) => o.serial), [2]);
```

Add to the test at line 398 ("reset restores the host layout..."): after a reset, applying a new host layout makes `canUndo("workbench.action.undoLayoutReset")` false.

`ChromeDomChecks.tsx`, "A pending undo becomes a notification whose button runs it, also in Do Not Disturb", mounted as the test at line 1399: set `doNotDisturb`, call `workbench.offerUndo("x", "Undo X", "X done", () => ran++)`; assert `store.history` holds one entry with `id === "undo:x"`, `title === "X done"`, `action.label === "Undo X"`; call `action.onClick()`; assert `ran === 1` and `store.history.length === 0`.

- [ ] **Step 2: Run and see them fail.** WEB `src/workbench/undoOffers.test.ts src/workbench/editorGroups.test.ts src/workbench/workbenchStore.test.ts`, then the DOM harness. Expected: `TS2305`/`TS2339` for `createUndoOffers`, `restoreEditorArrangement`, `pendingUndos`.
- [ ] **Step 3: Implement.** `restoreEditorArrangement`: keep `saved`'s split tree, sizes, locks and active group; each saved leaf keeps, in saved order, only tabs that still exist in `current` (taking the tab object from `current`); tabs in `current` that `saved` does not hold are appended to the saved active leaf; a leaf left empty collapses. `resetLayout()`: take `{ layout: serializeLayout(), editors: editors.editorModel() }` first, run as today, and when either changed call `offerUndo("workbench.action.undoLayoutReset", "Undo Layout Reset", "Layout reset", restore)`, where `restore` calls `restoreLayout(saved.layout)` and `editors.restoreEditorArrangement(saved.editors)`. Register the undo command with `workbenchAction` beside line 873, enabled while `canUndo`. Withdraw the offer where a host layout replaces `hostLayout`. In `NotificationContainer`, one `createEffect` over `workbench.pendingUndos()`: a new `serial` shows `{ id: "undo:" + offer.id, title: offer.message, message: "", color: "blue", withCloseButton: true, loading: false, autoClose: 6000, action: { label: offer.title, onClick: () => workbench.takeUndo(offer.id) } }`; an id that left the pending list is hidden with `store.hide`.
- [ ] **Step 4: Run and see them pass** (same commands; `ok`, 0 failed)
- [ ] **Step 5: Commit** (only if asked): `git add` the eight files above; `git commit -m "Make Reset Layout undoable on web"`

### Task 2: Web Clear All Notifications and theme reset offer undo

**Files:**
- Create: `web/src/workbench/themeOverrideUndo.ts`, `web/src/workbench/themeOverrideUndo.test.ts`
- Modify: `web/src/session/stores/NotificationProvider.tsx:274-282` and its context type, `web/src/session/viewerMutable.ts` (store type), `web/src/app/chrome/NotificationContainer.tsx:159-173`, `web/src/theme/types.ts:77`, `web/src/theme/ThemeProvider.tsx:418-423`, `web/src/app/chrome/ThemeBrowserDialog.tsx:195`, `web/src/workbench/WorkbenchSettings.tsx:105,143` and its action registrations
- Test: `web/src/session/stores/NotificationProvider.test.tsx`, `web/src/app/chrome/ChromeDomChecks.tsx`

**Interfaces:**
- Consumes: `UndoOffers` (Task 1).
- Produces:

```ts
// NotificationContextValue and the imperative store
clear(): Notification[];                           // was void; returns the entries it removed
restore(entries: readonly Notification[]): void;   // history only: no toast, no timer, onClose never fires again
// ThemeContextValue (additive)
restoreAppearance(value: AppearancePreferences): void; // commitAppearancePreferences(value)
// themeOverrideUndo.ts
export const restoreThemeOverrideId = "local.theme.restoreOverride";
type ThemeReset = Pick<ThemeContextValue, "retainedAppearance" | "resetAppearanceOverrides" | "restoreAppearance">;
export function resetThemeOverride(theme: ThemeReset, offers: Pick<UndoOffers, "offerUndo">): void;
```

- [ ] **Step 1: Write the failing tests.** `NotificationProvider.test.tsx`, "clear returns what it removed; restore puts it back in order without a toast or a second onClose": show `a` (with a counting `onClose`) and `b`; `const removed = store.clear()`; show `c`; `store.restore(removed)`. Assert `removed.map(id)` is `["a","b"]`, the counter is 1, `history.map(id)` is `["a","b","c"]`, `notifications.map(id)` is `["c"]`, and a further `clear()` leaves the counter at 1.

`ChromeDomChecks.tsx`, "Clear All Notifications offers its undo and two clears keep both batches": show `one`; invoke `local.notifications.clear`; assert `history.map(id)` is `["undo:local.notifications.restore"]` and the clear command is disabled; show `two`; clear again; invoke `local.notifications.restore`; assert `history.map(title)` is `["one","two"]` and `canUndo("local.notifications.restore")` is false.

`themeOverrideUndo.test.ts`, "resetting a pasted theme offers an undo that restores it; nothing saved offers nothing": with a fake theme holding `{ mode: null, vscodeThemeJson: '{"name":"Pasted"}' }`, `resetThemeOverride(theme, offers)` leaves `vscodeThemeJson === null`; `pendingUndos()` is `[{ id: "local.theme.restoreOverride", title: "Undo Reset Theme Override", message: "Theme override cleared", serial: 1 }]`; `takeUndo` restores the JSON; a second call on `{ mode: null, vscodeThemeJson: null }` leaves `pendingUndos()` empty.

- [ ] **Step 2: Run and see them fail** (WEB on the two unit files, then the DOM harness; `TS2339` for `restore`, `TS2305` for `resetThemeOverride`)
- [ ] **Step 3: Implement.** Clear All in `NotificationContainer`: `pending = [...pending, ...store.clear().filter((entry) => entry.id !== "undo:local.notifications.restore")].slice(-100)`, then `offerUndo("local.notifications.restore", "Undo Clear Notifications", "Notifications cleared", () => { store.restore(pending); pending = []; })`. Clear All is enabled only while history holds an entry other than that notice. `restore` inserts before entries that arrived since and drops the oldest beyond `historyLimit`. `resetThemeOverride` reads `retainedAppearance()` before resetting and offers only when `mode` or `vscodeThemeJson` was non-null. Replace the three `theme.resetAppearanceOverrides()` call sites with `resetThemeOverride(theme, store)`. Register both undo commands with `registerLocalAction`, enabled while `canUndo`: the notification one in `NotificationContainer`, the theme one in `WorkbenchSettings` (always mounted, `StudioApp.tsx:482`). Add `restoreAppearance` to every fake that `deno task typecheck` reports.
- [ ] **Step 4: Run and see them pass**; then `deno task typecheck`
- [ ] **Step 5: Commit** (only if asked): the files above; `"Offer undo for Clear All Notifications and theme reset on web"`

### Task 3: Native toast action, undoable Reset Layout and Clear All

**Files:**
- Modify: `apps/studio/src/studio_host.hpp` (ids), `apps/studio/src/studio_layout.hpp`, `apps/studio/src/studio_layout.cpp:86-99,187`, `apps/studio/src/studio_chrome.hpp`, `apps/studio/src/studio_chrome.cpp:279-318,397-406`
- Test: `apps/studio/src/checks/check_layout.cpp:403-416`, `apps/studio/src/checks/check_chrome.cpp:140-143`

**Interfaces:**
- Produces:

```cpp
inline constexpr auto undo_layout_reset_action = "studio.ui.undo-layout-reset";
inline constexpr auto restore_notifications_action = "studio.ui.restore-notifications";
struct StudioLayoutSnapshot {
    std::string layout, quick_input;   // layout is ViewLayout::serialize()
    Grid editor_sizes;
    bool maximized, toolbar_visible, agent_available, centered_layout, status_bar_visible, compact_rail;
};
// StudioLayout gains:  std::optional<StudioLayoutSnapshot> undo_reset;
// StudioChrome gains:  std::deque<StudioNotification> cleared;
```

- [ ] **Step 1: Write the failing checks.** `check_layout.cpp`: capture `const auto arranged = studio.layout.serialize();` before `answer(studio, U"Reset Layout")` (line 403). After the existing check at line 416:

```cpp
check(studio.chrome.latest() && studio.chrome.latest()->message == "Layout reset" &&
    studio.chrome.latest()->action == undo_layout_reset_action && studio.actions.status(undo_layout_reset_action).enabled,
    "Reset Layout: no undo was offered");
check(studio.actions.invoke(undo_layout_reset_action) && studio.layout.serialize() == arranged &&
    !studio.preferences.values().status_bar_visible && !studio.actions.status(undo_layout_reset_action).enabled &&
    studio.document.revision() == revision && studio.undo.state() == undo,
    "Reset Layout: undo did not restore the arrangement or touched the document");
```

Repeat once with Do Not Disturb set and one editor tab closed between the reset and the undo: `!studio.chrome.toast` while the command is enabled, the docks come back (`serialize() == arranged`) and the closed tab stays closed. Then invoke Reset Layout again so the checks after line 416 see the state they expect.

`check_chrome.cpp`, replacing lines 140-143 (an alert is active here, from `fail_open()`):

```cpp
const auto listed = studio.chrome.notifications.size();
choose(studio, clear_notifications_action);
check(!studio.alert.empty(), "Notifications: Clear All dismissed the active alert");
check(studio.chrome.notifications.size() == 1 && studio.chrome.latest()->action == restore_notifications_action &&
    studio.chrome.cleared.size() == listed && !studio.actions.status(clear_notifications_action).enabled,
    "Notifications: Clear All did not leave exactly its undo notice");
studio.notify_message("later");
studio.actions.invoke(clear_notifications_action);
check(studio.chrome.cleared.size() == listed + 1, "Notifications: a second Clear All dropped the first batch");
check(studio.actions.invoke(restore_notifications_action) && studio.chrome.notifications.size() == listed + 1 &&
    studio.chrome.cleared.empty() && !studio.actions.status(restore_notifications_action).enabled,
    "Notifications: undo did not restore the cleared entries");
```

End the block with the alert and the entries cleared, so the lines after it run unchanged.

- [ ] **Step 2: Run STUDIO and see the build fail** on `undo_layout_reset_action` and `cleared`
- [ ] **Step 3: Implement.** `notify()`: when `action` is a registered id, the toast's actions are `{action, <that action's registered title>}` followed by `{notification_item, "Show Notifications"}`. `place_notifications()`: run whichever of the toast's own action ids the overlay event names, and treat that button's control as focused for the pause. `reset_layout()`: take the snapshot after `exit_studio_zen`, run as today, and when anything changed store it in `ui.undo_reset` and call `studio.notify_message("Layout reset", false, undo_layout_reset_action)`. The undo action (enabled while `ui.undo_reset`) restores `layout`, `agent_view` availability, maximized, `toolbar_visible` and the four preferences, calls `restore_editor_sizes` and ignores its refusal (the groups changed since), then clears the slot. Clear All: move every entry except the one whose `action` is `restore_notifications_action` to the front of `chrome.cleared`, trim to `history_limit`, leave `studio.alert` alone, post `Notifications cleared` with `restore_notifications_action`; it is enabled only while another entry exists. The restore action appends `cleared` behind the newer entries, removes the undo notice, trims to `history_limit`, shows no toast.
- [ ] **Step 4: Run STUDIO and see it pass**
- [ ] **Step 5: Commit** (only if asked): the seven files above; `"Make Reset Layout and Clear All Notifications undoable in Studio"`

### Task 4: Native "Replace user profiles" runs at once and offers Restore

**Files:**
- Modify: `core/workbench/src/preferences_editor.cpp:69-72,116-127,143-145`, `core/workbench/include/rmlui_visual/preferences_editor.hpp:54` (private `confirming_` only), `apps/studio/src/studio_host.hpp`, `apps/studio/src/studio_preference_actions.cpp` (`dispatch_preferences`, `register_preference_actions`)
- Test: `apps/studio/src/checks/check_preferences.cpp:103-107`

**Interfaces:**
- Consumes: the toast action from Task 3.
- Produces: `inline constexpr auto restore_settings_action = "studio.ui.restore-settings";` titled "Restore Previous Settings", enabled while `PreferenceFiles::can_restore()`.

- [ ] **Step 1: Write the failing check.** Replace lines 103-107 with:

```cpp
answer(studio, U"Import Settings");
answer(studio, path.u32string().c_str());
check(studio.preferences.profile() == "Default" && studio.workbench.quick_pick_bounds(":confirm").height == 0,
    "Transfer: import waited for a confirmation");
check(studio.chrome.latest() && studio.chrome.latest()->action == restore_settings_action &&
    studio.chrome.latest()->message == "User profiles replaced. Restore is available until you close the app",
    "Transfer: no Restore was offered after replacing profiles");
check(studio.actions.invoke(restore_settings_action) && studio.preferences.profile() == "Keyboard",
    "Transfer: Restore did not bring back the replaced profiles");
```

- [ ] **Step 2: Run STUDIO and see the build fail** on `restore_settings_action`
- [ ] **Step 3: Implement.** In `PreferencesEditor`, `:continue` performs the pending Import or Connect at once and `:restore` performs Restore at once; delete the confirm page (lines 69-72), the `:confirm` branch and `confirming_`; no public signature changes. In `dispatch_preferences`, compare `write_portable_preferences(profiles_)` before and after `manage()`; when it changed, the command was Import, Connect or Sync and `files_.can_restore()`, call `studio.notify_message(<notice from the table>, false, restore_settings_action)`. The new action runs `manage(PreferenceCommand::Restore)` followed by the same `configure_profiles` refresh the callback already does.
- [ ] **Step 4: Run STUDIO and see it pass**; `ctest --test-dir build-dawn -C Release -R "^settings$"` still passes
- [ ] **Step 5: Commit** (only if asked): the five files above; `"Replace user profiles at once and offer Restore"`

### Task 5: One phrase for each kind of discard prompt

Two prompts exist and each keeps one wording on both frontends. A two-choice confirmation that only discards says `Discard Changes`. The three-choice save prompt keeps the platform's `Save` / `Don't Save` / `Cancel` (rule state-platform-conventions; it is also what VS Code shows), so `ask_unsaved` and the six Studio checks that choose `Don't Save` do not change. The one outlier today is the bridge's New Document question, which says `Discard`.

**Files:**
- Create: `tests/parity/action_safety.json` with `{"labels": {"discardChanges": "Discard Changes", "dontSave": "Don't Save"}, "web": [], "native": []}`
- Modify: `apps/studio/src/studio_host.hpp`, `apps/studio/src/studio.cpp:800`, `apps/studio/src/studio_web_bridge.cpp:305`, `apps/studio/CMakeLists.txt:32-33`, `web/src/workbench/editorController.ts:427`, `web/scripts/verifyStudioBridgeE2E.ts:248`
- Test: `web/src/workbench/parityFixtures.test.ts`, `apps/studio/src/checks/check_harness.{hpp,cpp}`, `apps/studio/src/checks/check_files.cpp:109`

**Interfaces:**
- Produces: `inline constexpr auto discard_changes_label = "Discard Changes";` and `inline constexpr auto dont_save_label = "Don't Save";` (`studio_host.hpp`); `export const discardChangesLabel = "Discard Changes";` (`editorController.ts`); compile definition `RMLUI_VISUAL_PARITY_DIR="${PROJECT_SOURCE_DIR}/tests/parity"` on `rmlui_visual_studio`; `nlohmann::json studio_check::action_safety();` in the check harness (reads `action_safety.json` once; Task 9 reuses it).

- [ ] **Step 1: Write the failing tests.** Web: `Deno.test("the Close Tab prompt uses the shared discard label", () => assertEquals(discardChangesLabel, readFixture("action_safety.json").labels.discardChanges));`. Native: at the start of `check_exit` (`check_files.cpp:109`) add `check(action_safety().at("labels").at("discardChanges") == discard_changes_label && action_safety().at("labels").at("dontSave") == dont_save_label, "Labels: a discard label differs from the parity fixture");`. The bridge's label is pinned by the existing end-to-end assertion at `web/scripts/verifyStudioBridgeE2E.ts:248`, updated in Step 3.
- [ ] **Step 2: Run and see them fail** (WEB `src/workbench/parityFixtures.test.ts`: `TS2305`; STUDIO: `discard_changes_label` undeclared)
- [ ] **Step 3: Implement.** The bridge's New Document question uses `{"discard", discard_changes_label, false, true}`; `ask_unsaved` reads `translated(studio, dont_save_label)` in place of its literal, with no change in what is shown; the web prompt uses `discardChangesLabel`; `verifyStudioBridgeE2E.ts:248` expects `"Discard Changes"`. The `"OK"`/`"Cancel"` fallbacks in `DialogModal.tsx:38-47` and `dialog_overlay.cpp:88-92` stay for hosts that declare no actions; the test-local dialogs in `tests/web_bridge_test.cpp:1929` and `tests/workbench_views_test.cpp:371` are not product copy and stay.
- [ ] **Step 4: Run both and see them pass.** `grep -rn '"Discard"' apps core web/src web/scripts` prints no product dialog label, and `grep -rn "Don't Save" apps/studio/src/studio.cpp` prints only comments.
- [ ] **Step 5: Commit** (only if asked): the files above; `"Use one label for each kind of discard prompt"`

### Task 6: Web view memory for filter, expansion and scroll

**Files:**
- Create: `web/src/workbench/viewMemory.ts`, `web/src/workbench/viewMemory.test.ts`
- Modify: `web/src/workbench/workbenchStore.ts` (compose, expose `viewMemory`), `web/src/workbench/WorkbenchSettings.tsx:427`, `web/src/modules/scene/CollectionView.tsx:149-164,444-451,590-604,1009-1020`, `web/src/app/renderWorkbenchView.tsx:382-402`
- Test: `web/src/workbench/views/workbenchViews.test.tsx`

**Interfaces:**
- Produces:

```ts
export interface CollectionMemory {
  scope: string; query: string; expansion: Readonly<Record<string, boolean>>; gallerySplit?: number; scrollTop: number;
}
export interface ViewMemory {
  read<T>(viewId: string): T | undefined;        // reactive per view id
  write<T>(viewId: string, value: T | undefined): void;
  flush(): void;                                 // write the current scope now
  watch(win: Window): () => void;                // flush on pagehide and when visibilitychange reports hidden
}
export const viewMemoryKey = (scope: string) => `rmlui_visual.view-state.v1:${encodeURIComponent(scope)}`;
type MemoryOptions = { scope: () => string | undefined; storage?: Pick<Storage, "getItem" | "setItem"> }; // no scope: ""
export function createViewMemory(options: MemoryOptions, reactive: { createSignal: typeof createSignal }): ViewMemory;
// CollectionProps (additive, optional)
memory?: { read(): CollectionMemory | undefined; write(next: CollectionMemory): void };
```

- [ ] **Step 1: Write the failing tests.** `viewMemory.test.ts` with a `Map`-backed fake `Storage`: "view memory survives a new store for the same workspace scope" (`write("outliner", m)`, `flush()`, a second `createViewMemory` on the same storage reads `m`); "memory is kept per workspace scope" (scope `"b"` reads `undefined`; setting the scope signal back to `"a"` reads `m`); "corrupt, missing or refused storage reads as empty and never throws" (stored value `"{"`; `getItem` throwing a `SecurityError`; `setItem` throwing a `QuotaExceededError` in `flush()`: every `read` returns `undefined` or the in-memory value, and no call throws).

`workbenchViews.test.tsx`, beside the test at line 3288, "CollectionView keeps its filter, expansion and scroll across unmount when given a memory": mount with `memory` closing over a local variable and a tree with a collapsed `root`; type `chi` in the filter, expand `root`, set the list's `scrollTop = 40` and dispatch `scroll`; `cleanup()`; mount again with the same `memory`. Assert `input.value === "chi"`, the `root` row has `aria-expanded="true"`, and the list's `scrollTop === 40`. Second test, "a memory saved for another scope is ignored": memory `{ scope: "first", query: "chi", expansion: {}, scrollTop: 0 }`, collection `scope: "second"`; assert `input.value === ""`.

- [ ] **Step 2: Run and see them fail** (WEB `src/workbench/viewMemory.test.ts`, then the DOM harness; `TS2305`, and `TS2322` on the `memory` prop)
- [ ] **Step 3: Implement.** The store builds `createViewMemory` with `scope: preferences.workspaceScope` and resolves storage as `workbenchPreferences.ts:284` does (`options.storage ?? globalThis.localStorage`); a scope change flushes the old scope and loads the new one. The key is separate from the preferences key so these writes never raise the preferences' `saving`, conflict or `beforeunload` prompts. Storage errors are caught the way `editorWindowsState.ts:104-131` does. `WorkbenchSettings` adds `onCleanup(store.viewMemory.watch(document.defaultView!))` beside `watchStorage`. In `CollectionView`, with `memory` present, `query`, `expansion` and `gallerySplit` read `memory.read()` when its `scope` equals `collection.scope ?? collection.id` and otherwise their defaults, and their setters write the whole record; `localSelection` and `focused` stay component signals; without `memory` all five signals behave as today. The reset effect (590-604) keeps clearing selection and focus and keeps the `!snapshot.gallery` rule. The scroll container writes `scrollTop` on `scroll` and applies it once the rows are ready. `renderWorkbenchView` passes `memory` built from `store.viewMemory` and the view `id`.
- [ ] **Step 4: Run and see them pass**; `deno task check:contracts` stays green
- [ ] **Step 5: Commit** (only if asked): the seven files above; `"Keep collection filter, expansion and scroll in the workbench store"`

### Task 7: Timeline keeps a manual pan and zoom across range and rate changes

**Files:**
- Modify: `web/src/modules/timeline/animationAxis.ts` (after `zoomFrames`), `web/src/modules/timeline/AnimationTracks.tsx:359-363`
- Test: `web/src/modules/timeline/animationGeometry.test.ts`

**Interfaces:**
- Produces: `export function remapFrames(view: FrameView, from: FrameGrid, to: FrameGrid, width: number): FrameView;`

- [ ] **Step 1: Write the failing test** (`frame` and `grid` are the file's constants: 24 fps, frames 1 to 251):

```ts
Deno.test("a manual view keeps its time and time per dp across grid changes, then clamps into the range", () => {
  const view = { first: 49, scale: 8 };
  assertEquals(remapFrames(view, grid, grid, 400), view);
  assertEquals(remapFrames(view, grid, frameGrid(frame, 250 * frame, 48, 1), 400), { first: 98, scale: 4 });
  assertEquals(remapFrames({ first: 201, scale: 8 }, grid, frameGrid(frame, 100 * frame, 24, 1), 400), { first: 51, scale: 8 });
  assertEquals(remapFrames({ first: 1, scale: 8 }, grid, frameGrid(101 * frame, 150 * frame, 24, 1), 400), { first: 101, scale: 8 });
  assertEquals(remapFrames({ first: -10, scale: 1 }, grid, grid, 400), { first: -10, scale: 1 }); // wider than the range
  const empty = frameGrid(frame, 0, 24, 1);
  assertEquals(remapFrames(view, grid, empty, 400), fitFrames(empty, 400));
});
```

- [ ] **Step 2: Run and see it fail** (WEB `src/modules/timeline/animationGeometry.test.ts`; `TS2305`)
- [ ] **Step 3: Implement**

```ts
const scale = clampNumber(view.scale * to.flicks / from.flicks, 1e-6, 1e6);
const lo = to.start / to.flicks, hi = to.end / to.flicks, span = width / scale;
const first = clampNumber(view.first * from.flicks / to.flicks, Math.min(lo, hi - span), Math.max(lo, hi - span));
```

Return `fitFrames(to, width)` when any input is not finite, `width <= 0` or `hi <= lo`. In `AnimationTracks`, split the effect at 359-363: on `sequence` change keep today's reset (`cancel()`, `rows.scrollTop = 0`, `setView(undefined)`); on `grid` change (deferred, with the previous grid) call `cancel()` and `setView((view) => view && remapFrames(view, previous, next, size().width / size().zoom))`, leaving `rows.scrollTop` alone. A view that was never panned stays `undefined` and keeps fitting.

- [ ] **Step 4: Run and see it pass**; then the DOM harness, which mounts the timeline
- [ ] **Step 5: Commit** (only if asked): the three files; `"Keep timeline pan and zoom across range and rate changes"`

### Task 8: Native layout and open tabs survive a restart

**Files:**
- Modify: `core/workbench/include/rmlui_visual/widget_manager.hpp` (public section, after `restore_editor_sizes`, line 341), `core/workbench/src/editor_controller.cpp`
- Create: `apps/studio/src/studio_layout_file.hpp`, `apps/studio/src/studio_layout_file.cpp`
- Modify: `apps/studio/CMakeLists.txt` (source list), `apps/studio/src/studio.cpp` (constructor after line 1334; `shut_down`, line 300)
- Test: `tests/editor_views_test.cpp`, `apps/studio/src/checks/check_layout.cpp`

**Interfaces:**
- Produces:

```cpp
// widget_manager.hpp (additive)
struct EditorArrangement {
    struct Group { std::vector<std::string> tabs; std::string selected; bool locked = false; };
    std::vector<Group> groups;
    std::vector<std::string> pins;
    std::size_t focused = 0; bool maximized = false; std::string grid;   // grid is Grid::serialize()
};
EditorArrangement editor_arrangement() const;
// False, and nothing changes, when the grid does not parse or no saved tab is still a registered editor view
bool restore_editor_arrangement(const EditorArrangement& saved);
// studio_layout_file.hpp
struct StudioLayoutFile { std::string layout; EditorArrangement editors; bool toolbar_visible = true; };
std::string write_studio_layout(const StudioLayoutFile& file);
std::optional<StudioLayoutFile> parse_studio_layout(std::string_view bytes);
enum class LayoutRestore { Restored, Missing, Corrupt };
LayoutRestore restore_studio_layout(Studio& studio, const std::filesystem::path& file);
bool save_studio_layout(Studio& studio, const std::filesystem::path& file);
```

- [ ] **Step 1: Write the failing controller case** in `editor_views_test.cpp`, `"a_saved_arrangement_restores_groups_and_drops_unregistered_tabs"`: register and open `A`, `B`, `C` as the neighbouring cases do, `split_editor("C", SplitDirection::Right)`, `pin_editor("A", true)`, `saved = editor_arrangement()`. Check `saved.groups[0].tabs == {"A","B"}`, `saved.groups[1].tabs == {"C"}`, `saved.pins == {"A"}`. Close `C` (the split collapses); check `restore_editor_arrangement(saved)` is true, `holds(editors(), 1, "C")`, `editors().pinned("A")`, `editors().focused() == saved.focused`. Set `saved.groups[1]` to the single tab `"gone"`; check restore is true, `!editors().visible(1)`, `holds(editors(), 0, "B")`. Set `saved.grid = "not a grid"`; check restore is false and `editor_arrangement().grid` is unchanged.
- [ ] **Step 2: Run and see it fail to build:** `cmake --build build-dawn --config Release --target editor_views_test` (`editor_arrangement` is not a member)
- [ ] **Step 3: Implement the controller pair.** Restore drops tabs that are not registered `ViewArea::Editor` views or are detached, removes the grid leaf of each group left empty, moves focus to the first remaining leaf when its group went, and hands the result to `EditorGroups::restore_grid`, which verifies before it changes anything. Views that leave the groups get `on_visibility_changed(false)` and no `on_close`; the closed-editor history is cleared. Run `ctest --test-dir build-dawn -C Release -R "^editor_views$" --output-on-failure`; pass prints `editor_views_test.cpp: N cases passed`.
- [ ] **Step 4: Write the failing Studio check** `check_layout_file(Studio& studio)`, called at the end of `check_layout`:

```cpp
TemporaryDirectory dir(studio);
const auto file = dir.path / "studio.layout";
const auto defaults = studio.layout.serialize();
check(restore_studio_layout(studio, file) == LayoutRestore::Missing, "Layout file: a missing file was not reported");
// hide the Panel and split the viewport editor to the right, then:
const auto layout = studio.layout.serialize(), grid = studio.controller.editor_arrangement().grid;
check(save_studio_layout(studio, file), "Layout file: the layout was not written");
studio.actions.invoke("studio.ui.reset-layout"); // and join the editor groups again
check(restore_studio_layout(studio, file) == LayoutRestore::Restored && studio.layout.serialize() == layout &&
    studio.controller.editor_arrangement().grid == grid, "Layout file: the saved layout and tabs did not come back");
// overwrite the file with "studio-layout-v1\nlayout \"broken", then:
check(restore_studio_layout(studio, file) == LayoutRestore::Corrupt && studio.layout.serialize() == defaults,
    "Layout file: a corrupt file did not fall back to the default layout");
```

Run STUDIO; the build fails on `restore_studio_layout`.

- [ ] **Step 5: Implement the file.** Text, `std::quoted` strings like `studio.preferences`, written with `save_file_atomically`, refused over the 1 MiB `file_limit`. Lines, in order: `studio-layout-v1`; `layout "<ViewLayout::serialize()>"`; `toolbar <0|1>`; `editors <focused> <maximized 0|1> "<grid>" <group count>`; then per group `group <locked 0|1> "<selected>" <tab count>` followed on the same line by `"<tab id>" <pinned 0|1>` per tab. It is a sibling file, not a new line kind in `studio.preferences`, because `StudioPreferences::read()` (line 188) rejects unknown line kinds and an older Studio would then call the whole preferences file corrupt. `restore_studio_layout`: no file is `Missing`; an unreadable or unparsable file or a refused `ViewLayout::restore` is `Corrupt` and re-applies `layout_ui.defaults`; a refused editor arrangement keeps the default editors and is still `Restored`. The constructor calls it only when preferences are loaded and `preferences.user_folder()` is not empty, with `user_folder() / "studio.layout"`, after the modules registered their views. `Corrupt` posts `notify_message("Saved layout could not be read. Using the default layout: " + file.u8string(), true)`; `Missing` posts `notify_message("No saved layout. Using the default layout")` unless `studio.preferences` is also absent (a first run). `shut_down` calls `save_studio_layout` first, under the same condition, while the controller still holds the tabs.

- [ ] **Step 6: Run STUDIO and see it pass**; `cmake -DROOT="$PWD" -P cmake/CheckBoundaries.cmake` prints no error
- [ ] **Step 7: Commit** (only if asked): the eight files above; `"Persist Studio layout and open tabs beside the preferences"`

### Task 9: Action-safety inventory and its two enumeration tests

**Files:**
- Modify: `tests/parity/action_safety.json` (fill `web` and `native`)
- Create: `apps/studio/src/checks/check_actions.cpp`
- Modify: `apps/studio/CMakeLists.txt` (source list), `apps/studio/src/checks/check_harness.hpp` (declare `void check_action_safety(Studio& studio);`), `apps/studio/src/studio_check.cpp:742`
- Test: `web/src/workbench/parityFixtures.test.ts`

**Interfaces:**
- Consumes: every command id added by Tasks 1-4; `studio_check::action_safety()` and `RMLUI_VISUAL_PARITY_DIR` (Task 5).
- Produces: rows `{ "id": string, "safety": "undoable" | "confirmed" | "harmless", "note": string }` in the `web` and `native` arrays. An `id` ending in `*` covers a family built from a prefix (`local.gizmo.*`). The rules' `tools\measure.py` can score Forgiveness from this file as (undoable + confirmed + harmless) / registered; it is not built here.

- [ ] **Step 1: Write the failing tests.** Web, in `parityFixtures.test.ts`: "every registered workbench command has an action-safety row" builds a store as `workbenchStore.test.ts` does and asserts `store.actionDefinitions().map((d) => d.id).filter((id) => !covered(rows, id))` equals `[]`. "every command id written in web source has a row, rows are well formed and none is stale" walks `src/**/*.{ts,tsx}` except `*.test.*`, `*Checks.tsx` and `generated/`, and collects every string literal matching `^(local|workbench\.action)\.[A-Za-z0-9_.-]+$` and every template literal that starts with such a prefix followed by `${` (recorded as `prefix*`). It asserts: none is uncovered; every `safety` is one of the three values; every `note` is non-empty; ids are unique; every `web` row matches an id from this scan or from the first test. A matching literal that is not a command id goes into a `notCommands` list in the test with its reason.

Native, `check_actions.cpp`: `check_action_safety` reads `action_safety().at("native")`, walks `studio.actions.all_actions()`, and fails with `("Action safety: no row for " + ids).c_str()`, then with `"Action safety: stale or malformed row " + ids` for rows that match no registered id or break the shape rules. Call it after `check_preferences` in `studio_check.cpp`.

- [ ] **Step 2: Run and see them fail.** WEB `src/workbench/parityFixtures.test.ts` lists every web id under the first assertion. STUDIO prints `Action safety: no row for ...` with every native id. Use the two lists to write the rows.
- [ ] **Step 3: Fill the fixture.** `undoable`: the note names the undo command. `confirmed`: the note quotes what the prompt says is lost. `harmless`: the note says why nothing the user arranged or entered is lost (a toggle, navigation, opening a picker, its own inverse). Rows that are not `harmless`:
  - `undoable`: `workbench.action.resetLayout` and `studio.ui.reset-layout` (Undo Layout Reset); `local.notifications.clear` and `studio.ui.clear-notifications` (Undo Clear Notifications); Close Others, Close to the Right, Close Saved and Close All on both frontends (Reopen Closed Editor; a modified tab is never closed); native commands that edit the document (`edit.undo`); `studio.ui.settings-sync` (Restore Previous Settings, until the app closes).
  - `confirmed`: web Close Tab ("Discard unsaved changes to <name>?" with Discard Changes; a clean tab reopens); native `studio.new`, Open, Close and Exit with unsaved changes ("Save changes to <file>?" with Save / Don't Save / Cancel).

Reset Toolbar, Reset Status Bar, Reset Location and Clear Command History are `harmless`: each puts back a default for a hide-list, one placement or a recency list, and the note says so.

- [ ] **Step 4: Run both and see them pass.** Then the gates: from `web/`, `deno task typecheck && deno task lint && deno task check:contracts && deno task check:tokens && deno task test`; from the root, `cmake -DROOT="$PWD" -P cmake/CheckBoundaries.cmake` and `cmake -DROOT="$PWD" -P cmake/CheckCodeStyle.cmake`, both silent.
- [ ] **Step 5: Commit** (only if asked): the six files above; `"Add the action-safety inventory and its enumeration tests"`
