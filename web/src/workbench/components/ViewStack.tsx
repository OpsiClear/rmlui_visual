import { createEffect, createMemo, createUniqueId, For, type JSX, on, onCleanup, Show } from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { hasOpenKeyboardDialog, isPlainKeyboardShortcut } from "../../utils/keyboardEventUtils.ts";
import { t } from "../locale.ts";
import { ToolButton } from "../ui/HoverTooltip.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { createDockDrag } from "./dockDrag.ts";
import { focusInside, rememberControl } from "./viewFocus.ts";
import { menuGesture, type ViewMenu } from "./viewMenu.tsx";

export function ViewStack(props: {
  store: WorkbenchStore;
  ids: () => string[];
  menu: ViewMenu;
  renderView: (id: string) => JSX.Element;
}) {
  const { store, menu } = props;
  const drag = createDockDrag(store);
  const sections = new Map<string, HTMLElement>();
  const layout = createMemo(() => {
    const next = new Map<string, string>();
    let previous = "", total = 0;
    for (const id of props.ids()) {
      if (store.viewCollapsed(id)) continue;
      if (previous) next.set(previous, id);
      total += store.stackWeight(id);
      previous = id;
    }
    return { next, total };
  });

  // Resize only the flexible content of the two expanded neighbours. Collapsed
  // headers between them keep their height and their saved weight.
  let cancel: (() => void) | undefined;
  createEffect(on([store.layoutVersion, store.dialog, store.quickPick, store.zenMode], () => cancel?.(), { defer: true }));
  onCleanup(() => cancel?.());

  function beginResize(event: PointerEvent, first: string, second: string, fraction: number) {
    if (
      event.button !== 0 || cancel || event.defaultPrevented ||
      event.ctrlKey || event.metaKey || event.altKey ||
      (event.isTrusted && !event.isPrimary)
    ) return;
    const sash = event.currentTarget as HTMLElement;
    const doc = sash.ownerDocument;
    const win = doc.defaultView!;
    const blocked = () => !sash.isConnected || store.dialog()?.open || store.quickPick() || hasOpenKeyboardDialog(doc);
    if (blocked()) return;
    const available = (id: string) => {
      const section = sections.get(id)!;
      return section.getBoundingClientRect().height - (parseFloat(win.getComputedStyle(section).flexBasis) || 0);
    };
    const size = available(first) + available(second);
    if (size <= 0) return;
    const { pointerId, clientY } = event;
    const value = (pointer: PointerEvent) => Math.max(0, Math.min(1, fraction + (pointer.clientY - clientY) / size));
    event.preventDefault();
    sash.focus({ preventScroll: true });
    if (event.isTrusted) sash.setPointerCapture(pointerId);
    const listeners = new win.AbortController();
    const capture = { capture: true, signal: listeners.signal };
    function finish() {
      cancel = undefined;
      listeners.abort();
      sash.style.removeProperty("transform");
      if (sash.hasPointerCapture?.(pointerId)) sash.releasePointerCapture(pointerId);
    }
    function interrupted(pointer: PointerEvent) {
      if (pointer.pointerId === pointerId) finish();
    }
    cancel = finish;
    win.addEventListener("pointermove", (pointer) => {
      if (pointer.pointerId !== pointerId) return;
      if (blocked()) return finish();
      sash.style.transform = `translateY(${(value(pointer) - fraction) * size}px)`;
    }, capture);
    win.addEventListener("pointerup", (pointer) => {
      if (pointer.pointerId !== pointerId) return;
      finish();
      if (!blocked() && pointer.clientY !== clientY) store.resizeStackPair(first, second, value(pointer));
    }, capture);
    win.addEventListener("pointercancel", interrupted, capture);
    sash.addEventListener("lostpointercapture", interrupted, capture);
    win.addEventListener("blur", finish, capture);
    win.addEventListener("pagehide", finish, capture);
    win.addEventListener("keydown", (key) => {
      if (key.key !== "Escape") return;
      key.preventDefault();
      key.stopPropagation();
      finish();
    }, capture);
  }

  function sash(first: string, second: string) {
    const fraction = createMemo(() => {
      const weight = store.stackWeight(first);
      return weight / (weight + store.stackWeight(second));
    });
    const label = createMemo(() =>
      t("Resize {first} and {second}", {
        first: accessibleIconName(store.viewLabel(first), first), second: accessibleIconName(store.viewLabel(second), second),
      })
    );
    return (
      <div
        class="workbench-sash workbench-sash--horizontal workbench-stack-sash"
        role="separator"
        aria-label={label()}
        aria-orientation="horizontal"
        aria-valuemin={0}
        aria-valuemax={100}
        aria-valuenow={Math.round(fraction() * 100)}
        tabIndex={0}
        onKeyDown={(event) => {
          if (!isPlainKeyboardShortcut(event, true) || cancel || store.quickPick() || hasOpenKeyboardDialog(event.currentTarget.ownerDocument)) return;
          const step = event.shiftKey ? 0.01 : 0.05;
          let next: number;
          if (event.key === "ArrowUp") next = fraction() - step;
          else if (event.key === "ArrowDown") next = fraction() + step;
          else if (event.key === "Home") next = 0;
          else if (event.key === "End") next = 1;
          else return;
          event.preventDefault();
          event.stopPropagation();
          store.resizeStackPair(first, second, next);
        }}
        onDblClick={() => store.resizeStackPair(first, second, 0.5)}
        onPointerDown={(event) => beginResize(event, first, second, fraction())}
      />
    );
  }

  return (
    <For each={props.ids()}>
      {(id) => {
        const expanded = createMemo(() => !store.viewCollapsed(id));
        const sectionId = createUniqueId();
        const name = createMemo(() => accessibleIconName(store.viewLabel(id), id));
        const managed = createMemo(() => store.hostManaged(id));
        const showMenu = (event: MouseEvent | KeyboardEvent) => {
          if (!menuGesture(event)) return;
          menu.open(event.currentTarget as HTMLElement, { container: store.viewContainer(id), view: id });
        };
        let actions!: HTMLButtonElement;
        let content!: HTMLDivElement;
        onCleanup(() => sections.delete(id));
        return (
          <>
            <section
              ref={(section) => sections.set(id, section)}
              class="workbench-view-section"
              classList={{ expanded: expanded() }}
              style={{ "flex-grow": expanded() ? String(store.stackWeight(id) / layout().total) : undefined }}
              aria-labelledby={`${sectionId}-label`}
              onFocusIn={({ target }) => {
                store.setFocusedView(id);
                if (expanded() && content.contains(target)) rememberControl(store, id, target);
              }}
            >
              <button
                ref={(header) => {
                  onCleanup(store.bindViewFocus(id, (inside) => {
                    if (!inside || !expanded() || !focusInside(store, id, content)) header.focus();
                  }));
                }}
                type="button"
                class="workbench-section-header"
                id={`${sectionId}-label`}
                data-dock-stack=""
                data-dock-view={id}
                aria-controls={expanded() ? sectionId : undefined}
                title={name()}
                aria-expanded={expanded()}
                aria-keyshortcuts="Shift+F10"
                onContextMenu={showMenu}
                onKeyDown={showMenu}
                onPointerDown={(event) => drag.begin(event, "view", id)}
                onClick={() => store.setViewCollapsed(id, expanded())}
              >
                <WorkbenchIcon name={expanded() ? "expand_more" : "chevron_right"} />
                <IconLabel text={store.viewLabel(id)} />
              </button>
              <Show when={!managed()}>
                <ToolButton
                  ref={actions}
                  class="workbench-icon-button workbench-section-actions"
                  tabIndex={-1}
                  aria-haspopup="menu"
                  aria-expanded={menu.anchor() === actions}
                  aria-label={t("Actions for {name}", { name: name() })}
                  onClick={showMenu}
                  onContextMenu={showMenu}
                  onKeyDown={showMenu}
                >
                  <WorkbenchIcon name="more_horiz" />
                </ToolButton>
              </Show>
              <Show when={expanded()}>
                <div ref={content} class="workbench-view-content" id={sectionId}>{props.renderView(id)}</div>
              </Show>
            </section>
            <Show
              when={(() => {
                const next = layout().next.get(id);
                return !managed() && next && !store.hostManaged(next) ? next : undefined;
              })()}
              keyed
            >
              {(second) => sash(id, second)}
            </Show>
          </>
        );
      }}
    </For>
  );
}
