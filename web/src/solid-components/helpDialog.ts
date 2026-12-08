/**
 * Pure data and helpers for the HelpDialog mini-app — kept in a JSX-free
 * module so Deno tests can import them without a JSX transformer. The
 * matching `HelpDialog.tsx` re-exports these for callers that want to
 * import everything from one place.
 *
 * Shortcuts are sourced from the actual runtime — `keyboardControlUtils.ts`
 * (WASD + arrow keys), `TimelineBar.tsx` (Space + arrows), and the
 * camera-controls library defaults (drag / scroll / right-drag).
 */

export interface HelpShortcutRow {
  /** Key combo as a string, e.g. "Drag", "Space", "W / A / S / D". */
  keys: string;
  /** Human-readable description of the action. */
  action: string;
}

export interface HelpSection {
  title: string;
  rows: ReadonlyArray<HelpShortcutRow>;
}

export const HELP_SECTIONS: ReadonlyArray<HelpSection> = [
  {
    title: "Mouse",
    rows: [
      { keys: "Drag", action: "Orbit camera around the scene" },
      { keys: "Right-drag", action: "Pan camera" },
      { keys: "Scroll", action: "Zoom in / out" },
      { keys: "Double-click", action: "Recenter camera on clicked point" },
    ],
  },
  {
    title: "Keyboard",
    rows: [
      // Sourced from keyboardControlUtils.ts (CameraKeyboardCode).
      {
        keys: "W / A / S / D",
        action: "Move camera forward / left / back / right",
      },
      { keys: "Q / E", action: "Lower / raise camera" },
      { keys: "Arrow keys", action: "Rotate camera (azimuth / polar)" },
      { keys: "?", action: "Open this Help dialog" },
      { keys: "Esc", action: "Cancel active selection mode or close dialogs" },
    ],
  },
  {
    title: "Touch",
    rows: [
      { keys: "One-finger drag", action: "Orbit camera" },
      { keys: "Two-finger pinch", action: "Zoom in / out" },
      { keys: "Two-finger drag", action: "Pan camera" },
    ],
  },
  {
    title: "Timeline",
    rows: [
      // Sourced from TimelineBar.tsx handleKeyDown.
      { keys: "Space", action: "Play / pause timeline" },
      { keys: "Arrow Left / Right", action: "Step one frame back / forward" },
      {
        keys: "Shift + Arrow Left / Right",
        action: "Step ten frames back / forward",
      },
      {
        keys: "Delete / Backspace",
        action:
          "Delete the selected timeline lane segment (requires a segment to be selected)",
      },
    ],
  },
] as const;

/**
 * Pure helper: returns true when a keyboard event should toggle the Help
 * dialog. The predicate is intentionally pure so we can test it without
 * spinning up the dialog or a DOM. We accept "?" as `event.key` (Shift+/
 * on most layouts) and skip activation when the user is currently focused
 * inside an editable element so typing "?" into a text input is not
 * hijacked.
 */
export interface HelpDialogHotkeyInputs {
  key: string;
  /** Whether the event originated from (or is inside) an editable element. */
  inEditableTarget: boolean;
}

export function shouldOpenHelpDialog(inputs: HelpDialogHotkeyInputs): boolean {
  if (inputs.inEditableTarget) return false;
  return inputs.key === "?";
}
