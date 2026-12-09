import { createEffect, createSignal, For, onCleanup } from "solid-js";
import { Portal } from "solid-js/web";
import "./workbenchViews.css";

export interface ContextMenuItem {
  id: string;
  label: string;
  enabled?: boolean;
}

export function ContextMenu(props: {
  x: number;
  y: number;
  items: readonly ContextMenuItem[];
  invokeAction: (id: string) => void;
  close: () => void;
}) {
  let menu!: HTMLDivElement;
  const [position, setPosition] = createSignal({ x: props.x, y: props.y });
  function place() {
    if (!menu) return;
    setPosition({
      x: Math.max(
        0,
        Math.min(props.x, globalThis.innerWidth - menu.offsetWidth),
      ),
      y: Math.max(
        0,
        Math.min(props.y, globalThis.innerHeight - menu.offsetHeight),
      ),
    });
  }
  createEffect(() => {
    props.items.length;
    place();
  });
  const enabledItems = () =>
    [...menu.querySelectorAll<HTMLButtonElement>("button")].filter((button) => !button.disabled);
  function attach(element: HTMLDivElement) {
    menu = element;
    const previous = document.activeElement;
    const outside = (event: PointerEvent) => {
      if (!menu.contains(event.target as Node)) props.close();
    };
    const key = (event: KeyboardEvent) => {
      if (event.key === "Escape") {
        event.preventDefault();
        event.stopPropagation();
        props.close();
      }
    };
    document.addEventListener("pointerdown", outside, true);
    document.addEventListener("keydown", key, true);
    globalThis.addEventListener("resize", place);
    queueMicrotask(() => {
      if (!menu.isConnected) return;
      place();
      (enabledItems()[0] ?? menu).focus();
    });
    onCleanup(() => {
      document.removeEventListener("pointerdown", outside, true);
      document.removeEventListener("keydown", key, true);
      globalThis.removeEventListener("resize", place);
      if (
        previous instanceof HTMLElement && menu.contains(document.activeElement)
      ) previous.focus();
    });
  }
  return (
    <Portal>
      <div
        ref={attach}
        class="wb-context-menu"
        role="menu"
        tabIndex={-1}
        style={{ left: position().x + "px", top: position().y + "px" }}
        onKeyDown={(event) => {
          if (!["ArrowDown", "ArrowUp", "Home", "End", "Enter"].includes(event.key)) return;
          const items = enabledItems();
          if (!items.length) return;
          event.preventDefault();
          const current = items.indexOf(
            document.activeElement as HTMLButtonElement,
          );
          if (event.key === "Enter") {
            items[current]?.click();
            return;
          }
          if (event.key === "Home" || event.key === "End") {
            items[event.key === "Home" ? 0 : items.length - 1].focus();
            return;
          }
          items[
            current < 0
              ? (event.key === "ArrowDown" ? 0 : items.length - 1)
              : (current + items.length +
                (event.key === "ArrowDown" ? 1 : -1)) % items.length
          ].focus();
        }}
      >
        <For each={props.items}>
          {(item) => (
            <button
              type="button"
              role="menuitem"
              disabled={item.enabled === false}
              onClick={() => {
                props.close();
                props.invokeAction(item.id);
              }}
            >
              {item.label}
            </button>
          )}
        </For>
      </div>
    </Portal>
  );
}
