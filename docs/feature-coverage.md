# Feature coverage and roadmap

Reviewed on 2026-12-02, after the creative tools timeline and animation
phase (F1): its first half (F1a), its canvas and the timeline. This page
traces every requirement set for the project to its current state and orders
the remaining work. It complements the approved
[platform architecture design](superpowers/specs/2026-11-29-platform-architecture-design.md),
the completed [foundation plan](superpowers/plans/2026-11-29-platform-foundation.md)
and its [deferred follow-ups](superpowers/plans/2026-11-29-platform-foundation-followups.md),
and the [creative tools design](superpowers/specs/2026-12-01-creative-tools-design.md)
with its completed [F0 plan](superpowers/plans/2026-12-01-creative-tools-f0.md),
the [F1 design](superpowers/specs/2026-12-02-creative-tools-f1-design.md) and
its completed [F1a plan](superpowers/plans/2026-12-02-creative-tools-f1a.md),
[canvas plan](superpowers/plans/2026-12-02-creative-tools-f1-canvas.md) and
[timeline plan](superpowers/plans/2026-12-03-creative-tools-f1b.md).

Status values: **Done** (implemented and tested), **Partial** (usable
foundations, named gaps), **Planned** (designed, not built), **Not started**
(needs a design first).

## Product requirements

| # | Requirement | Status | Evidence | What is missing |
|---|---|---|---|---|
| R1 | Stay a library that applications build on, not the application itself | Done | Ten `core/` targets; installed components `model`, `extensions`, `jobs`, `workbench`; README "Embed in an application" | Install `operators`, `project`, `animation` and `module` once their APIs settle |
| R2 | A workbench as clean as VS Code | Partial | Activity bar, sidebars, Panel, editor groups, Quick Pick, command center, status bar, settings and keybinding editors (see inventory below), drawn with VS Code 1.148.0's color themes, part sizes, title bar, menu bar and icon placement; Material Symbols icons; README "Theming and VS Code parity" | A recorded side-by-side comparison with VS Code (a hand check of each workbench part) |
| R3 | Principled layout, spacing, sizing and color | Done | Metric tokens in `core/workbench/src/design_tokens.cpp` with VS Code's values (22dp rows and controls, 35dp part titles, 48dp activity bar, 16/24dp icons); every color read from a `--vscode-<id>` variable of VS Code's color registry; CTest `design_tokens_literals` rejects literals and role tokens; `design_metric()` for C++ geometry; theme switches checked in the example and the studio | — |
| R4 | Project organized and abstracted ahead of time, with enforced boundaries | Done | `core/{model,operators,jobs,project,animation,extensions,workbench,canvas,gpu_dawn,module}`, `modules/{scene,inspector,timeline,viewport}` and `apps/studio`, each with private `src/`; the `boundaries` CTest rejects undeclared includes and unmapped directories in `core/` and `modules/`, RmlUi, GLFW and Dawn includes where they do not belong, and quoted includes that leave an app's `src/` | — |
| R5 | A written code style standard | Done | `CLAUDE.md` "Code style" and "Design tokens" | — |
| R6 | Blender-level power without Blender's confusion | Partial | `core/operators`: a hierarchical `Document` with cascade removal, change detail, revision, colors, references with integrity checks and times; undoable operators with grouping, drag merging and a saved marker; declared parameter schemas that `describe()` and `list()` return, and `OperatorResult` with refusal reasons (61 `document` and 58 `operators` test cases); an `EvaluatedView` that shows values at a time, which every module reads through; operators registered in `ActionRegistry` so palette, menus and shortcuts share them, and the palette prompts for missing string, number, choice and color parameters. The studio runs the seven `scene` operators from the Outliner, Properties, viewport Ctrl+drag, toolbar, Command Palette, status bar and Ctrl+Z / Ctrl+Shift+Z, edits several selected objects at once in Properties ("Mixed" values, one undo step), keys animated values through the timeline's commit operators, and shows every refusal as a status bar alert | No "adjust last operation" panel; no written UX rules for discoverability and consistency |
| R7 | Background work that never blocks the UI | Done | `core/jobs`: worker pool, progress, cancellation, completions only in `drain()`, a wake callback for hosts that wait for events (12 test cases); Notes Outline Checks and the studio's saves and loads use it | — |
| R8 | Modular UI components like DaVinci Resolve and ComfyUI | Partial | View containers, drag placement, stacked views, portable layouts, extension packages v1–v7 with native providers; the `Module` contract with services, a per-frame tick and the linked `scene`, `inspector`, `timeline` and `viewport` modules; editor-area views that the controller presents as splittable tabs | Workspace pages (phase F1); node graph editor (phase F2) |
| R9 | Built-in video editing | Partial | Primitives: `TextureViewport`, `TimelineAxis`, `TimelineScrubber` in `media_widgets.hpp`; sequences, tracks, clips, channels and keys as document objects with undoable operators (move, trim, split, delete); a timeline view with transport, snapping drags and a key strip on the canvas (`modules/timeline`); `TimeAxis` ticks | Media assets, decoding, media playback with a frame cache and audio sync, a viewer, waveforms and thumbnails, ripple edits, export (phase F4) |
| R10 | 3D rendering with `vispy_vulkan` (Dawn), used from C++ | Partial | `ViewportRenderer` seam with CPU picking; `TestSceneRenderer` draws the document's cubes, with their hierarchy and colors, on the shared Dawn device into `ViewportView`s that the workbench composites without a copy, renders only when something changed, and selects by click and box | The five changes in `vispy_vulkan` that the creative tools design lists, and a renderer on its scene layer (roadmap P2, creative tools phase F3) |
| R11 | One application-owned GPU device, with OpenGL kept for existing hosts | Done | `RenderBackend` seam; the two-argument constructor keeps OpenGL with identical output; opt-in `core/gpu_dawn` (`GpuDevice`, `DawnBackend`); the studio draws the workbench and its viewport on one device | Follow-ups: RmlUi layers, filters and shaders on Dawn; Dawn off Windows |
| R12 | A chat agent like Copilot in VS Code | Not started | Designed as phase F5 of the creative tools design. Prerequisites exist: operators with declared schemas and a listing (undoable agent tools), `OperatorResult` reasons, and jobs (streaming) | Chat panel, provider abstraction, tool generation from schemas, job chunk delivery |
| R13 | C++ core with optional embedded Python | Partial | The core is C++17 and has no Python dependency | Optional scripting module |
| R14 | Existing downstream host keeps configuring and building; coordinated changes, no shims | Partial | Library side done: same target names and include paths; README notes the per-target build-tree includes | The host's matching change is on a local branch and still needs a GUI and tests build |
| R15 | Public, AGPL-3.0-only, under the OpsiClear organisation | Partial | Repository published; history rewritten locally to drop AI co-author trailers and downstream host names | Force-push the rewritten `main`; delete the local backup branches |

## Workbench feature inventory

What a host gets today, compared with VS Code. The README documents each item.

| Area | Available now | Gap |
|---|---|---|
| Layout | Activity bar (side, top, hidden), primary and secondary sidebars, Panel with four alignments, editor area, sashes, grid splits, portable layout snapshots | No OS-level floating windows: one GLFW window and one RmlUi runtime (`ViewArea::Floating` exists only in the model) |
| Views | Containers, tabbed or stacked views, drag and keyboard placement, move targets, compact headers with overflow menus | — |
| Editors | `EditorGroups<Id>` with N-way splits, pin, reorder, cross-group drag, close and dirty markers, for hosts that draw their own editors; `WorkbenchController` editor-area views with tab strips, sashes, a tab menu and split copies through `duplicate`, placed by `place_editors()` | No text or code editor component; editor-area tabs are not persisted |
| Commands | `ActionRegistry` with `when` and `enablement` clauses, context keys, captured action targets, palette and menu placement | — |
| Quick Pick | Command Palette, Quick Open, menus, multi-select, Unicode case folding, IME caret | — |
| Title bar | VS Code's custom title bar on Windows (`TitleBar::Custom`): app icon, menu bar with keyboard and Alt handling and a collapsed form, command center pill with compact captions, layout controls, window controls with snap layouts; the same bar inside the client area elsewhere | Custom caption only on Windows; no menu mnemonics or submenus |
| Settings and keys | `PreferencesEditor` for typed settings and layered shortcut profiles, chord recording, conflict handling | — |
| Status bar | Actions with exact targets, alerts, keyboard focus | — |
| Lists and trees | Virtualized collections, tree projection, filtering, controlled multi-select, progress rows, empty and error actions | — |
| Feedback | Overlays (toasts with actions), breadcrumbs, action bars, tooltips | No notification centre or history |
| Extensions | `.rvis.json` packages v1–v7, live providers, native C provider modules, install, update and rollback, package browser | No marketplace |
| Theming | VS Code color themes: built-in Dark 2026, Light 2026 and both high-contrast themes, VS Code theme files and unpacked theme extensions, color customizations, `theme_color()`, `--vscode-*` variables for host sheets, Windows contrast palettes; README guide and migration notes | No theme picker UI; no product icon themes |
| Icons | Embedded Material Symbols subset (90 names) through `$(name)` glyphs and labels; `icon_font()` for other toolkits; manifest `activityIcon`; optional host icon provider with retained meshes | A name outside the subset needs `tools/material_symbols/subset.py` |
| Accessibility | Windows UI Automation for buttons, tabs, collections and Quick Pick, and canvas items as host controls | No macOS or Linux accessibility |
| Localization | Host `Translate` callbacks; localized labels throughout | No bundled translations |
| Platforms | OpenGL 3.3 path documented for Windows, Linux and macOS (4.1 core); opt-in Dawn path on Windows | Dawn off Windows (its SDK export is Windows/MSVC x64 only) |
| Quality gates | 22 CTest tests (token literals, eight boundary checks, operators, document, evaluated_view, jobs, title_bar, time_axis, icons, color_theme, theme_loader, extensions_manifest, property_panel, editor_views, canvas) plus example and Notes `--check` and the installed-SDK build; the Dawn build adds `gpu_dawn`, `module`, `scene`, `inspector`, `inspector_pane`, `scale`, `project`, `animation`, `timeline`, `timeline_dawn`, `viewport`, `studio` and `canvas_backends`, 35 in all; cost cases compare sizes (n against 8n) | No CI; Windows is the only platform exercised recently |

## Architecture spec coverage

| Spec item | Status | Notes |
|---|---|---|
| Goal 1: GPU ownership (`RenderBackend`, `gpu_dawn`, Dawn RmlUi renderer with stencil clip masks) | Done | `core/gpu_dawn`; RmlUi layers, filters and shaders are unsupported, as `DawnBackend`'s class comment lists |
| Goal 2: data, operators and undo | Done | `core/operators` |
| Goal 3: jobs | Done | `core/jobs`; installed component |
| Goal 4: enforced module boundaries | Done | `core/`, `modules/` and `apps/` |
| Goal 5: vertical slice (`viewport`, `inspector`, `studio`) | Done | `modules/{scene,inspector,viewport}`, `apps/studio` |
| `Module` contract, derived from two real consumers | Done | `core/module`; `scene`, `inspector`, `timeline` and `viewport` use it |
| Headless tests and boundary test | Done | 22 CTest tests; the Dawn build adds the headless `module`, `scene`, `inspector`, `scale`, `project` and `animation` |
| Studio `--check` with pixel readback (skips without Vulkan) | Done | CTest `studio`; exits 77 without Vulkan |
| `vispy_vulkan` changes (linkable runtime, external device, render to texture, C++ scene layer) | Not started | Phase 2, in that repository |

## Creative tools F0 coverage

What the foundation phase of the
[creative tools design](superpowers/specs/2026-12-01-creative-tools-design.md)
delivered. The README documents each item.

| F0 item | Status | Evidence | Left for later |
|---|---|---|---|
| Document hierarchy: parent and ordered children, cascade removal in one undo step | Done | `Change::create_child`, `remove`, `move`; `Document::parent`, `children`, `roots`, `is_ancestor`; depth cap `document_max_depth`; Outliner tree; Set Parent and Clear Parent | — |
| `apply` cost, per-object change detail, revision, saved marker | Done | `DocumentChange::changes`, `Document::revision()`, `UndoStack::state()`, `mark_saved()`, `modified()`; cost cases in the `document` test (`many_small_applies_stay_fast`, `one_large_apply_reports_in_linear_time`) | — |
| Color value and an object color | Done | `DocumentColor`, `parse_color()`, `format_color()`; `object.set_color`, `default_object_color`; the viewport draws each color | Alpha is stored but the test renderer draws cubes opaque |
| `Document::replace` | Done | Clears undo, raises the revision, notifies with `replaced`; drafts, prompts and drags end on a replace | — |
| Project files | Done | `core/project`: strict versioned JSON, newer versions refused, migration table with one step (1 → 2), atomic save; studio New, Open, Save, Save As, Exit with the unsaved question and the "● " marker | A native file dialog (paths come from a Quick Pick prompt). Version 2 and its first migration step came with F1a |
| Selection as an ordered set with a primary | Done | `Selection`; Outliner Ctrl, Shift and anchor; Properties multi-edit; viewport tint, click and box selection | — |
| Operator schemas, listing, `OperatorResult`, groups | Done | `OperatorDefinition`, `describe()`, `list()`, `poll()`, `OperatorResult` (`done`, `reason`, `created`, `error`), `OperatorGroup` | Numeric ranges and a "defaults to the context item" flag in schemas |
| Palette parameter prompts | Done | `ParameterPrompt` for string, number, choice and color parameters; `ask()` for host questions; refusals as a status bar alert | — |
| Module services and tick | Partial | `ModuleContext::actions`, `keys`, `translate`; `Module::tick()`; `JobSystem::set_wake()`; the studio waits for events | `ModuleContext::jobs` and `settings`, which have no module consumer yet (F1) |
| Editor-area views | Done | `WorkbenchController::place_editors()`, `duplicate`, `on_close`, `open_editor()`, `close_editor()`, `split_editor()`; the viewport is a splittable editor tab with a Viewport action to reopen it | Persisting editor-area tabs, with the workspace pages of F1 |
| Viewport input and render on change | Partial | Click with a 3 dp slop, Ctrl and Shift modifiers, `B` box selection, CPU picking, `invalidate()` and `needs_render()` | Move and hover events, which wait for a consumer (F3) |
| Vector and color property fields | Done | `PropertyKind::Vector` and `Color`, `PropertyComponent`, the `.property-*` classes | — |

## Creative tools F1a coverage

What the first half of the timeline and animation phase delivered, as the
[F1 design](superpowers/specs/2026-12-02-creative-tools-f1-design.md) and the
[F1a plan](superpowers/plans/2026-12-02-creative-tools-f1a.md) set it out. The
README documents each item. Test names are cases of the CTest test named first;
studio steps are named by their failure-message prefix in
`apps/studio/src/studio_check.cpp`.

| F1a item | Status | Evidence | Left for later |
|---|---|---|---|
| `Selection` as a class: O(1) `contains()`, bulk `replace()` and `add_all()`, a process-wide `revision()`, `prune(document, change)` | Done | `module`: `selection_revision_follows_changes_only`, `bulk_forms_skip_repeats_and_empty_ids`, `prune_from_a_change_matches_a_full_prune`; `scale`: `pruning_one_deleted_object_does_not_walk_the_selection`; studio "Pruned anchor" and "Foreign ID" | — |
| Set-based scene targets, memoized polls, bulk selection | Done | `scale`: `select_all_is_linear`, `delete_of_a_tenth_is_linear`, `repeated_polls_are_memoized`, `a_transform_change_does_not_walk_the_selection`; `scene`: `remembered_polls_follow_the_selection_document_and_item` | — |
| `ObjectTypes`, `ModuleContext::types`, the Outliner's type filter, Select All of shown objects, Set Parent refusing a hidden parent | Done | `module`: `object_types_refuse_bad_registrations`, `shown_objects_cut_hidden_subtrees`; `inspector`: `hidden_types_and_their_subtrees_leave_the_outliner`, `outliner_follows_the_object_types`, `shift_range_and_anchor_skip_hidden_types`; `scene`: `select_all_selects_shown_objects`, `set_parent_refuses_a_hidden_parent`; `scale`: `select_all_of_shown_objects_is_linear`; studio "Type wakes" and "Animation" | — |
| `Document::preorder()` and batched sibling removal | Done | `document`: `preorder_is_cached_and_follows_changes`, `batched_removal_undoes_to_the_same_positions`, `batched_and_one_at_a_time_removal_agree`, `removing_a_tenth_of_many_siblings_is_linear` | — |
| `Ref` and `Time` values and parameter types, `time_limit` | Done | `document`: `equal_ref_and_time_sets_are_no_ops`, `times_compare_and_add`; `operators`: `ref_and_time_parameters_are_typed` | — (`PropertyKind::Time` came with the timeline) |
| Reference integrity, the reverse index, `referrers()` | Done | `document`: `dangling_references_are_refused`, `references_are_judged_on_the_final_state`, `undo_and_redo_keep_references_whole`, `references_agree_with_a_rebuild_in_random_changes`, `referrer_lookup_does_not_scan` | — |
| `remove_with_referrers()` and the scene's Delete | Done | `document`: `remove_with_referrers_takes_chains`, `remove_with_referrers_costs_what_it_removes`; `scene`: `deleting_an_animated_cube_undoes_whole`, `delete_takes_the_referrers_of_hidden_descendants`; studio "Animation" | — |
| Project format version 2: `ref` and `time` tags, migration from version 1, byte-exact fixtures | Done | `project`: `version1_saves_as_version2_unchanged`, `extreme_times_round_trip`, `a_dangling_reference_refuses_the_load`, `version2_fixture_loads`, `reference_and_time_tags_are_strict`; studio "Version 2" and "Open a newer file" | — |
| `EvaluatedView` and `EvaluationProvider`: order, laziness, revision, errors, re-entry | Done | `evaluated_view` (22 cases), among them `higher_order_wins_and_evaluation_is_lazy`, `a_throwing_provider_contributes_nothing`, `reference_overrides_are_refused`, `a_provider_that_uses_its_view_is_refused`, `two_views_never_share_a_revision`, `an_evaluation_is_linear_in_its_overrides` | — |
| `ModuleContext::evaluated`, `evaluated_view()`, `WorldMatrices`; the scene reads through the view | Done | `module`: `evaluated_view_falls_back_to_the_document`; `scene`: `world_matrices_read_the_view`, `scene_operators_read_stored_values`; `scale`: `world_matrices_are_linear` | — |
| The inspector shows evaluated values; driven edits go to the commit operator or are refused | Done | `inspector`: `fields_show_the_evaluated_values`, `driven_edits_refuse_at_any_time`, `an_undriven_commit_ignores_the_time`, `a_driven_commit_runs_the_drivers_commit_operator`; studio "Evaluated" | — (the timeline's provider names commit operators) |
| The viewport draws, picks and drags through the view | Done | `viewport`: `the_renderer_draws_evaluated_transforms`, `picks_use_the_matrices_of_the_drawn_frame`, `a_drag_leaves_out_an_object_driven_without_a_commit_operator`, `a_drag_keys_the_time_of_each_move` (a drag now records each time it moves at); studio "Time redraws" and "Driven drag" | — |
| Groups with a merge key | Done | `operators`: `groups_with_one_merge_key_are_one_step`, `a_commit_with_a_keyed_group_s_key_merges_into_it` | — |
| Animation core: frame rates and component addresses | Done | `animation`: `common_rates_are_exact`, `frames_and_times_round_trip_without_drift`, `negative_times_floor`, `components_address_each_type` | — |
| Key evaluation: constant, linear and bezier segments | Done | `animation`: `single_and_duplicate_keys`, `bezier_follows_its_handles`, `keys_beyond_the_limit_are_ignored`, `lookup_cost_is_logarithmic` | — |
| `AnimationIndex` and `animation_provider()` | Done | `animation`: `clips_tracks_and_mute`, `incremental_index_matches_a_rebuild`, `a_listener_order_cannot_leave_it_stale`, `times_beyond_the_limit_are_ignored`, `a_key_edit_costs_its_clip`, `evaluation_cost_follows_channels` | — |
| `key_property()` | Done | `animation`: `key_property_refuses_in_order_with_an_empty_change`, `key_property_keys_the_channel_that_drives_the_value`, `key_property_grows_a_clip_to_the_sequence_end_or_the_next_clip`, `key_property_keys_beside_overlapping_clips`, `key_property_round_trips_and_undoes_at_random` | — (the other builders came with the timeline) |
| The studio drives its view from the document's animation | Done | The timeline module replaced the interim wiring; studio "Animation" keys a cube with I and checks the Outliner, the viewport, driven edits, undo, save and open | — |

## Creative tools F1 canvas coverage

What the canvas of the timeline and animation phase delivered, as the
[F1 design](superpowers/specs/2026-12-02-creative-tools-f1-design.md) and the
[canvas plan](superpowers/plans/2026-12-02-creative-tools-f1-canvas.md) set it
out. The README section "Canvas" documents each item. Test names are cases of
the CTest test named first; example and studio steps are named by their
failure-message prefix in `examples/workbench.cpp` and
`apps/studio/src/studio_check.cpp`.

| Canvas item | Status | Evidence | Left for later |
|---|---|---|---|
| `core/canvas`, built with the workbench and not installed, with its boundary entry | Done | `boundaries`; the example and the studio link it | Installing it once its API settles |
| `CanvasView`: content in doubles, independent x and y scales, `to_view()`, `to_content()`, zoom about a point, pan | Done | `canvas`: `view_round_trips`, `zoom_keeps_the_anchor_and_y`, `zoom_y_keeps_the_anchor_and_x`, `zoom_clamps_to_the_minimum`, `pan_moves_the_content_with_the_drag`, `zoom_ignores_invalid_input`, `invalid_views_are_refused` | — |
| Layers of immutable items, retained 512 px tiles, culling, snapped and feathered edges, self-clipping | Done | `canvas`: `bad_layers_are_refused`, `layers_draw_by_order_then_name`, `pan_translates_retained_tiles`, `culling_builds_only_visible_items`, `items_cross_tile_edges_without_seams`, `drawing_stays_inside_the_canvas`, `feathered_edges_have_coverage_levels`, `draws_far_from_the_origin`, `selection_rebuilds_its_tiles` | — |
| The vertex cap and its one warning | Done | `canvas`: `dense_tile_stops_at_the_vertex_cap`, `dense_text_stops_at_the_vertex_cap`; `canvas_backends`: `dense_layers_on_dawn` | — |
| Text: font-engine glyphs at their pixel size, at most eight sizes, elision | Done | `canvas`: `text_draws_in_the_document_font`, `text_is_generated_at_its_pixel_size`, `long_text_is_elided`, `text_sizes_stay_bounded`, `fractional_pan_moves_text_by_whole_pixels`, `new_glyphs_refresh_built_tiles`, `elision_keeps_code_points_and_marks`, `text_without_a_font_face_draws_nothing`, `zooming_creates_no_text_sizes` | Zoom-scaled text (F2) |
| Theme colors as color IDs, read each frame; high-contrast outlines; dp ratio changes | Done | `canvas`: `rect_pixels_take_the_theme_color`, `theme_change_reaches_offscreen_tiles`, `high_contrast_outlines_items`, `selection_uses_selected_colors`, `unchanged_selection_costs_a_comparison`, `dp_change_matches_a_fresh_canvas`, `theme_swaps_rebuild_only_for_used_colors`, `broken_variables_log_once_per_sheet`; `design_tokens_literals` scans the canvas sources | — |
| Hit testing | Done | `canvas`: `hit_picks_the_topmost_item`, `hit_matches_drawn_pixels`, `hit_respects_clipping_and_cover`, `hit_costs_follow_nearby_items`, `item_boxes_match_drawn_half_pixels` | — |
| Events: Down, Drag, Up with `cancelled`, Click with `clicks`, Move with its leave, Wheel, Key, Activate, Focus | Done | `canvas`: `pointer_events_report_content_points`, `capture_ends_with_the_gesture`, `wheel_is_reported_and_stopped`, `keys_are_reported_and_enter_activates`, `double_clicks_count_on_one_item`, `moves_report_hover_and_leave`, `moves_keep_their_order`, `hiding_queues_one_leave`, `focus_events_follow_the_element`, `secondary_press_ends_where_the_pointer_leaves`, `destroyed_focused_canvas_reports_the_loss`, `focus_moving_to_a_widget_cancels_the_press` | — |
| `navigate_canvas()`: wheel zoom and pan, drag pan on empty space | Done | `canvas`: `navigation_zooms_about_the_pointer`, `navigation_reports_what_it_consumed`, `cancelled_drags_do_not_pan_further`; example "Canvas"; studio "Timeline view" | — |
| Keyboard navigation between items | Done | `canvas`: `neighbors_step_by_position_within_a_row`, `neighbor_steps_cost_the_row`; example "Canvas"; studio "Timeline view" (Ctrl with the arrows) | — |
| Item widgets for visible items | Done | `canvas`: `widgets_exist_only_for_visible_items`, `widget_follows_its_item_while_panning`, `focused_widget_survives_culling`, `mouse_down_on_a_widget_is_not_a_canvas_press`, `widget_builder_cannot_change_the_canvas`, `throwing_widget_builder_is_logged_once`, `widgets_follow_a_layout_move`, `widgets_are_clipped_at_every_edge`; example "Canvas" (the diagnostics widget on clip 0, clipped at the canvas's edge) | — |
| Accessibility through the host frame | Done | `canvas`: `visible_named_items_are_published`, `publishing_costs_the_visible_items`, `focus_is_published_while_the_canvas_has_it`, `requests_map_to_events`, `list_focus_request_focuses_the_canvas`, `canvas_ids_cannot_collide`, `blurring_the_content_context_ends_the_focus_claim`; studio "Timeline view" (published controls, routed requests, focus moving to the workbench and back) and "Timeline menus" (a press on content that takes no focus cancelling the return) | — |
| The same picture on OpenGL and Dawn | Done | `canvas_backends`: `same_picture_on_both_renderers`, `comparison_catches_real_differences` | — |
| Cost at 10,000 items, counted | Done | `canvas`: `scale_10000_items` | — |
| Consumers: the diagnostics scene as a fixture, and the timeline | Done | `canvas`: `diagnostics_scene_follows_its_contract`; example "Canvas"; the timeline draws its ruler and rows on the canvas, and the studio's Canvas Diagnostics view is gone | — |

## Creative tools F1 timeline coverage

What the second half of the timeline and animation phase delivered, as the
[F1 design](superpowers/specs/2026-12-02-creative-tools-f1-design.md) and the
[timeline plan](superpowers/plans/2026-12-03-creative-tools-f1b.md) set it
out. The README sections "Animation core", "Modules", "Timeline", "Studio" and
"Migrating from earlier releases" document each item. Test names are cases of
the CTest test named first; example and studio steps are named by their
failure-message prefix in `examples/workbench.cpp` and
`apps/studio/src/studio_check.cpp`. Animation follows Blender.

| Timeline item | Status | Evidence | Left for later |
|---|---|---|---|
| `commit_value()`, `AnimationIndex::value()` and `animates()`, `time_at()`, names per type | Done | `animation`: `commit_keys_changed_animated_components_and_stores_the_rest`, `commit_of_the_shown_value_changes_nothing`, `commit_refuses_in_key_propertys_order`, `commit_keys_what_a_grown_clip_would_change`, `commit_value_round_trips_at_random`, `value_and_animates_read_one_sequence`, `time_at_rounds_to_the_nearest_flick`, `new_animation_objects_are_named_per_type` | — |
| Structure builders: sequences, tracks, clips, split, delete; Add Clip without room on a new track | Done | `animation`: `add_sequence_holds_one_animation_track`, `structure_edits_refuse_at_the_time_limit`, `add_clip_without_room_goes_on_a_new_track_above`, `clips_on_one_track_cannot_overlap`, `split_keeps_every_value`, `delete_carries_and_drops_empty_channels`, `structure_edits_reach_a_live_index_and_undo_exactly` | Ripple edits (F4) |
| Key builders, Bezier keys with flat third handles, the nearest key time | Done | `animation`: `new_keys_are_bezier_with_flat_third_handles`, `flat_segments_stay_between_their_values`, `bezier_gets_flat_third_handles`, `key_edits_refuse_at_the_time_limit`, `key_times_judge_the_end_state`, `moved_keys_never_share_a_time_at_random`, `adjacent_key_times_step_to_what_the_timeline_shows` | Auto-key, keying sets, "Clean Keys", cyclic extrapolation |
| Spatial object types in the scene, Properties and the viewport | Done | `module`: `unregistered_types_are_spatial`; `scene`: `spatial_operators_skip_or_refuse_other_types`, `parenting_skips_or_refuses_other_types`, `set_parent_refuses_a_non_spatial_parent_before_a_hidden_one`, `a_non_spatial_ancestor_carries_nothing`; `inspector`: `properties_show_spatial_fields_for_spatial_objects`; `viewport`: `ctrl_drag_measures_from_the_last_spatial_member`; studio "Type registry" and "Select All drag" | — |
| `TimeAxis` in the installed `model` | Done | `time_axis` (15 cases), among them `ticks_step_through_frames_seconds_and_minutes`, `every_step_of_the_ladder_and_its_majors`, `a_tick_keeps_its_index_across_pans`, `tick_cost_follows_the_ticks_not_the_range` | — |
| Scrubber theme colors | Done | example `verify_scrubber()` in several themes | — |
| `PropertyKind::Time`, key states and buttons, four icons | Done | `property_panel`: `time_fields_draft_frames_and_validate_flicks`, `typed_frames_land_in_their_frames_at_inexact_rates`, `long_time_drafts_are_refused_by_length`, `key_buttons_follow_the_key_state`, `existing_initializers_still_compile`; `icons`; example `verify_property_fields()` | A `Translate` hook for the property panel's built-in strings |
| `modules/timeline`: types, the provider and the commit operators; edits during playback | Done | `timeline`: `attach_registers_types_and_the_provider`, `driven_commits_key_through_the_timeline`, `a_group_of_commits_never_stops_halfway`, `a_driven_edit_records_while_playing_and_seeks_when_paused`, `asking_for_the_commit_operator_never_pauses`, `a_refused_commit_does_not_pause` | — |
| Timeline operators and the timeline selection | Done | `timeline`: `every_timeline_operator_is_one_undoable_step`, `operators_act_on_the_timeline_selection`, `set_key_time_keeps_the_keys_of_a_channel_apart`, `timeline_operators_declare_what_they_read`, `timeline_operators_refuse_with_the_builders_reasons`, `the_selection_prunes_and_clears_on_replace`, `repeated_polls_are_memoized` | — |
| Transport on a lent clock | Done | `timeline`: `playback_follows_the_clock_on_whole_frames`, `playback_is_exact_after_hours`, `inexact_rates_disable_stepping`, `ticks_ask_for_frames_only_while_playing`, `new_sequences_cover_frames_1_to_250`, `next_and_previous_key_seek` | A playback speed setter; a saved playhead |
| Key buttons in Properties | Done | `inspector`: `key_buttons_show_and_run_the_keying_operator`, `key_states_come_from_the_shown_object`, `keying_a_field_keys_every_spatial_object_in_one_step`; `inspector_pane`: `the_pane_follows_the_view_in_its_tick`; studio "Key buttons" and "Key pane" | — |
| Rows and the canvas scene | Done | `timeline`: `rows_follow_tracks_objects_and_properties`, `diamonds_stand_for_keys_at_one_time`, `muted_tracks_and_far_keys`, `scene_ids_escape_document_ids`, `layers_rebuild_what_changed`, `scene_cost_follows_the_keys` | Sticky clip labels, level of detail for sub-pixel clips |
| The timeline view: playhead, ruler, clicks, boxes, keys, headers, picker, accessibility, replace | Done | `timeline` and `timeline_dawn`: `the_view_draws_rows_and_follows_the_playhead`, `clicks_boxes_and_escape_select`, `keys_drive_the_transport_while_focused`, `later_tracks_draw_on_top`, `accessibility_changes_the_timeline_selection`, `replace_resets_the_timeline`, `a_far_key_keeps_hits_cheap`; studio "Timeline view" | Scroll bars |
| Drags: preview, snapping, one commit | Done | `timeline`: `a_drag_previews_without_changing_the_document`, `clip_moves_and_trims_snap_and_clamp`, `interrupted_drags_change_nothing`, `a_drag_of_many_keys_commits_once`, `a_key_dropped_onto_another_replaces_it_until_undo` | Live viewport feedback during key drags |
| Key strip and context menu | Done | `timeline`: `the_key_strip_shows_and_commits`, `commit_draft_commits_the_strip_now`, `a_right_click_raises_the_context_menu`, `the_menu_key_raises_the_menu`, `a_menu_anchor_follows_the_framebuffer_scale`; studio "Timeline menus" and "Strip drafts" | The curve editor |
| The viewport records a Ctrl+drag during playback; Escape or a lost focus takes it back | Done | `viewport`: `a_drag_while_playing_records_from_the_curve_it_began_with`, `a_cancelled_drag_takes_back_what_it_recorded`; `operators`: `discard_takes_back_a_gesture_without_a_trace`, `discard_restores_the_redo_history`; `evaluated_view`: `a_bound_view_reads_a_copy_as_it_stood`; studio "Timeline" | A drag start that copies less than the whole document |
| The studio attaches the timeline; done-when | Done | studio "Animation", "Timeline", "Timeline files" and the teardown probe | Workspace pages, persisted editor-area tabs |

## Roadmap

Each phase gets its own design or plan, then subagent-driven execution with
review. Phase 1 unblocks every later phase. After the `Module` contract lands,
phases 3, 5 and 6 can run alongside phase 2.

```
P0 housekeeping ─► P1 GPU slice ─┬─► P2 vispy_vulkan in C++ ─► P4 video editing
                                 ├─► P3 modular composition ─► P4
                                 ├─► P5 chat agent
                                 └─► P6 optional Python
P7 cross-cutting work runs alongside every phase
```

### Creative tools phases

The [creative tools design](superpowers/specs/2026-12-01-creative-tools-design.md)
refines P2 to P5 into phases F0 to F5 on one document and shared operators:
F3 is P2's renderer, F1 and F2 carry P3's workspace pages and node graph, F4
is P4 and F5 is P5. Each phase gets its own plan.

| Phase | Status | Delivers | Waits for |
|---|---|---|---|
| F0 foundation | Done | Document hierarchy, change detail, revision, colors and `replace()`; versioned project files; multi-selection; operator schemas, `OperatorResult` and groups; palette prompts; module services and tick; editor-area views; viewport click and box selection with render on change; vector and color fields; studio New, Open, Save, Save As and Exit, a splittable viewport tab and on-demand redraw (see "Creative tools F0 coverage") | — |
| F1 timeline and animation | Done except workspace pages (layout version 5), persisted editor-area tabs, the curve editor and `ModuleContext::jobs` and `settings` (see "Creative tools F1a coverage", "Creative tools F1 canvas coverage" and "Creative tools F1 timeline coverage") | `Ref` and `Time` values, the evaluated view, the canvas, keys and clips with their operators, transport actions, a timeline view, workspace pages (layout version 5) and persisted editor-area tabs; `ModuleContext::jobs` and `settings` with their first consumers | The plans for workspace pages and the curve editor |
| F2 node graph | Planned | Node types, typed ports, incremental evaluation on `jobs`, a canvas node editor | F1's shared base |
| F3 real 3D renderer | Blocked | `viewport_vispy` on the shared device, mesh and volume from C++, move and hover viewport events | The renderer repository's owner agreeing to its five changes |
| F4 video editing | Planned | Media assets, a decoder interface, job chunks and priorities, a viewer, playback, export | F1 |
| F5 assistant | Planned | Tools generated from operator schemas, a `destructive` flag, turn undo groups, providers, a chat panel; job chunks if F4 has not added them | F0 only |

### P0 — Housekeeping (now)

- Force-push the rewritten `main`, then delete `backup/pre-trailer-rewrite` and
  `backup/pre-host-scrub`.
- Build the downstream host's GUI and tests against this checkout. Then
  publish its coordinated change.
- Add CI. Run the headless targets, token and boundary checks on every push,
  plus the GL examples where a GPU or software renderer is available.
- Triage the 23 deferred follow-ups.

### P1 — GPU slice (spec goals 1 and 5, done)

- **Deliverables:**
  - `RenderBackend` seam with the OpenGL backend unchanged.
  - `gpu_dawn`: `GpuDevice` and `DawnBackend` with textures, scissor,
    transforms and stencil clip masks.
  - The `Module` contract.
  - `modules/viewport`: `ViewportView`, `ViewportRenderer` and
    `TestSceneRenderer`.
  - `modules/inspector`: Outliner over `Document`, Properties through
    `property_panel`.
  - `apps/studio`: Dawn workbench with undo/redo wired in.
- **Done when:**
  - `rmlui_visual_studio --check` adds, moves, undoes and redoes an object, and
    pixel readback confirms each step.
  - Existing OpenGL hosts and both example checks are unchanged.
  - The boundary check covers `modules/` and `apps/`.

### P2 — `vispy_vulkan` from C++

- **Deliverables, in that repository:**
  - A linkable runtime library target exported in its native SDK.
  - Entry points that accept an external Dawn instance and device.
  - Canvases that render into a caller-provided texture.
- **Deliverables here:** `modules/viewport_vispy`, implementing
  `ViewportRenderer` on the shared device.
- **Later:** a C++ scene layer (meshes, volumes, images, lines and markers,
  cameras), so callers never issue raw draw commands.
- **Done when:** the studio shows a VisPy mesh and volume from C++ alone, with
  no Python and no second device.

### P3 — Modular composition (DaVinci Resolve pages, ComfyUI graphs)

- **Workspace pages:** named sets of modules, layout and keymap, switched from
  the activity bar or top bar, like Resolve's Media, Edit and Color pages.
- **Node graph foundation:**
  - Nodes and links are `Document` objects, so undo and scripting come for
    free.
  - A node editor view.
  - Evaluation runs on `jobs`, with per-node progress and cancellation.
- **Done when:** a workspace switch restores its own layout and keymap, and a
  small graph evaluates in the background and is fully undoable.

### P4 — Video editing

- **Deliverables:**
  - A media decoding abstraction, with an optional decoder dependency to
    choose (for example an LGPL build of FFmpeg).
  - A timeline model: tracks and clips as `Document` objects.
  - Operators for cut, trim, split, ripple and move. Drags merge into one undo
    step.
  - A timeline view built on `TimelineAxis` and `TimelineScrubber`, with GPU
    thumbnails and waveforms.
  - A viewer that reuses the viewport surface.
  - A playback engine: decoding on `jobs`, a frame cache, and audio-clock sync.
  - Export as a cancellable job with progress.
- **Done when:** a clip can be imported, trimmed, split, played back in sync
  and exported, and every edit undoes.

### P5 — Chat agent (Copilot-like)

- **First step:** a design pass. Agreed constraints:
  - The agent acts only through operators, so every change is visible,
    respects each operator's availability check and undoes.
  - One agent turn is one undo group.
  - Destructive operators ask for confirmation.
- **Deliverables:**
  - A chat panel: streaming transcript, rendered markdown, action cards.
  - A model-provider abstraction, with credentials in the OS credential store.
  - Context providers for the selection, the active document and visible
    views.
  - Requests run on `jobs`.
- **Done when:** the agent completes a multi-step edit in the studio, the edit
  undoes as one step, and the panel works offline without crashing or
  blocking.

### P6 — Optional embedded Python

- **Deliverables:**
  - An opt-in `scripting` module embedding CPython through nanobind, the same
    binding stack `vispy_vulkan` uses.
  - Bindings for `Document`, operators, actions and `jobs`.
  - A console view and an add-on loader. Scripts are trusted code, like native
    providers.
- **Done when:** a script adds a panel and runs an undoable operator, and a
  build without the module has no Python dependency.

### P7 — Cross-cutting (continuous)

- Done with the VS Code parity work: the Material Symbols icon set and the
  README theming guide.
- Written UX rules for "powerful but not confusing":
  - every command reachable from the palette;
  - disabled reasons instead of hidden controls;
  - consistent operator names;
  - undo for every document change;
  - no modal traps.
- The Dawn path on Linux and macOS; accessibility beyond Windows.
- Documentation beyond the README; performance budgets for frame time and
  memory.

## Decisions needed before the later phases

| Phase | Decision |
|---|---|
| P2 / F3 | Whether Windows-only Dawn is acceptable for the first release; the device feature list and the renderer scene layer's API |
| P3 / F2 | Proposed by the creative tools design: a general typed dataflow core with a small first node set. Open: the port type system, the cache key and eviction, and the node menu |
| P4 / F4 | Decoder dependency and codecs (the design proposes FFmpeg as shared libraries behind an opt-in option, with Media Foundation as the alternative); target containers and frame rates; the cache format |
| P5 / F5 | Model providers (cloud, local or both); which operators the agent may run without confirmation; the context budget, the markdown subset and the confirmation UI |
| P6 | Python version, and whether the interpreter is bundled or found on the system |
| P7 | Decided: Material Symbols Outlined (Apache-2.0), as a static subset |
| F1 | The curve editor and the page switcher |
| After F0 | A native file dialog in place of the Quick Pick path prompt; numeric ranges and a "defaults to the context item" flag in operator schemas; whether the test renderer draws a color's alpha |
