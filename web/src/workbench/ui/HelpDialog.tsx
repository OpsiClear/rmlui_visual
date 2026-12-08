/**
 * HelpDialog mini-app — in-viewer keyboard / mouse / touch / timeline
 * shortcut reference. Opened from the Help button in the top bar and from
 * the global "?" (Shift+/) shortcut.
 *
 * Content is grouped into four sections (Mouse, Keyboard, Touch, Timeline)
 * to match the audit checklist. Shortcuts are sourced from the actual
 * runtime — keyboardControlUtils.ts (WASD + arrow keys), TimelineBar.tsx
 * (Space + arrows), and the camera-controls library defaults (drag /
 * scroll / right-drag).
 */
import { type Component, For } from "solid-js";

import WorkbenchDialog from "./WorkbenchDialog.tsx";
import { HELP_SECTIONS } from "./helpDialog.ts";

// Re-export the pure helpers so callers can keep a single import.
export {
  HELP_SECTIONS,
  type HelpDialogHotkeyInputs,
  type HelpSection,
  type HelpShortcutRow,
  shouldOpenHelpDialog,
} from "./helpDialog.ts";

// =============================================================================
// Component
// =============================================================================

interface HelpDialogContentProps {
  close: () => void;
}

const HelpDialog: Component<HelpDialogContentProps> = (props) => {
  return (
    <WorkbenchDialog
      open
      onOpenChange={(open) => {
        if (!open) props.close();
      }}
      size="md"
    >
      <WorkbenchDialog.Header>
        <WorkbenchDialog.Title>Keyboard shortcuts</WorkbenchDialog.Title>
        <WorkbenchDialog.CloseButton />
      </WorkbenchDialog.Header>
      <WorkbenchDialog.Body>
        <div
          style={{
            display: "flex",
            "flex-direction": "column",
            gap: "var(--viser-spacing-md, 1rem)",
          }}
        >
          <For each={HELP_SECTIONS}>
            {(section) => (
              <section aria-labelledby={`help-section-${section.title}`}>
                <h3
                  id={`help-section-${section.title}`}
                  style={{
                    margin: "0 0 var(--viser-spacing-xs, 0.25rem)",
                    "font-size": "var(--viser-typography-fontSize-sm, 13px)",
                    "font-weight": "600",
                    color: "var(--vscode-foreground)",
                  }}
                >
                  {section.title}
                </h3>
                <dl
                  style={{
                    margin: 0,
                    display: "grid",
                    "grid-template-columns": "auto 1fr",
                    "column-gap": "var(--viser-spacing-md, 1rem)",
                    "row-gap": "var(--viser-spacing-xs, 0.25rem)",
                    "font-size": "var(--viser-typography-fontSize-sm, 13px)",
                  }}
                >
                  <For each={section.rows}>
                    {(row) => (
                      <>
                        <dt
                          style={{
                            "font-family":
                              "var(--viser-typography-fontFamily-mono, monospace)",
                            color:
                              "var(--vscode-textPreformat-foreground, #ce9178)",
                            "white-space": "nowrap",
                          }}
                        >
                          {row.keys}
                        </dt>
                        <dd
                          style={{
                            margin: 0,
                            color: "var(--vscode-foreground)",
                          }}
                        >
                          {row.action}
                        </dd>
                      </>
                    )}
                  </For>
                </dl>
              </section>
            )}
          </For>
        </div>
      </WorkbenchDialog.Body>
    </WorkbenchDialog>
  );
};

export default HelpDialog;
