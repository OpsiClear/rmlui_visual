import {
    createEffect,
    createMemo,
    createSignal,
    createUniqueId,
    For,
    type JSX,
    on,
    onCleanup,
    Show,
    type Signal,
} from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { hasOpenKeyboardDialog, isPlainKeyboardShortcut } from "../../utils/keyboardEventUtils.ts";
import { t } from "../locale.ts";
import type { ViewArea } from "../types.ts";
import HoverTooltip, { toolHint } from "../ui/HoverTooltip.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { createDockDrag } from "./dockDrag.ts";
import { focusContainer } from "./viewFocus.ts";

const primaryArea = "PrimarySideBar";
const noSeparators: readonly boolean[] = [];

function sameOrder<T>(a: readonly T[], b: readonly T[]) {
  return a.length === b.length && a.every((value, i) => value === b[i]);
}

// A host may omit the Activity Bar without changing the saved position.
const rails = new WeakMap<WorkbenchStore, Signal<number>>();
function railCount(store: WorkbenchStore) {
  let count = rails.get(store);
  if (!count) {
    count = createSignal(0);
    rails.set(store, count);
  }
  return count;
}

export function activityBarMounted(store: WorkbenchStore) {
  return store.activityBarPosition() !== "Hidden" && railCount(store)[0]() > 0;
}

function contribution(store: WorkbenchStore, id: string) {
  return store.activityDestinations().find((entry) => entry.id === id);
}

export function activityTitle(store: WorkbenchStore, id: string) {
  // An ID stands in for a missing title, and is never translated.
  if (store.containerTitle(id) !== id) return store.containerLabel(id);
  const title = contribution(store, id)?.title;
  return title ? t(title) : id;
}

// A contribution describes the button, not its placement. Even an all-closed
// container has a destination: activating it reopens its preferred view.
export function activityContainerIds(store: WorkbenchStore): string[] {
  return store.activityContainerIds();
}

export function WorkbenchActivityBar(props: {
  store: WorkbenchStore;
  inline?: boolean;
  children?: JSX.Element;
  /** A declared theme toggle takes the utility slot instead of the Settings dialog launcher. */
  themeAction?: string;
  settingsAction?: string;
  toolHelp?: Readonly<Record<string, string>>;
  onReveal?: (area: ViewArea) => void;
}) {
  const { store } = props;
  const position = createMemo(store.activityBarPosition);
  const horizontal = () => position() === "Top" || position() === "Bottom";
  const compact = createMemo(() => position() === "Side" && store.preferences.values().compactRail);
  const labeled = createMemo(() => store.activityBarLabels && !props.inline && position() === "Side" && !compact());
  const iconSize = createMemo<"md" | "lg">(() => horizontal() || compact() ? "md" : "lg");
  const ids = createMemo<string[]>(() => activityContainerIds(store), [], { equals: sameOrder });
  // Metadata can move buttons without changing the list or its viewport. Only
  // changed boundaries, not badge updates, should scroll the current item back into view.
  const separatorBefore = createMemo<readonly boolean[]>(() => {
    if (props.inline || position() !== "Side" || !store.activityDestinations().some((item) => item.activityGroup)) {
      return noSeparators;
    }
    let previous: string | undefined;
    return ids().map((id) => {
      const group = contribution(store, id)?.activityGroup;
      const split = !!previous && !!group && previous !== group;
      previous = group;
      return split;
    });
  }, noSeparators, { equals: sameOrder });
  const drag = createDockDrag(store);
  const buttons = new Map<string, HTMLButtonElement>();
  const [focused, setFocused] = createSignal<string>();
  // Capture focus before Solid removes or moves any of the keyed buttons.
  const beforeReconcile = createMemo(on(ids, () => focused()));
  let list!: HTMLDivElement;
  let utilities!: HTMLDivElement;

  const primarySelection = createMemo(() =>
    store.areaToggleStatus(primaryArea).checked ? store.selectedContainer(primaryArea) : ""
  );
  const tabStop = createMemo(() => {
    const current = focused();
    return current && ids().includes(current) ? current : primarySelection() || ids()[0];
  });
  const utility = createMemo(() => {
    const id = props.themeAction || props.settingsAction;
    if (!id || ids().includes(id)) return;
    const action = store.describeAction(id);
    return action?.status.visible ? action : undefined;
  });

  function reveal(button: HTMLButtonElement) {
    const side = !horizontal();
    const offset = side ? button.offsetTop : button.offsetLeft;
    const size = side ? button.offsetHeight : button.offsetWidth;
    const extent = side ? list.clientHeight : list.clientWidth;
    const scroll = side ? "scrollTop" : "scrollLeft";
    if (offset < list[scroll]) list[scroll] = offset;
    else if (offset + size > list[scroll] + extent) list[scroll] = offset + size - extent;
  }

  function watchList(element: HTMLDivElement) {
    list = element;
    const [, setCount] = railCount(store);
    setCount((count) => count + 1);
    createEffect(on(ids, () => {
      const restore = beforeReconcile();
      const { activeElement, body } = element.ownerDocument;
      if (!restore || (activeElement !== body && activeElement?.isConnected)) return;
      const target = buttons.get(restore) ?? buttons.get(tabStop()) ??
        utilities.querySelector<HTMLButtonElement>("button:not(:disabled)");
      target?.focus({ preventScroll: true });
    }, { defer: true }));
    const showCurrent = () => {
      const item = buttons.get(tabStop());
      if (item) reveal(item);
    };
    // Enlarging the labels changes the row pitch even if the list itself doesn't resize.
    const labelSize = createMemo(() => labeled() ? store.preferences.values().textSize : 0);
    createEffect(on([ids, primarySelection, position, compact, separatorBefore, labelSize], showCurrent));
    const observer = new ResizeObserver(showCurrent);
    observer.observe(list);
    onCleanup(() => {
      const doc = element.ownerDocument;
      const workspace = element.contains(doc.activeElement) && element.closest(".app-workspace-area");
      observer.disconnect();
      setFocused(undefined);
      setCount((count) => count - 1);
      if (workspace) queueMicrotask(() => {
        if (!workspace.isConnected || (doc.activeElement !== doc.body && doc.activeElement?.isConnected) ||
          hasOpenKeyboardDialog(doc)) return;
        workspace.querySelector<HTMLButtonElement>(
          '.app-left-panel-area .workbench-sidebar-tabs [aria-selected="true"], .app-left-panel-area .workbench-sidebar-layout',
        )?.focus({ preventScroll: true });
      });
    });
  }

  function navigate(event: KeyboardEvent, index: number) {
    if (!isPlainKeyboardShortcut(event)) return;
    const next = horizontal() ? "ArrowRight" : "ArrowDown";
    const previous = horizontal() ? "ArrowLeft" : "ArrowUp";
    const key = event.key;
    if (key !== next && key !== previous && key !== "Home" && key !== "End") return;
    event.preventDefault();
    event.stopPropagation();
    const count = ids().length;
    const target = key === "Home" ? 0 : key === "End" ? count - 1
      : (index + (key === next ? 1 : -1) + count) % count;
    buttons.get(ids()[target])!.focus({ preventScroll: true });
  }

  function destination(id: string, index: () => number) {
    const item = createMemo(() => contribution(store, id));
    const title = createMemo(() => accessibleIconName(activityTitle(store, id), id));
    const name = createMemo(() => store.activityIcon(id));
    const views = createMemo(() => store.viewsInContainer(id));
    const collection = createMemo(() => {
      const collections = store.collections();
      for (const view of views()) {
        if (collections[view]?.activityBadge) return collections[view];
      }
    });
    const badge = createMemo(() => collection()?.activityBadge ?? item()?.badge);
    const alert = createMemo(() => {
      const live = collection();
      return live ? live.activityBadgeAlert : item()?.alert;
    });
    // The navigation command belongs to the view, not its position in the rail.
    const target = createMemo(() => store.preferredView(id) || (views().length === 1 ? views()[0] : ""));
    const shortcut = createMemo(() => {
      const action = target() && store.describeAction(target());
      return action && action.status.enabled ? action.definition.shortcut : undefined;
    });
    const description = () => {
      const help = props.toolHelp?.[id] ?? props.toolHelp?.[target()];
      return help && t(help);
    };
    const hint = createMemo(() => {
      const label = toolHint(title(), shortcut());
      const count = badge();
      const shown = !count ? label : `${label} (${alert() ? t("Warning: {count}", { count }) : count})`;
      return toolHint(shown, undefined, description());
    });
    const badgeId = createUniqueId();
    const current = () => primarySelection() === id;
    onCleanup(() => buttons.delete(id));

    function activate() {
      if (props.inline && store.selectContainer(primaryArea, id)) props.onReveal?.(primaryArea);
      else if (current()) store.toggleArea(primaryArea);
      else if (store.revealContainer(primaryArea, id)) props.onReveal?.(primaryArea);
    }
    function click(event: MouseEvent) {
      if (store.containerArea(id) !== primaryArea) return;
      (event.currentTarget as HTMLButtonElement).focus({ preventScroll: true });
      const actions = store.activityActions;
      if (actions && Object.hasOwn(actions, id)) store.performAction(actions[id], "click", activate);
      else activate();
      // As in VS Code, the user goes on in the container that opens. After closing it the focus stays here.
      if (current()) focusContainer(store, id);
    }

    const control = (
      <HoverTooltip text={hint()} popup="only">
        <button
          ref={(button) => buttons.set(id, button)}
          type="button"
          class="workbench-activity-item"
          classList={{ active: current() }}
          data-container-id={id}
          aria-label={title()}
          aria-description={description()}
          aria-keyshortcuts={shortcut()?.replace("Ctrl+", "Control+")}
          aria-current={current() ? "true" : undefined}
          aria-expanded={current()}
          aria-describedby={badge() ? badgeId : undefined}
          tabIndex={tabStop() === id ? 0 : -1}
          onFocus={(event) => {
            setFocused(id);
            reveal(event.currentTarget);
          }}
          onBlur={() => setFocused(undefined)}
          onKeyDown={(event) => navigate(event, index())}
          onPointerDown={(event) => drag.begin(event, "container", id)}
          onClick={click}
        >
          <span class="workbench-activity-indicator" aria-hidden="true" />
          <WorkbenchIcon name={name()} size={iconSize()} />
          <Show when={labeled()}>
            <span class="workbench-activity-label" aria-hidden="true">{title()}</span>
          </Show>
          <Show when={badge()}>
            <span id={badgeId} class="workbench-activity-badge" classList={{ alert: alert() }}>
              {badge()}
            </span>
          </Show>
        </button>
      </HoverTooltip>
    );
    return (
      <>
        <Show when={separatorBefore()[index()]}>
          <span class="workbench-activity-separator" aria-hidden="true" />
        </Show>
        {control}
      </>
    );
  }

  return (
    <Show when={position() !== "Hidden"}>
      <nav
        class="workbench-activity-bar"
        aria-label={t("Activity Bar")}
        classList={{
          "workbench-activity-bar--horizontal": horizontal(),
          "workbench-activity-bar--top": position() === "Top",
          "workbench-activity-bar--bottom": position() === "Bottom",
          "workbench-activity-bar--compact": compact(),
          "workbench-activity-bar--labeled": labeled(),
          "workbench-activity-bar--right": position() === "Side" && store.sideBarPosition() === "Right",
        }}
      >
        <div
          ref={watchList}
          class="workbench-activity-views"
          role="toolbar"
          aria-label={t("Views")}
          aria-orientation={horizontal() ? "horizontal" : "vertical"}
          on:wheel={(event) => {
            if (!horizontal() || event.deltaX || event.ctrlKey || list.scrollWidth <= list.clientWidth) return;
            event.preventDefault();
            const unit = event.deltaMode === 1 ? list.clientHeight : event.deltaMode === 2 ? list.clientWidth : 1;
            list.scrollLeft += event.deltaY * unit;
          }}
        >
          <For each={ids()}>{destination}</For>
        </div>
        <div ref={utilities} class="workbench-activity-utilities">
          {props.children}
          <Show when={utility()}>
            {(action) => {
              const title = createMemo(() => accessibleIconName(t(action().definition.title), action().definition.id));
              const reason = () => action().status.disabledReason && t(action().status.disabledReason!);
              const hint = () => {
                const { id, shortcut } = action().definition;
                const help = props.toolHelp?.[id];
                return toolHint(title(), shortcut, reason() || help && t(help));
              };
              return (
                <HoverTooltip text={hint()} popup="only">
                  <button
                    type="button"
                    class="workbench-activity-item"
                    disabled={!action().status.enabled}
                    aria-label={props.themeAction ? title() : t("Settings")}
                    aria-description={reason() || hint()}
                    aria-keyshortcuts={action().definition.shortcut?.replace("Ctrl+", "Control+")}
                    aria-haspopup={props.themeAction ? undefined : "dialog"}
                    aria-pressed={props.themeAction ? action().status.checked : undefined}
                    onClick={(event) => {
                      event.currentTarget.focus({ preventScroll: true });
                      store.invokeAction(action().definition.id, {}, "click");
                    }}
                  >
                    <Show when={props.themeAction}>
                      <span class="workbench-activity-indicator" aria-hidden="true" />
                    </Show>
                    <WorkbenchIcon name={props.themeAction ? "palette" : "settings"} size={iconSize()} />
                  </button>
                </HoverTooltip>
              );
            }}
          </Show>
        </div>
      </nav>
    </Show>
  );
}
