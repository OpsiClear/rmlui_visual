import {
  createContext,
  createEffect,
  createMemo,
  createSignal,
  Index,
  type JSX,
  onCleanup,
  onMount,
  Show,
  useContext,
} from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName, parseIconLabel } from "../../icons/iconNames.ts";
import { onEditorWindow } from "../editorDocuments.ts";
import { t } from "../locale.ts";
import { ToolButton, toolHint } from "../ui/HoverTooltip.tsx";
import type { ActionTrigger } from "../types.ts";
import { actionMenuItem, ContextMenu, type ContextMenuItem } from "../views/ContextMenu.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { appendToolbarChoices, createChromeMenu, customizeToolbar, editorToolScope } from "./chromeVisibility.ts";
import "./editorArea.css";

export interface EditorTool extends ContextMenuItem {
  run: (trigger?: ActionTrigger) => void;
  primary?: boolean;
  group?: number;
  glyph?: () => JSX.Element;
}

export interface EditorToolbarModel {
  label: string;
  caption?: string;
  modified?: boolean;
  showActiveChoice?: boolean;
  scope?: string;
  class?: string;
  tools: readonly EditorTool[];
  overflow?: readonly EditorTool[];
  configureAction?: (id: string, tool: EditorTool) => void;
}

export function editorCloseAction(store: WorkbenchStore, view: string, bar?: EditorToolbarModel) {
  const context = { view, scope: bar?.scope };
  const action = store.actionsAt(`editor.${view}.close`, context)[0];
  if (!action) return;
  const { definition, status } = action;
  return {
    id: definition.id,
    context,
    label: accessibleIconName(t(definition.title), definition.id),
    shortcut: definition.shortcut,
    enabled: status.enabled,
    disabledReason: status.disabledReason && t(status.disabledReason),
    run: (trigger?: ActionTrigger) => {
      // A tab menu can outlive the document it was opened for.
      if (bar?.scope === context.scope) store.invokeAction(definition.id, context, trigger);
    },
  };
}

export const EditorToolbarHost = createContext<{
  store: WorkbenchStore;
  view: string;
  active: () => boolean;
  floating: () => boolean;
  register: (bar: EditorToolbarModel) => () => void;
}>();

// The editor surface owns the callbacks and their lifetime. Only the strip moves
// between group headers; a detached or embedded surface docks it above its canvas.
export function EditorToolbar(props: EditorToolbarModel) {
  const host = useContext(EditorToolbarHost);
  if (host) onCleanup(host.register(props));
  return (
    <Show when={!host || host.floating()}>
      <EditorToolbarRow bar={props} store={host?.store} view={host?.view} />
    </Show>
  );
}

// Resolve before ranking: resize must not transfer a choice to another checked contribution.
// Leave live getters on the original tools intact unless their presentation needs correction.
function resolveTools(tools: readonly EditorTool[], selected: Set<string>) {
  let changed: EditorTool[] | undefined;
  for (let index = 0; index < tools.length; index++) {
    const tool = tools[index];
    const { toolbar } = tool;
    if (!toolbar) continue;
    const requested = tool.checked;
    const checked = toolbar.role === "command" ? undefined :
      !!requested && (toolbar.role !== "choice" || !selected.has(toolbar.group));
    if (checked && toolbar.role === "choice") selected.add(toolbar.group);
    // An alternate glyph must not move menu-only actions into the button row.
    const icon = toolbar.role === "toggle" && !checked && (tool.icon || tool.glyph) ? toolbar.uncheckedIcon : undefined;
    if (checked !== requested || icon) {
      changed ??= tools.slice();
      changed[index] = icon ? { ...tool, checked, icon, glyph: undefined } : { ...tool, checked };
    }
  }
  return changed ?? tools;
}

function priority(tool: EditorTool) {
  if (tool.checked) return tool.toolbar?.role === "toggle" ? 1 : 0;
  return tool.enabled === false ? 4 : tool.primary ? 2 : 3;
}

export function EditorToolbarRow(props: {
  bar: EditorToolbarModel;
  store?: WorkbenchStore;
  view?: string;
  groupActions?: () => EditorTool[];
  locked?: boolean;
}) {
  let row!: HTMLDivElement;
  let trigger!: HTMLButtonElement;
  const [metrics, setMetrics] = createSignal({ width: Infinity, button: 1, gap: 0, section: 0 });
  const menu = createChromeMenu();
  const scope = createMemo(() => editorToolScope(props.view));
  const hidden = () => props.store?.preferences.values().hiddenTools;
  const contributedTools = createMemo<readonly EditorTool[]>(() => {
    const { store, view } = props;
    if (!store) return props.bar.tools;
    const context = { view };
    const commands = [...props.bar.tools];
    const contributed = store.actionsAt("editor.title", context);
    const toggleGroups = new Set(contributed.filter(({ definition }) => definition.toolbar?.role === "toggle")
      .map(({ group }) => group));
    for (const entry of contributed) {
      const { definition } = entry;
      const action: EditorTool = {
        ...actionMenuItem(entry),
        id: `editor.title:${definition.id}`,
        label: accessibleIconName(t(definition.title), definition.id),
        icon: parseIconLabel(definition.title).find((part) => part.icon)?.icon,
        primary: !toggleGroups.size || toggleGroups.has(entry.group),
        group: entry.group,
        run: (trigger) => store.invokeAction(definition.id, context, trigger),
      };
      props.bar.configureAction?.(definition.id, action);
      commands.push(action);
    }
    const resetId = "workbench.action.resetLayout";
    const reset = props.groupActions && store.describeAction(resetId);
    if (reset?.status.visible && !contributed.some(({ definition }) => definition.id === resetId)) {
      commands.push({
        ...actionMenuItem(reset),
        icon: "restart_alt",
        toolbar: { role: "command" },
        checked: undefined,
        run: (trigger) => store.invokeAction(resetId, {}, trigger),
      });
    }
    return commands;
  });
  const resolved = createMemo(() => {
    const selected = new Set<string>();
    return {
      tools: resolveTools(contributedTools(), selected),
      overflow: props.bar.overflow && resolveTools(props.bar.overflow, selected),
      group: props.groupActions && resolveTools(props.groupActions(), selected),
    };
  });
  const actions = () => resolved().tools;
  const active = createMemo(() => {
    if (!props.bar.showActiveChoice) return;
    const selected = (tool: EditorTool) => tool.toolbar?.role === "choice" && tool.checked;
    return actions().find(selected) ?? resolved().overflow?.find(selected);
  });
  const layout = createMemo(() => {
    const all = actions();
    const { width, button, gap, section } = metrics();
    const ids = hidden();
    const current = active();
    const visible: EditorTool[] = [];
    // Track contiguous runs in the host's order. Unclassified trailing
    // actions retain their section even when its first command is hidden.
    const groups = new Map<EditorTool, number>();
    let previous = 0, group = 0;
    for (const item of all) {
      if (item.group !== undefined && item.group !== previous) {
        if (groups.size) group++;
        previous = item.group;
      }
      groups.set(item, group);
      if ((item.icon || item.glyph) && (item === current || !ids?.includes(scope() + item.id))) visible.push(item);
    }
    let required = visible.length * (button + gap) - gap;
    for (let i = 1; i < visible.length; i++) {
      if (groups.get(visible[i]) !== groups.get(visible[i - 1])) required += section;
    }
    const more = !!props.groupActions || !!props.bar.overflow?.length || !!props.store && all.length > 0 ||
      all.length > visible.length || required > width;
    let remaining = width - required - (more ? button + gap : 0);
    // When a menu-only mode cannot be named beside the strip, surface its
    // pressed button temporarily. Switching modes restores the configured row.
    if (current && !groups.has(current) && (current.icon || current.glyph) && remaining < 4 * button) {
      remaining -= button + gap + (visible.length ? section : 0);
      groups.set(current, -1);
      visible.unshift(current);
    }
    let tools = visible;
    if (remaining < 0) {
      remaining = width - button;
      const keep = new Set<EditorTool>();
      const kept = new Set<number>();
      const ranked = visible.slice().sort((a, b) => priority(a) - priority(b));
      for (const item of ranked) {
        const group = groups.get(item)!;
        const cost = button + gap + (kept.size && !kept.has(group) ? section : 0);
        if (cost > remaining) continue;
        remaining -= cost;
        keep.add(item);
        kept.add(group);
      }
      tools = visible.filter((tool) => keep.has(tool));
    }
    const mode = remaining >= 4 * button ? current?.label : undefined;
    return { tools, groups, more, mode };
  });
  const moreHint = () => props.locked
    ? t("Locked Group: More tools: {toolbar}, editor actions and customization", { toolbar: props.bar.label })
    : t("More tools: {toolbar}, editor actions and customization", { toolbar: props.bar.label });
  const displayed = () => layout().tools;
  const hasMore = () => layout().more;
  function menuItems() {
    const items: ContextMenuItem[] = [];
    const { tools, groups } = layout();
    let previous: number | undefined;
    for (const action of actions()) {
      if (tools.includes(action)) continue;
      const group = groups.get(action);
      items.push(previous !== undefined && group !== previous ? { ...action, separatorBefore: true } : action);
      previous = group;
    }
    const { overflow, group } = resolved();
    if (overflow) {
      let first = true;
      for (const item of overflow) {
        if (tools.includes(item)) continue;
        items.push(first && items.length ? { ...item, separatorBefore: true } : item);
        first = false;
      }
    }
    if (group) items.push(...group);
    const ids = hidden();
    if (ids) {
      appendToolbarChoices(items, actions().filter((item) => item.icon || item.glyph), ids, menu.anchor(), scope());
    }
    return items;
  }
  function invoke(id: string) {
    if (props.store && customizeToolbar(props.store.preferences, id, menu, scope())) return;
    const { tools, overflow, group } = resolved();
    const match = (item: EditorTool) => item.id === id;
    (tools.find(match) ?? overflow?.find(match) ?? group?.find(match))?.run("menu");
  }
  createEffect(() => {
    if (menu.anchor() && (!hasMore() || props.store?.dialog()?.open || props.store?.quickPick())) menu.close();
  });
  onMount(() => {
    onCleanup(onEditorWindow(row, (view) => {
      const resize = new view.ResizeObserver(() => {
        const { width, height } = row.getBoundingClientRect();
        if (!width || !height) return;
        const style = view.getComputedStyle(row);
        const gap = parseFloat(style.columnGap) || 0;
        const section = parseFloat(style.getPropertyValue("--space-3")) || 0;
        const last = metrics();
        if (width === last.width && height === last.button && gap === last.gap && section === last.section) return;
        const focus = row.ownerDocument.activeElement;
        const index = focus?.parentElement === row ? Array.prototype.indexOf.call(row.children, focus) : -1;
        const current = displayed()[index];
        setMetrics({ width, button: height, gap, section });
        if (current) {
          const next = displayed().indexOf(current);
          if (next !== index) {
            const target = next < 0 ? trigger : row.children[next] as HTMLButtonElement;
            target.focus({ preventScroll: true });
          }
        } else if (focus === trigger && !hasMore()) {
          row.querySelector<HTMLButtonElement>("button:enabled")?.focus({ preventScroll: true });
        }
      });
      resize.observe(row);
      return () => resize.disconnect();
    }));
  });

  return (
    <div
      class="workbench-editor-tool-row"
      ref={menu.region}
      tabIndex={-1}
      onContextMenu={(event) => hasMore() && menu.contextMenu(event)}
      onKeyDown={(event) => hasMore() && menu.keyDown(event)}
    >
      <div ref={row} class={`workbench-editor-tools ${props.bar.class ?? ""}`} role="group" aria-label={props.bar.label}>
        <Index each={displayed()}>
          {(action, index) => {
            const choiceGroup = () => {
              const toolbar = action().toolbar;
              return toolbar?.role === "choice" ? toolbar.group : undefined;
            };
            const selected = () => !!action().checked && action().toolbar?.role !== "toggle";
            const checkMark = () => {
              const toolbar = action().toolbar;
              return toolbar?.role === "toggle" && !toolbar.uncheckedIcon && action().checked;
            };
            return (
              <ToolButton
                class="workbench-icon-button"
                classList={{
                  selected: selected(),
                  checked: !!action().checked && action().toolbar?.role === "toggle",
                  "group-start": index > 0 && layout().groups.get(displayed()[index - 1]) !== layout().groups.get(action()),
                }}
                data-chrome-tool={action().id}
                data-tool-role={action().toolbar?.role}
                data-choice-group={choiceGroup()}
                aria-label={action().label}
                aria-description={action().disabledReason || action().hint}
                aria-pressed={action().checked}
                aria-keyshortcuts={action().ariaKeyShortcuts ?? action().shortcut?.replace("Ctrl+", "Control+")}
                hint={toolHint(action().label, action().shortcut, action().disabledReason || action().hint)}
                disabled={action().enabled === false}
                onClick={() => action().run("click")}
              >
                {action().glyph?.() ?? <WorkbenchIcon name={action().icon!} size="md" />}
                <Show when={selected() && action().enabled !== false}>
                  <WorkbenchIcon name="toolbar_selection" class="toolbar-selection" />
                </Show>
                <Show when={checkMark()}>
                  <WorkbenchIcon name="check" class="toolbar-toggle-check" />
                </Show>
              </ToolButton>
            );
          }}
        </Index>
        <Show when={hasMore()}>
          <ToolButton
            ref={(element) => {
              trigger = element;
              menu.trigger(element);
            }}
            class="workbench-icon-button"
            hint={moreHint()}
            aria-label={t("More tools")}
            aria-description={t("{toolbar}, editor actions and customization", { toolbar: props.bar.label })}
            aria-expanded={!!menu.anchor()}
            aria-haspopup="menu"
            onClick={() => menu.open()}
          >
            <WorkbenchIcon name={props.locked ? "lock" : "more_horiz"} size="md" />
          </ToolButton>
        </Show>
        <Show when={layout().mode}>
          <span class="workbench-editor-mode" aria-hidden="true">{layout().mode}</span>
        </Show>
        <Show when={menu.anchor()} keyed>
          {(anchor) => (
            <ContextMenu anchor={anchor} label={t("More tools")} items={menuItems()} close={menu.close} invokeAction={invoke} />
          )}
        </Show>
      </div>
    </div>
  );
}
