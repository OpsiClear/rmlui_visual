import { createEffect, createMemo, createSignal, For, onCleanup, onMount, Show } from "solid-js";
import { useViewer } from "../../session/ViewerContext.tsx";
import { useNotifications } from "../../session/stores/NotificationProvider.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { ContextMenu, type ContextMenuItem } from "../../workbench/views/ContextMenu.tsx";
import type { StatusBarItem } from "../../workbench/types.ts";
import type { WorkbenchStore } from "../../workbench/workbenchStore.ts";
import { ConnectionStatus } from "./ConnectionStatus.tsx";
import { sanitizeDisplayServerUrl } from "./connectionStatus.ts";
import { createChromeMenu, toggleVisibility } from "../../workbench/components/chromeVisibility.ts";
import "./statusChrome.css";
import HoverTooltip, {
  useHoverText,
} from "../../workbench/ui/HoverTooltip.tsx";
import { message, t } from "../../workbench/locale.ts";

const connectionId = "local.connection";
const bellId = "local.notifications.show";
const serverSettings = "local.chrome.developer";
const runPrefix = "run:";
const togglePrefix = "toggle:";

function statusLabel(item: StatusBarItem) {
  return accessibleIconName(t(item.text), item.tooltip && t(item.tooltip)) || item.id;
}

function StatusItem(props: { item: StatusBarItem; store: WorkbenchStore; overflow: boolean }) {
  const label = createMemo(() => statusLabel(props.item));
  const status = createMemo(() =>
    !props.overflow && props.item.command
      ? props.store.describeAction(props.item.command)?.status
      : undefined
  );
  const help = () => {
    const text = status()?.disabledReason || props.item.tooltip;
    return text && t(text);
  };

  return (
    <HoverTooltip
      text={help() && help() !== label() ? `${label()} · ${help()}` : label()}
      disabled={props.overflow}
      popup
    >
      <Show
        when={props.item.command}
        fallback={
          <span
            class="workbench-status-item"
            classList={{ warning: props.item.warning }}
            role="status"
            aria-label={label()}
          >
            <IconLabel text={t(props.item.text)} />
          </span>
        }
      >
        {(command) => (
          <button
            type="button"
            class="workbench-status-item"
            classList={{ warning: props.item.warning }}
            aria-label={label()}
            aria-description={help()}
            disabled={!status()?.enabled}
            onClick={() => props.store.invokeAction(command())}
          >
            <IconLabel text={t(props.item.text)} />
          </button>
        )}
      </Show>
    </HoverTooltip>
  );
}

function navigateStatus(event: KeyboardEvent & { currentTarget: HTMLElement }) {
  if (
    !(event.target instanceof HTMLButtonElement) ||
    event.altKey || event.ctrlKey || event.metaKey ||
    !["ArrowLeft", "ArrowRight", "Home", "End"].includes(event.key)
  ) return;
  const buttons = event.currentTarget.querySelectorAll<HTMLButtonElement>("button");
  const step = event.key === "Home" || event.key === "ArrowRight" ? 1 : -1;
  const start = event.key === "Home" ? 0 : event.key === "End" ? buttons.length - 1
    : Array.prototype.indexOf.call(buttons, event.target) + step;
  for (let i = start; i >= 0 && i < buttons.length; i += step) {
    if (buttons[i].closest("[inert], [hidden], :disabled")) continue;
    buttons[i].focus();
    break;
  }
  event.preventDefault();
  event.stopPropagation();
}

export function StatusPanel() {
  const viewer = useViewer();
  const store = viewer.workbenchStore;
  const hoverText = useHoverText("status");
  const notifications = useNotifications();
  const quiet = () => store.preferences.values().doNotDisturb;
  const notificationInfo = createMemo(() => {
    const count = notifications.history.length;
    const description = count === 1 ? t("{count} notification", { count }) : t("{count} notifications", { count });
    return quiet() ? `${description} · ${t("Do Not Disturb on")}` : description;
  });
  const connectionInMenu = () => viewer.messageSource === "websocket" && store.editorToolbar();
  const hidden = createMemo(() => store.preferences.values().hiddenStatus);
  const ordered = createMemo(() =>
    [...store.statusBarItems()].sort((a, b) =>
      (b.priority ?? 0) - (a.priority ?? 0)
    )
  );
  const visible = createMemo(() => ordered().filter((item) => !hidden().includes(item.id)));
  const standalone = viewer.messageSource === "standalone";
  const menuControls = () => !standalone && store.menuControls();
  const offerBell = createMemo(() =>
    !menuControls() || quiet() || notifications.history.length > 0 ||
    !ordered().some((item) => item.command === bellId)
  );
  const menu = createChromeMenu(true);
  onCleanup(store.registerLocalAction({
    id: "local.status.customize", title: message("Customize Status Bar"), category: message("View"),
    placements: [{ surface: "menubar.view", group: 4, order: 2 }],
  }, () => menu.open()));
  const [overflow, setOverflow] = createSignal(new Set<string>(), {
    equals(a, b) {
      if (a.size !== b.size) return false;
      for (const id of a) if (!b.has(id)) return false;
      return true;
    },
  });
  let strip!: HTMLDivElement;
  let trigger!: HTMLButtonElement;
  const slots = new Map<string, HTMLElement>();

  function pack() {
    const candidates = visible();
    const bounds = strip.getBoundingClientRect();
    if (!bounds.width && !bounds.height) return;
    const connection = slots.get(connectionId)!;
    const connectionWidth = connection.hidden ? 0 : connection.getBoundingClientRect().width;
    const alert = connectionInMenu() && !viewer.websocketConnected();
    let available = bounds.width - (alert ? connectionWidth : 0);
    const pending = new Map<StatusBarItem, number>();
    // Break priority ties from the outside in. A narrow strip retains the
    // trailing reading of a right-aligned group without reordering its text.
    for (let first = 0; first < candidates.length;) {
      let end = first + 1;
      while (end < candidates.length && (candidates[end].priority ?? 0) === (candidates[first].priority ?? 0)) ++end;
      for (let i = first; i < end; ++i) {
        const item = candidates[i];
        if (item.alignment === "left") pending.set(item, slots.get(item.id)!.getBoundingClientRect().width);
      }
      for (let i = end - 1; i >= first; --i) {
        const item = candidates[i];
        if (item.alignment === "right") pending.set(item, slots.get(item.id)!.getBoundingClientRect().width);
      }
      first = end;
    }

    // Reserve warnings, then a foothold at either end before filling in priority order.
    const represented = { left: false, right: false };
    function take(item: StatusBarItem, width: number) {
      if (width > available) return;
      available -= width;
      represented[item.alignment] = true;
      pending.delete(item);
    }
    for (const [item, width] of pending) if (item.warning) take(item, width);
    for (const [item, width] of pending) if (!represented[item.alignment]) take(item, width);
    for (const [item, width] of pending) take(item, width);

    const next = new Set<string>();
    for (const item of pending.keys()) next.add(item.id);
    if (!alert && connectionWidth > available) next.add(connectionId);
    for (const id of next) {
      if (slots.get(id)!.contains(strip.ownerDocument.activeElement)) {
        if (trigger.hidden) queueMicrotask(() => trigger.focus({ preventScroll: true }));
        else trigger.focus({ preventScroll: true });
        break;
      }
    }
    setOverflow(next);
  }

  const observer = typeof ResizeObserver === "undefined" ? undefined : new ResizeObserver(pack);
  onMount(() => observer?.observe(strip));
  onCleanup(() => observer?.disconnect());
  createEffect(pack);

  function watch(id: string, slot: HTMLElement) {
    slots.set(id, slot);
    observer?.observe(slot);
    onCleanup(() => {
      observer?.unobserve(slot);
      if (slots.get(id) === slot) slots.delete(id);
    });
  }

  function side(alignment: StatusBarItem["alignment"]) {
    const entries = createMemo(() => visible().filter((item) => item.alignment === alignment));
    return (
      <For each={entries().map((item) => item.id)}>
        {(id, index) => {
          // A tooltip may update before For disposes a removed slot or moves its index.
          const item = createMemo((prior: StatusBarItem) => {
            const current = entries()[index()];
            return current?.id === id ? current : prior;
          }, entries()[index()]);
          const joined = () => menuControls() && alignment === "right" && index() > 0 &&
            item().priority !== undefined && entries()[index() - 1]?.priority === item().priority;
          return (
            <span
              ref={(slot) => watch(id, slot)}
              class="workbench-status-slot"
              classList={{ "workbench-status-joined": joined() }}
              inert={overflow().has(id)}
            >
              <Show when={joined()}>
                <span class="workbench-status-divider" aria-hidden="true"> | </span>
              </Show>
              <StatusItem item={item()} store={store} overflow={overflow().has(id)} />
            </span>
          );
        }}
      </For>
    );
  }

  function items(): ContextMenuItem[] {
    const choices: ContextMenuItem[] = [];
    const hiddenCommands: ContextMenuItem[] = [];
    for (const item of ordered()) {
      if (!item.command || !overflow().has(item.id) && !hidden().includes(item.id)) continue;
      const status = store.describeAction(item.command)?.status;
      const reason = status?.disabledReason || item.tooltip;
      const commands = hidden().includes(item.id) ? hiddenCommands : choices;
      commands.push({
        id: runPrefix + item.id,
        label: t("Run {command}", { command: statusLabel(item) }),
        enabled: !!status?.enabled,
        disabledReason: reason && t(reason),
      });
    }
    if (hidden().includes(bellId)) {
      hiddenCommands.push({ id: runPrefix + bellId, label: t("Run {command}", { command: t("Notification Center") }) });
    }
    if (connectionInMenu()) {
      choices.push({
        id: serverSettings,
        label: viewer.websocketConnected() ? t("Connected · Server Settings") : t("Server Settings"),
        hint: sanitizeDisplayServerUrl(viewer.serverUrl()),
        separatorBefore: choices.length > 0,
      });
    } else {
      choices.push({
        id: togglePrefix + connectionId,
        label: standalone ? t("Standalone") : menuControls() ? t("Connection Alerts") : t("Connection Status"),
        checked: !hidden().includes(connectionId),
        keepOpen: true,
        separatorBefore: choices.length > 0,
      });
    }
    for (const item of ordered()) {
      choices.push({
        id: togglePrefix + item.id,
        label: statusLabel(item),
        checked: !hidden().includes(item.id),
        keepOpen: true,
      });
    }
    if (offerBell() || hidden().includes(bellId)) {
      choices.push({
        id: togglePrefix + bellId,
        label: t("Notification Center"),
        checked: !hidden().includes(bellId),
        keepOpen: true,
      });
    }
    // Keep the active checkbox in place when toggling it makes its command available here.
    if (hiddenCommands.length) {
      hiddenCommands[0].separatorBefore = true;
      choices.push(...hiddenCommands);
    }
    choices.push({
      id: "local.status.restore",
      label: t("Show All Status Items"),
      enabled: hidden().length > 0,
      separatorBefore: true,
    });
    return choices;
  }

  return (
    <footer
      class="workbench-status-bar"
      classList={{
        "workbench-status-bar--menu-controls": menuControls(),
        "workbench-status-bar--editor-toolbar": store.editorToolbar(),
      }}
      aria-label={t("Status Bar")}
      ref={menu.region}
      tabIndex={-1}
      onContextMenu={menu.contextMenu}
      onKeyDown={(event) => {
        menu.keyDown(event);
        if (!event.defaultPrevented) navigateStatus(event);
      }}
    >
      <div ref={strip} class="workbench-status-items">
        <span
          ref={(slot) => watch(connectionId, slot)}
          class="workbench-status-slot workbench-connection-slot"
          hidden={connectionInMenu() ? viewer.websocketConnected()
            : hidden().includes(connectionId) || (menuControls() && viewer.websocketConnected())}
          inert={overflow().has(connectionId)}
        >
          <Show when={standalone} fallback={<ConnectionStatus />}>
            <span class="workbench-status-item">
              <IconLabel text={`$(layers) ${t("Standalone")}`} />
            </span>
          </Show>
        </span>
        {side("left")}
        <span class="workbench-status-spacer">
          <Show when={hoverText()}>
            <span class="workbench-status-hover">{hoverText()}</span>
          </Show>
        </span>
        {side("right")}
      </div>
      <Show when={offerBell() && !hidden().includes(bellId)}>
        <HoverTooltip text={`${t("Notification Center")} · ${notificationInfo()}`} popup>
          <button
            type="button"
            class="workbench-status-item workbench-notification-trigger"
            aria-label={store.editorToolbar() ? quiet() ? t("Do Not Disturb · Notifications") : t("Notifications")
              : t("Notification Center")}
            aria-description={notificationInfo()}
            aria-haspopup="dialog"
            onClick={() => store.invokeAction(bellId)}
          >
            <WorkbenchIcon name="notifications" />
            <Show when={store.editorToolbar()}>
              <span class="workbench-notification-label">{quiet() ? t("Do Not Disturb") : t("Notifications")}</span>
            </Show>
            <Show when={quiet()}><span class="workbench-notification-quiet">{t("DND")}</span></Show>
            <Show when={notifications.history.length > 0}>
              <span>{store.editorToolbar() ? `(${notifications.history.length})` : notifications.history.length}</span>
            </Show>
          </button>
        </HoverTooltip>
      </Show>
      <HoverTooltip text={t("Customize Status Bar")} popup>
        <button
          ref={(element) => {
            trigger = element;
            menu.trigger(element);
          }}
          type="button"
          class="workbench-status-item"
          aria-label={t("Customize Status Bar")}
          hidden={!store.editorToolbar() && menuControls() && !hidden().length && !overflow().size}
          aria-expanded={!!menu.anchor()}
          aria-haspopup="menu"
          onClick={() => menu.open()}
        >
          <WorkbenchIcon name={store.editorToolbar() ? "tune" : "more_horiz"} />
          <Show when={store.editorToolbar() && quiet() && hidden().includes(bellId)}>
            <span>{t("DND")}</span>
          </Show>
        </button>
      </HoverTooltip>
      <Show when={menu.anchor()} keyed>
        {(anchor) => (
          <ContextMenu
            label={t("Customize Status Bar")}
            anchor={anchor}
            above
            items={items()}
            close={menu.close}
            invokeAction={(id) => {
              if (id === "local.status.restore") {
                store.preferences.setEffective("hiddenStatus", []);
                menu.restore();
              } else if (id === serverSettings) {
                store.invokeAction(id);
              } else if (id.startsWith(runPrefix)) {
                const itemId = id.slice(runPrefix.length);
                const command = itemId === bellId ? bellId : ordered().find((entry) => entry.id === itemId)?.command;
                if (command) store.invokeAction(command);
              } else {
                const itemId = id.slice(togglePrefix.length);
                toggleVisibility(store.preferences, "hiddenStatus", itemId);
              }
            }}
          />
        )}
      </Show>
    </footer>
  );
}
