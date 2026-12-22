import { createMemo, createSignal, Index, onCleanup, onMount, Show } from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { useWorkbenchStore } from "../../session/ViewerContext.tsx";
import { useUiDebugLabel } from "../../session/uiDebugLabel.ts";
import type { ActionPresentation } from "../../workbench/types.ts";
import HoverTooltip from "../../workbench/ui/HoverTooltip.tsx";
import { actionMenuItem, ContextMenu, type ContextMenuItem } from "../../workbench/views/ContextMenu.tsx";
import {
  appendToolbarChoices, type ChromeMenu, commandCenterId, createChromeMenu, customizeToolbar, layoutButtons,
} from "../../workbench/components/chromeVisibility.ts";
import { message, t } from "../../workbench/locale.ts";

const icons: Record<string, string> = {
  "object.add": "add",
  "edit.undo": "undo",
  "edit.redo": "redo",
  "local.chrome.help": "info",
  "local.accessibilityHelp": "info",
  "local.chrome.theme": "palette",
  "local.chrome.developer": "bug_report",
  "local.layout.customize": "tune",
  "local.status.customize": "dock_to_bottom",
  "local.toolbar.reset": "restart_alt",
  "local.viewport.resetView": "restart_alt",
  "local.viewport.saveImage": "image",
  "local.settings": "settings",
  "local.shortcuts": "keyboard",
  "local.profiles": "layers",
  "local.notifications.show": "notifications",
};

const preferences = ["local.shortcuts", "local.profiles", "local.chrome.developer"];
const editorPreferences = ["local.settings", "local.chrome.theme", ...preferences];
const more = "local.toolbar.more";
const sections = {
  "local.toolbar.viewport": { title: message("Viewport Tools"), icon: "view_in_ar" },
  "local.toolbar.customize": { title: message("Customize Toolbar"), icon: "more_horiz" },
  "local.toolbar.preferences": { title: message("Preferences"), icon: "settings" },
};
type ToolbarPage = keyof typeof sections | typeof more;

export interface ToolbarMenu extends ChromeMenu {
  page(): ToolbarPage | undefined;
  setPage(page: ToolbarPage): void;
}

export function createToolbarMenu(): ToolbarMenu {
  const menu = createChromeMenu();
  const [page, setPage] = createSignal<ToolbarPage>();
  return {
    ...menu, page, setPage,
    close() {
      menu.close();
      setPage(undefined);
    },
  };
}

function name(action: ActionPresentation) {
  return accessibleIconName(t(action.definition.title), action.definition.id);
}

export function TitleActions(props: { actions: readonly ActionPresentation[]; limit?: number }) {
  const store = useWorkbenchStore();
  const debug = useUiDebugLabel();
  const visible = createMemo(() => {
    const hidden = store.preferences.values().hiddenTools;
    return hidden.length ? props.actions.filter(({ definition }) => !hidden.includes(definition.id)) : props.actions;
  });
  return (
    <Index each={visible()}>
      {(action, index) => {
        const icon = createMemo(() => {
          const id = action().definition.id;
          return Object.hasOwn(icons, id) ? icons[id] : undefined;
        });
        const label = createMemo(() => name(action()));
        const help = createMemo(() => {
          const { definition, status } = action();
          if (status.disabledReason) return t(status.disabledReason);
          const text = definition.shortcut ? `${label()} (${definition.shortcut})` : label();
          return definition.id.startsWith("local.") ? debug.appendClientSuffix(text) : text;
        });
        return (
          <HoverTooltip text={help()} popup>
            <button
              type="button"
              class="workbench-icon-button"
              classList={{
                selected: action().status.checked,
                "workbench-titlebar-text-action": !icon(),
                "workbench-toolbar-overflow": index >= (props.limit ?? Infinity),
              }}
              data-chrome-tool={action().definition.id}
              aria-label={label()}
              aria-description={help()}
              aria-keyshortcuts={action().definition.shortcut?.replace("Ctrl+", "Control+")}
              aria-pressed={action().definition.toolbar?.role === "toggle" || action().definition.toolbar?.role === "choice"
                ? action().status.checked : action().status.checked || undefined}
              disabled={!action().status.enabled}
              onClick={() => store.invokeAction(action().definition.id)}
            >
              <Show when={icon()} fallback={<IconLabel text={t(action().definition.title)} />}>
                {(symbol) => <WorkbenchIcon name={symbol()} />}
              </Show>
            </button>
          </HoverTooltip>
        );
      }}
    </Index>
  );
}

export function TitleToolbar(props: {
  actions: readonly ActionPresentation[];
  controls: readonly ActionPresentation[];
  gallery?: ActionPresentation;
  menu: ToolbarMenu;
  compact?: boolean;
  editor?: boolean;
}) {
  const store = useWorkbenchStore();
  const menu = props.menu;
  const commandCenter = () => store.titleBar().visible && store.titleBar().commandCenter;
  const layout = () => store.titleBar().visible && store.titleBar().layoutControls;
  const showTrigger = () => store.editorToolbar() || props.compact || !store.menuControls() || props.actions.length || layout() ||
    commandCenter() && store.preferences.values().hiddenTools.includes(commandCenterId);
  const [limit, setLimit] = createSignal(Infinity);
  let trigger!: HTMLButtonElement;
  const label = () => props.compact ? t("Open navigation menu") : t("More Actions");

  function page(): ToolbarPage {
    if (!store.editorToolbar()) return more;
    // A context gesture goes straight to visibility choices for the targeted control.
    return menu.page() ?? (menu.anchor()?.dataset.chromeTool ? "local.toolbar.customize" : more);
  }

  function menuLabel() {
    const id = page();
    if (id !== more) return t(sections[id].title);
    return props.compact ? t("Navigation menu") : t("More Actions");
  }

  function attachRow(row: HTMLDivElement) {
    if (props.editor && !store.titleBar().visible) menu.region(row);
    onCleanup(() => {
      const doc = row.ownerDocument;
      const anchor = menu.anchor();
      const open = anchor && row.contains(anchor);
      if (!open && !row.contains(doc.activeElement)) return;
      // Reparenting replaces the trigger. Never leave its menu anchored to a detached node.
      if (open) menu.close();
      queueMicrotask(() => {
        if (doc.activeElement === doc.body) menu.restore();
      });
    });
  }

  function fitCommands(row: HTMLDivElement) {
    onMount(() => {
      const slot = row.parentElement!;
      const observer = new ResizeObserver(() => {
        const bounds = slot.getBoundingClientRect();
        if (row.getBoundingClientRect().width <= bounds.width) {
          setLimit(Infinity);
          return;
        }
        const buttons = row.getElementsByTagName("button");
        const rtl = getComputedStyle(row).direction === "rtl";
        const fits = (element: Element) => rtl ? element.getBoundingClientRect().left >= bounds.left
          : element.getBoundingClientRect().right <= bounds.right;
        let count = 0;
        while (count < buttons.length && fits(buttons[count])) count++;
        const active = row.ownerDocument.activeElement;
        if (active && row.contains(active) && !fits(active)) trigger.focus();
        setLimit(count);
      });
      observer.observe(slot);
      observer.observe(row);
      onCleanup(() => observer.disconnect());
    });
  }

  function appendChoices(result: ContextMenuItem[], hidden: readonly string[]) {
    const editor = store.editorToolbar();
    const tools = props.actions.map((action) => ({ id: action.definition.id, label: name(action) }));
    if (!store.menuControls() || editor) {
      for (const action of props.controls) tools.push({ id: action.definition.id, label: name(action) });
    }
    if (layout()) {
      for (const { id, label } of layoutButtons) {
        if (tools.some((tool) => tool.id === id)) continue;
        const area = t(label);
        tools.push({ id, label: editor ? t("{area} Button", { area }) : t("Toggle {area}", { area }) });
      }
    }
    if (commandCenter()) tools.push({ id: commandCenterId, label: t("Command Center") });
    appendToolbarChoices(result, tools, hidden, menu.anchor());
  }

  function items(): ContextMenuItem[] {
    const hidden = store.preferences.values().hiddenTools;
    const editor = store.editorToolbar();
    const result: ContextMenuItem[] = [];
    function append(action: ActionPresentation | undefined, separate = false) {
      if (!action?.status.visible || result.some((item) => item.id === action.definition.id)) return;
      const item = actionMenuItem(action, separate && result.length > 0);
      item.label = name(action);
      if (editor && (item.id === "local.layout.customize" || item.id === "local.status.customize")) item.label += "...";
      if (Object.hasOwn(icons, item.id)) item.icon = icons[item.id];
      result.push(item);
    }
    function section(id: keyof typeof sections, separate = false) {
      const { title, icon } = sections[id];
      result.push({ id, label: `${t(title)}...`, icon, keepOpen: true, separatorBefore: separate && result.length > 0 });
    }
    const current = page();
    if (current !== more) {
      if (current === "local.toolbar.viewport") {
        let group: number | undefined;
        for (const action of store.actionsAt("viewport.tools")) {
          append(action, group !== action.group);
          group = action.group;
        }
      } else if (current === "local.toolbar.preferences") {
        for (const id of editorPreferences) append(store.describeAction(id));
        append(store.describeAction("local.chrome.help"), true);
      } else {
        appendChoices(result, hidden);
        // Only More survives every visibility change. A context gesture may remove its own anchor.
        if (menu.anchor() === trigger) for (const item of result) item.keepOpen = true;
      }
      result.push({
        id: more, label: props.compact ? t("Back to Navigation") : t("Back to More Actions"),
        icon: "arrow_back", keepOpen: true, separatorBefore: result.length > 0,
      });
      return result;
    }

    let shown = 0;
    for (const command of props.actions) {
      if (props.compact && !props.editor || hidden.includes(command.definition.id) || shown++ >= limit()) append(command);
    }
    if (!editor) {
      for (const command of props.controls) {
        if (props.compact || hidden.includes(command.definition.id)) append(command);
      }
    }
    if (layout()) {
      for (const { id } of layoutButtons) {
        if (props.compact || hidden.includes(id)) append(store.describeAction(id), id === layoutButtons[0].id);
      }
    }
    if (commandCenter() && hidden.includes(commandCenterId)) {
      append(props.gallery ?? store.describeAction("local.quickOpen"), true);
      append(store.describeAction("workbench.action.showCommands"));
    }
    if (editor && store.actionsAt("viewport.tools").length) section("local.toolbar.viewport", true);
    append(store.describeAction("local.layout.customize"), true);
    if (editor) {
      section("local.toolbar.customize");
      append(store.describeAction("local.status.customize"));
      if (hidden.length && (hidden.includes(commandCenterId) || layoutButtons.some(({ id }) => hidden.includes(id)) ||
        props.actions.some(({ definition }) => hidden.includes(definition.id)) ||
        props.controls.some(({ definition }) => hidden.includes(definition.id)))) {
        append(store.describeAction("local.toolbar.reset"));
      }
      section("local.toolbar.preferences", true);
      append(store.describeAction("local.accessibilityHelp"));
    } else {
      appendChoices(result, hidden);
      for (const id of preferences) append(store.describeAction(id), id === preferences[0]);
    }
    append(store.describeAction("local.notifications.show"));
    return result;
  }

  return (
    <>
      <Show when={showTrigger()}>
        <div
          ref={attachRow}
          class="workbench-titlebar-slot workbench-custom-toolbar"
          classList={{ "workbench-editor-command-bar": props.editor }}
          role="group"
          aria-label={t("Toolbar")}
          hidden={props.editor && store.zenMode()}
          onContextMenu={menu.contextMenu}
          onKeyDown={menu.keyDown}
        >
          <Show when={!props.compact || props.editor}>
            <div class="workbench-toolbar-commands">
              <div class="workbench-toolbar-command-list" ref={fitCommands}>
                <TitleActions actions={props.actions} limit={limit()} />
              </div>
            </div>
          </Show>
          <HoverTooltip popup text={label()}>
            <button
              ref={(element) => {
                trigger = element;
                menu.trigger(element);
              }}
              type="button"
              class="workbench-icon-button"
              aria-label={label()}
              aria-expanded={!!menu.anchor()}
              aria-haspopup="menu"
              onClick={() => menu.open()}
            >
              <WorkbenchIcon name={props.compact ? "menu" : "more_horiz"} />
            </button>
          </HoverTooltip>
        </div>
      </Show>
      <Show when={menu.anchor()} keyed>
        {(anchor) => (
          <ContextMenu
            anchor={anchor}
            label={menuLabel()}
            items={items()}
            close={menu.close}
            invokeAction={(id) => {
              if (id === more || Object.hasOwn(sections, id)) menu.setPage(id as ToolbarPage);
              else if (customizeToolbar(store.preferences, id, menu)) {
                if (menu.anchor()) menu.setPage(more);
              } else store.invokeAction(id);
            }}
          />
        )}
      </Show>
    </>
  );
}
