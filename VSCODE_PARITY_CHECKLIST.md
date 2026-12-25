# VS Code workbench parity checklist

Scope: the shipped Web and Native Studio workbenches, not every SDK host. An **editor** here is a tabbed work surface. Recreating the text editor, language tools, Copilot, integrated terminal or extension marketplace is out of scope.

**Starting point.** Both frontends already have docked regions, split groups, F6 focus cycling, command search, status items, notifications and high-contrast styling. A native SDK control or host callback does not imply a discoverable Studio command. A missing shared check does not imply missing UI behavior.

**Priority:** P0 = core interaction or accessibility barrier; P1 = everyday workflow; P2 = additional customization. **Both** means Web and Native Studio; **CI** means a shared regression check. Priorities and acceptance criteria are project targets, not VS Code specifications.

**Done:** demonstrate the stated outcome on every named surface, including keyboard access for interactive controls, and add a repeatable regression check. For CI items, both renderers must run the same scenario and a mismatch must identify the failing surface and expectation.

Checkmarks cover the named cases, not every combination of contributions. See the [surface audit and release plan](#5-surface-audit-and-release-plan) for gaps that appear when those parts are used together.

## 1. Frontend differences

See [Studio workflows](docs/reference/WEB_AND_BRIDGE.md#using-the-workbench-in-studio-and-web) for the shipped entry points.

- [x] F01 · P0 · Web — Drag a tab to reorder, move between groups or split at an edge; show the target and leave the layout unchanged on Escape.
- [x] F02 · P0 · Web — Move a tab left, right or to another group by keyboard; focus follows the moved tab without changing its contents.
- [x] F03 · P1 · Web — Pin and unpin tabs; Close Others preserves pinned and non-closable tabs.
- [x] F04 · P1 · Web — Open a tab menu by pointer or keyboard; close, move and split actions target that tab and exclude invalid operations.
- [x] F05 · P1 · Web — Expose overflow for the current group alongside global open-editor search; selecting a hidden tab reveals it without displacing strip actions.
- [x] F06 · P0 · Native Studio — Expose sidebar side, Panel position and alignment, and Activity Bar placement in View and the Command Palette; indicate current choices.
- [x] F07 · P1 · Both — Expose Panel maximize/restore and Reset Layout; restore returns the prior size and reset returns the host layout without losing open work.
- [x] F08 · P0 · Web — Give Quick Open its own title-bar entry and shortcut; selecting an editor navigates to it while Command Palette continues to run actions.
- [x] F09 · P1 · Web — Offer searchable User and Workspace settings; show the effective value, persist overrides and reveal the inherited value on reset.
- [x] F10 · P1 · Web — Record, edit, remove and reset shortcuts; flag conflicts in overlapping contexts and apply the saved binding after reload.
- [x] F11 · P1 · Web — Show the host's named 3D editor as a tab with group actions; keep implicit single-canvas scenes tabless and 2D-only sessions free of a 3D canvas.

## 2. Shared workbench patterns

The shared placement model supports a Panel on any edge and a side, top, bottom or hidden Activity Bar. Experimental VS Code patterns are marked separately.

- [x] W01 · P0 · Both — Switch between recently used editors and focus groups by number or direction without traversing every region with F6.
- [x] W02 · P1 · Both — Navigate Back and Forward through editor visits across groups, skipping closed targets without losing the current selection.
- [x] W03 · P1 · Both — Open a notification center from the status bar; review expired toasts, invoke available actions and clear individual or all entries.
- [x] W04 · P1 · Both — Enable Do Not Disturb; routine toasts stay silent but remain available in the center, and the status bar indicates the mode.
- [x] W05 · P2 · Both — Switch named profiles and recover each profile's theme, user settings and keybindings without overwriting workspace overrides.
- [x] W06 · P1 · Both — Hide a toolbar command in More Actions, invoke it there and reset the toolbar to its original order.
- [x] W07 · P1 · Both — Toggle individual status items from a keyboard-accessible menu; hidden choices survive restart and can be restored.
- [x] W08 · P1 · Both — Open Customize Layout, move the Panel to the top, change alignment and region visibility, then restore defaults from the same surface.
- [x] W09 · P2 · Both — Place the Activity Bar at the bottom or use a compact side rail; active indicators, badges and keyboard selection remain usable.
- [x] W10 · P2 · Both — Reposition Quick Input between top and center; the picker stays within the window after resizing and supports reset.
- [x] W11 · P1 · Both — Enter Zen Mode and exit by keyboard; restore prior region visibility, group sizes and focus.
- [x] W12 · P2 · Both — Toggle Centered Layout independently of Zen Mode; resizing preserves balanced margins until space runs out.
- [x] W13 · P1 · Both — Lock a group against implicit opens and maximize it independently; explicit opens still work and restore recovers the split proportions.
- [x] W14 · P2 · Both — Change pinned-tab sizing and show pinned tabs on a separate row without changing tab order or selection.
- [x] W15 · P2 · Both — Move an editor into a floating window and back; preserve unsaved state and return keyboard focus to the editor.
- [x] W16 · P1 · Both — Open View searches the available docked views, reveals a closed view in the right region and transfers keyboard focus without requiring host search.
- [x] W17 · P1 · Both — Toggle either sidebar, the panel or Zen Mode with a rebindable shortcut. Never dispatch through a foreground dialog.
- [x] W18 · P1 · Both — Cycle recent editors in both directions and reopen eligible closed editors without reviving discarded work or stale documents.
- [x] W19 · P1 · Both — Close to the Right, Close Saved and Close All apply only within the targeted group and protect pinned tabs.
- [x] W20 · P1 · Both — Show recent commands once, clear history on request and keep disabled reasons discoverable through search.

## 3. Visual properties and accessibility

- [x] A01 · P2 · Both — Offer compact and default workbench density (experimental VS Code pattern); rows, tabs and controls resize together without clipped labels.
- [x] A02 · P1 · Both — Zoom the whole workbench in, out and back to default; retain the selected zoom on reopen independently of viewport camera zoom.
- [x] A03 · P2 · Both — Studio proposal: let users adjust UI text size independently of zoom; labels, line heights and icons remain aligned at each supported size.
- [x] A04 · P1 · Both — Allow dimming of unfocused groups; the active group stays distinct and focus indicators remain visible in high contrast.
- [x] A05 · P0 · Both — Honor reduced motion across menus, dialogs, progress and notifications; replace nonessential movement without losing state feedback.
- [x] A06 · P0 · Both — Provide an Accessible View for transient messages and hover content; users can read it by keyboard and return to the invoking control.
- [x] A07 · P0 · Both — Open context-sensitive accessibility help from the keyboard; list navigation, available actions and how to leave the focused region.
- [x] A08 · P1 · Both — Lock a hover, move focus into its content, activate a link or action and dismiss it without a pointer.
- [x] A09 · P0 · Both — Resize a table column from its header by keyboard; announce the new width and retain header focus.
- [x] A10 · P1 · Both — Let users enable or mute accessibility signals for progress and errors; keep a readable alternative when sound is off.
- [x] A11 · P0 · Web — Never leave a detached or clipped close button actionable when a tab scrolls out of view. Keyboard selection reveals the tab.
- [x] A12 · P1 · Native Studio — Preview tabs retain readable, visually distinct captions even when the host supplies only an upright face.
- [x] A13 · P1 · Web — Show one empty-view heading per pane. Keep related X, Y and Z controls on one row at the default dock width, and stack them together when narrow.

## 4. Shared contract guarantees

Run the [renderer checks](docs/reference/WEB_AND_BRIDGE.md#bridge-configuration-and-view-data) with `deno task check:ui` from `web/` and `ctest -R '^workbench_views_' --output-on-failure` in a native build. The [fixtures](tests/parity/) share scenarios and thresholds; screenshots are reviewed per renderer.

- [x] C01 · P1 · CI — Compare rendered tab, toolbar, status, sash and focus-ring dimensions with shared logical metrics and explicit rounding tolerances.
- [x] C02 · P1 · CI — Exercise applicable default, hover, focus, pressed, selected, disabled, empty, loading and error states for representative controls and views in all four themes.
- [x] C03 · P0 · CI — Replay F6/Shift+F6, tab navigation, picker acceptance and modal cancellation; assert each focus target and restoration to the invoker.
- [x] C04 · P0 · CI — Compare browser and native accessibility output for names, roles, values, states, available actions and live updates on tabs, dialogs and jobs.
- [x] C05 · P0 · CI — Measure rendered contrast in all four themes; require at least 4.5:1 for normal text and 3:1 for focus and essential control boundaries.
- [x] C06 · P1 · CI — Compare deterministic screenshots against reviewed per-renderer baselines; publish image diffs for unexpected clipping, spacing or color changes.
- [x] C07 · P1 · CI — Exercise 1×, 1.5× and 2× scale with enlarged text and zoom; verify hit targets match drawn controls and overlays stay anchored.
- [x] C08 · P0 · CI — At 320, 390, 920 and 1365 logical pixels wide, reach navigation, tab actions and dialog buttons without overlap or off-screen focus.
- [x] C09 · P1 · CI — Replay tab drag, cancellation, edge split and keyboard moves; compare target cues, resulting group order, active tab and focus.
- [x] C10 · P1 · CI — Run the same table sort and selection, job cancellation and dialog accept/cancel flows; compare emitted actions, payloads and visible results.
- [x] C11 · P1 · CI — Use the [same tab sequence](tests/parity/workbench_navigation.json) to close and reopen editors beside a pinned tab; check both groups, visible content, focus and exhausted recovery history.

**Host responsibilities:** Studio contributes scene-object search. Search across project assets and opening or restoring product-specific documents require host support. Neither is a prerequisite for navigating the workbench itself.

## 5. Surface audit and release plan

### What moves

**VS Code reference.** A [view belongs to a container](https://code.visualstudio.com/api/ux-guidelines/views); moving a view need not move its siblings. [Sidebars](https://code.visualstudio.com/api/ux-guidelines/sidebars) group related views and merge a lone view's actions into the header. The [Panel](https://code.visualstudio.com/api/ux-guidelines/panel) suits supporting work that benefits from width. Content must also fit a sidebar. [Move, group and reset](https://code.visualstudio.com/docs/configure/custom-layout#_drag-and-drop-views-and-panels) have keyboard alternatives. Keep [status](https://code.visualstudio.com/api/ux-guidelines/status-bar) short: global on the left, contextual on the right.

**Our placement rules.** The three dock destinations are Primary Side Bar, Secondary Side Bar and Panel. Primary is a role, not necessarily the left edge. Only its containers appear on the Activity Bar. [Floating editor windows](https://code.visualstudio.com/docs/configure/custom-layout#_floating-windows) (W15) are separate from docking views. Dropping a view outside a dock does not create a window. A host may explicitly offer its own floating tools.

- Drag a movable container title, tab or activity icon to move the group. Drag a member tab or section heading to move just that view. Drop on a highlighted destination or use the insertion mark to reorder. Escape cancels. A divider resizes; it does not move a view.
- On Web, use **Move View** in the Command Palette or open a tab's menu with `Shift+F10`. In a native view header, open **View actions** for the selected view's ordering and **Move to** choices. Only eligible destinations are offered.
- **Open View** reveals a view where it is. **Reset View Location** returns one view to its home. **Customize Layout** changes whole regions; **Reset Layout** restores the workspace arrangement.

### Who decides

The VS Code sources illustrate a division of responsibilities, not APIs to copy. Follow the [feature ownership contract](specs/feature_ownership.json) and [control roles](docs/reference/WORKBENCH_REFERENCE.md#control-states).

| Reference | Workbench responsibility |
| --- | --- |
| [Descriptors and locations](https://github.com/microsoft/vscode/blob/main/src/vs/workbench/common/views.ts) | Hosts contribute stable IDs, names, default containers, allowed placements, content and commands. Labels, icons and current screen coordinates never identify a destination. |
| [View descriptor service](https://github.com/microsoft/vscode/blob/main/src/vs/workbench/services/views/browser/viewDescriptorService.ts) | [Native](core/model/include/rmlui_visual/views.hpp) and [Web](web/src/workbench/viewLayout.ts) `ViewLayout` own placement, order, selection, visibility, collapse, extents and stack weights. Check container-to-area and view-to-container policies separately, including restore. |
| [Views service](https://github.com/microsoft/vscode/blob/main/src/vs/workbench/services/views/browser/viewsService.ts) | [WorkbenchController](core/workbench/include/rmlui_visual/widget_manager.hpp) and [Web store](web/src/workbench/workbenchStore.ts) route commands and gestures through the model. Recheck on release, commit once, then reveal and focus the mounted target. The [bridge](docs/reference/WEB_AND_BRIDGE.md#bridge-configuration-and-view-data) exchanges snapshots; the host chooses storage. |
| [View pane container](https://github.com/microsoft/vscode/blob/main/src/vs/workbench/browser/parts/views/viewPaneContainer.ts) | Renderers measure headers, sashes and bodies, paint legal drop cues, expose accessible controls and mount content. One gesture has one owner. Responsive hiding and overflow must not rewrite saved placement. |

### Acceptance by surface

The middle column records source findings at the design baseline or limits of existing evidence, **not** a list of reproduced runtime failures. Work in priority order. Each exit case needs both a user-visible result and a check of the affected state.

| Priority / surface | Evidence or gap | Remediation and release check |
| --- | --- | --- |
| P0 · Sidebars, Panel, rail | Web drag started only on the primary rail. The [Studio bridge](apps/studio/src/studio_web_bridge.cpp) hides it; the [standalone configuration](web/public/configs/studio_workbench.json) lacked the inset Panel move menu. W16 tests reveal, not movement. | With and without the rail, move a group and then a single member by header and keyboard, including an inactive tab. Cover empty/collapsed targets, reversed sides and every Panel edge. Reject fixed, private, stale, self and no-change drops without a cue, activation or saved edit. |
| P0 · Stacks, focus, restore | [Layout fixtures](tests/parity/view_layout_cases.json) describe state, not whether the right body is usable. C09 concerns editors. | Reorder, resize and collapse sections, switch tabs, hide/reopen, reset one view and restore a snapshot. Check order, proportions, selection and focus. Escape, lost capture, blur, a modal or replaced layout must clear the preview without a click or mutation. Check rejected edits and late acknowledgments in the [relay](web/src/protocol/layer1Handler.test.ts). |
| P0 · Menus, dialogs, pickers, overlays | C03 isolates modal cancellation; a toast can be painted above a dialog. | Open a dialog over a focused editor, receive a notification and dismiss the dialog. Only the foreground owner takes input; no underlying shortcut fires. Escape unwinds one layer at a time and restores visible focus. |
| P0 · Launch, documents, split editors, viewport | [Live Studio](web/scripts/verifyStudioBrowserSmoke.ts) exercises an empty scene, selection and Timeline. It does not qualify every document/window arrangement. | Start empty and restored. Split, lock, resize, detach and return a modified editor. Check one current tab per group, title/dirty/close ownership, overflow, preserved edits, camera and selection. Canvas input must stop at chrome and interactive overlays. Check noninteractive 2D captions for selected-item priority, clipping and unchanged picking after pan and zoom. |
| P1 · Title, navigation, toolbars | Web menu triggers were ordinary buttons unlike the native menu bar. Rail navigation, expansion and tool selection can be confused. | Inspect both accessibility trees in full and collapsed menus. Check one current primary destination, none when closed, independent focus, one choice per tool group, independent toggles and unselected commands, including overflow. Use C03–C04 and [chrome checks](web/src/app/chrome/ChromeDomChecks.tsx). |
| P1 · Headers, settings, inputs | Adjacent container and member lists can read as peers. [Native properties](core/workbench/src/property_panel.cpp) used a 0/1 choice for Boolean; some field styles used list-row height. | Distinguish parent and child selection; merge a sole title, keep actions inline and hidden tabs reachable. Compare Boolean/choice and mixed state, shared input height, wrapping and focus in `property_panel`, `inspector_pane` and [form geometry](web/scripts/workbenchFormGeometry.tsx). |
| P1 · Collections, jobs, feedback | C10 samples actions. Web static readouts used individual status regions. | Distinguish unavailable, empty, loading and failed content where supported. Test row actions without activation and cancel/retry. Announce meaningful transitions once, not each reading. Record unsupported states explicitly. |
| P1 · [Tables](docs/reference/WORKBENCH_REFERENCE.md#workbench-data-views) | C10 does not establish that a source switch preserves the right query and action target. Web loading and error states extend beyond the native table snapshot. | Compare a plain table and a populated two-source pane. Switch by pointer and keyboard, filter to no matches and clear, sort, page, resize and move to a narrow sidebar. Check the active source, visible rows, summary, focus and exact command target on return. Reject late input from the previous scope. Distinguish a single empty prompt from a filtered result. |
| P1 · Typography, translation, contrast, density | Matching tokens or [text engine](docs/reference/WORKBENCH_REFERENCE.md#shared-text-rendering) pixels do not establish legibility in a pane. | Run C05, C07–C08 with long translated labels, fallback glyphs, compact/default density, enlarged text independent of zoom and forced colors. Compare raster size, line box, truncation, accessible name, caret and hit bounds. |
| P2 · Combined chrome and tools | Separate title/rail and status tests can miss duplicate Settings or notification controls; color editors offer different affordances. | Compose the whole shell with and without contributed controls. Keep one direct trigger per action plus menu routes. Compare picker and text entry for the same color, validation and cancellation. |

**Release evidence.** Pair [gesture replay](web/src/workbench/layout/layoutBehavior.tsx) and [header tests](web/src/workbench/views/workbenchViews.test.tsx) with `workbench_views` and the shared layout cases. Run the renderer checks in §4 and `deno task check:studio-live` for Studio. The [704 × 252 visual fixture](tests/parity/workbench_visual.json) samples title, rail, table and jobs. Preserve its reviewed baselines, exact comparisons and existing tolerances. A matching image cannot prove the right view moved: assert the destination, visible label, action target and focus independently in each client.

## Sources

- Native SDK and Studio: [tab actions](core/model/include/rmlui_visual/editor_tabs.hpp), [layout](core/model/include/rmlui_visual/workbench_layout.hpp), [command center](core/workbench/src/workbench_regions.cpp), [preferences](core/workbench/src/preferences_editor.cpp), [Studio actions](apps/studio/src/studio.cpp).
- Web UI: [editor area](web/src/workbench/components/WorkbenchEditorArea.tsx), [title bar](web/src/workbench/components/WorkbenchTitleBar.tsx), [workbench actions](web/src/workbench/workbenchStore.ts), [settings](web/src/app/chrome/TopPanel.tsx), [notifications](web/src/session/stores/NotificationProvider.tsx).
- UI and checks: [native accessibility](core/model/include/rmlui_visual/accessibility.hpp), [web contrast](web/src/workbench/workbenchContrast.css), [shared fixture](tests/parity/workbench_ui.json), [native checks](tests/cmake/workbench.cmake), [web checks](web/scripts/workbenchUiContract.tsx).
- VS Code: [Custom layout](https://code.visualstudio.com/docs/configure/custom-layout), [UX guidelines](https://code.visualstudio.com/api/ux-guidelines/overview), [Accessibility](https://code.visualstudio.com/docs/configure/accessibility/accessibility), [Settings](https://code.visualstudio.com/docs/configure/settings), [Keyboard shortcuts](https://code.visualstudio.com/docs/configure/keybindings), [Profiles](https://code.visualstudio.com/docs/configure/profiles).
