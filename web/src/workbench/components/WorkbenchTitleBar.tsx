import {
  createMemo,
  createSignal,
  For,
  type JSX,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";
import type { MenuBarMenu } from "../types.ts";

const controls = [
  {
    icon: "dock_to_left",
    label: "Toggle Primary Side Bar",
    action: "toggleSidebarVisibility",
  },
  { icon: "dock_to_bottom", label: "Toggle Panel", action: "togglePanel" },
  {
    icon: "dock_to_right",
    label: "Toggle Secondary Side Bar",
    action: "toggleAuxiliaryBar",
  },
];

function MenuEntry(props: {
  store: WorkbenchStore;
  menu: MenuBarMenu;
  open: boolean;
  onToggle: (trigger: HTMLButtonElement) => void;
  onHover: (trigger: HTMLButtonElement) => void;
  onClose: () => void;
}) {
  let trigger!: HTMLButtonElement;
  const actions = createMemo(() => props.store.actionsAt(props.menu.surface));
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
        onClick={() => props.onToggle(trigger)}
      >
        {props.menu.title}
      </button>
      <Show when={props.open}>
        <div
          class="workbench-menu workbench-menubar-dropdown"
          role="group"
          aria-label={props.menu.title}
        >
          <For each={actions()}>
            {(action, index) => (
              <>
                <Show
                  when={index() > 0 &&
                    actions()[index() - 1].group !== action.group}
                >
                  <div class="workbench-menu-separator" role="separator" />
                </Show>
                <button
                  type="button"
                  class="workbench-menu-item"
                  classList={{ selected: action.status.checked }}
                  disabled={!action.status.enabled}
                  title={action.status.disabledReason}
                  onClick={() => {
                    props.onClose();
                    props.store.invokeAction(action.definition.id);
                  }}
                >
                  <span class="workbench-menu-check">
                    <Show when={action.status.checked}>
                      <WorkbenchIcon name="check" />
                    </Show>
                  </span>
                  {action.definition.title}
                  <Show when={action.definition.shortcut}>
                    <kbd class="workbench-keybinding-chip">
                      {action.definition.shortcut}
                    </kbd>
                  </Show>
                </button>
              </>
            )}
          </For>
        </div>
      </Show>
    </div>
  );
}

export function WorkbenchTitleBar(props: {
  store: WorkbenchStore;
  leftSlot?: JSX.Element;
  rightSlot?: JSX.Element;
}) {
  const config = () => props.store.titleBar();
  const [openMenu, setOpenMenu] = createSignal<string>();
  let menubar: HTMLDivElement | undefined;
  let openTrigger: HTMLButtonElement | undefined;

  function closeMenu(restoreFocus = false) {
    if (restoreFocus) openTrigger?.focus();
    openTrigger = undefined;
    setOpenMenu(undefined);
  }
  function open(id: string, trigger: HTMLButtonElement) {
    openTrigger = trigger;
    setOpenMenu(id);
  }
  onMount(() => {
    const dismiss = (event: PointerEvent) => {
      if (!menubar?.contains(event.target as Node)) closeMenu();
    };
    const keydown = (event: KeyboardEvent) => {
      if (event.key === "Escape" && openMenu()) {
        event.preventDefault();
        closeMenu(true);
      }
    };
    document.addEventListener("pointerdown", dismiss);
    document.addEventListener("keydown", keydown);
    onCleanup(() => {
      document.removeEventListener("pointerdown", dismiss);
      document.removeEventListener("keydown", keydown);
    });
  });

  return (
    <header class="workbench-titlebar">
      <div class="workbench-titlebar-left">
        {props.leftSlot}
        <Show when={config().visible}>
          <Show when={config().appIcon}>
            <span class="workbench-titlebar-app-icon" title={config().title}>
              <IconLabel text={config().appIcon} />
            </span>
          </Show>
          <div class="workbench-menubar" ref={menubar}>
            <For each={config().menus}>
              {(menu) => (
                <MenuEntry
                  store={props.store}
                  menu={menu}
                  open={openMenu() === menu.id}
                  onToggle={(trigger) => {
                    if (openMenu() === menu.id) closeMenu();
                    else open(menu.id, trigger);
                  }}
                  onHover={(trigger) => {
                    if (openMenu()) open(menu.id, trigger);
                  }}
                  onClose={() => closeMenu(true)}
                />
              )}
            </For>
          </div>
        </Show>
      </div>
      <div>
        <Show when={config().visible && config().commandCenter}>
          <button
            type="button"
            class="workbench-command-center"
            aria-label="Command Palette"
            title="Command Palette (Ctrl+Shift+P)"
            onClick={() =>
              props.store.invokeAction("workbench.action.showCommands")}
          >
            <WorkbenchIcon name="search" size="search" />
            <span class="workbench-command-center-label">
              {config().title || "Search"}
            </span>
          </button>
        </Show>
      </div>
      <div class="workbench-titlebar-right">
        <Show when={config().visible && config().layoutControls}>
          <div class="workbench-header-actions">
            <For each={controls}>
              {(control) => {
                const action = () => "workbench.action." + control.action;
                const selected = () =>
                  props.store.describeAction(action())?.status.checked ?? false;
                return (
                  <button
                    type="button"
                    class="workbench-icon-button"
                    classList={{ selected: selected() }}
                    aria-pressed={selected()}
                    aria-label={control.label}
                    title={control.label}
                    onClick={() => props.store.invokeAction(action())}
                  >
                    <WorkbenchIcon name={control.icon} />
                  </button>
                );
              }}
            </For>
          </div>
        </Show>
        {props.rightSlot}
      </div>
    </header>
  );
}
