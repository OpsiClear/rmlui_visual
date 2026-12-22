import {
    createEffect,
    createMemo,
    createSignal,
    For, type JSX,
    on,
    onCleanup,
    onMount,
    Show
} from "solid-js";
import { Portal } from "solid-js/web";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { message, t } from "../locale.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";
import type { ActionPresentation, MenuBarMenu } from "../types.ts";
import HoverTooltip, { ToolButton, toolHint } from "../ui/HoverTooltip.tsx";
import { actionMenuItem, ContextMenu, type ContextMenuItem, MenuItems } from "../views/ContextMenu.tsx";
import { type ChromeMenu, commandCenterId, createChromeMenu, type LayoutButton, layoutButtons } from "./chromeVisibility.ts";
import "./titleBar.css";
import { accessibleIconName } from "../../icons/iconNames.ts";

const enabledItem = "button:not(:disabled)";

// Material names the wide pane; the dock is the narrow strip opposite it.
const dockIcons = {
  Left: "dock_to_right",
  Right: "dock_to_left",
  Bottom: "dock_to_bottom",
  Top: "dock_to_bottom", // Rotated by workbench-panel-icon-top.
} as const;

function MenuEntry(props: {
  store: WorkbenchStore;
  menu: MenuBarMenu;
  menuActions?: (surface: string) => readonly ActionPresentation[];
  open: boolean;
  anchor?: HTMLButtonElement;
  menuRef: (el: HTMLDivElement) => void;
  onToggle: (trigger: HTMLButtonElement, keyboard: boolean) => void;
  onHover: (trigger: HTMLButtonElement) => void;
  onClose: () => void;
}) {
  let trigger!: HTMLButtonElement;
  const items = createMemo(() => {
    if (!props.open) return [];
    const actions = props.menuActions?.(props.menu.surface) ?? props.store.actionsAt(props.menu.surface);
    return actions.map((action, index) =>
      actionMenuItem(action, index > 0 && actions[index - 1].group !== action.group)
    );
  });
  return (
    <div
      class="workbench-menubar-entry"
      onMouseEnter={() => props.onHover(trigger)}
    >
      <button
        ref={trigger}
        type="button"
        class="workbench-menubar-trigger"
        classList={{ open: props.open }}
        aria-expanded={props.open}
        aria-haspopup="menu"
        onClick={(event) => props.onToggle(trigger, event.detail === 0)}
        onKeyDown={(event) => {
          if (props.open || (event.key !== "ArrowDown" && event.key !== "ArrowUp")) return;
          event.preventDefault();
          props.onToggle(trigger, true);
        }}
      >
        <IconLabel text={t(props.menu.title)} />
      </button>
      <Show when={props.open}>
        <Portal>
          <div
            ref={(el) => {
              props.menuRef(el);
              const anchor = props.anchor ?? trigger;
              const view = anchor.ownerDocument.defaultView!;
              const place = () => {
                if (!el.isConnected) return;
                const rect = anchor.getBoundingClientRect();
                const left = Math.max(0, Math.min(rect.left, view.innerWidth - el.offsetWidth));
                const top = Math.max(0, Math.min(rect.bottom, view.innerHeight - el.offsetHeight));
                el.style.left = `${left}px`;
                el.style.top = `${top}px`;
              };
              const observer = new ResizeObserver(place);
              observer.observe(anchor);
              observer.observe(el);
              view.addEventListener("resize", place);
              queueMicrotask(place);
              onCleanup(() => {
                observer.disconnect();
                view.removeEventListener("resize", place);
              });
            }}
            class="workbench-menu workbench-menubar-dropdown"
            role="menu"
            aria-label={t(props.menu.title)}
          >
            <MenuItems
              menubar
              items={items()}
              close={props.onClose}
              invokeAction={(id) => props.store.invokeAction(id, {}, "menu")}
            />
          </div>
        </Portal>
      </Show>
    </div>
  );
}

function LayoutMenu(props: { store: WorkbenchStore; controls: readonly LayoutButton[] }) {
  const menu = createChromeMenu();
  function items() {
    const entries: ContextMenuItem[] = [];
    const hidden = props.store.preferences.values().hiddenTools;
    for (const { id, area, label } of props.controls) {
      if (hidden.includes(id)) continue;
      const action = props.store.describeAction(id);
      if (!action?.status.visible) continue;
      const { enabled, checked, disabledReason } = action.status;
      const target = props.store.areaToggleContainer(area);
      entries.push({
        id, enabled, checked, disabledReason: disabledReason && t(disabledReason), shortcut: action.definition.shortcut,
        label: target ? accessibleIconName(props.store.containerLabel(target), t(label)) : t(label),
      });
    }
    const customize = props.store.describeAction("local.layout.customize");
    if (customize?.status.visible) entries.push(actionMenuItem(customize, entries.length > 0));
    return entries;
  }
  createEffect(() => {
    if (menu.anchor() && (props.store.quickPick() || props.store.contextKeys().modalOpen)) menu.close();
  });
  return (
    <div class="workbench-header-actions" ref={menu.region}>
      <button
        ref={menu.trigger}
        type="button"
        class="workbench-menubar-trigger workbench-layout-menu-trigger"
        classList={{ open: !!menu.anchor() }}
        aria-label={t("Layout")}
        aria-haspopup="menu"
        aria-expanded={!!menu.anchor()}
        onKeyDown={menu.keyDown}
        onClick={() => menu.anchor() ? menu.close() : menu.open()}
      >
        <IconLabel text={t("Layout")} />
        <WorkbenchIcon name="expand_more" />
      </button>
      <Show when={menu.anchor()} keyed>
        {(anchor) => (
          <ContextMenu
            anchor={anchor}
            items={items()}
            close={menu.close}
            invokeAction={(id) => props.store.invokeAction(id, {}, "menu")}
          />
        )}
      </Show>
    </div>
  );
}

export function WorkbenchTitleBar(props: {
  store: WorkbenchStore;
  compact?: boolean;
  menuControls?: boolean;
  toolbarMenu?: ChromeMenu;
  quickOpenAction?: ActionPresentation;
  quickOpenCaption?: string;
  layoutControls?: readonly LayoutButton[];
  layoutMenu?: boolean;
  menuActions?: (surface: string) => readonly ActionPresentation[];
  leftSlot?: JSX.Element;
  rightSlot?: JSX.Element;
}) {
  const config = createMemo(() => {
    const bar = props.store.titleBar();
    if (!props.store.agentAvailable() || bar.menus.some((menu) => menu.surface === "menubar.view")) return bar;
    return { ...bar, menus: [...bar.menus, { id: "workbench.view", title: message("View"), surface: "menubar.view" }] };
  });
  // Host captions are file names, not icon markup.
  const caption = createMemo(() => props.store.documentTitle()?.replaceAll("$(", "\\$(") ?? t(config().title));
  const hidden = () => props.store.preferences.values().hiddenTools;
  const layoutControls = createMemo(() => {
    const bar = config();
    if (bar.visible && bar.layoutControls) return props.layoutControls ?? layoutButtons;
  });
  const icons = createMemo(() => {
    if (props.layoutMenu || props.compact) return;
    const excluded = hidden();
    return layoutControls()?.filter(({ id }) =>
      !excluded.includes(id) && props.store.describeAction(id)?.status.visible !== false
    );
  });
  // A host can nominate a view's reveal command in place of the stock layout
  // controls. Its button belongs here only while the view lives in the other dock.
  const layoutActions = createMemo(() => config().visible && !config().layoutControls
    ? props.store.actionsAt("titlebar.layout") : undefined);
  const dockAction = createMemo(() => layoutActions()?.find(({ definition }) =>
    props.store.viewArea(definition.id) === "SecondarySideBar"
  ));
  function dockPosition(area: (typeof layoutButtons)[number]["area"]) {
    if (area === "Panel") return props.store.panelPosition();
    const primary = props.store.sideBarPosition();
    return area === "PrimarySideBar" ? primary : primary === "Left" ? "Right" : "Left";
  }
  const [openMenu, setOpenMenu] = createSignal<string>();
  const [collapsed, setCollapsed] = createSignal(false);
  const [choosing, setChoosing] = createSignal(false);
  const [compactSearch, setCompactSearch] = createSignal(false);
  const quickOpenName = () => t(props.quickOpenAction?.definition.title || message("Quick Open"));
  const quickOpenHelp = createMemo(() => {
    const action = props.quickOpenAction;
    if (action?.status.disabledReason) return t(action.status.disabledReason);
    const shortcut = action
      ? action.definition.shortcut
      : props.store.preferences.shortcut("local.quickOpen", "Ctrl+P");
    const help = shortcut ? `${quickOpenName()} (${shortcut})` : quickOpenName();
    const document = props.store.documentTitle();
    if (!document) return help;
    return props.store.documentModified() ? `${help} · ${document} · ${t("Modified")}` : `${help} · ${document}`;
  });
  const paletteHelp = createMemo(() => {
    const shortcut = props.store.preferences.shortcut("workbench.action.showCommands", "Ctrl+Shift+P");
    return toolHint(t("Command Palette"), shortcut);
  });
  let appIcon!: HTMLSpanElement;
  let center!: HTMLDivElement;
  let right!: HTMLDivElement;
  let menubar: HTMLDivElement | undefined;
  let applicationMenu!: HTMLButtonElement;
  let openMenuEl: HTMLDivElement | undefined;
  let openTrigger: HTMLButtonElement | undefined;

  function closeMenu(restoreFocus = false) {
    if (restoreFocus) openTrigger?.focus();
    openTrigger = undefined;
    openMenuEl = undefined;
    setOpenMenu(undefined);
  }
  // A replacement menu can reuse the ID without owning the old trigger or focus.
  createEffect(on(() => config().menus, () => {
    setChoosing(false);
    closeMenu();
  }, { defer: true }));

  function open(id: string, trigger: HTMLButtonElement, keyboard = false) {
    openTrigger = trigger;
    setOpenMenu(id);
    if (keyboard) {
      queueMicrotask(() => openMenuEl?.querySelector<HTMLButtonElement>(enabledItem)?.focus());
    }
  }
  function fitCommandCenter(pill: HTMLDivElement) {
    onMount(() => {
      const observer = new ResizeObserver(() => {
        const threshold = getComputedStyle(pill).getPropertyValue("--size-command-center-compact");
        setCompactSearch(pill.getBoundingClientRect().width < Number.parseFloat(threshold));
      });
      observer.observe(pill);
      onCleanup(() => observer.disconnect());
    });
  }
  function fitMenus(titles: HTMLDivElement) {
    onMount(() => {
      const bar = menubar!;
      const header = center.parentElement!;
      // The hidden row keeps its intrinsic width, even as fonts and menu titles change.
      const observer = new ResizeObserver(() => {
        const rect = bar.getBoundingClientRect();
        let available = rect.width;
        if (!props.compact) {
          // On desktop, first shift and shrink the pill; only then fold the menu titles.
          available = header.getBoundingClientRect().right - right.getBoundingClientRect().width -
            rect.left - Number.parseFloat(getComputedStyle(center).minWidth);
          const tools = bar.nextElementSibling;
          if (tools) {
            const style = getComputedStyle(tools);
            const minimum = style.minWidth === "auto" ? tools.getBoundingClientRect().width :
              Number.parseFloat(style.minWidth);
            available -= Number.parseFloat(style.marginInlineStart) + minimum;
          }
        }
        const collapse = titles.getBoundingClientRect().width > available;
        if (collapse === collapsed()) return;
        const focused = choosing() || bar.contains(document.activeElement) ||
          openMenuEl?.contains(document.activeElement);
        setChoosing(false);
        closeMenu();
        setCollapsed(collapse);
        if (focused) (collapse ? applicationMenu : titles.querySelector("button"))?.focus();
      });
      observer.observe(bar);
      observer.observe(titles);
      observer.observe(header);
      observer.observe(appIcon);
      observer.observe(center);
      observer.observe(right);
      onCleanup(() => {
        observer.disconnect();
        setChoosing(false);
        closeMenu();
      });
    });
  }
  onMount(() => {
    const dismiss = (event: Event) => {
      if (!openMenu()) return;
      const target = event.target as Node;
      // Accessibility Help temporarily borrows focus from a live menu item.
      if (target instanceof Element && target.closest(".rvis-dialog-overlay")) return;
      if (!menubar?.contains(target) && !openMenuEl?.contains(target)) {
        closeMenu();
      }
    };
    const keydown = (event: KeyboardEvent) => {
      if (event.defaultPrevented || !menubar) return;
      const inBar = menubar.contains(event.target as Node);
      if (!inBar && !openMenuEl?.contains(event.target as Node)) return;
      if (event.key === "ArrowLeft" || event.key === "ArrowRight") {
        const step = event.key === "ArrowRight" ? 1 : -1;
        event.preventDefault();
        if (collapsed()) {
          if (!openMenu()) return;
          const menus = config().menus;
          const index = menus.findIndex((menu) => menu.id === openMenu());
          open(menus[(index + step + menus.length) % menus.length].id, applicationMenu, true);
          return;
        }
        const triggers = Array.from(menubar.querySelectorAll("button"));
        const current = inBar ? document.activeElement : openTrigger;
        const index = triggers.findIndex((trigger) => trigger === current);
        const next = triggers[(index + step + triggers.length) % triggers.length];
        next.focus();
        if (openMenu()) next.click();
        return;
      }
      if (!openMenu()) return;
      if (event.key === "Escape" || event.key === "Tab") {
        if (event.key === "Escape") event.preventDefault();
        closeMenu(true);
        return;
      }
      const items = openMenuEl?.querySelectorAll<HTMLButtonElement>(enabledItem);
      if (!items?.length) return;
      const index = Array.from(items).findIndex((item) => item === document.activeElement);
      let next: number;
      if (event.key === "ArrowDown") next = (index + 1) % items.length;
      else if (event.key === "ArrowUp") next = index <= 0 ? items.length - 1 : index - 1;
      else if (event.key === "Home") next = 0;
      else if (event.key === "End") next = items.length - 1;
      else return;
      event.preventDefault();
      items[next].focus();
    };
    const onWindowBlur = () => closeMenu(false);
    document.addEventListener("pointerdown", dismiss, true);
    document.addEventListener("focusin", dismiss);
    document.addEventListener("keydown", keydown);
    globalThis.addEventListener("blur", onWindowBlur);
    globalThis.addEventListener("pagehide", onWindowBlur);
    onCleanup(() => {
      document.removeEventListener("pointerdown", dismiss, true);
      document.removeEventListener("focusin", dismiss);
      document.removeEventListener("keydown", keydown);
      globalThis.removeEventListener("blur", onWindowBlur);
      globalThis.removeEventListener("pagehide", onWindowBlur);
    });
  });

  return (
    <header
      ref={(el) => props.toolbarMenu?.region(el)}
      tabIndex={-1}
      onContextMenu={(event) => props.toolbarMenu?.contextMenu(event)}
      onKeyDown={(event) => props.toolbarMenu?.keyDown(event)}
      class="workbench-titlebar"
      classList={{
        "workbench-titlebar--compact": props.compact,
        "workbench-titlebar--menu-controls": props.menuControls,
        "workbench-titlebar--layout-menu": props.layoutMenu,
        "workbench-titlebar--editor-toolbar": props.store.editorToolbar(),
      }}
    >
      <div class="workbench-titlebar-left">
        <Show when={config().visible}>
          <span ref={appIcon} class="workbench-titlebar-app-icon" aria-hidden="true">
            <Show when={!props.compact && config().appIcon}>
              <IconLabel text={config().appIcon} />
            </Show>
          </span>
          <div class="workbench-menubar" ref={menubar}>
            <Show when={config().menus.length > 0}>
              <div class="workbench-menubar-titles" ref={fitMenus} classList={{ collapsed: collapsed() }}>
                <For each={config().menus}>
                  {(menu) => (
                    <MenuEntry
                      store={props.store}
                      menu={menu}
                      menuActions={props.menuActions}
                      anchor={collapsed() ? applicationMenu : undefined}
                      open={openMenu() === menu.id}
                      menuRef={(el) => {
                        openMenuEl = el;
                      }}
                      onToggle={(trigger, keyboard) => {
                        if (openMenu() === menu.id) closeMenu();
                        else open(menu.id, trigger, keyboard);
                      }}
                      onHover={(trigger) => {
                        if (openMenu()) open(menu.id, trigger);
                      }}
                      onClose={() => closeMenu(true)}
                    />
                  )}
                </For>
              </div>
              <Show when={collapsed()}>
                <button
                  type="button"
                  ref={applicationMenu}
                  class="workbench-menubar-trigger"
                  classList={{ open: choosing() || !!openMenu() }}
                  aria-label={t("Application Menu")}
                  aria-haspopup="menu"
                  aria-expanded={choosing() || !!openMenu()}
                  onClick={() => openMenu() ? closeMenu() : setChoosing(true)}
                  onKeyDown={(event) => {
                    if (openMenu() || (event.key !== "ArrowDown" && event.key !== "ArrowUp")) return;
                    event.preventDefault();
                    setChoosing(true);
                  }}
                >
                  <WorkbenchIcon name="menu" />
                </button>
                <Show when={choosing()}>
                  <ContextMenu
                    anchor={applicationMenu}
                    label={t("Application Menu")}
                    items={config().menus.map(({ id, title }) => ({ id, label: t(title) }))}
                    close={() => setChoosing(false)}
                    invokeAction={(id) => open(id, applicationMenu, true)}
                  />
                </Show>
              </Show>
            </Show>
          </div>
        </Show>
        {props.leftSlot}
      </div>
      <div class="workbench-titlebar-center" ref={center}>
        <Show
          when={config().visible && config().commandCenter && !hidden().includes(commandCenterId)}
          fallback={
            <Show when={config().visible && caption()}>
              <IconLabel text={caption()} />
            </Show>
          }
        >
          <div
            class="workbench-command-center-group"
            role="group"
            aria-label={t("Command Center")}
            ref={fitCommandCenter}
          >
            <HoverTooltip popup text={quickOpenHelp()}>
              <button
                type="button"
                class="workbench-command-center workbench-quick-open"
                data-chrome-tool={commandCenterId}
                aria-label={quickOpenName()}
                aria-description={quickOpenHelp()}
                aria-haspopup="dialog"
                disabled={props.quickOpenAction?.status.enabled === false}
                onClick={() => props.store.invokeAction(props.quickOpenAction?.definition.id ?? "local.quickOpen", {}, "click")}
              >
                <WorkbenchIcon name="search" size="search" />
                <span class="workbench-command-center-label">
                  <IconLabel text={!props.store.documentTitle() && (props.quickOpenAction || !caption())
                    ? (compactSearch() ? t("Search") : t(props.quickOpenCaption || "") || quickOpenName())
                    : caption()} />
                </span>
              </button>
            </HoverTooltip>
            <HoverTooltip popup text={paletteHelp()}>
              <button
                type="button"
                class="workbench-command-center workbench-command-palette"
                data-chrome-tool={commandCenterId}
                aria-label={t("Command Palette")}
                aria-description={paletteHelp()}
                aria-haspopup="dialog"
                onClick={() => props.store.invokeAction("workbench.action.showCommands", {}, "click")}
              >
                <WorkbenchIcon name="chevron_right" />
              </button>
            </HoverTooltip>
          </div>
        </Show>
      </div>
      <div class="workbench-titlebar-end">
        <div class="workbench-titlebar-right" ref={right}>
          <Show when={icons()?.length}>
            <div class="workbench-header-actions" role="group" aria-label={t("Layout")}>
              <For each={icons()}>
                {(control) => {
                  const action = createMemo(() => props.store.describeAction(control.id));
                  const label = () => t(control.toggle);
                  const reason = () => {
                    const text = action()?.status.disabledReason;
                    return text && t(text);
                  };
                  const help = createMemo(() => toolHint(label(), action()?.definition.shortcut, reason()));
                  const position = createMemo(() => dockPosition(control.area));
                  return (
                    <ToolButton
                      class="workbench-icon-button workbench-dock-toggle"
                      aria-pressed={action()?.status.checked ?? false}
                      aria-keyshortcuts={action()?.definition.shortcut?.replace("Ctrl+", "Control+")}
                      aria-description={reason()}
                      disabled={!action()?.status.enabled}
                      data-chrome-tool={control.id}
                      data-dock-toggle={control.area}
                      aria-label={label()}
                      hint={help()}
                      onClick={() => props.store.invokeAction(control.id, {}, "click")}
                    >
                      <WorkbenchIcon
                        name={dockIcons[position()]}
                        size="md"
                        class={position() === "Top" ? "workbench-panel-icon-top" : undefined}
                      />
                    </ToolButton>
                  );
                }}
              </For>
            </div>
          </Show>
          {props.rightSlot}
          <Show when={props.layoutMenu && layoutControls()}>
            {(controls) => <LayoutMenu store={props.store} controls={controls()} />}
          </Show>
          <Show when={dockAction()}>
            {(action) => {
              const id = () => action().definition.id;
              const label = createMemo(() => accessibleIconName(t(action().definition.title), id()));
              const reason = () => action().status.disabledReason && t(action().status.disabledReason!);
              const pressed = createMemo(() => props.store.viewShowing(id()));
              return (
                <ToolButton
                  class="workbench-icon-button workbench-view-toggle"
                  classList={{ selected: pressed() }}
                  aria-label={label()}
                  aria-pressed={pressed()}
                  aria-keyshortcuts={action().definition.shortcut?.replace("Ctrl+", "Control+")}
                  aria-description={reason()}
                  hint={toolHint(label(), action().definition.shortcut, reason())}
                  disabled={!action().status.enabled || !props.store.areaToggleStatus("SecondarySideBar").enabled}
                  onClick={(event) => {
                    event.currentTarget.focus({ preventScroll: true });
                    if (pressed()) props.store.toggleArea("SecondarySideBar");
                    else props.store.revealView(id());
                  }}
                >
                  <WorkbenchIcon name={dockIcons[dockPosition("SecondarySideBar")]} size="md" />
                </ToolButton>
              );
            }}
          </Show>
        </div>
      </div>
    </header>
  );
}
