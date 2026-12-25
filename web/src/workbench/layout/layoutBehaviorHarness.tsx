import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import type { JSX } from "solid-js";
import { render } from "solid-js/web";

export function mount(component: () => JSX.Element) {
  const host = document.createElement("div");
  document.body.append(host);
  const dispose = render(component, host);
  return {
    host,
    cleanup: async () => {
      dispose();
      host.remove();
      await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
    },
  };
}

export function keydown(key: string, options: KeyboardEventInit = {}) {
  const event = new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, ...options });
  document.activeElement!.dispatchEvent(event);
  return event.defaultPrevented;
}

export function press(key: string, options?: KeyboardEventInit) {
  assert.ok(keydown(key, options), `expected ${key} to be handled`);
}

export function box(node: Element, x: number, y: number, width: number, height: number) {
  Object.defineProperty(node, "getBoundingClientRect", {
    configurable: true, value: () => new DOMRect(x, y, width, height),
  });
}

export function dockPointer(node: Element, type: string, clientX: number, clientY: number) {
  node.dispatchEvent(new PointerEvent(type, { clientX, clientY, button: 0, pointerId: 1, bubbles: true, cancelable: true }));
}

export function dockClick(node: Element) {
  return node.dispatchEvent(new MouseEvent("click", { detail: 1, bubbles: true, cancelable: true }));
}

export function dockCue() {
  const cues = document.querySelectorAll<HTMLElement>(".workbench-dock-drop");
  assert.ok(cues.length <= 1, "a pointer owns at most one drop preview");
  return cues.item(0);
}
