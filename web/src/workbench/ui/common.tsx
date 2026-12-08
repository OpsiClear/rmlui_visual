import { type JSX } from "solid-js";
import type { Component } from "solid-js";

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
