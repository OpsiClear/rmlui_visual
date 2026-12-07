import { Component, JSX, useContext } from "solid-js";
import { GuiComponentContext } from "../solid-control-panel/GuiComponentContext.tsx";

/**
 * Shared input styling constants for consistent appearance across all input components.
 * Used by TextInput, PropertyInput, NumberInput, etc.
 */
export const INPUT_STYLES = {
  /** Standard text input style */
  base: {
    height: "var(--viser-component-input-height)",
    "min-height": "var(--viser-component-input-height)",
    width: "100%",
    "font-size": "var(--viser-component-input-fontSize)",
    padding: "var(--viser-component-input-padding)",
    "background-color": "var(--vscode-input-background)",
    color: "var(--vscode-input-foreground)",
    border: "1px solid var(--vscode-input-border)",
    "border-radius": "var(--viser-radius-sm)",
    outline: "none",
    "box-sizing": "border-box" as const,
  } as JSX.CSSProperties,

  /** Monospace font style for code/JSON inputs */
  mono: {
    "font-family": "var(--viser-typography-fontFamily-mono)",
  } as JSX.CSSProperties,

  /** Error state border */
  error: {
    "border-color": "var(--vscode-inputValidation-errorBorder)",
  } as JSX.CSSProperties,
} as const;

export const ViserInputComponent: Component<{
  uuid: string;
  children: JSX.Element;
  label?: string;
  hint?: string | null;
  control_layout?: "horizontal" | "vertical" | "none";
}> = (props) => {
  const guiContext = useContext(GuiComponentContext)!;

  // Apply label wrapper if label is provided
  const labeledContent = () => {
    if (props.label && props.control_layout !== "none") {
      if (props.control_layout === "vertical") {
        return (
          <div>
            <div
              style={{
                "font-size": "var(--viser-typography-fontSize-sm)",
                "font-weight": "var(--viser-typography-fontWeight-normal)",
                "margin-bottom": "var(--viser-spacing-xs)",
                "letter-spacing":
                  "var(--viser-component-typography-letterSpacingTight)",
                color: "var(--vscode-foreground)",
              }}
            >
              {props.label}
            </div>
            {props.children}
          </div>
        );
      } else {
        return (
          <LabeledInput
            label={props.label}
            input={props.children}
            folderDepth={guiContext.folderDepth}
          />
        );
      }
    }
    return props.children;
  };

  // Tooltip is handled at the dispatch level in Generated.tsx
  return (
    <div
      style={{
        "padding-top": "var(--viser-spacing-xs)",
        "padding-bottom": "var(--viser-spacing-xs)",
        "padding-left": "var(--viser-spacing-sm)",
        "padding-right": "var(--viser-spacing-sm)",
        "min-width": "0",
        overflow: "hidden",
      }}
    >
      {labeledContent()}
    </div>
  );
};

/**
 * Wrapper for display-only GUI components (Label, Image, Markdown, Log, etc.)
 * that need consistent padding but no label/input layout.
 */
export const ViserDisplayComponent: Component<{
  children: JSX.Element;
}> = (props) => {
  return (
    <div
      style={{
        "padding-top": "var(--viser-spacing-xs)",
        "padding-bottom": "var(--viser-spacing-xs)",
        "padding-left": "var(--viser-spacing-sm)",
        "padding-right": "var(--viser-spacing-sm)",
        "min-width": "0",
        overflow: "hidden",
      }}
    >
      {props.children}
    </div>
  );
};

/** GUI input with a label horizontally placed to the left of it. */
export const LabeledInput: Component<{
  label: string;
  input: JSX.Element;
  folderDepth?: number;
}> = (props) => {
  const depth = () => props.folderDepth ?? 0;
  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        width: "100%",
        "min-width": "0",
        "box-sizing": "border-box",
      }}
    >
      <div
        style={{
          "padding-right": "var(--viser-spacing-sm)",
          width: `${6.5 - depth() * 0.5}em`,
          "flex-shrink": "0",
        }}
      >
        <label
          style={{
            color: "var(--vscode-foreground)",
            "font-size": "var(--viser-typography-fontSize-sm)",
            "font-weight": "var(--viser-typography-fontWeight-normal)",
            "line-height": "var(--viser-typography-lineHeight-relaxed)",
            "letter-spacing":
              "var(--viser-component-typography-letterSpacingTight)",
            "user-select": "text",
          }}
        >
          {props.label}
        </label>
      </div>
      <div
        style={{
          "flex-grow": "1",
          "flex-basis": "0",
          "min-width": "0",
        }}
      >
        {props.input}
      </div>
    </div>
  );
};
