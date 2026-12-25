import { strict as assert } from "node:assert";
import type { JSX } from "solid-js";
import { render } from "solid-js/web";
import type { TableSnapshot } from "../types.ts";

export function mount(component: () => JSX.Element) {
  const host = document.createElement("div");
  document.body.append(host);
  const dispose = render(component, host);
  return {
    host,
    cleanup: () => {
      dispose();
      host.remove();
    },
  };
}

export function tablePage(offset: number, revision: number): TableSnapshot {
  return {
    viewId: "records",
    revision,
    totalRows: 1000,
    totalUnfiltered: 1000,
    columns: [{
      id: "name",
      label: "Name",
      sortable: true,
      numeric: false,
      widthDp: 120,
    }],
    rows: Array.from({ length: 100 }, (_, i) => ({
      id: String(offset + i),
      cells: [{ text: "Record " + (offset + i) }],
      selected: offset + i === 0,
      badge: "",
    })),
    primaryId: "0",
    anchorId: "0",
    selectedIds: ["0"],
    query: {
      offset,
      limit: 100,
      sortColumn: "",
      ascending: true,
      filterText: "",
    },
  };
}

export function tableViewport(host: Element) {
  const viewport = host.querySelector<HTMLElement>('[role="grid"]')!;
  const heading = host.querySelector<HTMLElement>(".wb-table-header")!;
  Object.defineProperty(heading, "clientHeight", { value: 24 });
  Object.defineProperty(heading, "offsetHeight", { value: 25 });
  Object.defineProperty(viewport, "clientHeight", { value: 145 });
  viewport.dispatchEvent(new Event("scroll"));
  return viewport;
}

export function selectedPanel(tab: HTMLButtonElement) {
  const list = tab.closest('[role="tablist"]')!;
  const panel = document.getElementById(tab.getAttribute("aria-controls")!)!;
  assert.equal(panel.getAttribute("role"), "tabpanel");
  assert.equal(panel.getAttribute("aria-labelledby"), tab.id);
  assert.equal(document.getElementById(tab.id), tab);
  for (const item of list.querySelectorAll<HTMLButtonElement>('[role="tab"]')) {
    assert.equal(item.getAttribute("aria-controls"), panel.id);
    assert.equal(item.getAttribute("aria-selected"), String(item === tab));
    assert.equal(item.tabIndex, item === tab ? 0 : -1);
    assert.equal(item.hasAttribute("aria-pressed"), false);
  }
  return panel;
}

export function tabKey(tab: HTMLElement, key: string, options: KeyboardEventInit = {}) {
  const event = new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, ...options });
  tab.dispatchEvent(event);
  return event.defaultPrevented;
}

export async function waitFor<T>(read: () => T | null | undefined, label = "element"): Promise<T> {
  for (let i = 0; i < 100; i++) {
    const value = read();
    if (value !== null && value !== undefined) return value;
    await new Promise((resolve) => setTimeout(resolve, 10));
  }
  throw new Error(`Timed out waiting for ${label}`);
}
