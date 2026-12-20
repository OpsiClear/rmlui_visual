# Design-rules audit and improvement design

Date: 2026-12-19. Audited: the working tree of `rmlui_visual` on `main`, uncommitted work included.
Rule set: `../design_rules` as of 2026-12-19 11:24 (84 adopted rules, 15 proposed, 13 principles, 4 check types).

This document is the spec for the plans in `docs/superpowers/plans/2026-12-19-*.md`. Sections 1 to 5 are the audit. Section 6 lists the decisions that are the owner's to make. Section 7 defines the improvements (I1 to I11), each with its plan. Section 8 is the backlog.

## 1. Method and evidence

The rule set classifies each rule by how it is verified: automated (35), visual (18), review (30), user test (1). This audit used four kinds of evidence, tagged throughout:

| Tag | Meaning |
| --- | --- |
| **T** | Output of the rules' own `tools/build.py` or `tools/measure.py`, run today on a scratch copy with a profile built from this product's values |
| **M** | Measured today from shipped files (font metrics with fontTools, colours from the generated theme file) |
| **R** | Seen or measured today on a real render of the built Studio and its web frontend |
| **V** | A code line I read myself |
| **A** | A static read by an audit pass earlier today, not re-read by me. No source file has changed since that pass |

What was run: `uv run tools/build.py rmlui_visual` on a scratch copy of the rules; fontTools on the five shipped text faces; `deno task check:tokens` and `deno task check:contracts` (both pass); the built `build-dawn/Release/rmlui_visual_studio.exe` (built 2026-12-18 23:14; only `core/node_graph*` sources are newer) for the renders in section 4. No C++ was rebuilt and no test suite was run.

Not covered: usability with real users, screen-reader output, frame times under load, bundled third-party themes (they fare worse than the built-ins and are left out of the verdicts).

`core/node_graph` and `core/node_graph_model` are untracked, native-only and not mounted by any app. The graph rules (`shape-edge-*`, `shape-dense-graph`, `shape-anchor-inset`, `shape-groups`, `depth-z-order`, `space-card-height`, `space-aspect-ratio`) apply only there, so a failure of one of them affects no shipped screen.

## 2. Result

<!-- tally:start -->
Of the 84 adopted rules, 12 pass, 47 are partly met, 22 fail and 3 could not be verified. Of the 35 must-level rules, 3 pass and 16 fail.

| | Rules | Pass | Partial | Fail | Not verified | Not done |
| --- | --- | --- | --- | --- | --- | --- |
| Must | 35 | 3 | 15 | 16 | 1 | 0 |
| Should | 49 | 9 | 32 | 6 | 1 | 1 |
| **All** | 84 | 12 | 47 | 22 | 2 | 1 |

| By check type | Rules | Pass | Partial | Fail | Not verified | Not done |
| --- | --- | --- | --- | --- | --- | --- |
| Automated | 35 | 4 | 17 | 13 | 1 | 0 |
| Visual | 18 | 0 | 11 | 6 | 1 | 0 |
| Review | 30 | 8 | 19 | 3 | 0 | 0 |
| User test | 1 | 0 | 0 | 0 | 0 | 1 |

Must-level failures (16): `type-families`, `type-stem-floor`, `type-title-priority`, `color-contrast`, `color-not-alone`, `space-grid`, `shape-signifiers`, `state-target-size`, `state-single-selection`, `state-keyboard`, `state-accessible-names`, `state-focus-visible`, `state-persistence`, `state-operational-states`, `state-undo-over-confirm`, `state-error-message`.

Should-level failures (6): `type-body-size`, `type-scale-step`, `type-tracking`, `type-path-truncation`, `space-aspect-ratio`, `shape-anchor-inset`.
<!-- tally:end -->

### 2.1 The rules' own tool on this product's values (T)

Profile: `tools/design_rules/rmlui_visual.yaml` does not exist yet (plan I1 creates it); the audit used a hand-built equivalent.

| Status | Rule | Detail |
| --- | --- | --- |
| WARN | `type-body-size` | floor is 14.1 px at 55 cm; body role starts at 13 px (x-height 0.18 deg) |
| WARN | `type-scale-step` | caption 11 px to small 12 px is 1.09x with the same weight and case |
| WARN | `type-scale-step` | small 12 px to body 13 px is 1.08x with the same weight and case |
| WARN | `type-stem-floor` | micro at 9 px, weight 400: stem is 0.72 device px at 1.0x |
| WARN | `type-stem-floor` | caption at 11 px, weight 400: stem is 0.88 device px at 1.0x |
| WARN | `type-stem-floor` | view title at 11 px, weight 400: stem is 0.88 device px at 1.0x |
| WARN | `type-stem-floor` | small at 12 px, weight 400: stem is 0.96 device px at 1.0x |
| WARN | `space-card-height` | job card: total 66 px; off the 4 px grid: [22] |
| WARN | `space-proximity-ratio` | smallest outer gap / largest inner padding = 1.00x |
| WARN | `state-target-size` | pointer 22 px, touch 28 px |
| WARN | `color-polarity` | dark ink #bfbfbf has relative luminance 0.52 |
| WARN | `type-zoom-slots` | alt_slots [10, 13, 17]: steps 1.30x to 1.31x (target 1.20-1.30) |
| PASS | `type-caps-size` | caps floor is 10.4 px; view title starts at 11 px |
| PASS | `color-contrast` | dark ink on the four surface steps: 10.1, 9.5, 8.8, 7.5 : 1 |
| PASS | `type-zoom-slots` | slots [7, 9, 11, 14, 18]: steps 1.22x to 1.29x |
| INFO | `type-optical-centre` | capitals sit 0.026 em below box centre with the font's own metrics |

### 2.2 Where the rule set disagrees with itself

These are findings about `../design_rules`, not about this product. They matter because several product warnings are the same ones.

1. The rules' default profile fails 8 of its own checks (`type-body-size`, `type-caps-size`, `type-scale-step`, `type-stem-floor`, `space-card-height` twice, `color-polarity`, `type-zoom-slots`). T
2. `type-line-height` and `space-grid` cannot both hold for prose at 12 px or at 14 px: no multiple of 4 lies in 17.4-19.2 or in 20.3-22.4. They can at 13 px (20) and 16 px (24). 14 px is the rule set's own body floor. M
3. `type-stem-floor` contradicts its own gloss. The formula fails weight 400 below 12.5 px at 1x with Plex's measured stem of 0.080 em (below 11.8 px with the profile's typical 0.085), while the text says the rule "means no weight below 400 under 24 px". M
4. `type-zoom-slots` blesses 7, 9 and 10 px canvas text, which fails `type-stem-floor` (0.56-0.80 device px) and the 0.2 deg floor that `space-aspect-ratio` invokes. The rule that would reconcile them, `type-zoom-floor`, is only proposed. M
5. `state-platform-conventions` defers to a profile whose own comment says of its command-palette binding that "most applications bind this to Print".

## 3. Verdicts

Verdict is about conformance. Level: M = must, S = should. For automated rules, "gate" says whether an assertion runs on every build today.

### 3.1 Type (27 rules)

| Rule | Lvl | Check | Verdict | Evidence |
| --- | --- | --- | --- | --- |
| `type-body-size` | S | auto | Fail | T: 13 px against a 14.1 px floor. A: wrapped prose also runs at 12 px (toasts, assistant) and 11 px. VS Code parity. No gate |
| `type-caps-size` | S | auto | Pass | T: 11 px caps against a 10.4 px floor |
| `type-scale-step` | S | auto | Fail | T: 11, 12 and 13 px share weight 400 and case |
| `type-role-count` | S | review | Partial | V: four size tokens (`--font-micro` 9, `--font-caption` 11, `--font-small` 12, `--font-body` 13 in `tools/design_tokens/tokens.json`); 12 and 13 are near-duplicates. A: off-token sizes 0.9em, 11.375 px, literals `10px`, `24px`, `label_size = 11` |
| `type-card-tiers` | S | review | Partial | A: job cards, toasts and gallery rows show at most three tiers. Node cards show six or seven size, weight and colour combinations (`node_graph_renderer.cpp:1173-1333`) |
| `type-face` | S | review | Partial | M: x-height 0.516 em. IBM Plex Sans is a grotesque with moderately open apertures, not a humanist face; a judgement call |
| `type-glyph-distinct` | M | visual | Partial | M: `I` is serifed (0.28 em wide), `l` is tailed, `1` is flagged. `0` and `O` differ by shape only, the font has no `zero` feature, and no monospace ships for identifiers |
| `type-families` | M | review | Fail | V: Studio registers one face (`apps/studio/src/studio.cpp:76`), so all 12 native `font-weight: bold` rules render Regular (`text_font_engine.cpp:460-468`). A: `quick_pick_view.cpp:126-129` fakes bold with a shadow. V: web's default family declares only 400 (`web/src/index.css:9-19`) |
| `type-stem-floor` | M | auto | Fail | T, M: see 2.1; web dark theme at 2 dppx and below swaps in faces with stems of 0.066 em and 0.040 em (0.86 and 0.52 device px at 13 px, 1x) (`web/src/index.css:104-111`, `tools/typography/generate.py:28-30`); these faces are the fallback under Studio's painted text layer, seen in focused fields and where the layer is absent. No gate |
| `type-weight-before-size` | S | review | Partial | Web uses 600 and muted ink. Native has no second weight, so hierarchy rests on size, case and colour |
| `type-line-height` | S | auto | Partial | A: body 13/18 = 1.38 fits compact rows. Wrapped prose runs 12/16 = 1.33 (toasts, tooltips) and 13/16 = 1.23 (web inspector). Line boxes 18, 22, 30, 33 are off grid. No gate |
| `type-box-height` | M | auto | Partial | M: ascent + descent is 1.30 em, so 13 px needs 16.9 px. A: 13/16 line boxes in the web inspector and in compact density; compact badge is 9 px text in a 10 px line; native keybinding chip has line-height equal to font size under `overflow: hidden` (`quick_pick_view.cpp:141-145`). No gate |
| `type-spacing-override` | M | auto | Partial | R: with the override applied on four Light 2026 screens no painted label is cut. But the web paints labels as bitmaps from its own text engine and re-shapes them only on resize, visibility or DOM change (`web/src/workbench/typography/dom.ts:78-222`), so 41 of 64 runs on the workbench kept their old spacing ("Add Track", the dialog title, ruler numbers). V: the run builder reads letter spacing and line height, never word spacing (`runs.ts:232-244`). Native has no user override. No gate |
| `type-measure` | S | auto | Partial | A: popups cap at 450 dp (about 63-70 characters). Pane prose is uncapped (assistant, job errors, log) |
| `type-flush-left` | S | review | Partial | A: a six-word empty state is centred in both frontends (`web/src/app/chrome/assistant.css:185`, `workbench_views_stylesheet.hpp:591`); host messages are centred in the 2D viewport. No `justify` anywhere |
| `type-case` | S | review | Partial | A: capitals are confined to view titles and section headers, but apply to host strings of any length |
| `type-tracking` | S | auto | Fail | A: no `letter-spacing` anywhere; 11 px capitals are untracked. A convention, and VS Code parity |
| `type-glyph-conventions` | S | review | Partial | A: 34 strings use ASCII `...` and 23 use `…`; "Move View..." and "Move View…" both exist, as do "Loading jobs..." and "Loading rows…". Peer metadata uses ` · ` in 89 strings but ` \| ` in 13, ` - ` in 4, ` — ` in 16. V: native inspector folders use `v` and `>` as chevrons (`controls_pane.cpp:911`) |
| `type-tabular-numerals` | M | auto | Pass | M: all ten digits advance 600 units in every shipped face. Web also sets `tabular-nums`. No gate |
| `type-mono-scale` | S | auto | Partial | A: no monospace ships; three different fallback stacks on web; the ratio is 0.92 in the timeline scale and 1.0 in the log view |
| `type-qualified-names` | S | review | Pass | A: rows and quick pick show the name in primary ink with the description muted to its right (`default_stylesheet.hpp:328`, `collectionViews.css:66`) |
| `type-title-priority` | M | visual | Fail | R: the web dialog title "New Document" is painted 93 px wide in a box measured at 89.8 px and loses part of its last glyph with no ellipsis, in both themes (cause: the browser lays out weight 600 with Regular advances because the default family declares only 400; fixed by I4). A: the description shrinks before the title. Native badges are `flex-shrink: 0` and uncapped (`default_stylesheet.hpp:337`); truncated native rows and plain tabs have no tooltip; 2D viewport labels clip at 160 dp with no ellipsis |
| `type-path-truncation` | S | visual | Fail | A: no middle elision in either frontend (`text_engine.h:33-37`) |
| `type-pill-labels` | S | visual | Partial | A: web badges are single-line with a width cap; native badges have no cap and `.collection-badge` no ellipsis; only the activity badge has a fixed height |
| `type-error-wrap` | M | review | Pass | V: toast and job error text wrap (`workbenchChrome.css:1492-1497`, `workbenchViews.css:.wb-job-error`). A: native likewise |
| `type-zoom-slots` | S | auto | Partial | A: the node graph uses the profile's slots exactly and a test asserts zero fallbacks (`tests/node_graph_test.cpp:259-268`). Web 3D labels are a world-scaled `24px` bitmap; the native timeline uses a literal 11 |
| `type-optical-centre` | S | visual | Not verified | M: by the font's own metrics capitals sit 0.026 em below box centre (0.3 px at 13 px). The web face overrides ascent and descent (`web/src/index.css:16-17`), which gives 0.10 em (1.3 px) by formula, but the web paints labels through its own text engine, so the formula may not describe what is drawn. Not measured on the render |

### 3.2 Color (5 rules)

| Rule | Lvl | Check | Verdict | Evidence |
| --- | --- | --- | --- | --- |
| `color-contrast` | M | auto | Fail | T: body ink passes on every surface step. A: 32 text and 4 icon pairs fail in the built-in themes; field edges are 1.13-1.41 and flat-list selection fills 1.19-1.50 against a required 3. M: placeholders 2.34 (dark), 2.85 (light). Gate samples none of the failing pairs (`tests/parity/workbench_states.json`). R: on the render the enabled failures are placeholders (2.34, 2.85), the palette hint (2.16, 2.73) and the pressed Loop toggle icon in dark (2.73); in dark, 25 of 373 sampled labels pass by CSS colour but paint below 4.5 (11 px axis letters 4.35 against 5.18). Property fields, which use the repaired role token, render borders at 5.18 and 6.29; the weak edges are on the palette, generic inputs and selects, and timeline fields |
| `color-polarity` | S | auto | Partial | A light theme ships. T: dark ink luminance 0.52 against a target near 0.8, 10.1:1 against 12-16:1. The rule's number is marked chosen |
| `color-tokens` | M | auto | Partial | Chrome sheets hold no raw colours and are lint-gated (both gates pass today). A: about 25 web TS and 21 C++ literals in viewport drawing code sit outside the lint |
| `color-not-alone` | M | visual | Fail | A: animated and keyed property keys are the same glyph in green and yellow (`viewControls.css:867-873`); 3D selection is a recolour; flat-list selection is a fill; status-bar warning is a fill |
| `color-accent-budget` | S | visual | Partial | R: title bar, side bar and status bar hold no saturated pixel. The dark timeline uses three different blues (fill #297aa0, ring and tab underline #3994bc, clip bar #57a3f8); the light timeline carries blue, olive and orange at once; job progress is grey in dark and accent blue in light (synthetic data) |

### 3.3 Space (8 rules)

| Rule | Lvl | Check | Verdict | Evidence |
| --- | --- | --- | --- | --- |
| `space-grid` | M | auto | Fail | V: 37 of 81 dp tokens are off the 4 px grid, mostly VS Code parity (22, 35, 6, 5, 9, 7). V: compact density rounds 4 to 3, 8 to 6, 16 to 13 (`design_tokens.cpp:68-69`). Both renderers snap regions to device pixels. No gate |
| `space-proximity-ratio` | S | auto | Partial | T: job cards 1.00x. A: toolbars 4-5x, dialogs 1.5x, settings 1.0x |
| `space-common-region` | S | visual | Partial | Job cards use an enclosure. A: timeline rows and web Settings rows use repeated full-width hairlines |
| `space-alignment-axes` | S | visual | Partial | R: the rules' Alignment measure is 1.00 on every screen. Distinct text-left edges on the populated workbench: 9 in the secondary side bar, 10 in the panel, 4 in the side bar. Near misses of 1 px: palette rows at 438 and 437, menu chips at 360.94 and 361.94. Table view (synthetic data): tab title 475, header 474, empty text 478 |
| `space-no-overlap` | M | auto | Partial | A: chrome overflows through deterministic fitters and no overlap was found. Node graph: bounds are estimated from byte counts and no de-overlap pass exists (`node_graph_renderer.cpp:66-71`, `node_graph_geometry.cpp:343`) |
| `space-card-height` | S | auto | Partial | T: job card height is the sum of its rows, with one 22 px row off grid. A: node card height is host-supplied with slack, and most of its parts are off grid |
| `space-aspect-ratio` | S | auto | Fail | A: node-graph fit takes the smaller ratio with no aspect matching; text pins at 7 dp once fitted (`node_graph_view.cpp:429-432`) |
| `space-zones` | S | review | Pass | Activity bar, side bar, editor, panel and status bar are fixed zones |

### 3.4 Shape (8 rules)

| Rule | Lvl | Check | Verdict | Evidence |
| --- | --- | --- | --- | --- |
| `shape-signifiers` | M | visual | Fail | R: in Dark 2026 "Add Track", "Add Clip" and the sequence selector have no fill and no border and read as plain text (Light gives them a fill); seven chrome buttons and each Settings row's Reset are invisible until hover; sashes are 1 px and 4 px lines with no grip; sortable and fixed table headers look alike. A: palette, select and timeline field borders are below 1.5:1; the file-picker Browse button does nothing in shipped hosts |
| `shape-single-divider` | S | visual | Partial | A: inspector folder headers and web Settings rows double up; shared-edge borders are otherwise suppressed |
| `shape-identity-cue` | S | visual | Partial | A: toasts carry one severity icon. Job cards show an icon only in terminal states. Node graph: SystemBox carries two cues, StateBox none |
| `shape-edge-crossings` | S | auto | Partial | A: node positions are host-supplied and there is no layout step or crossing count. Anchors on a side are sorted by the far endpoint, which uncrosses edges that share a side |
| `shape-edge-continuity` | S | auto | Partial | A: default edges are cubic beziers; step styles are sharp polylines; nothing controls crossing angle |
| `shape-dense-graph` | S | auto | Partial | A: dimming triggers at more than 24 visible edges whatever the node count (`node_graph_renderer.cpp:1819`); 24 equals 3n - 6 only at n = 10 |
| `shape-anchor-inset` | S | auto | Fail | A: effective inset is 12% of the side; radius plus port radius is 15.4 px on a workflow card, so any side under 128 px fails, including the default 112 px height. Spread is uneven for four or more anchors |
| `shape-groups` | M | auto | Partial | A: header drag moves descendants (tested). Child drag refits the parent (model test only). Collapse centres horizontally only. Edge aggregation is untested. Title-bar avoidance is a soft cost on one routing branch |

### 3.5 Depth (2 rules)

| Rule | Lvl | Check | Verdict | Evidence |
| --- | --- | --- | --- | --- |
| `depth-z-order` | M | auto | Pass | A: layer numbers match the profile exactly (`node_graph_renderer.cpp:1491-2272`). No test asserts the order; three guide kinds are drawn in the decorations layer |
| `depth-figure-ground` | M | visual | Partial | M: dark surfaces step #121314, #191a1b, #202122, #2c2d2e with borders. R: every web popup is opaque and the dialog has a 55% scrim, but the steps are faint: chrome against editor 1.07 (dark) and 1.04 (light), popup fill against what is behind it 1.15 and 1.04, popup border 1.31 and 1.26; the dark popup shadow changes pixels by 1-2 levels of 255 and menus have none. A: native dialogs have no scrim; a selected 2D feature can sit under later ones and cannot be picked |

### 3.6 Time (4 rules)

| Rule | Lvl | Check | Verdict | Evidence |
| --- | --- | --- | --- | --- |
| `time-direct-manipulation` | M | auto | Not verified | Nothing measures frame time. A: web input is local-first with per-frame coalescing. Native 2D viewport re-tessellates every vector on each camera change; the node graph rebuilds its scene on every drag event |
| `time-response-tiers` | M | auto | Partial | A: determinate progress and Cancel exist. No ETA; unknown progress shows 0%; a pending table query that still has rows shows only `aria-busy` and never times out; no cue has an onset delay or a minimum display; three native sites carry their own 5 s and 10 s constants (`jobs_view_pane.cpp:170`, `dialog_overlay.cpp:146`, `viewport2d_renderer.cpp:289`) |
| `time-command-speed` | S | auto | Pass | R, sampled: web in headless Chromium, five runs each, input to first frame: open palette 65 ms median (87 max), toggle side bar 38 (45), switch theme 168 (196), against a 400 ms limit. Native not measured. No gate |
| `time-first-glance` | S | user test | Not done | No user-test artefact exists in the repo |

### 3.7 State (30 rules)

| Rule | Lvl | Check | Verdict | Evidence |
| --- | --- | --- | --- | --- |
| `state-component-states` | M | visual | Partial | A: no Active state on tabs, rows, menu items or checkboxes; native inputs have no error state. Three state changes resize: bold on a selected tree title, and native focus border widths of 0 to 1 and 1 to 2 |
| `state-target-size` | M | auto | Fail | T: 22 px. V: tree twisties are 16x16 (`default_stylesheet.hpp:315-316`); native timeline toolbar buttons are 22x22 with no gap. A: sash grab 6 px (4 px on the web panel sash); no 44 px touch path. The tests pin heights to tokens; one asserts a minimum. R: 140 of 215 interactive positions on Studio's web screens have a smaller side under 24 px and none sits inside a larger clickable parent; timeline toggles and key markers are 16 x 16, status-bar items 21 px high, the command centre 20 px |
| `state-target-placement` | S | review | Pass | Close buttons sit on their tabs, row actions in their rows, rails at the edges |
| `state-primary-actions` | S | review | Partial | Main toolbar shows three actions and a More menu, with a command palette. A: native timeline toolbar shows nine inline plus a select, with no overflow |
| `state-navigation-shape` | S | review | Pass | V: two levels; View menu entries are registered in numbered placement groups (`widget_manager.cpp:88-128`). The Edit menu holds two items |
| `state-platform-conventions` | S | review | Partial | V: native redo is Ctrl+Shift+Z only (`studio.cpp:1570-1577`). A: Delete and Select All are unbound natively; only Ctrl is tested, so no Cmd on macOS |
| `state-click-not-hover` | M | review | Partial | A: menus and rails open on click and nothing opens on hover. R: seven chrome buttons and each Settings row's Reset appear only on hover; they keep their space, but the rule allows hover to reveal tooltips only |
| `state-single-selection` | M | auto | Fail | One canonical selection feeds tree, inspector, viewport and timeline. A: a selected group draws nothing on the canvas in either frontend (`documentSceneProjection.ts:131-149`, `scene_pipelines.cpp:201`), and Studio publishes no breadcrumbs |
| `state-empty` | M | visual | Partial | Outliner, Properties and Timeline explain themselves and offer an action. A: "No jobs.", "No results yet.", "No log output." are generic; scatter, channel list and the 2D viewport are blank. R: Controls says "No controls in this document." with no action, and an empty Viewport editor shows nothing |
| `state-staged-disclosure` | S | review | Pass | List, then selection, then details, with sections collapsed by default |
| `state-reversible-canvas` | S | review | Partial | Timeline snap, undo and redo, reset layout exist. V: Escape does not cancel a web 3D gizmo drag, which commits live while dragging (`web/src/modules/viewport/DocumentSceneLayer.tsx:104-195`), or a node-graph drag (`node_graph_view.cpp:1052-1055`; `canvas.hpp:87` leaves that to the host). No fit-selection in the shipped viewports |
| `state-keyboard` | M | auto | Fail | V: Studio's dock sashes move through pointer handling only; the framework's keyboard-resize hook covers stacked view sections, which Studio does not use (`apps/studio/src/studio_layout.cpp:205-215`). A: 2D vector selection is pointer-only in both; timeline key and clip moves are drag-only |
| `state-accessible-names` | M | auto | Fail | V: the native frame is built from timeline, objects table, assistant and chrome only (`studio.cpp:1505-1510`); Properties, Controls and both viewports publish nothing, and floating editor windows have no tree. V: on the web the 3D container is a named group (`Viewer3DViewport.tsx:89-99`) but its canvas says nothing about what it shows, and 2D features are captions with no role. V: job rows put every percent change in a polite live region in both frontends (`JobsView.tsx:150-158`, `jobs_view_pane.cpp:268-276`). `core/canvas` does this correctly through a UI Automation provider |
| `state-focus-visible` | M | visual | Fail | M: in Light 2026 `focusBorder`, `button.background` and `button.border` are all #0069cc, so the ring on a primary button is 1.00:1. A: 1.27 in Dark and 1.64 in High Contrast Light; the translucent dark ring is 2.98 on popups and 2.40 on a selected row; native 2D viewport and canvas elements have no focus style. R: focusing the light primary button changes 12 pixels; the dark ring measures 1.27 against the button; on the destructive button the ring replaces the red border while focused |
| `state-task-model` | S | review | Pass | Views are the user's objects: Outliner, Properties, Timeline, Jobs |
| `state-absorb-complexity` | S | review | Partial | A: native layout is not persisted, so it is rearranged each session; file paths are typed by hand |
| `state-stable-nouns` | S | review | Partial | A: "Reset View" means the camera and "Reset View Location" means docking. The standalone web config and two demo files call the Outliner "Explorer" or "Scene" and Properties "Inspector"; Studio itself serves "Outliner" and "Properties" to both frontends |
| `state-orientation` | M | review | Partial | Active highlights exist. A: no breadcrumbs in Studio; no user Fit in the 2D viewport or timeline; 3D has Reset View only |
| `state-recognition` | S | review | Partial | Palette and shortcut hints are widespread. A: native toolbar tooltips omit shortcuts for Add, Undo and Redo; scatter gestures are unhinted |
| `state-direct-links` | S | review | Partial | A: web host breadcrumbs are spans; Browse leads nowhere |
| `state-accelerators` | S | review | Partial | A: Delete Object and Select All have no native chord; web actions placed on a Help menu have no menu to appear in |
| `state-persistence` | M | auto | Fail | A theme switch loses nothing. A: on the web, filter text, gallery split and scroll die when a pane unmounts, and so does tree expansion in a live session (`CollectionView.tsx:444-451`); web layout is not saved locally outside a live session; web timeline zoom resets on range change; native layout and tabs are not written to disk |
| `state-no-focus-stealing` | M | review | Partial | Toasts never take focus and data never reveals a panel. A: a republished host dialog refocuses and overwrites typed input (`DialogModal.tsx:15-28`, `dialog_overlay.cpp:53-119`). R: choosing a theme card moves focus to the File menu button |
| `state-operational-states` | M | visual | Fail | V: a protocol-level close stops retries while the toast says "reconnecting..." (`WebsocketServerWorker.ts:376-384`, `ConnectionStatus.tsx:56-70`); job commands are dropped while disconnected (`layer1Handler.ts:605-607`); operator refusals never reach the browser (`layer1Handler.ts:458-474`, `web_bridge.cpp:1600-1661`). A: a blob fetch failure renders as empty; the native table has no error branch |
| `state-undo-over-confirm` | M | review | Fail | V: Reset Layout runs with neither undo nor confirmation (`workbenchStore.ts:327-334`). A: so does Clear All Notifications; "Replace user profiles?" confirms a restorable action with "Confirm". Document edits and the save dialog are right |
| `state-error-message` | M | review | Fail | A: 7 of 54 sampled messages have all three parts; raw exception text is shown in five places |
| `state-action-labels` | S | review | Partial | A: product dialogs name their verb; host dialogs default to OK and Cancel. V: a two-choice discard is "Discard Changes" on the web tab prompt (`editorController.ts:427`) and "Discard" on the bridge's New Document dialog (`studio_web_bridge.cpp:305`) |
| `state-provenance` | M | visual | Partial | Agent approvals, override and undo groups are strong; property key states are shown. A: no capability-limit text; stale data is unmarked |
| `state-contextual-help` | S | review | Pass | Inline hints, shortcut tooltips, a `?` palette provider, no tour |
| `state-boundary-data` | M | auto | Partial | Tables are windowed and say "N of M rows". A: web collection, scatter and log are not windowed; four silent caps (500 matches, 128 labels, 64 thumbnails, 100 notifications) |

## 4. Rendered evidence

Rendered today, 1440 x 900 at 1x, in Dark 2026 and Light 2026: the web frontend served by the built Studio through its web bridge (default workbench empty and populated, command palette, New Document dialog, Settings, theme picker, View menu; Notification Center and the Controls empty state in light only), and four offscreen frames of native Studio. Layouts were exported from the DOM and scored with the rules' `tools/measure.py`.

Studio publishes no Jobs or Table view (`publish_table` and `publish_jobs` are called only by the bridge and its test), so those two views were rendered from the real web build fed by a scratch host with invented rows and jobs. Findings from them are marked "synthetic data".

Not rendered: the high-contrast themes, the 2D viewport, the node graph, other window sizes and scale factors, hover and pressed states (bar one toggle), and the native palette, dialog and Settings. Native frames were looked at, not measured.

What the render added to the static read:

| Finding | Rule | Detail |
| --- | --- | --- |
| No focus indicator on the light primary button | `state-focus-visible` | Ring, fill and border are all #0069cc; focus changes 12 pixels. Dark: 1.27:1. On the destructive button the ring replaces the red border |
| Dialog title cut mid-glyph | `type-title-priority` | "New Document" at weight 600 is painted 93 px wide in a box the browser measured at 89.8 px; the heading clips it and its ellipsis never triggers. Probable cause: the browser measures with a face that has no real 600 (see I4) while the text engine draws Semibold |
| Buttons that read as plain text | `shape-signifiers` | Dark 2026 only: "Add Track", "Add Clip", the sequence selector. In the same theme the Jobs card's "Cancel" has a border |
| User text spacing reaches under half the labels | `type-spacing-override` | Labels are bitmaps from the web's own text engine, re-shaped on resize, visibility or DOM change, not on a style change. Runs that did re-shape grew as expected and nothing painted was cut |
| 140 of 215 targets under 24 px | `state-target-size` | 22 px rows, buttons and fields; 16 x 16 timeline toggles and key markers; 21 px status items; 20 px command centre |
| Surface steps of 1.04 to 1.15 | `depth-figure-ground` | Every popup is opaque and bordered, but the dark shadow is 1-2 levels of 255 and menus have none |
| Focus jumps after a theme change | `state-no-focus-stealing` | Choosing a theme card leaves focus on the File menu button |
| View menu is as tall as the window | `state-navigation-shape` | 31 entries, 857 px; at 900 px height its last entry is cut by the popup's own edge. Scrolling was not tested |
| Routine commands are fast | `time-command-speed` | 65, 38 and 168 ms median for palette, side bar and theme |
| A failed job looks like a running one | `state-operational-states` | Same bar colour; the bar is grey in dark and accent blue in light (synthetic data) |

## 5. Principle measures

The rules' `tools/measure.py` scores a layout from 0 to 1 on each principle. These are the first scores for this product, from a DOM export written for this audit, so they are a baseline, not a verdict.

| Principle | Grade | Pass mark | 17 Studio screens | 4 Jobs and Table screens (synthetic data) |
| --- | --- | --- | --- | --- |
| Alignment | formal | none | 1.00 | 0.98-1.00 |
| Proximity | formal | 0.33 | 0.00-0.30 | 0.00-0.18 |
| Contrast | grounded | 1.0 | 0.92-0.99 | 0.97-0.99 |
| Emphasis | heuristic | none | 0.00 | 0.04-0.25 |
| Proportion | grounded | 1.0 | 0.38-0.55 | 0.33-0.67 |
| Balance | formal | none | 0.62-0.95 | 0.62-0.86 |
| Repetition | formal | 1.0 | 0.84-1.00 | 0.89-0.99 |
| Rhythm | formal | none | 0.16-0.24 | 0.21-0.43 |
| Unity | formal | none | 0.00-0.67 | 0.00-0.54 |
| Hierarchy, Movement, Feedback, Forgiveness | | | no input | no input |

How to read them:

- Contrast and Proportion are the two grounded measures and both miss their mark on every screen. Proportion restates decisions D1 and D3: it counts 13 px text against the 14 px floor and 22 px targets against the minimum. Contrast counts disabled controls, which WCAG exempts; the enabled failures are listed under `color-contrast`.
- Emphasis is 0.00 on Studio screens because two equally sized focusable containers tie for the most prominent item. That is a property of the export, not of the design.
- Proximity, Rhythm and Unity depend on how the export assigns items to groups, which has not been validated against the rules' examples.
- The last four need reading order, ranks, timed events and an action list, which the export did not carry. Plan I11 adds the event export.

## 6. Decisions for the owner

Each is a place where a product value and a rule disagree and the fix is a choice, not a defect. The gate in I1 records the answer in `tools/design_rules/baseline.yaml`.

| # | Disagreement | Options | Recommendation |
| --- | --- | --- | --- |
| D1 | Body text is 13 px; the floor is 14.1 px (`type-body-size`, should) | Waive for VS Code parity, or make the default text size 14 px | Waive. The text-size setting already exists, and 14 px breaks the parity fixtures |
| D2 | 12 px and 13 px are told apart by size alone (`type-scale-step`, should) | Waive, or retire `--font-small` in favour of body in muted ink or caption | Retire it over time: it serves Repetition and removes 52 uses of a near-duplicate. Not planned yet |
| D3 | Rows and controls are 22 px (`state-target-size` and `space-grid`, both must) | Keep 22 px and widen hit areas where possible (I7), or move rows to 24 px | Keep 22 px, do I7, and waive the stacked-row case. Moving to 24 px is the only full fix and gives up VS Code metric parity |
| D4 | Dark ink has luminance 0.52; the rule wants about 0.8 (`color-polarity`, should, chosen) | Waive, or lighten the theme's foreground | Waive. Contrast is 10.1:1, and the rule's own evidence note says the benefit of a particular off-white is not quantified |
| D5 | Dark-theme graded faces have sub-pixel stems at 1x (`type-stem-floor`, must) | Gate each face by device pixel ratio (I4), or keep the current look and waive | Gate, after comparing before and after captures. This reverses a deliberate choice, so it needs sign-off. The visible effect should be small: Studio's text layer paints most labels with ungraded Plex, so the graded faces show only in focused fields and where the layer is absent. With the gate, Windows scaling of 100% and 125% shows no graded text, 150% only muted inset labels, 175% and 200% most of it |
| D6 | Plex Regular is 0.96 device px at 12 px and less below (`type-stem-floor`, must) | Waive, or raise every text size to 13 px or more | Waive and fix the rule (see 2.2 item 3): no regular-weight UI sans meets the formula at 11 px on a 1x display |
| D7 | Capital labels are untracked (`type-tracking`, should, convention) | Add one tracking token for capital labels, or waive | Add the token: two rules per frontend, no layout risk. Not planned yet |
| D8 | CI needs the rule graph, which lives outside the repo and outside git | Vendor a copy, add a submodule, or check it out in CI | Put the rules under git first; then a submodule. I1 works with any of the three |
| D9 | Buttons that do not look like buttons (`shape-signifiers`, must). In Dark 2026 the secondary button's fill is transparent and one web rule sets its edge to zero width outside high-contrast themes (`viewControls.css:105-109`), so "Add Track" and "Add Clip" are drawn as plain text; seven chrome buttons and each Settings row's Reset appear only on hover | Always draw the edge, in the role token the Jobs card's button already uses; or waive. Separately: show hover-only buttons at rest in muted ink, or waive them for VS Code parity | Draw the edge (I3 Task 8, optional): the two themes and the two button classes already disagree with each other. Waive the hover-only buttons: they match VS Code and are reachable from the keyboard |

### 6.1 Decisions taken (2026-12-19)

The owner delegated these choices ("just make the universal optimal decision for me"). Each follows the recommendation in the table above. Every plan is implemented as its own run of commits on the branch `design-rules-implementation`, so any one of them can be dropped without the others.

| # | Decision | Effect on the plans |
| --- | --- | --- |
| D1 | Waive: body text stays 13 px | Baseline entry `waived` (I1) |
| D2 | Accept for now; retiring `--font-small` stays in the backlog | Baseline entries `waived` (I1) |
| D3 | Rows and controls stay 22 px; hit areas widen | I7 Tasks 1 to 7 run, Task 8 does not; baseline entries `waived` |
| D4 | Waive: dark ink stays as the theme defines it | Baseline entry `waived` |
| D5 | Gate each graded block at its stem floor | I4 Tasks 7 and 8 run after the captures of Task 1 are compared |
| D6 | Waive: Plex Regular stays at 9 to 12 px | Baseline entries `waived` |
| D7 | Add a tracking token for capital labels, later | Backlog; no plan yet |
| D8 | The rules stay a sibling folder for now. A submodule needs a remote for the rules, which only the owner can create | The gate skips where the folder is absent; I1 Task 5 Step 7 (the CI checkout) waits |
| D9 | Secondary buttons draw an edge in every theme; hover-only chrome buttons stay as they are | I3 Task 8 runs |

Execution: subagent-driven, in the order given under "Order and shared files".

## 7. Improvements

Each improvement names the principle it serves, the rules it closes, the cause it removes, and how the result is verified. All follow the rule set's convention: fix the shared token, layout or renderer logic, not one component.

| # | Improvement | Principle | Rules closed (must unless marked) | Plan |
| --- | --- | --- | --- | --- |
| I1 | Design-rules gate | Repetition, Unity | makes every `auto` rule with a number checkable; `space-grid`, `state-target-size`, `type-stem-floor` as ratchets | `plans/2026-12-19-design-rules-gate.md` |
| I2 | Truthful connection and command state (web) | Feedback | `state-operational-states`, `state-error-message` | `plans/2026-12-19-web-operational-truth.md` |
| I3 | Contrast and focus by construction | Contrast | `color-contrast`, `state-focus-visible`, `color-not-alone`; part of `shape-signifiers` if D9 is accepted | `plans/2026-12-19-contrast-and-focus.md` |
| I4 | Real weights and a stem floor | Contrast, Hierarchy | `type-families`, `type-stem-floor`; `type-weight-before-size` (should) | `plans/2026-12-19-type-weights-and-stem-floor.md` |
| I5 | Accessibility coverage by registration | Forgiveness | `state-accessible-names` | `plans/2026-12-19-accessibility-coverage.md` |
| I6 | One shortcut table, complete keyboard paths | Forgiveness, Repetition | `state-keyboard`; `state-platform-conventions`, `state-accelerators`, `state-reversible-canvas` (should) | `plans/2026-12-19-keyboard-parity.md` |
| I7 | Hit areas and density on the grid | Proportion, Rhythm | `state-target-size`, `space-grid` (compact density) | `plans/2026-12-19-hit-targets-and-density.md` |
| I8 | Reversible actions and durable view state | Forgiveness | `state-undo-over-confirm`, `state-persistence`; `state-action-labels` (should) | `plans/2026-12-19-reversible-actions-and-persistence.md` |
| I9 | Errors and empty states with a fixed shape | Feedback | `state-error-message`, `state-operational-states`, `state-empty` | `plans/2026-12-19-structured-user-errors.md` |
| I10 | One selection everywhere, and a way back | Unity, Movement | `state-single-selection`, `state-orientation`; `state-direct-links`, `state-stable-nouns` (should) | `plans/2026-12-19-selection-and-orientation.md` |
| I11 | Indicators matched to the wait | Feedback | `time-response-tiers`, `state-operational-states` (unknown progress); `time-command-speed` (should) | `plans/2026-12-19-response-tiers.md` |

### I1 Design-rules gate

Cause: the rules live outside the repo with their own checker and nothing here runs it. The project's parity checklist claims contrast and target coverage that the rules' checker contradicts.

Mechanism: a generated product profile (`tools/design_rules/rmlui_visual.yaml`) built from the sources of truth (tokens, font files, theme source) plus a small hand-written input file for what cannot be derived. A checker imports the rules' `check_profile`, adds three product checks (grid, pointer targets, stems per face), and compares the result with a baseline file. A new disagreement fails the build; so does a baseline entry that no longer occurs. Every baseline entry carries a decision: waived, fix-planned or undecided.

Verified by: the gate itself in CTest and CI.

### I2 Truthful connection and command state (web)

Cause: the browser's command channel is fire-and-forget and the connection has three phases, so the frontend cannot tell working from dead or refused.

Mechanism: one connection state with a terminal `failed` phase and a reason, from the socket worker to every view; the bridge answers job commands and action invokes that carry a `requestId` and advertises that on the handshake, so an older host is never reported as unanswered; every state-changing command is tracked to one of ok, refused, timeout or offline (10 s limit); one notifier turns a non-ok outcome into a three-part message; views bound to host data read one `live` signal and show a stale banner with their commands disabled, and the 3D scene stays on screen while disconnected; a UI config that cannot be read raises a warning instead of silently falling back.

Verified by: deno tests on the worker, the registry and the views, and a bridge test for the replies. Unknown job progress and the cue for a pending table query belong to I11.

### I3 Contrast and focus by construction

Cause: components use raw theme IDs where contrast-repairing role tokens already exist; the focus ring is one colour that can equal a button's fill; the contrast gate samples a hand-picked few pairs.

Mechanism: a declared contrast-pair manifest (`tests/parity/contrast_pairs.json`) evaluated by each frontend's own colour resolver in the four built-in themes and, for role tokens, the nine bundled ones; a sheet scan that bans the raw theme IDs the failing rules used (placeholder, field and dropdown borders, list outlines, the warning icon, `focusBorder` in focus rules); six new role tokens that pick the first candidate reaching the minimum on every surface they are drawn on (focus ring, its inner line, muted icon, warning icon, alert badge, toolbar text); an inner line on filled controls so the ring is visible against the fill, drawn without changing geometry; a one-border-width rail for selection in flat lists and tables; a different glyph for animated keys and a ring for keyed ones.

Verified by: the manifest tests in both frontends, which fail before the sheet changes and pass after, and a native pixel test of the focused primary button. An optional last task gives every secondary text button an edge (D9); field and dropdown edges reach 3:1 through the manifest's `field-edge` row, which also gives the timeline's sequence selector a visible boundary. Visible changes to sign off: the Dark 2026 focus ring becomes opaque, and the Light 2026 warning icon becomes the theme's olive `charts.yellow` because no registered amber reaches 3:1 there.

### I4 Real weights and a stem floor

Cause: Studio registers one face; the web's default family declares one weight; graded faces are switched on by a query that selects exactly the resolutions where their stems are sub-pixel.

Mechanism: Studio finds the Semibold file beside its Regular one and registers it in the existing bold slot (no public API change); the Quick Pick shadow becomes a real weight; the web's default family declares Semibold for 600 to 700, which also makes the browser lay out bold text with the advances the text layer paints (the cause of the clipped dialog title); a static gate in each frontend requires every `font-weight` to resolve to a declared face; `tools/typography/generate.py` measures each graded block's stem and derives the device pixel ratio at which it reaches one device pixel at the smallest size it is used (1.34, 1.69, 1.70 and 1.93 dppx), and the generated CSS switches each block on only at or above that ratio. The inset graded family needs 2.20 dppx, above the 2 dppx cap, and is removed.

Verified by: a font-engine test, the two static gates, the generator's own tests, and a browser check at five pixel ratios. The first task produces before and after captures; the two tasks that change the graded faces wait for sign-off (D5), the rest do not.

### I5 Accessibility coverage by registration

Cause: accessibility is opt-in per module and Studio assembles the frame from a hand-written list.

Mechanism: the view registry every pane already goes through gains two optional callbacks with the signatures the timeline and objects table already use, and the controller builds the frame by iterating registered views; Properties, Controls, the 2D viewport, the 3D viewport and floating windows gain contributions; the web's 3D canvas states the selection, its 2D features become a hidden list, and the menubar gets its role; job rows in both frontends announce state changes, not each percent.

Verified by: a Studio check that enumerates registered views and fails when one contributes nothing or a node lacks a name or usable bounds. A real screen-reader pass stays manual.

### I6 One shortcut table, complete keyboard paths

Cause: each frontend defines its bindings separately and nothing compares them; drags have no shared cancel path.

Mechanism: a shared fixture (`tests/parity/shortcuts.json`) that each frontend's test checks against its real keymap; native gains Ctrl+Y, Delete, Backspace and Select All behind a focus scope so they never fire while typing; dock sashes gain a keyboard path in the framework; Escape cancels a web gizmo drag and discards the undo step it had already committed (an additive protocol operation); selected timeline keys and clips nudge one frame with `,` and `.` (every arrow chord is taken); 2D features can be focused and selected from the keyboard.

Verified by: the parity tests and one test per cancelled drag.

### I7 Hit areas and density on the grid

Cause: a control's hit area is its visual box, the visual boxes are pinned to VS Code metrics, and the tests pin heights instead of asserting a minimum; compact density multiplies by 0.8 and rounds.

Mechanism: a minimum-target token (24 dp, 44 dp for coarse pointers on web) and one hit-area mechanism per frontend, applied to twisties, timeline toggles, the filter clear button, swatches, sashes and dropdown options; compact density steps one stop down the named spacing scale instead of multiplying; the shared fixture declares a minimum hit size per archetype and both harnesses probe it.

Verified by: the extended fixture in default and compact density. Leaves D3 open.

### I8 Reversible actions and durable view state

Cause: layout and chrome mutations bypass the undo stack; view state lives in component signals or process memory; no inventory says how each command is made safe.

Mechanism: destructive layout and chrome commands snapshot first, run immediately, and offer a dedicated undo command in a notification and in the palette (the document undo stack is not reused: it drives the save prompt and is cleared with the document); restorable actions stop asking for confirmation; a two-choice discard says "Discard Changes" everywhere while the save prompt keeps the platform's Save / Don't Save / Cancel; tree expansion and filter text move into the workbench store; native layout and tabs persist to disk; a parity fixture (`tests/parity/action_safety.json`) lists every state-changing command as undoable, confirmed or harmless, and a test fails when a registered command is missing from it.

Verified by: the inventory test in both frontends and round-trip tests for each snapshot.

### I9 Errors and empty states with a fixed shape

Cause: user-facing messages are free-form strings at each call site and exception text passes straight through; a failed load can fall into the "no data" branch.

Mechanism: one message shape in C++ and TypeScript (what happened, why or reach, next step, details); one adapter per language from a caught exception; view state as an explicit set (loading, empty with reason and action, partial, stale, failed) applied to every data view; empty-state text in a parity fixture; a static gate that forbids assigning exception text to a user-visible field outside the adapter, with the eleven sites not migrated here held in a baseline that may only shrink.

Verified by: the fixture tests and the static gate.

### I10 One selection everywhere, and a way back

Cause: selection is canonical in the model but each view chooses its own projection, and two are missing: the canvas has none for a group and Studio has no breadcrumb projection. View names are typed separately in each frontend.

Mechanism: one pure projection per frontend, pinned to a shared fixture, marks every descendant of a selected group and yields one bounds outline; each frontend derives the selection path from the document and selection it already holds (the protocol carries no breadcrumb field and gains none) and shows it as clickable crumbs, with a root crumb that clears the selection; the 2D viewport and timeline gain a user Fit command; native 2D zoom is clamped like the web's; a vocabulary fixture fixes one name per view and command, and the camera command becomes "Reset Camera".

Verified by: projection tests on a shared scene fixture and title assertions against the vocabulary.

### I11 Indicators matched to the wait

Cause: waiting is handled per view with ad-hoc constants and the job model has no field for the long tier.

Mechanism: one wait-tier helper per frontend with the rule's thresholds in one shared place, a delayed onset and a minimum display time; an optional ETA, an explicit indeterminate flag and a retryable flag on the job model through the bridge and web view (the fraction stays on the wire, because deployed web peers reject a job without one); an ETA estimated from the observed rate when the host gives none; a bounded in-memory record of command durations with an export in the rules' event format, which gives the Feedback measure real input without wall-clock assertions in tests.

Verified by: fake-clock tests in both frontends.

### Order and shared files

The eleven plans are not independent pieces of code. Seven of them edit `apps/studio/src/studio.cpp`, five edit the 2D viewport view in each frontend, and four edit `JobsView.tsx`, `TableView.tsx` and `workbenchChrome.css`. Run them one at a time on one tree, in this order:

I1, I2, I9, I11, I3, I5, I6, I7, I8, I10, I4.

I1 is first because it turns every later fix into a baseline entry that disappears. I2, I9 and I11 are the Feedback chain and depend on each other in that order. I3 precedes I7 (same sheets). I4 is last because two of its tasks wait on D5; its first six tasks can run at any point. I3 Task 8 waits on D9, and I7 Task 8 on D3.

Where two plans change the same behaviour, one owns it:

- Unknown job progress and the cue for a pending table query: I11. I2 touches neither.
- The web Jobs command lock: I2 (it follows the command's outcome). I11 converts only the dialog lock and the assistant timer.
- The 10 s limit: I11's fixture. I2 defines `ATTENTION_LIMIT_MS`; I11 makes it an alias and asserts the two are equal.
- Connection and command-outcome messages: I2. Every other user-facing error and empty state: I9.
- The Jobs loading text ("Loading jobs…", a real ellipsis): I9.
- The text of discard prompts: I8. The save prompt keeps Save / Don't Save / Cancel.
- The names "Reset Camera" and "Reset View Location": I10.
- The stem-floor entries of the I1 baseline: I4 Task 7 removes them and the three graded faces from the gate's inputs.

Files named by the most plans (from the plans' own file lists):

| File | Plans |
| --- | --- |
| `apps/studio/src/studio.cpp` | I4, I5, I6, I8, I9, I10, I11 |
| `web/src/workbench/views/workbenchViews.test.tsx` | I2, I3, I5, I8, I9, I10, I11 |
| `tests/workbench_views_test.cpp` | I3, I5, I6, I7, I9, I11 |
| `Viewport2DView.tsx`, `viewport2d_view.cpp` | I5, I6, I9, I10, I11 |
| `apps/studio/src/studio_check.cpp` | I4, I5, I6, I8, I10 |
| `JobsView.tsx` | I2, I5, I9, I11 |
| `TableView.tsx` | I2, I7, I9, I11 |
| `renderWorkbenchView.tsx` | I2, I8, I9, I11 |
| `workbenchChrome.css` | I2, I3, I7, I11 |
| `CollectionView.tsx` | I7, I8, I9, I11 |
| `AnimationTracks.tsx` | I6, I7, I8, I10 |
| `web_bridge.cpp`, `layer1Messages.ts` | I2, I6, I11 |
| `default_stylesheet.hpp`, `viewControls.css` | I3, I7 and one other |

Each plan was written against the tree as it is today. Line numbers cited by a later plan move once an earlier one lands; every citation also names the rule, function or test, which is what to search for. Expected test output in the plans is derived from reading the code: nothing was built or run while writing them.

## 8. Backlog (not planned)

| Item | Rules | Note |
| --- | --- | --- |
| Node graph conformance | `space-no-overlap`, `shape-anchor-inset`, `shape-dense-graph`, `shape-groups`, `space-card-height`, `space-aspect-ratio`, `type-card-tiers`, `shape-identity-cue` | The module is in active, uncommitted development. Concrete fixes: measure text instead of estimating from byte counts; inset anchors by radius plus port radius; trigger dimming at more than 3n - 6 edges; cancel drags on Escape; coalesce drag events; assert layer order in a test |
| Middle elision for paths | `type-path-truncation` | A fifth mode in the text engine and a matching web utility |
| Prose line height and measure | `type-line-height`, `type-measure` | A prose line-height token and a character cap on pane prose |
| Title protection | `type-title-priority` | Cap native badges; tooltips on truncated native rows and tabs |
| Remaining signifiers | `shape-signifiers` | A grip on sashes at rest or on hover (I7 widens the grab area but draws nothing); a sort affordance on sortable table headers; the file-picker Browse button, which does nothing in shipped hosts |
| Bitmap text and user style overrides | `type-spacing-override` | The web text engine re-shapes on resize, not on a style change, and never reads word spacing: 41 of 64 runs ignore a text-spacing override. Re-shape on a computed-style change, or fall back to DOM text when an override is detected |
| Long menus | `state-navigation-shape` | The View menu has 31 entries and is 857 px high; its last entry is cut off in a 900 px window. Group into submenus or confirm the menu scrolls |
| Focus after a theme change | `state-no-focus-stealing` | Choosing a theme card moves focus to the File menu; return it to the card |
| Native unknown progress | `state-operational-states` | `jobs_view_pane.cpp:78` and `core/jobs/src/jobs.cpp:33` treat a non-finite fraction as zero; I11 Task 6 adds the field, these two readers should use it |
| Windowing and truncation notices | `state-boundary-data` | Window web collection, scatter and log; state every cap |
| Viewport overlay colours | `color-tokens`, `color-not-alone` | Theme the gizmo, guide and label colours; outline 3D selection |
| Drag frame time | `time-direct-manipulation` | Cache 2D vector tessellation across camera changes; measure with the I11 recorder |
| Usability sessions | `time-first-glance` | The one rule only users can verify |
| Layout export for `tools/measure.py` | all 13 principle measures | Section 5 shows it is feasible from the web DOM |
| Icon stroke | proposed `shape-icons` | The icon subset is weight 300 with a 0.054 em stroke: 0.87 device px at 16 dp at 1x. Needs the upstream variable font to pick the weight that clears one pixel |
| Bold in the graded fallback families | `type-families` | The four graded web families other than the removed inset one declare 400 only, so bold text that falls back to them still collapses to Regular |
| Proposed rules already met or cheap | `time-motion` (met), `state-hover-content`, `state-drag-alternative` (partly I6) | Track when the rule set adopts them |

## 9. Evidence index

- Rules' tool output and the product profile used: `%TEMP%\claude\s\582697088742\scratchpad\reaudit\design_rules\` (scratch; I1 replaces it).
- Renders and layout exports: `%TEMP%\claude\s\582697088742\scratchpad\reaudit\render\` (scratch).
- Colour pair computations from the first pass: `%TEMP%\claude\s\582697088742\scratchpad\color_audit\` (scratch).
