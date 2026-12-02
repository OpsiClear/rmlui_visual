/**
 * Code Editor Dialog component.
 *
 * A modal dialog that wraps the Monaco Editor for file editing.
 * Shows file content with syntax highlighting and provides save/close controls.
 */

import { createEffect, createSignal, Show } from "solid-js";
import { Portal } from "solid-js/web";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "./HoverTooltip.tsx";
import { MonacoEditor } from "./MonacoEditor.tsx";
import { shouldResetCodeEditorDraft } from "./codeEditorDialogState.ts";

export interface CodeEditorDialogProps {
  /** Whether the dialog is open */
  open: boolean;
  /** File path being edited */
  filePath: string;
  /** Initial file content */
  content: string;
  /** Language for syntax highlighting */
  language: string;
  /** Whether the file is read-only */
  readonly?: boolean;
  /** Callback when dialog is closed */
  onClose: (dirty: boolean) => void;
  /** Callback when file is saved */
  onSave: (content: string) => void;
}

export function CodeEditorDialog(props: CodeEditorDialogProps) {
  let overlayRef: HTMLDivElement | undefined;
  const [content, setContent] = createSignal(props.content);
  const [isDirty, setIsDirty] = createSignal(false);
  const [originalContent, setOriginalContent] = createSignal(props.content);
  const [showUnsavedWarning, setShowUnsavedWarning] = createSignal(false);

  // Sync state when opening a new file or when the server refreshes a clean draft.
  createEffect<
    {
      content: string;
      filePath: string;
      open: boolean;
    } | undefined
  >((previousProps) => {
    const nextProps = {
      content: props.content,
      filePath: props.filePath,
      open: props.open,
    };

    if (
      shouldResetCodeEditorDraft({
        isDirty: isDirty(),
        nextContent: nextProps.content,
        nextFilePath: nextProps.filePath,
        nextOpen: nextProps.open,
        previousContent: previousProps?.content,
        previousFilePath: previousProps?.filePath,
        previousOpen: previousProps?.open,
      })
    ) {
      setContent(nextProps.content);
      setOriginalContent(nextProps.content);
      setIsDirty(false);
      setShowUnsavedWarning(false);
    }

    return nextProps;
  }, undefined);

  // Get just the filename from the path
  const fileName = () => {
    const parts = props.filePath.split("/");
    return parts[parts.length - 1];
  };

  const handleChange = (newContent: string) => {
    setContent(newContent);
    // Fix: properly track dirty state - reset to false if content matches original
    setIsDirty(newContent !== originalContent());
  };

  const handleSave = () => {
    props.onSave(content());
    setOriginalContent(content());
    setIsDirty(false);
  };

  const handleClose = () => {
    // Show warning if there are unsaved changes
    if (isDirty() && !props.readonly) {
      setShowUnsavedWarning(true);
    } else {
      props.onClose(isDirty());
    }
  };

  const handleConfirmClose = () => {
    setShowUnsavedWarning(false);
    props.onClose(true);
  };

  const handleCancelClose = () => {
    setShowUnsavedWarning(false);
  };

  const handleKeyDown = (e: KeyboardEvent) => {
    // Close on Escape
    if (e.key === "Escape") {
      if (showUnsavedWarning()) {
        handleCancelClose();
      } else {
        handleClose();
      }
    }
  };

  // Move focus onto the overlay div whenever the dialog opens so that
  // keyboard events (Escape, Tab) are received without a prior click.
  createEffect(() => {
    if (props.open) {
      // Allow the Portal to render before focusing
      queueMicrotask(() => overlayRef?.focus());
    }
  });

  return (
    <Show when={props.open}>
      <Portal>
        <div
          ref={overlayRef}
          class="code-editor-overlay"
          role="dialog"
          aria-modal="true"
          aria-labelledby="code-editor-title"
          // tabIndex allows programmatic focus so the overlay can receive
          // keyboard events (including Escape) immediately on open.
          tabIndex={-1}
          style={{
            position: "fixed",
            top: 0,
            left: 0,
            right: 0,
            bottom: 0,
            "background-color":
              "var(--viser-overlay-background, rgba(0, 0, 0, 0.5))",
            "z-index": "var(--viser-zIndex-overlay)",
            display: "flex",
            "align-items": "center",
            "justify-content": "center",
            padding: "var(--viser-spacing-xl)",
            // Required so the overlay can receive focus programmatically.
            outline: "none",
          }}
          onClick={(e) => {
            if (e.target === e.currentTarget) {
              handleClose();
            }
          }}
          onKeyDown={handleKeyDown}
        >
          {/* Unsaved changes warning dialog */}
          <Show when={showUnsavedWarning()}>
            <div
              role="alertdialog"
              aria-modal="true"
              aria-labelledby="unsaved-warning-title"
              style={{
                position: "absolute",
                "z-index": "calc(var(--viser-zIndex-overlay) + 1)",
                "background-color": "var(--vscode-editorWidget-background)",
                border: "1px solid var(--vscode-editorWidget-border)",
                "border-radius": "var(--viser-radius-md)",
                padding: "var(--viser-spacing-xl)",
                "box-shadow": "var(--viser-shadow-xl)",
                "max-width": "400px",
              }}
            >
              <h3
                id="unsaved-warning-title"
                style={{
                  margin: "0 0 var(--viser-spacing-md) 0",
                  color: "var(--vscode-foreground)",
                  "font-size": "var(--viser-typography-fontSize-xl)",
                }}
              >
                Unsaved Changes
              </h3>
              <p
                style={{
                  margin: "0 0 var(--viser-spacing-lg) 0",
                  color: "var(--vscode-descriptionForeground)",
                  "font-size": "var(--viser-typography-fontSize-lg)",
                }}
              >
                You have unsaved changes. Are you sure you want to close without
                saving?
              </p>
              <div
                style={{
                  display: "flex",
                  gap: "var(--viser-spacing-md)",
                  "justify-content": "flex-end",
                }}
              >
                <button
                  type="button"
                  onClick={handleCancelClose}
                  style={{
                    padding: "var(--viser-spacing-sm) var(--viser-spacing-md)",
                    "border-radius": "var(--viser-radius-sm)",
                    border: "1px solid var(--vscode-editorWidget-border)",
                    "background-color": "transparent",
                    color: "var(--vscode-foreground)",
                    cursor: "pointer",
                    "font-size": "var(--viser-typography-fontSize-lg)",
                  }}
                >
                  Cancel
                </button>
                <button
                  type="button"
                  onClick={handleConfirmClose}
                  style={{
                    padding: "var(--viser-spacing-sm) var(--viser-spacing-md)",
                    "border-radius": "var(--viser-radius-sm)",
                    border: "none",
                    "background-color":
                      "var(--vscode-inputValidation-errorBackground)",
                    color: "var(--vscode-errorForeground)",
                    cursor: "pointer",
                    "font-size": "var(--viser-typography-fontSize-lg)",
                  }}
                >
                  Discard Changes
                </button>
              </div>
            </div>
          </Show>

          <div
            class="code-editor-dialog"
            style={{
              "background-color": "var(--vscode-editorWidget-background)",
              border: "1px solid var(--vscode-editorWidget-border)",
              "border-radius": "var(--viser-radius-md)",
              width: "90vw",
              "max-width": "1200px",
              height: "80vh",
              display: "flex",
              "flex-direction": "column",
              "box-shadow": "var(--viser-shadow-lg)",
            }}
          >
            {/* Header */}
            <div
              class="code-editor-header"
              style={{
                display: "flex",
                "align-items": "center",
                "justify-content": "space-between",
                padding: "var(--viser-spacing-md) var(--viser-spacing-lg)",
                "border-bottom": "1px solid var(--vscode-editorWidget-border)",
                "background-color": "var(--vscode-sideBar-background)",
              }}
            >
              <div
                style={{
                  display: "flex",
                  "align-items": "center",
                  gap: "var(--viser-spacing-md)",
                  color: "var(--vscode-foreground)",
                }}
              >
                <LucideIcon name="file-code" size={18} />
                <span id="code-editor-title" style={{ "font-weight": "500" }}>
                  {fileName()}
                  {isDirty() && (
                    <span
                      style={{
                        color: "var(--vscode-editorWarning-foreground)",
                      }}
                    >
                      *
                    </span>
                  )}
                </span>
                <span
                  style={{
                    color: "var(--vscode-descriptionForeground)",
                    "font-size": "var(--viser-typography-fontSize-md)",
                    "margin-left": "var(--viser-spacing-md)",
                  }}
                >
                  {props.filePath}
                </span>
                {props.readonly && (
                  <span
                    style={{
                      color: "var(--vscode-descriptionForeground)",
                      "font-size": "var(--viser-typography-fontSize-sm)",
                      padding:
                        "var(--viser-spacing-xs) var(--viser-spacing-sm)",
                      "border-radius": "var(--viser-radius-xs)",
                      "background-color":
                        "var(--vscode-button-secondaryBackground)",
                      "margin-left": "var(--viser-spacing-md)",
                    }}
                  >
                    READ-ONLY
                  </span>
                )}
              </div>
              <div style={{ display: "flex", gap: "var(--viser-spacing-md)" }}>
                {!props.readonly && (
                  <button
                    type="button"
                    onClick={handleSave}
                    disabled={!isDirty()}
                    style={{
                      display: "flex",
                      "align-items": "center",
                      gap: "var(--viser-spacing-sm)",
                      padding:
                        "var(--viser-spacing-sm) var(--viser-spacing-md)",
                      "border-radius": "var(--viser-radius-sm)",
                      border: "none",
                      "background-color": isDirty()
                        ? "var(--vscode-button-background)"
                        : "var(--vscode-button-secondaryBackground)",
                      color: isDirty()
                        ? "var(--vscode-button-foreground)"
                        : "var(--vscode-descriptionForeground)",
                      cursor: isDirty() ? "pointer" : "default",
                      "font-size": "var(--viser-typography-fontSize-lg)",
                    }}
                  >
                    <LucideIcon name="save" size={14} />
                    Save
                  </button>
                )}
                <HoverTooltip text="Close editor" popup>
                  <button
                    type="button"
                    onClick={handleClose}
                    aria-label="Close editor"
                    style={{
                      display: "flex",
                      "align-items": "center",
                      "justify-content": "center",
                      padding: "var(--viser-spacing-sm)",
                      "border-radius": "var(--viser-radius-sm)",
                      border: "none",
                      "background-color": "transparent",
                      color: "var(--vscode-descriptionForeground)",
                      cursor: "pointer",
                    }}
                    onMouseEnter={(e) => {
                      e.currentTarget.style.backgroundColor =
                        "var(--vscode-list-hoverBackground)";
                    }}
                    onMouseLeave={(e) => {
                      e.currentTarget.style.backgroundColor = "transparent";
                    }}
                  >
                    <LucideIcon name="x" size={18} />
                  </button>
                </HoverTooltip>
              </div>
            </div>

            {/* Editor */}
            <div
              class="code-editor-body"
              style={{
                flex: 1,
                overflow: "hidden",
                padding: "0",
              }}
            >
              <MonacoEditor
                value={props.content}
                language={props.language}
                readonly={props.readonly}
                onChange={handleChange}
                onSave={handleSave}
                height="100%"
                theme="vs-dark"
                minimap
                fontSize={14}
                wordWrap="on"
              />
            </div>

            {/* Footer */}
            <div
              class="code-editor-footer"
              style={{
                display: "flex",
                "align-items": "center",
                "justify-content": "space-between",
                padding: "var(--viser-spacing-md) var(--viser-spacing-lg)",
                "border-top": "1px solid var(--vscode-editorWidget-border)",
                "background-color": "var(--vscode-sideBar-background)",
                "font-size": "var(--viser-typography-fontSize-md)",
                color: "var(--vscode-descriptionForeground)",
              }}
            >
              <div>
                Language:{" "}
                <span style={{ color: "var(--vscode-foreground)" }}>
                  {props.language}
                </span>
              </div>
              <div>
                Press{" "}
                <kbd
                  style={{
                    padding: "var(--viser-spacing-xs) var(--viser-spacing-sm)",
                    "background-color":
                      "var(--vscode-button-secondaryBackground)",
                    "border-radius": "var(--viser-radius-xs)",
                  }}
                >
                  Ctrl+S
                </kbd>{" "}
                to save
                {" | "}
                Press{" "}
                <kbd
                  style={{
                    padding: "var(--viser-spacing-xs) var(--viser-spacing-sm)",
                    "background-color":
                      "var(--vscode-button-secondaryBackground)",
                    "border-radius": "var(--viser-radius-xs)",
                  }}
                >
                  Esc
                </kbd>{" "}
                to close
              </div>
            </div>
          </div>
        </div>
      </Portal>
    </Show>
  );
}

export default CodeEditorDialog;
