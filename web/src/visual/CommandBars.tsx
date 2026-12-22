import { createMemo, For, Index, type JSX, Show } from "solid-js";
import { accessibleIconName, parseIconLabel } from "../icons/iconNames.ts";
import { IconLabel, WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import {
  appendToolbarChoices,
  createChromeMenu,
  customizeToolbar,
  toggleVisibility,
} from "../workbench/components/chromeVisibility.ts";
import { t } from "../workbench/locale.ts";
import type { ActionPresentation, StatusBarItem } from "../workbench/types.ts";
import HoverTooltip, { ToolButton, toolHint } from "../workbench/ui/HoverTooltip.tsx";
import { actionMenuItem, ContextMenu, type ContextMenuItem } from "../workbench/views/ContextMenu.tsx";
import type { WorkbenchStore } from "../workbench/workbenchStore.ts";

interface BarProps {
  store: WorkbenchStore;
  children?: JSX.Element;
}

export function ApplicationToolbar(props: BarProps & {
  actions: readonly ActionPresentation[];
  toolHelp?: Readonly<Record<string, string>>;
  editor?: boolean;
}) {
  const { store } = props;
  const menu = createChromeMenu();
  const tools = createMemo(() => props.actions.map((action) => {
    const { id, title, toolbar } = action.definition;
    const { checked } = action.status;
    const icon = toolbar?.role === "toggle" && !checked && toolbar.uncheckedIcon ||
      parseIconLabel(title).find((part) => part.icon)?.icon;
    return { ...actionMenuItem(action), icon, label: accessibleIconName(t(title), id) };
  }));
  const visible = createMemo(() => {
    const hidden = store.preferences.values().hiddenTools;
    return tools().filter(({ id }) => !hidden.includes(id));
  });
  function items() {
    const choices: ContextMenuItem[] = [];
    appendToolbarChoices(choices, tools(), store.preferences.values().hiddenTools, menu.anchor());
    return choices;
  }
  return (
    <div
      class="rvis-application-toolbar"
      classList={{ "workbench-editor-command-bar": props.editor }}
      role="toolbar"
      aria-label={t("Application actions")}
      tabIndex={-1}
      ref={menu.region}
      onContextMenu={(event) => tools().length > 0 && menu.contextMenu(event)}
      onKeyDown={(event) => tools().length > 0 && menu.keyDown(event)}
    >
      <Index each={visible()}>
        {(tool) => {
          const description = () => {
            const help = props.toolHelp?.[tool().id];
            return tool().disabledReason || help && t(help);
          };
          return (
            <HoverTooltip text={toolHint(tool().label, tool().shortcut, description())} popup="only">
              <button
                type="button"
                class="workbench-icon-button"
                classList={{ selected: tool().checked, "workbench-titlebar-text-action": !tool().icon }}
                data-chrome-tool={tool().id}
                aria-label={tool().label}
                aria-description={description()}
                aria-pressed={tool().checked}
                aria-keyshortcuts={tool().shortcut?.replace("Ctrl+", "Control+")}
                disabled={tool().enabled === false}
                onClick={() => store.invokeAction(tool().id, {}, "click")}
              >
                <Show when={tool().icon} fallback={tool().label}>
                  {(icon) => <WorkbenchIcon name={icon()} />}
                </Show>
              </button>
            </HoverTooltip>
          );
        }}
      </Index>
      {props.children}
      <Show when={tools().length}>
        <ToolButton
          ref={menu.trigger}
          class="workbench-icon-button"
          aria-label={t("Customize Toolbar")}
          aria-haspopup="menu"
          aria-expanded={!!menu.anchor()}
          onClick={() => menu.open()}
        >
          <WorkbenchIcon name="more_horiz" />
        </ToolButton>
      </Show>
      <Show when={menu.anchor()} keyed>
        {(anchor) => (
          <ContextMenu anchor={anchor} label={t("Customize Toolbar")} items={items()} close={menu.close}
            invokeAction={(id) => customizeToolbar(store.preferences, id, menu)} />
        )}
      </Show>
    </div>
  );
}

export function ApplicationStatus(props: BarProps) {
  const { store } = props;
  const menu = createChromeMenu(true);
  const hidden = createMemo(() => store.preferences.values().hiddenStatus);
  const items = createMemo(() => store.statusBarItems().filter(({ id }) => !hidden().includes(id))
    .sort((a, b) => (b.priority ?? 0) - (a.priority ?? 0)));
  function item(value: StatusBarItem) {
    const status = createMemo(() => value.command ? store.describeAction(value.command)?.status : undefined);
    const text = () => t(value.text);
    const tooltip = () => value.tooltip && t(value.tooltip);
    const reason = () => status()?.disabledReason && t(status()!.disabledReason!);
    return (
      <Show when={status()?.visible !== false}>
        <Show when={value.command} fallback={
          <span class="workbench-status-item" classList={{ warning: value.warning }} role="status" title={tooltip()}>
            <IconLabel text={text()} />
          </span>
        }>
          {(command) => (
            <button
              type="button"
              class="workbench-status-item"
              classList={{ warning: value.warning }}
              aria-label={accessibleIconName(text(), tooltip()) || value.id}
              title={reason() || tooltip()}
              disabled={!status()?.enabled}
              onClick={() => store.invokeAction(command(), {}, "click")}
            >
              <IconLabel text={text()} />
            </button>
          )}
        </Show>
      </Show>
    );
  }
  return (
    <footer
      class="workbench-status-bar"
      ref={menu.region}
      tabIndex={-1}
      aria-label={t("Status Bar")}
      onContextMenu={(event) => store.statusBarItems().length > 0 && menu.contextMenu(event)}
      onKeyDown={(event) => store.statusBarItems().length > 0 && menu.keyDown(event)}
    >
      <For each={items().filter(({ alignment }) => alignment === "left")}>{item}</For>
      <div class="workbench-status-spacer">{props.children}</div>
      <For each={items().filter(({ alignment }) => alignment === "right")}>{item}</For>
      <Show when={menu.anchor()} keyed>
        {(anchor) => (
          <ContextMenu
            anchor={anchor} label={t("Customize Status Bar")} close={menu.close}
            items={store.statusBarItems().map(({ id, text, tooltip }) => ({
              id, label: accessibleIconName(t(text), tooltip && t(tooltip)) || id, checked: !hidden().includes(id), keepOpen: true,
            }))}
            invokeAction={(id) => toggleVisibility(store.preferences, "hiddenStatus", id)}
          />
        )}
      </Show>
    </footer>
  );
}
