import { type JSX } from "solid-js";
import type { Component } from "solid-js";

export const INPUT_STYLES = {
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

  mono: {
    "font-family": "var(--viser-typography-fontFamily-mono)",
  } as JSX.CSSProperties,

  error: {
    "border-color": "var(--vscode-inputValidation-errorBorder)",
  } as JSX.CSSProperties,
} as const;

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
