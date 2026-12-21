import { type Component, For, type JSX } from "solid-js";

// Keep the binding intact for dispatch and ARIA. Break after modifiers, never inside Ctrl++.
export function shortcutHint(shortcut: string) {
  const label = shortcut.replace(/(^|[+\s])Arrow(Left|Right|Up|Down)(?=\s|$)/g, "$1$2");
  return (
    <kbd class="workbench-shortcut">
      <span>
        <For each={label.split(/(?<=\+)(?=[^+\s])/)}>
          {(part, index) => <>{index() > 0 && <wbr />}{part}</>}
        </For>
      </span>
    </kbd>
  );
}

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
          "padding-right": "var(--rvis-spacing-sm)",
          width: `${6.5 - depth() * 0.5}em`,
          "flex-shrink": "0",
        }}
      >
        <label
          style={{
            color: "var(--vscode-foreground)",
            "font-size": "var(--rvis-typography-fontSize-sm)",
            "font-weight": "var(--rvis-typography-fontWeight-normal)",
            "line-height": "var(--rvis-typography-lineHeight-relaxed)",
            "letter-spacing":
              "var(--rvis-component-typography-letterSpacingTight)",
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
