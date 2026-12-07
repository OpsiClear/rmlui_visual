import { type Component, createMemo } from "solid-js";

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
        padding: "var(--viser-spacing-lg)",
        background: "var(--vscode-editor-background)",
        color: "var(--vscode-editor-foreground)",
      }}
    >
      <div
        style={{
          width: "min(32rem, 100%)",
          padding: "var(--viser-spacing-md)",
          border: "1px solid var(--vscode-panel-border)",
          "border-radius": "var(--viser-radius-sm)",
          background: "var(--vscode-sideBar-background)",
          display: "flex",
          "flex-direction": "column",
          gap: "var(--viser-spacing-sm)",
          "box-shadow": "var(--viser-shadow-panel)",
        }}
      >
        <div
          style={{
            "font-size": "var(--viser-typography-fontSize-md)",
            "font-weight": 600,
          }}
        >
          Viewer runtime failed
        </div>
        <div
          style={{
            color: "var(--vscode-descriptionForeground)",
            "font-size": "var(--viser-typography-fontSize-sm)",
            "line-height": "1.4",
          }}
        >
          The client hit an unrecoverable viewport error. Reload the viewer to
          restore the session.
        </div>
        <code
          style={{
            display: "block",
            padding: "var(--viser-spacing-sm)",
            background: "var(--vscode-editor-background)",
            border: "1px solid var(--vscode-panel-border)",
            "border-radius": "var(--viser-radius-xs)",
            "font-size": "var(--viser-typography-fontSize-sm)",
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
