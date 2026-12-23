import { createEffect, createMemo, createSignal, createUniqueId, For, type JSX, on, onCleanup, Show } from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { isPlainKeyboardShortcut } from "../../utils/keyboardEventUtils.ts";
import { t } from "../locale.ts";
import { ToolButton } from "../ui/HoverTooltip.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { createDockDrag } from "./dockDrag.ts";
import { nextTab, tabId, watchTabRow } from "./tabNavigation.ts";
import { focusContainer, focusInside, rememberControl } from "./viewFocus.ts";
import { createViewMenu, menuGesture, type ViewMenu, type ViewMenuItem } from "./viewMenu.tsx";
import { ViewStack } from "./ViewStack.tsx";
import { activityBarMounted, activityTitle } from "./WorkbenchActivityBar.tsx";
import "./sidebarHeading.css";

interface Tabs {
  panelId: string;
  ids: () => string[];
  selected: () => string;
  /** On screen, in the current language. */
  title: (id: string) => string;
  activate: (id: string) => void;
}

interface ViewTabs extends Tabs {
  store: WorkbenchStore;
  container: () => string;
  stacked: () => boolean;
  menu: ViewMenu;
}

export interface AreaTabs extends Tabs {
  area: "PrimarySideBar" | "SecondarySideBar" | "Panel";
  viewTabs: () => boolean;
  nested: () => boolean;
  /** The English title behind `title`, to compare with a host's own labels. */
  source: (id: string) => string;
  heading: () => string;
  views: ViewTabs;
}

const tabOrder = {
  equals: (a: string[], b: string[]) => a.length === b.length && a.every((id, i) => id === b[i]),
};

function createViews(store: WorkbenchStore, container: () => string): ViewTabs {
  const ids = createMemo<string[]>(() => store.viewsInContainer(container(), true), [], tabOrder);
  return {
    store,
    container,
    ids,
    menu: createViewMenu(store),
    panelId: createUniqueId(),
    stacked: createMemo(() => ids().length > 1 && store.containerStacked(container())),
    selected: createMemo(() => store.preferredView(container())),
    title: store.viewLabel,
    activate: store.revealView,
  };
}

export function panelTabsInHeader(store: WorkbenchStore) {
  return store.insetSidebars() || store.editorToolbar();
}

export function createAreaTabs(
  store: WorkbenchStore, area: AreaTabs["area"], hiddenActivityBarFallback: "tabs" | "title" = "tabs",
): AreaTabs {
  const containers = createMemo<string[]>(() => store.containersInArea(area, true), [], tabOrder);
  const views = createViews(store, createMemo(() => store.selectedContainer(area)));
  // The rail switches primary containers. Only sibling views need tabs inside the active one.
  const rail = () => area === "PrimarySideBar" && activityBarMounted(store);
  const viewTabs = createMemo(() =>
    (rail() || containers().length === 1) && !views.stacked() && views.ids().length > 1
  );
  const nested = createMemo(() => !viewTabs() && !views.stacked() && views.ids().length > 1);
  const heading = createMemo(() => {
    if (area !== "PrimarySideBar" || viewTabs()) return "";
    const title = hiddenActivityBarFallback === "title" && store.activityBarPosition() === "Hidden";
    return rail() || title ? activityTitle(store, views.container()) : "";
  });
  const ids = createMemo(() => viewTabs() ? views.ids() : containers());
  const selected = createMemo(() => viewTabs() ? views.selected() : views.container());
  /** The view a tab is named after. Other tabs carry their container's name. */
  function namesake(id: string) {
    if (viewTabs()) return id;
    if (area === "Panel" && containers().length === 1 && views.ids().length === 1) return views.selected();
  }
  function title(id: string) {
    const view = namesake(id);
    if (view !== undefined) return store.viewLabel(view);
    return area === "PrimarySideBar" ? activityTitle(store, id) : store.containerLabel(id);
  }
  function source(id: string) {
    const view = namesake(id);
    if (view !== undefined) return store.viewTitle(view);
    const name = store.containerTitle(id);
    if (area !== "PrimarySideBar" || name !== id) return name;
    return store.activityDestinations().find((entry) => entry.id === id)?.title || id;
  }
  function activate(id: string) {
    if (viewTabs()) views.activate(id);
    else if (store.containerStacked(id) && store.viewsInContainer(id, true).length > 1) store.selectContainer(area, id);
    else store.revealContainer(area, id);
  }
  return { area, views, viewTabs, nested, source, heading, ids, selected, title, activate, panelId: createUniqueId() };
}

function activateAndFocus(list: HTMLElement, tabs: Tabs, id: string) {
  tabs.activate(id);
  const tab = list.ownerDocument.getElementById(tabId(tabs.panelId, tabs.selected()));
  const target = tab?.hasAttribute("aria-hidden")
    ? list.closest(".workbench-panel-tabs")?.querySelector<HTMLElement>('[role="tab"][tabindex="0"]')
    : tab;
  target?.focus({ preventScroll: true });
}

function tabChoices(items: ViewMenuItem[], tabs: Tabs, anchor: HTMLElement) {
  const toolbar = { role: "choice", group: tabs.panelId } as const;
  for (const id of tabs.ids()) {
    items.push({
      id: tabId(tabs.panelId, id), label: tabs.title(id), checked: id === tabs.selected(), toolbar,
      run: () => anchor.matches('[role="tab"]') ? activateAndFocus(anchor, tabs, id) : tabs.activate(id),
    });
  }
}

function TabButtons(props: {
  tabs: AreaTabs | ViewTabs;
  overflow?: () => Set<string> | undefined;
  openMenu: (anchor: HTMLElement) => void;
}) {
  const { tabs } = props;
  const outer = "views" in tabs ? tabs : undefined;
  const views = "views" in tabs ? tabs.views : tabs;
  const { store } = views;
  const drag = createDockDrag(store);
  return (
    <For each={tabs.ids()}>
      {(id, index) => {
        const name = createMemo(() => accessibleIconName(tabs.title(id), id));
        const buttonId = tabId(tabs.panelId, id);
        const selected = createMemo(() => tabs.selected() === id);
        const hidden = createMemo(() => props.overflow?.()?.has(buttonId));
        const group = createMemo(() => outer && !outer.viewTabs() ? id : undefined);
        // A lone tab is both the only pane's handle and a container insertion target.
        const view = createMemo(() => {
          if (!group()) return id;
          const members = selected() ? views.ids() : store.viewsInContainer(id, true);
          return members.length === 1 ? members[0] : undefined;
        });
        const collapsed = createMemo(() => !!view() && store.viewCollapsed(view()!));
        return (
          <button
            type="button"
            role="tab"
            class="workbench-panel-tab"
            classList={{ overflowed: hidden() }}
            id={buttonId}
            title={name()}
            data-dock-container={group()}
            data-dock-view={view()}
            aria-label={name()}
            aria-description={collapsed() ? t("Collapsed. Activate to expand.") : undefined}
            aria-controls={tabs.selected() ? tabs.panelId : undefined}
            aria-selected={selected()}
            aria-hidden={hidden() || undefined}
            aria-keyshortcuts="Shift+F10"
            tabIndex={!hidden() && (selected() || (!tabs.selected() && index() === 0)) ? 0 : -1}
            onFocus={() => store.setFocusedView(view() ?? store.preferredView(id))}
            onPointerDown={(event) => drag.begin(event, group() ? "container" : "view", id)}
            onClick={() => tabs.activate(id)}
            onContextMenu={(event) => {
              if (menuGesture(event)) props.openMenu(event.currentTarget);
            }}
            onKeyDown={(event) => {
              if (menuGesture(event)) return props.openMenu(event.currentTarget);
              const next = nextTab(event, tabs.ids(), id);
              if (next !== undefined) activateAndFocus(event.currentTarget, tabs, next);
            }}
          >
            <Show when={collapsed()}><WorkbenchIcon name="chevron_right" /></Show>
            <IconLabel text={tabs.title(id)} />
          </button>
        );
      }}
    </For>
  );
}

function ViewTabList(props: { tabs: ViewTabs; label: string }) {
  const { tabs } = props;
  let list!: HTMLDivElement;
  function openMenu(anchor: HTMLElement) {
    const choices: ViewMenuItem[] = [];
    if (list.scrollWidth > list.clientWidth) tabChoices(choices, tabs, anchor);
    tabs.menu.open(anchor, {
      container: tabs.container(), view: anchor.dataset.dockView, choices,
      panelId: tabs.store.containerArea(tabs.container()) === "Panel" ? tabs.panelId : undefined,
    });
  }
  return (
    <div
      ref={(element) => {
        list = element;
        watchTabRow(element, tabs.ids, tabs.selected);
      }}
      class="workbench-panel-tabs workbench-sidebar-header workbench-child-tabs"
      role="tablist"
      aria-label={props.label}
    >
      <TabButtons tabs={tabs} openMenu={openMenu} />
    </div>
  );
}

export function SideBarTabs(props: { tabs: AreaTabs; onReset?: () => void; children?: JSX.Element }) {
  const { area, ids, selected, views, viewTabs, nested, heading, panelId } = props.tabs;
  const { store, container, menu, stacked } = views;
  const drag = createDockDrag(store);
  const primary = area === "PrimarySideBar";
  const panel = area === "Panel";
  const inline = createMemo(() => panel && panelTabsInHeader(store));
  const label = () => panel ? t("Panel views") : primary ? t("Primary Side Bar") : t("Secondary Side Bar");
  const menuLabel = () => panel ? t("View actions") : primary ? t("Primary Side Bar Layout") : t("Secondary Side Bar Layout");
  const menuHint = () => panel || !overflow() ? menuLabel()
    : primary ? t("More views and Primary Side Bar layout") : t("More views and Secondary Side Bar layout");
  const [overflow, setOverflow] = createSignal<Set<string>>();
  let list!: HTMLDivElement;
  let layout!: HTMLButtonElement;
  const name = createMemo(() => heading() && accessibleIconName(heading(), selected()));
  const collapsedHeading = createMemo(() => !!heading() && !stacked() && store.viewCollapsed(views.selected()));
  const hadTabFocus = createMemo(on([ids, heading, nested, inline], () => list?.contains(list.ownerDocument.activeElement)));

  function fitTabs() {
    if (!list.clientWidth) return;
    const buttons = list.querySelectorAll<HTMLButtonElement>('[role="tab"]');
    const children = inline() && nested() ? list.lastElementChild : undefined;
    const compact = children && list.clientWidth < 2 * layout.offsetWidth;
    const current = (button: HTMLButtonElement) => button.getAttribute("aria-selected") === "true" ||
      (!selected() && button === buttons[0]);
    let hidden: Set<string> | undefined;
    let room = list.clientWidth;
    for (const button of buttons) {
      if (compact && button.parentElement !== children) (hidden ??= new Set()).add(button.id);
      else if (current(button)) room -= button.offsetWidth;
    }
    // Reserve both active labels first, then keep siblings of the active view
    // together before spending any remaining space on other containers.
    function fit(child: boolean) {
      for (const button of buttons) {
        if ((button.parentElement === children) !== child || current(button)) continue;
        const width = button.offsetWidth;
        if (width <= room) room -= width;
        else (hidden ??= new Set()).add(button.id);
      }
    }
    if (children) fit(true);
    if (!compact) fit(false);
    const focused = list.ownerDocument.activeElement;
    if (!panel) {
      const packed = room < layout.offsetWidth;
      list.toggleAttribute("data-close-in-menu", packed);
      if (packed && focused?.matches(".workbench-sidebar-toggle") && list.parentElement?.contains(focused) &&
        getComputedStyle(focused).visibility === "hidden") {
        layout.focus({ preventScroll: true });
      }
    }
    setOverflow(hidden);
    if (focused && list.contains(focused) && hidden?.has(focused.id)) {
      const tabs = compact || focused.parentElement === children ? views : props.tabs;
      (list.ownerDocument.getElementById(tabId(tabs.panelId, tabs.selected())) ?? layout).focus({ preventScroll: true });
    }
  }

  createEffect(() => {
    if (heading() || !ids().length || panel && !inline()) {
      setOverflow(undefined);
      list.removeAttribute("data-close-in-menu");
      if (panel && !inline()) watchTabRow(list, ids, selected);
      return;
    }
    if (inline() && nested()) views.ids();
    const doc = list.ownerDocument;
    const win = doc.defaultView!;
    let pending = 0;
    // The text renderer supplies intrinsic label widths outside the observer's layout pass.
    function scheduleFit() {
      if (!pending) pending = win.requestAnimationFrame(() => {
        pending = 0;
        fitTabs();
      });
    }
    const observer = new win.ResizeObserver(scheduleFit);
    observer.observe(list);
    for (const button of list.querySelectorAll("button")) observer.observe(button);
    doc.fonts?.addEventListener("loadingdone", scheduleFit);
    win.addEventListener("resize", scheduleFit);
    onCleanup(() => {
      observer.disconnect();
      doc.fonts?.removeEventListener("loadingdone", scheduleFit);
      win.removeEventListener("resize", scheduleFit);
      if (pending) win.cancelAnimationFrame(pending);
    });
    createEffect(on([selected, views.selected], fitTabs));
  });
  createEffect(on([ids, heading, nested, inline], () => {
    const { activeElement, body } = list.ownerDocument;
    if (hadTabFocus() && (activeElement === body || !activeElement?.isConnected)) {
      (list.querySelector<HTMLButtonElement>('[role="tab"][tabindex="0"]') ?? layout)?.focus({ preventScroll: true });
    }
  }, { defer: true }));

  function layoutMenu(anchor: HTMLElement) {
    const group = anchor.dataset.dockContainer;
    const id = group || container() || ids()[0];
    const view = anchor.dataset.dockView ?? (anchor === layout && !stacked() ? views.selected() : undefined);
    const choices: ViewMenuItem[] = [];
    const current = id === container() && (!view || views.selected() === view);
    if (current && primary && (heading() || (anchor === layout && activityBarMounted(store)))) {
      const containers = store.containersInArea(area, true);
      const toolbar = { role: "choice", group: "sidebar.activities" } as const;
      if (containers.length > 1) for (const item of containers) {
        choices.push({
          id: `container:${item}`, label: activityTitle(store, item), toolbar, checked: item === id,
          run() {
            if (store.revealContainer(area, item)) focusContainer(store, item);
          },
        });
      }
    }
    if (current && !heading()) {
      const hidden = overflow();
      const outerOverflow = panel && !inline() ? list.scrollWidth > list.clientWidth
        : hidden && ids().some((item) => hidden.has(tabId(panelId, item)));
      if (outerOverflow) tabChoices(choices, props.tabs, anchor);
      if (nested()) {
        const row = list.ownerDocument.getElementById(tabId(views.panelId, views.selected()))?.parentElement;
        const childOverflow = inline() ? hidden && views.ids().some((item) => hidden.has(tabId(views.panelId, item)))
          : outerOverflow || row && row.scrollWidth > row.clientWidth;
        if (childOverflow) tabChoices(choices, views, anchor);
      }
    }
    menu.open(anchor, {
      label: menuLabel(), container: id, view, choices, onReset: props.onReset,
      groupTitle: group || anchor === layout ? primary ? activityTitle(store, id) : store.containerLabel(id) : undefined,
      panelId: panel ? nested() ? views.panelId : panelId : undefined,
    });
  }

  function triggerMenu(event: MouseEvent | KeyboardEvent) {
    if (menuGesture(event)) layoutMenu(event.currentTarget as HTMLElement);
  }
  return (
    <>
      <div
        ref={list}
        class={heading() ? "workbench-sidebar-title" : panel && !inline()
          ? "workbench-panel-tabs" : "workbench-panel-tabs workbench-sidebar-tabs"}
        id={heading() ? `${panelId}-title` : undefined}
        role={heading() ? "heading" : !inline() && ids().length ? "tablist" : undefined}
        aria-level={heading() ? 2 : undefined}
        aria-label={inline() ? undefined : name() || label()}
        aria-keyshortcuts={heading() ? "Shift+F10" : undefined}
        tabIndex={collapsedHeading() ? 0 : -1}
        aria-description={collapsedHeading() ? t("Collapsed. Activate to expand.") : undefined}
        title={name() || undefined}
        data-dock-container={heading() ? container() : undefined}
        data-dock-view={heading() && !stacked() ? views.selected() : undefined}
        onFocus={() => { if (heading()) store.setFocusedView(views.selected()); }}
        onFocusOut={(event) => {
          if ((event.relatedTarget as Element | null)?.closest?.(".app-canvas-area")) store.setFocusedView("");
        }}
        onPointerDown={(event) => {
          if (heading()) drag.begin(event, "container", container());
        }}
        onClick={() => { if (collapsedHeading()) views.activate(views.selected()); }}
        onContextMenu={(event) => { if (heading()) triggerMenu(event); }}
        onKeyDown={(event) => {
          if (!heading()) return;
          if (collapsedHeading() && isPlainKeyboardShortcut(event) && (event.key === "Enter" || event.key === " ")) {
            event.preventDefault();
            event.stopPropagation();
            views.activate(views.selected());
            store.focusView(views.selected());
          } else triggerMenu(event);
        }}
      >
        <Show when={heading()} fallback={
          <Show when={inline()} fallback={<TabButtons tabs={props.tabs} overflow={overflow} openMenu={layoutMenu} />}>
            <div
              class="workbench-sidebar-tabs workbench-panel-tab-group"
              role="tablist"
              aria-hidden={nested() && overflow()?.has(tabId(panelId, selected())) || undefined}
              aria-label={viewTabs() ? t("Panel views") : t("View containers")}
            >
              <TabButtons tabs={props.tabs} overflow={overflow} openMenu={layoutMenu} />
            </div>
            <Show when={nested()}>
              <div class="workbench-sidebar-tabs workbench-panel-tab-group" role="tablist" aria-label={t("Views")}>
                <TabButtons tabs={views} overflow={overflow} openMenu={layoutMenu} />
              </div>
            </Show>
          </Show>
        }>
          <Show when={collapsedHeading()}><WorkbenchIcon name="chevron_right" /></Show>
          <IconLabel text={heading()} />
        </Show>
      </div>
      {props.children}
      <Show when={ids().length > 0}>
        <ToolButton
          ref={layout}
          class="workbench-icon-button workbench-sidebar-layout"
          aria-label={menuLabel()}
          aria-haspopup="menu"
          aria-expanded={menu.anchor() === layout}
          aria-keyshortcuts="Shift+F10"
          hint={menuHint()}
          onContextMenu={triggerMenu}
          onKeyDown={triggerMenu}
          onClick={triggerMenu}
        >
          <WorkbenchIcon name="more_horiz" />
        </ToolButton>
      </Show>
      <menu.Popup />
    </>
  );
}

export function WorkbenchViewContainer(props: {
  /** `visibleTitle` is the English title above the view, for comparison only. */
  renderView?: (viewId: string, visibleTitle: () => string | undefined) => JSX.Element;
} & ({ tabs: AreaTabs } | { store: WorkbenchStore; containerId: string; showTabs?: boolean })) {
  const outer = "tabs" in props ? props.tabs : undefined;
  const views = "tabs" in props ? props.tabs.views : createViews(props.store, () => props.containerId);
  const { store, container, selected, stacked, menu } = views;
  const nested = "tabs" in props
    ? props.tabs.nested
    : createMemo(() => !stacked() && views.ids().length > 1 && props.showTabs !== false);
  const renderView = (id: string) => props.renderView?.(id, () =>
    stacked() || nested() ? store.viewTitle(id) : outer?.source(outer.selected())
  ) ?? <IconLabel text={views.title(id)} />;
  const expanded = createMemo(() => !!selected() && !store.viewCollapsed(selected()));
  let panel!: HTMLDivElement;
  let content!: HTMLDivElement;
  createEffect(() => {
    const id = selected();
    if (!id || stacked()) return;
    onCleanup(store.bindViewFocus(id, (inside) => {
      if (expanded()) {
        if (!inside || !focusInside(store, id, content)) (nested() ? content : panel).focus();
        return;
      }
      const target = nested() ? tabId(views.panelId, id)
        : outer?.heading() ? `${outer.panelId}-title` : outer ? tabId(outer.panelId, outer.selected()) : "";
      (panel.ownerDocument.getElementById(target) ?? panel).focus();
    }));
  });

  return (
    <Show when={container()}>
      <div
        ref={panel}
        class="workbench-view-container"
        role={outer?.heading() ? "region" : outer ? "tabpanel" : undefined}
        id={outer?.panelId}
        aria-labelledby={outer?.heading() ? `${outer.panelId}-title` : outer ? tabId(outer.panelId, outer.selected()) : undefined}
        tabIndex={outer && !nested() && !stacked() && expanded() ? 0 : -1}
        onFocusIn={(event) => {
          const target = event.target as Element;
          if (!stacked() && event.currentTarget.contains(target) && !target.closest('[role="tablist"]')) {
            store.setFocusedView(selected());
            if (target !== content && content.contains(target)) rememberControl(store, selected(), target);
          }
        }}
        onFocusOut={(event) => {
          if ((event.relatedTarget as Element | null)?.closest?.(".app-canvas-area")) store.setFocusedView("");
        }}
      >
        <Show
          when={stacked()}
          fallback={
            <>
              <Show when={nested() && !(outer?.area === "Panel" && panelTabsInHeader(store))}>
                <ViewTabList tabs={views} label={outer?.area === "PrimarySideBar" ? t("Primary Side Bar views")
                  : outer?.area === "SecondarySideBar" ? t("Secondary Side Bar views") : t("Views")} />
              </Show>
              <div
                ref={content}
                class="workbench-view-content"
                role={nested() ? "tabpanel" : undefined}
                id={nested() ? views.panelId : undefined}
                aria-labelledby={nested() ? tabId(views.panelId, selected()) : undefined}
                tabIndex={nested() && expanded() ? 0 : -1}
              >
                <Show when={expanded() && selected()} keyed>{renderView}</Show>
              </div>
            </>
          }
        >
          <ViewStack store={store} ids={views.ids} menu={menu} renderView={renderView} />
        </Show>
        <Show when={!outer}><menu.Popup /></Show>
      </div>
    </Show>
  );
}
