import {
  type Component,
  createSignal,
  type JSX,
  onCleanup,
  Show,
} from "solid-js";
import { Portal } from "solid-js/web";

/**
 * HoverTooltip — hover info with optional floating popup.
 *
 * By default, only publishes text to the global signal (status bar).
 * When `popup` is true, also shows a floating tooltip near the element.
 * Use `popup` for icon-only buttons that need a visible tooltip.
 *
 * Positioning: always anchored to the first child element of the wrapper
 * (the button/anchor being wrapped). This is deterministic regardless of
 * where the mouse enters (icon SVG, padding, wrapper div).
 */

// Global signal: the status bar can optionally read this.
const [hoverText, setHoverText] = createSignal<string | null>(null);

export function useHoverText() {
  return hoverText;
}

// Tooltip colors derive from `editorHoverWidget.*` first, then fall through
// to `editorWidget.*` and finally to the editor's own foreground/background.
// This guarantees a valid bg/fg pair on every theme — including light themes
// that omit the hover tokens — without baking in any dark-mode constants.
const TOOLTIP_STYLE: JSX.CSSProperties = {
  position: "fixed",
  "z-index": "10000",
  padding: "3px 8px",
  "font-size": "12px",
  "font-family": "var(--vscode-font-family, sans-serif)",
  "background-color":
    "var(--vscode-editorHoverWidget-background, var(--vscode-editorWidget-background, var(--vscode-editor-background)))",
  color:
    "var(--vscode-editorHoverWidget-foreground, var(--vscode-editorWidget-foreground, var(--vscode-editor-foreground)))",
  border:
    "1px solid var(--vscode-editorHoverWidget-border, var(--vscode-editorWidget-border, transparent))",
  "border-radius": "var(--viser-radius-xs, 4px)",
  "box-shadow": "var(--viser-shadow-dropdown, 0 2px 8px rgba(0,0,0,0.18))",
  "pointer-events": "none",
  "white-space": "nowrap",
  "max-width": "300px",
  overflow: "hidden",
  "text-overflow": "ellipsis",
};

const HoverTooltip: Component<{
  text: string | null | undefined;
  disabled?: boolean;
  /** Show a floating popup tooltip. Use for icon-only buttons. */
  popup?: boolean;
  children: JSX.Element;
}> = (props) => {
  let ref: HTMLSpanElement | undefined;
  const [showPopup, setShowPopup] = createSignal(false);
  const [pos, setPos] = createSignal({ x: 0, y: 0 });

  const show = () => {
    if (!props.text || props.disabled) return;
    setHoverText(props.text);
    if (!props.popup || !ref) return;

    // Always position relative to the first child element (the wrapped
    // button/anchor). This is deterministic — doesn't depend on which
    // sub-element the mouse entered through.
    const child = ref.firstElementChild;
    const rect = child?.getBoundingClientRect();
    if (rect && rect.width > 0) {
      const vw = globalThis.innerWidth;
      const vh = globalThis.innerHeight;
      const estW = Math.min((props.text?.length ?? 0) * 8 + 16, 300);
      const x = Math.max(
        estW / 2 + 4,
        Math.min(rect.left + rect.width / 2, vw - estW / 2 - 4),
      );
      let y = rect.bottom + 4;
      if (y + 28 > vh) y = rect.top - 28;
      setPos({ x, y });
    }
    setShowPopup(true);
  };

  const hide = () => {
    setShowPopup(false);
    setHoverText(null);
  };

  // mouseover/mouseout bubble through display:contents wrappers.
  // pointerenter/leave do not (they need a box).
  const onMouseOver = (e: MouseEvent) => {
    const related = e.relatedTarget as Node | null;
    if (ref && related && ref.contains(related)) return;
    show();
  };

  const onMouseOut = (e: MouseEvent) => {
    const related = e.relatedTarget as Node | null;
    if (ref && related && ref.contains(related)) return;
    hide();
  };

  onCleanup(() => hide());

  return (
    <span
      ref={ref}
      on:mouseover={onMouseOver}
      on:mouseout={onMouseOut}
      style={{ display: "contents" }}
    >
      {props.children}
      <Show when={showPopup() && props.text}>
        <Portal>
          <div
            style={{
              ...TOOLTIP_STYLE,
              left: `${pos().x}px`,
              top: `${pos().y}px`,
              transform: "translateX(-50%)",
            }}
          >
            {props.text}
          </div>
        </Portal>
      </Show>
    </span>
  );
};

export default HoverTooltip;
