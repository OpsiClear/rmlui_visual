import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  isEditableKeyboardContext,
  isEditableKeyboardElement,
  shouldHandlePlaybackSpacebar,
  shouldHandlePlaybackTransportKey,
  shouldHandleTimelineDeleteKey,
  shouldIgnoreKeyboardTargets,
} from "./keyboardEventUtils.ts";

// ============================================================================
// shouldIgnoreKeyboardTargets
// ============================================================================

Deno.test("shouldIgnoreKeyboardTargets ignores editable targets", () => {
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "input" } }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "INPUT" } }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "textarea" } }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "TEXTAREA" } }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "select" } }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "SELECT" } }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({
      target: { isContentEditable: true, tagName: "div" },
    }),
    true,
  );
});

Deno.test("shouldIgnoreKeyboardTargets ignores interactive targets", () => {
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "button" } }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "BUTTON" } }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "a" } }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({
      target: {
        tagName: "div",
        getAttribute: (name) => name === "role" ? "menuitem" : null,
      },
    }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({
      target: {
        tagName: "div",
        getAttribute: (name) => name === "role" ? "slider" : null,
      },
    }),
    true,
  );
});

Deno.test("tree, grid and dialog descendants keep their keyboard input", () => {
  for (const role of ["tree", "treeitem", "grid", "gridcell", "dialog", "alertdialog"]) {
    const child = {
      tagName: "span",
      parentElement: {
        getAttribute: (name: string) => name === "role" ? role : null,
      },
    };
    assertEquals(shouldIgnoreKeyboardTargets({ target: child }), true);
    assertEquals(
      shouldHandlePlaybackTransportKey({
        code: "ArrowLeft",
        target: { tagName: "body" },
        activeElement: child,
      }),
      false,
    );
  }
});

Deno.test("shouldIgnoreKeyboardTargets allows non-interactive targets", () => {
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "div" } }),
    false,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: "span" } }),
    false,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({
      target: { isContentEditable: false, tagName: "div" },
    }),
    false,
  );
});

Deno.test("shouldIgnoreKeyboardTargets falls back to activeElement", () => {
  assertEquals(
    shouldIgnoreKeyboardTargets({
      activeElement: { tagName: "textarea" },
      target: { tagName: "div" },
    }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({
      activeElement: { tagName: "input" },
      target: null,
    }),
    true,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({
      activeElement: { tagName: "div" },
      target: { tagName: "div" },
    }),
    false,
  );
});

Deno.test("shouldIgnoreKeyboardTargets handles null/undefined gracefully", () => {
  assertEquals(shouldIgnoreKeyboardTargets({}), false);
  assertEquals(shouldIgnoreKeyboardTargets({ target: null }), false);
  assertEquals(
    shouldIgnoreKeyboardTargets({ activeElement: null, target: null }),
    false,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({ target: { tagName: null } }),
    false,
  );
  assertEquals(
    shouldIgnoreKeyboardTargets({ activeElement: undefined }),
    false,
  );
});

// ============================================================================
// shouldHandlePlaybackSpacebar
// ============================================================================

Deno.test("shouldHandlePlaybackSpacebar handles Space on non-editable target", () => {
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Space",
      target: { tagName: "div" },
    }),
    true,
  );
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Space",
      target: { tagName: "body" },
    }),
    true,
  );
});

Deno.test("shouldHandlePlaybackSpacebar rejects Space on editable target", () => {
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Space",
      target: { tagName: "input" },
    }),
    false,
  );
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Space",
      target: { tagName: "textarea" },
    }),
    false,
  );
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Space",
      target: { tagName: "select" },
    }),
    false,
  );
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Space",
      target: { isContentEditable: true, tagName: "div" },
    }),
    false,
  );
});

Deno.test("shouldHandlePlaybackSpacebar rejects non-Space keys", () => {
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Enter",
      target: { tagName: "div" },
    }),
    false,
  );
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "KeyA",
      target: { tagName: "div" },
    }),
    false,
  );
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Escape",
      target: { tagName: "div" },
    }),
    false,
  );
});

Deno.test("shouldHandlePlaybackSpacebar checks activeElement fallback", () => {
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Space",
      activeElement: { tagName: "input" },
      target: { tagName: "div" },
    }),
    false,
  );
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Space",
      activeElement: { tagName: "div" },
      target: { tagName: "div" },
    }),
    true,
  );
});

Deno.test("shouldHandlePlaybackSpacebar rejects interactive active elements", () => {
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Space",
      activeElement: { tagName: "button" },
      target: { tagName: "button" },
    }),
    false,
  );
  assertEquals(
    shouldHandlePlaybackSpacebar({
      code: "Space",
      activeElement: {
        tagName: "div",
        getAttribute: (name) => name === "role" ? "menuitem" : null,
      },
      target: {
        tagName: "div",
        getAttribute: (name) => name === "role" ? "menuitem" : null,
      },
    }),
    false,
  );
});

Deno.test("shouldHandlePlaybackTransportKey accepts transport arrows", () => {
  assertEquals(
    shouldHandlePlaybackTransportKey({
      code: "ArrowLeft",
      target: { tagName: "div" },
    }),
    true,
  );
  assertEquals(
    shouldHandlePlaybackTransportKey({
      code: "ArrowRight",
      target: { tagName: "div" },
    }),
    true,
  );
});

Deno.test("shouldHandlePlaybackTransportKey still ignores editable targets", () => {
  assertEquals(
    shouldHandlePlaybackTransportKey({
      code: "ArrowLeft",
      target: { tagName: "input" },
    }),
    false,
  );
});

Deno.test("shouldHandlePlaybackTransportKey ignores focused controls", () => {
  assertEquals(
    shouldHandlePlaybackTransportKey({
      code: "ArrowRight",
      activeElement: { tagName: "button" },
      target: { tagName: "button" },
    }),
    false,
  );
  assertEquals(
    shouldHandlePlaybackTransportKey({
      code: "ArrowLeft",
      activeElement: {
        tagName: "div",
        getAttribute: (name) => name === "role" ? "slider" : null,
      },
      target: {
        tagName: "div",
        getAttribute: (name) => name === "role" ? "slider" : null,
      },
    }),
    false,
  );
});

Deno.test("shouldHandleTimelineDeleteKey requires timeline focus context", () => {
  const timelineRoot = {
    tagName: "div",
    contains: (target: unknown) => target === timelineChild,
  };
  const timelineChild = { tagName: "div" };

  assertEquals(
    shouldHandleTimelineDeleteKey({
      key: "Delete",
      timelineRoot,
      target: timelineChild,
    }),
    true,
  );
  assertEquals(
    shouldHandleTimelineDeleteKey({
      key: "Backspace",
      timelineRoot,
      activeElement: timelineChild,
      target: { tagName: "body" },
    }),
    true,
  );
  assertEquals(
    shouldHandleTimelineDeleteKey({
      key: "Delete",
      timelineRoot,
      target: { tagName: "body" },
    }),
    false,
  );
});

Deno.test("shouldHandleTimelineDeleteKey ignores interactive timeline targets", () => {
  const timelineButton = { tagName: "button" };
  const timelineRoot = {
    tagName: "div",
    contains: (target: unknown) => target === timelineButton,
  };

  assertEquals(
    shouldHandleTimelineDeleteKey({
      key: "Delete",
      timelineRoot,
      activeElement: timelineButton,
      target: timelineButton,
    }),
    false,
  );
});

// ============================================================================
// isEditableKeyboardElement / isEditableKeyboardContext — R2-W3.2 coverage.
// ----------------------------------------------------------------------------
// The "?" hotkey in TopPanel.tsx now uses the strict editable predicate so
// it fires even when focus is on a button/slider/link. Make sure the
// distinction between this predicate and the broader
// `shouldIgnoreKeyboardTargets` stays intact: the former MUST NOT match
// interactive widgets, otherwise the W3.2 fix regresses.
// ============================================================================

Deno.test(
  "isEditableKeyboardElement returns true only for typing surfaces",
  () => {
    assertEquals(isEditableKeyboardElement({ tagName: "input" }), true);
    assertEquals(isEditableKeyboardElement({ tagName: "textarea" }), true);
    assertEquals(isEditableKeyboardElement({ tagName: "select" }), true);
    assertEquals(
      isEditableKeyboardElement({
        tagName: "div",
        isContentEditable: true,
      }),
      true,
    );

    // Crucially, interactive widgets MUST NOT count as editable. This is
    // what makes the "?" hotkey usable even when focus is on the Help
    // button (where it lands after click).
    assertEquals(isEditableKeyboardElement({ tagName: "button" }), false);
    assertEquals(isEditableKeyboardElement({ tagName: "a" }), false);
    assertEquals(
      isEditableKeyboardElement({
        tagName: "div",
        getAttribute: (name) => name === "role" ? "slider" : null,
      }),
      false,
    );
    assertEquals(isEditableKeyboardElement(null), false);
    assertEquals(isEditableKeyboardElement(undefined), false);
  },
);

Deno.test(
  "isEditableKeyboardContext checks BOTH target and activeElement",
  () => {
    // Either side being editable means the hotkey should defer.
    assertEquals(
      isEditableKeyboardContext({
        target: { tagName: "input" },
      }),
      true,
    );
    assertEquals(
      isEditableKeyboardContext({
        activeElement: { tagName: "textarea" },
      }),
      true,
    );
    // Neither side editable → hotkey is free to fire.
    assertEquals(
      isEditableKeyboardContext({
        target: { tagName: "button" },
        activeElement: { tagName: "button" },
      }),
      false,
    );
    assertEquals(
      isEditableKeyboardContext({
        target: { tagName: "div" },
        activeElement: null,
      }),
      false,
    );
  },
);
