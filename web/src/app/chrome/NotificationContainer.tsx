import { createMemo, createSignal, For, onCleanup, Show } from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { useWorkbenchStore } from "../../session/ViewerContext.tsx";
import HoverTooltip from "../../workbench/ui/HoverTooltip.tsx";
import WorkbenchDialog from "../../workbench/ui/WorkbenchDialog.tsx";
import { message, t } from "../../workbench/locale.ts";
import {
  type Notification,
  useNotifications,
} from "../../session/stores/NotificationProvider.tsx";
import "./statusChrome.css";

const severityIcon = {
  info: "info",
  warning: "warning",
  error: "error",
  success: "check_circle",
};

const severityName = {
  info: message("info"),
  warning: message("warning"),
  error: message("error"),
  success: message("success"),
};

function severity(color: Notification["color"]): keyof typeof severityIcon {
  switch (color) {
    case "red":
      return "error";
    case "yellow":
    case "orange":
      return "warning";
    case "green":
    case "lime":
    case "teal":
      return "success";
    default:
      return "info";
  }
}

function NotificationItem(props: {
  notification: Notification;
  center?: boolean;
}) {
  const store = useNotifications();
  const kind = () => severity(props.notification.color);
  const closeLabel = () => props.center
    ? t("Clear notification: {title}", { title: props.notification.title })
    : t("Close notification");
  let article!: HTMLElement;

  let hovered = false;
  let focused = false;
  const notificationId = props.notification.id;

  // Expiry and progress updates can remove a focused row just as a click can.
  onCleanup(() => {
    if (hovered || focused) {
      hovered = false;
      focused = false;
      if (!props.center) store.resume?.(notificationId);
    }
    if (!article.contains(document.activeElement)) return;
    const next = article.nextElementSibling ?? article.previousElementSibling;
    const target = next?.querySelector("button") ?? article.closest(".workbench-notification-center")
      ?.querySelector("button");
    queueMicrotask(() => {
      if (document.activeElement !== document.body) return;
      if (target?.isConnected) target.focus();
      else document.querySelector<HTMLButtonElement>(".workbench-notification-trigger")?.focus();
    });
  });

  return (
    <article
      ref={article}
      class="workbench-toast"
      role={props.center ? "article" : kind() === "error" ? "alert" : "status"}
      aria-label={props.center ? `${t(severityName[kind()])}: ${props.notification.title}` : t(severityName[kind()])}
      onMouseEnter={() => {
        hovered = true;
        if (!props.center) store.pause?.(props.notification.id);
      }}
      onMouseLeave={() => {
        hovered = false;
        if (!props.center && !focused) store.resume?.(props.notification.id);
      }}
      onFocusIn={() => {
        focused = true;
        if (!props.center) store.pause?.(props.notification.id);
      }}
      onFocusOut={(event) => {
        if (!article.contains(event.relatedTarget as Node | null)) {
          focused = false;
          if (!props.center && !hovered) store.resume?.(props.notification.id);
        }
      }}
      onKeyDown={(event) => {
        if (props.center || event.key !== "Escape" || !props.notification.withCloseButton) return;
        event.preventDefault();
        event.stopPropagation();
        store.hide(props.notification.id);
      }}
    >
      <div class="workbench-toast-header">
        <WorkbenchIcon
          name={severityIcon[kind()]}
          size="toast"
          class={`workbench-toast-icon--${kind()}`}
        />
        <Show when={props.notification.loading}>
          <span class="workbench-toast-spinner" aria-label={t("Loading")} role="progressbar">
            <span aria-hidden="true">{t("Loading")}</span>
          </span>
        </Show>
        <strong class="workbench-toast-title">{props.notification.title}</strong>
        <Show when={props.center || props.notification.withCloseButton}>
          <HoverTooltip text={closeLabel()} popup>
            <button
              type="button"
              class="workbench-icon-button"
              aria-label={closeLabel()}
              onClick={() => store.hide(props.notification.id)}
            >
              <WorkbenchIcon name="close" />
            </button>
          </HoverTooltip>
        </Show>
      </div>
      <Show when={props.notification.message}>
        <div class="workbench-toast-message">{props.notification.message}</div>
      </Show>
      <Show when={props.notification.action}>
        {(action) => (
          <button
            type="button"
            class="workbench-toast-action"
            aria-label={accessibleIconName(action().label, props.notification.title)}
            classList={{
              primary: action().variant === "filled",
              outline: action().variant === "outline",
            }}
            onClick={() => {
              const current = props.notification;
              action().onClick();
              // The action may have replaced this notification with the same id.
              if (store.history.includes(current)) store.hide(current.id);
            }}
          >
            <IconLabel text={action().label} />
          </button>
        )}
      </Show>
    </article>
  );
}

export function NotificationContainer() {
  const store = useNotifications();
  const workbench = useWorkbenchStore();
  const [open, setOpen] = createSignal(false);
  const quiet = () => workbench.preferences.values().doNotDisturb;
  const category = message("Notifications");
  onCleanup(workbench.registerLocalAction(
    { id: "local.notifications.show", title: message("Show Notification Center"), category,
      placements: [{ surface: "menubar.help", group: 0, order: 1 }] },
    () => setOpen(true),
  ));
  onCleanup(workbench.registerLocalAction(
    { id: "local.notifications.quiet", title: message("Toggle Do Not Disturb"), category, placements: [] },
    () => workbench.preferences.setEffective("doNotDisturb", !quiet()),
    () => ({ checked: quiet() }),
  ));
  onCleanup(workbench.registerLocalAction(
    { id: "local.notifications.clear", title: message("Clear All Notifications"), category, placements: [] },
    store.clear,
    () => ({ enabled: store.history.length > 0 }),
  ));
  let toggle!: HTMLButtonElement;

  const sameIds = (previous: readonly string[], next: readonly string[]) =>
    previous.length === next.length && previous.every((id, index) => id === next[index]);
  const toastById = createMemo(() => new Map(store.notifications.map((entry) => [entry.id, entry])));
  const toastIds = createMemo(() => store.notifications.map((entry) => entry.id), undefined, { equals: sameIds });
  const historyById = createMemo(() => new Map(store.history.map((entry) => [entry.id, entry])));
  const historyIds = createMemo(
    () => store.history.toReversed().map((entry) => entry.id),
    undefined,
    { equals: sameIds },
  );

  return (
    <Show
      when={open()}
      fallback={
        <div class="workbench-toast-stack">
          <For each={toastIds()}>
            {(id) => (
              <Show when={toastById().get(id)}>
                {(entry) => <NotificationItem notification={entry()} />}
              </Show>
            )}
          </For>
        </div>
      }
    >
      <WorkbenchDialog open onOpenChange={setOpen}>
        <WorkbenchDialog.Header>
          <WorkbenchDialog.Title>{t("Notification Center")}</WorkbenchDialog.Title>
          <WorkbenchDialog.CloseButton />
        </WorkbenchDialog.Header>
        <WorkbenchDialog.Body>
          <div class="workbench-notification-center">
            <div class="workbench-notification-controls">
              <button
                ref={toggle}
                type="button"
                class="workbench-toast-action"
                aria-label={t("Do Not Disturb")}
                aria-pressed={quiet()}
                onClick={() => workbench.invokeAction("local.notifications.quiet")}
              >
                <WorkbenchIcon name={quiet() ? "check" : "notifications"} />
                {t("Do Not Disturb")}
              </button>
              <button
                type="button"
                class="workbench-toast-action"
                aria-label={t("Clear All")}
                disabled={!store.history.length}
                onClick={() => {
                  toggle.focus();
                  workbench.invokeAction("local.notifications.clear");
                }}
              >
                {t("Clear All")}
              </button>
            </div>
            <Show when={quiet()}>
              <div class="rvis-dialog-hint">{t("Only errors appear as toasts. Other messages stay here.")}</div>
            </Show>
            <div class="workbench-notification-history">
              <For each={historyIds()} fallback={<div role="status">{t("No notifications")}</div>}>
                {(id) => (
                  <Show when={historyById().get(id)}>
                    {(entry) => <NotificationItem center notification={entry()} />}
                  </Show>
                )}
              </For>
            </div>
          </div>
        </WorkbenchDialog.Body>
      </WorkbenchDialog>
    </Show>
  );
}
