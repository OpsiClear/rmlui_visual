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
        padding: "var(--space-6)",
        background: "var(--vscode-editor-background)",
        color: "var(--vscode-editor-foreground)",
      }}
    >
      <div
        style={{
          width: "min(32rem, 100%)",
          padding: "var(--space-4)",
          border: "1px solid var(--vscode-panel-border)",
          "border-radius": "var(--radius)",
          background: "var(--vscode-sideBar-background)",
          display: "flex",
          "flex-direction": "column",
          gap: "var(--space-3)",
          "box-shadow": "var(--vscode-shadow-lg)",
        }}
      >
        <div
          style={{
            "font-size": "var(--font-body)",
            "font-weight": 600,
          }}
        >
          {t("Viewer runtime failed")}
        </div>
        <div
          style={{
            color: "var(--vscode-descriptionForeground)",
            "font-size": "var(--font-small)",
            "line-height": "1.4",
          }}
        >
          {t("The client hit an unrecoverable viewport error. Reload the viewer to restore the session.")}
        </div>
        <code
          style={{
            display: "block",
            padding: "var(--space-3)",
            background: "var(--vscode-editor-background)",
            border: "1px solid var(--vscode-panel-border)",
            "border-radius": "var(--radius-s)",
            "font-size": "var(--font-small)",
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
