import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  createEmptyStateHintLatch,
  shouldShowEmptyStateHint,
  SYNTHETIC_SCENE_NODE_NAMES,
} from "./emptyStateHint.ts";

/**
 * The EmptyStateHint component itself plumbs the viewer context, control
 * panel state, and the scene-tree store proxy together — heavier than what
 * makes sense for a Deno unit test. The visibility predicate
 * `shouldShowEmptyStateHint` carries the actual behaviour the U2.4 audit
 * was about: detect "scene is empty AND root GUI is empty AND the user has
 * not dismissed yet" without conflating it with "the scene tree store has
 * 0 keys" (it always seeds `""` and `/WorldAxes`).
 */

Deno.test(
  "EmptyStateHint is hidden when the scene has user content (any non-synthetic node)",
  () => {
    const show = shouldShowEmptyStateHint({
      sceneNodeNames: ["", "/WorldAxes", "/my_mesh"],
      rootGuiCount: 0,
      dismissed: false,
    });
    assertEquals(show, false);
  },
);

Deno.test(
  "EmptyStateHint is hidden when GUI panels have content even if the scene is empty",
  () => {
    const show = shouldShowEmptyStateHint({
      sceneNodeNames: ["", "/WorldAxes"],
      rootGuiCount: 3,
      dismissed: false,
    });
    assertEquals(show, false);
  },
);

Deno.test(
  "EmptyStateHint is shown when both scene and GUI are empty",
  () => {
    const show = shouldShowEmptyStateHint({
      sceneNodeNames: ["", "/WorldAxes"],
      rootGuiCount: 0,
      dismissed: false,
    });
    assertEquals(show, true);
  },
);

Deno.test(
  "EmptyStateHint is shown when even the synthetic nodes have not arrived yet",
  () => {
    // Edge case: the scene store has not seeded "/WorldAxes" yet (e.g.
    // mid-initialisation). The hint should still be visible because there
    // is still no user content.
    const show = shouldShowEmptyStateHint({
      sceneNodeNames: [],
      rootGuiCount: 0,
      dismissed: false,
    });
    assertEquals(show, true);
  },
);

Deno.test(
  "EmptyStateHint is hidden once the user dismisses it for the session",
  () => {
    const show = shouldShowEmptyStateHint({
      sceneNodeNames: ["", "/WorldAxes"],
      rootGuiCount: 0,
      dismissed: true,
    });
    assertEquals(show, false);
  },
);

Deno.test(
  "SYNTHETIC_SCENE_NODE_NAMES contains the root and /WorldAxes seed nodes",
  () => {
    // Guards against accidentally renaming the synthetic seed nodes in
    // sceneModel.ts without updating the empty-state predicate. If this
    // assertion ever needs to be changed, the predicate must be updated
    // in lockstep — otherwise the welcome card will mistake the synthetic
    // helpers for user content.
    assertEquals(SYNTHETIC_SCENE_NODE_NAMES.has(""), true);
    assertEquals(SYNTHETIC_SCENE_NODE_NAMES.has("/WorldAxes"), true);
    assertEquals(SYNTHETIC_SCENE_NODE_NAMES.has("/user_object"), false);
  },
);

// ============================================================================
// createEmptyStateHintLatch — short-circuit + dismiss-reset behaviour (R2-W3.3
// + R2-W4.10).
// ============================================================================

Deno.test(
  "createEmptyStateHintLatch: short-circuits to false once dismissed (no further re-read)",
  () => {
    const latch = createEmptyStateHintLatch();
    // Initial verdict — empty scene, not dismissed → visible.
    assertEquals(
      latch.visible({
        sceneNodeNames: [],
        rootGuiCount: 0,
        dismissed: false,
      }),
      true,
    );
    // User dismisses. Latch should now report `false` once and stay that
    // way regardless of incoming inputs.
    assertEquals(
      latch.visible({
        sceneNodeNames: [],
        rootGuiCount: 0,
        dismissed: true,
      }),
      false,
    );
    // Even if dismissed flips back without a reset (e.g. someone tries to
    // re-show by flipping the flag), the latch still reports false. The
    // only way to revive is `latch.reset()` — see the test below.
    assertEquals(
      latch.visible({
        sceneNodeNames: [],
        rootGuiCount: 0,
        dismissed: false,
      }),
      false,
    );
  },
);

Deno.test(
  "createEmptyStateHintLatch: short-circuits once scene content arrives",
  () => {
    const latch = createEmptyStateHintLatch();
    assertEquals(
      latch.visible({
        sceneNodeNames: [],
        rootGuiCount: 0,
        dismissed: false,
      }),
      true,
    );
    // Scene gains a user mesh — verdict latches to false.
    assertEquals(
      latch.visible({
        sceneNodeNames: ["", "/WorldAxes", "/my_mesh"],
        rootGuiCount: 0,
        dismissed: false,
      }),
      false,
    );
    // Even if every user node is removed afterwards, the welcome hint
    // does not come back. (The session has already "started".)
    assertEquals(
      latch.visible({
        sceneNodeNames: [],
        rootGuiCount: 0,
        dismissed: false,
      }),
      false,
    );
  },
);

Deno.test(
  "test_dismiss_resets_on_reconnect_transition: latch.reset() re-enables visibility",
  () => {
    // Mirrors the reconnect path in EmptyStateHint.tsx: on a
    // disconnected → connected transition, the component constructs a
    // fresh latch (equivalent to calling reset() here). After reset, an
    // empty / non-dismissed scene must be visible again.
    const latch = createEmptyStateHintLatch();
    latch.visible({
      sceneNodeNames: [],
      rootGuiCount: 0,
      dismissed: true,
    });
    // The latch is now in the "hidden forever" state.
    assertEquals(
      latch.visible({
        sceneNodeNames: [],
        rootGuiCount: 0,
        dismissed: false,
      }),
      false,
    );
    // Reconnect arrives — reset the latch.
    latch.reset();
    assertEquals(
      latch.visible({
        sceneNodeNames: [],
        rootGuiCount: 0,
        dismissed: false,
      }),
      true,
    );
  },
);
