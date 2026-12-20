import { createEffect, onCleanup } from "solid-js";
import { isPlainKeyboardShortcut } from "../../utils/keyboardEventUtils.ts";

export function tabId(panelId: string, id: string) {
  return `${panelId}-tab-${encodeURIComponent(id)}`;
}

export function nextTab<T>(event: KeyboardEvent, tabs: readonly T[], current: T) {
  if (!isPlainKeyboardShortcut(event)) return;
  const count = tabs.length;
  let index: number;
  switch (event.key) {
    case "ArrowLeft": index = (tabs.indexOf(current) + count - 1) % count; break;
    case "ArrowRight": index = (tabs.indexOf(current) + 1) % count; break;
    case "Home": index = 0; break;
    case "End": index = count - 1; break;
    default: return;
  }
  event.preventDefault();
  event.stopPropagation();
  return tabs[index];
}

function revealTab(list: HTMLElement, label: HTMLElement) {
  // Include an editor's close action in the scroll target, not in its selection.
  const tab = label.closest<HTMLElement>(".workbench-editor-tab") ?? label;
  const left = tab.offsetLeft;
  // Leave room for independently rounded offsets and widths at fractional zoom.
  const end = Math.min(left, left + tab.offsetWidth - list.clientWidth + (tab === label ? 0 : 1));
  if (left < list.scrollLeft) list.scrollLeft = left;
  else if (end > list.scrollLeft) list.scrollLeft = end;
}

export function revealSelectedTab(list: HTMLElement) {
  if (list.scrollWidth <= list.clientWidth) return;
  const label = list.querySelector<HTMLElement>('[role="tab"][aria-selected="true"][tabindex="0"]') ??
    list.querySelector<HTMLElement>('[role="tab"][aria-selected="true"]');
  if (label) revealTab(list, label);
}

// Only the two slots crossing a scrollport edge can expose a detached close.
// Use painted coordinates, allowing one pixel for scroll snapping.
function cutSlot(list: HTMLElement, edge: number) {
  const tabs = list.children;
  let low = 0, high = tabs.length;
  while (low < high) {
    const index = (low + high) >>> 1;
    const tab = tabs[index];
    const rect = tab.getBoundingClientRect();
    if (edge <= rect.left + 1) high = index;
    else if (edge >= rect.right - 1) low = index + 1;
    else return tab;
  }
}

function watchEditorEdges(list: HTMLElement) {
  let first: Element | undefined, last: Element | undefined;
  function update() {
    const { scrollLeft, clientWidth, scrollWidth } = list;
    const rect = scrollWidth > clientWidth ? list.getBoundingClientRect() : undefined;
    const left = rect && scrollLeft > 0 ? cutSlot(list, rect.left) : undefined;
    const right = rect && scrollLeft + clientWidth < scrollWidth ? cutSlot(list, rect.right) : undefined;
    if (left === first && right === last) return;
    first?.removeAttribute("data-clipped");
    last?.removeAttribute("data-clipped");
    first = left;
    last = right;
    first?.setAttribute("data-clipped", "");
    last?.setAttribute("data-clipped", "");
  }
  function focus(event: FocusEvent) {
    const label = event.target as HTMLElement;
    if (!label.matches('[role="tab"]:focus-visible')) return;
    revealTab(list, label);
    update();
  }
  list.addEventListener("scroll", update);
  list.addEventListener("focusin", focus);
  onCleanup(() => {
    list.removeEventListener("scroll", update);
    list.removeEventListener("focusin", focus);
  });
  return update;
}

export function watchTabRow(list: HTMLElement, contents: () => void, selection: () => string | null | undefined) {
  const updateEdges = list.classList.contains("workbench-editor-tab-list") ? watchEditorEdges(list) : undefined;
  const observer = new ResizeObserver((entries) => {
    if (updateEdges) {
      const row = entries.find((entry) => entry.target === list);
      if (row) {
        const style = getComputedStyle(list);
        const min = parseFloat(style.getPropertyValue("--size-tab-min")) +
          parseFloat(style.getPropertyValue("--size-tab-close"));
        list.toggleAttribute("data-label-only", row.contentRect.width < min);
      }
    }
    const focused = updateEdges && list.querySelector<HTMLElement>('[role="tab"]:focus-visible');
    if (focused) revealTab(list, focused);
    else revealSelectedTab(list);
    updateEdges?.();
  });
  createEffect(() => {
    contents();
    observer.observe(list);
    // A new caption, marker or close command can push the selection offscreen without resizing the row.
    for (const tab of list.children) observer.observe(tab);
    onCleanup(() => observer.disconnect());
    createEffect(() => {
      if (selection()) revealSelectedTab(list);
      updateEdges?.();
    });
  });
}
