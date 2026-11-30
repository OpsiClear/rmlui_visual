# Platform foundation: deferred follow-ups

Minor findings from the per-task and final reviews of the foundation plan, deferred by the final whole-branch review's triage. None blocks merge; pick them up in later work.

- Task 1: contrast pixel check passes without the new body.contrast token block (block untested)
- Task 1: no behavioral light/dark test for Quick Pick and status bar recolouring (only the lexical check)
- Task 1: metric("--space-4") inside the per-item loop in quick_pick_view present; design_metric linear scan each layout pass
- Task 1: verify_token_override leaks its temp dir on failure; fixed dir name collides across concurrent runs
- Task 1: scrollbar min-height borrows --space-5 (spacing) for a size; Quick Pick text 14 to 13dp visible change
- Task 1: CheckDesignTokens dp pattern matches inside comments (document in script header)
- Task 1: the design_metric malformed-value throw path is untested
- Task 2: search_text.hpp search_words contains a literal tab where the original used "\t"; restore the escape
- Task 2: search_text.hpp uses std::size_t without <cstddef>
- Task 2: the include order in quick_pick_view.cpp and settings.cpp puts search_text.hpp out of the CLAUDE.md order
- Task 2: boundary tests register only in full (workbench ON) builds
- Task 3: host docs/rmlui.md:78 and docs/ui-feature-coverage.md links point at ../../rmlui_visual/include/rmlui_visual/*.hpp (stale after the move; fix at re-pin)
- Task 4: a listener that throws after mutation loses the inverse, so UndoStack records no step though the document changed
- Task 4: listeners are notified for no-op edits (unset of absent, create then remove)
- Task 4: undo_label/redo_label disagree with can_undo/can_redo while a group is open
- Task 4: untested intra-change sequences, OperatorRegistry::remove, nested group with limit
- Task 4: CLAUDE.md test list omits the operators test
- Task 4: operators is not installed or exported (per spec, new targets are in-tree only for now; revisit with jobs ruling A)
- Task 4: Change class member layout differs from the other headers
- Task 4: Change::create exposes a public position hint (clamped, safe; small API leak)
- Task 5: JobHandle::wait() hangs forever if the JobSystem is destroyed while the job is still pending (the destructor never marks pending states finished)
- Task 5: the Notes completion ignores outcome.error, so a non-invalid_argument exception (bad_alloc) shows as success; it used to rethrow via future::get
- Task 5: a throwing completion in drain() loses the rest of its batch
- Task 5: std::thread creation failure partway through construction terminates the process
- Task 5: ready.push_back(job) copies two std::functions
- Task 5: on a default-constructed JobHandle, wait() returns immediately but finished() is false
- Task 5: completion_can_submit busy-spins on drain() with yield; wait() would be bounded
- Task 5: CLAUDE.md boundary sentence omits jobs from the headless list, and the CTest list omits operators and jobs
- Final: parked — README.md:130-131 says a WORKBENCH=OFF install contains operators, but only model and jobs are installed — Ruling: real and Minor; nothing builds on it; fix in the next docs touch.
- Final: CheckBoundaries file(GLOB) silently matches nothing if ROOT has glob metacharacters such as [x]
