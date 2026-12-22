import { type Component, createMemo } from "solid-js";
import { t } from "../workbench/locale.ts";

export const ViewerRuntimeFallback: Component<{ error: unknown }> = (props) => {
  const errorText = createMemo(() => {
    const error = props.error;
    if (error instanceof Error && error.message.length > 0) {
      return error.message;
    }
    return String(error);
  });

  return (
    <div
      style={{
        width: "100%",
        height: "100%",
        display: "flex",
        "align-items": "center",
        "justify-content": "center",
        padding: "var(--rvis-spacing-lg)",
        background: "var(--vscode-editor-background)",
        color: "var(--vscode-editor-foreground)",
      }}
    >
      <div
        style={{
          width: "min(32rem, 100%)",
          padding: "var(--rvis-spacing-md)",
          border: "1px solid var(--vscode-panel-border)",
          "border-radius": "var(--rvis-radius-sm)",
          background: "var(--vscode-sideBar-background)",
          display: "flex",
          "flex-direction": "column",
          gap: "var(--rvis-spacing-sm)",
          "box-shadow": "var(--rvis-shadow-panel)",
        }}
      >
        <div
          style={{
            "font-size": "var(--rvis-typography-fontSize-md)",
            "font-weight": 600,
          }}
        >
          {t("Viewer runtime failed")}
        </div>
        <div
          style={{
            color: "var(--vscode-descriptionForeground)",
            "font-size": "var(--rvis-typography-fontSize-sm)",
            "line-height": "1.4",
          }}
        >
          {t("The client hit an unrecoverable viewport error. Reload the viewer to restore the session.")}
        </div>
        <code
          style={{
            display: "block",
            padding: "var(--rvis-spacing-sm)",
            background: "var(--vscode-editor-background)",
            border: "1px solid var(--vscode-panel-border)",
            "border-radius": "var(--rvis-radius-xs)",
            "font-size": "var(--rvis-typography-fontSize-sm)",
            "white-space": "pre-wrap",
            "word-break": "break-word",
          }}
        >
          {errorText()}
        </code>
      </div>
    </div>
  );
};
