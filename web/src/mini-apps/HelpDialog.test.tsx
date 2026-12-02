import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  HELP_SECTIONS,
  type HelpSection,
  shouldOpenHelpDialog,
} from "./helpDialog.ts";

/**
 * The HelpDialog component itself wraps Kobalte's Dialog primitive — full
 * integration testing needs JSDOM, the mini-app registry, and a viewer
 * context tree, which is out of scope for a Deno unit test. The two public
 * surfaces with actual logic are:
 *
 *   1. HELP_SECTIONS — the static data the dialog renders. Tested for
 *      structure so the four-sections requirement (U2.5) does not silently
 *      regress.
 *   2. shouldOpenHelpDialog — the pure predicate the global "?" handler
 *      uses to decide whether to open the dialog. Tested for the two
 *      relevant edge cases (correct key match, suppression while typing).
 */

function sectionByTitle(title: string): HelpSection | undefined {
  return HELP_SECTIONS.find((s) => s.title === title);
}

Deno.test("HelpDialog mounts with all four sections (Mouse, Keyboard, Touch, Timeline)", () => {
  assertEquals(HELP_SECTIONS.length, 4);
  for (const title of ["Mouse", "Keyboard", "Touch", "Timeline"]) {
    const section = sectionByTitle(title);
    assertStrictEquals(
      section?.title,
      title,
      `Expected a section titled "${title}" in HELP_SECTIONS`,
    );
    // Each section must have at least one row, otherwise rendering it is
    // just dead space.
    assertEquals(
      (section?.rows.length ?? 0) > 0,
      true,
      `Section "${title}" must have at least one shortcut row`,
    );
  }
});

Deno.test("HelpDialog Keyboard section lists the real WASD + arrow shortcuts", () => {
  const keyboard = sectionByTitle("Keyboard");
  const allKeys = keyboard!.rows.map((r) => r.keys).join(" | ");
  // Sourced from keyboardControlUtils.ts → CameraKeyboardCode.
  assertEquals(allKeys.includes("W / A / S / D"), true);
  assertEquals(allKeys.includes("Q / E"), true);
  assertEquals(allKeys.includes("Arrow keys"), true);
  // The Help-dialog hotkey itself must be documented.
  assertEquals(allKeys.includes("?"), true);
});

Deno.test("HelpDialog Timeline section lists the real Space + arrow shortcuts", () => {
  const timeline = sectionByTitle("Timeline");
  const allKeys = timeline!.rows.map((r) => r.keys).join(" | ");
  // Sourced from TimelineBar.tsx → handleKeyDown.
  assertEquals(allKeys.includes("Space"), true);
  assertEquals(allKeys.includes("Arrow Left / Right"), true);
  assertEquals(allKeys.includes("Shift"), true);
});

Deno.test(
  "HelpDialog Timeline Delete/Backspace row clarifies the selection requirement (R2-W3.6)",
  () => {
    // R2-W3.6: the row's action string was previously the unhelpful
    // "Delete the selected lane segment", which left users wondering
    // why the shortcut "didn't do anything" when no segment was
    // selected. The new copy must mention both "timeline lane segment"
    // and the selection precondition.
    const timeline = sectionByTitle("Timeline");
    const deleteRow = timeline!.rows.find((r) => r.keys.includes("Delete"));
    assertEquals(
      deleteRow !== undefined,
      true,
      "Timeline section must have a Delete/Backspace row",
    );
    assertEquals(
      deleteRow!.action.includes("timeline lane segment"),
      true,
      "Delete row should mention 'timeline lane segment' (was: " +
        JSON.stringify(deleteRow!.action) + ")",
    );
    assertEquals(
      deleteRow!.action.toLowerCase().includes("selected"),
      true,
      "Delete row should mention the selection requirement (was: " +
        JSON.stringify(deleteRow!.action) + ")",
    );
  },
);

Deno.test("shouldOpenHelpDialog returns true on ? key (Shift+/) when not in an editable target", () => {
  assertEquals(
    shouldOpenHelpDialog({ key: "?", inEditableTarget: false }),
    true,
  );
});

Deno.test("shouldOpenHelpDialog suppresses the shortcut when the user is typing in an input", () => {
  // Pressing "?" inside a text input or contenteditable should not hijack
  // the keystroke.
  assertEquals(
    shouldOpenHelpDialog({ key: "?", inEditableTarget: true }),
    false,
  );
});

Deno.test("shouldOpenHelpDialog only matches '?'; other keys are ignored", () => {
  assertEquals(
    shouldOpenHelpDialog({ key: "h", inEditableTarget: false }),
    false,
  );
  assertEquals(
    shouldOpenHelpDialog({ key: "/", inEditableTarget: false }),
    false,
  );
  assertEquals(
    shouldOpenHelpDialog({ key: "Escape", inEditableTarget: false }),
    false,
  );
});
