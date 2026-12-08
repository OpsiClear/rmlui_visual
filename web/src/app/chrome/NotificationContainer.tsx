import { createEffect, For, onCleanup, Show } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import HoverTooltip from "../../workbench/ui/HoverTooltip.tsx";
import {
  type Notification,
  useNotifications,
} from "../../session/stores/NotificationProvider.tsx";

const severityIcon = {
  info: "info",
  warning: "warning",
  error: "error",
  success: "check_circle",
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
  onHide: (id: string) => void;
}) {
  const kind = () => severity(props.notification.color);
  createEffect(() => {
    const { autoClose, createdAt, id } = props.notification;
    if (autoClose === false) return;
    const timeout = globalThis.setTimeout(
      () => props.onHide(id),
      Math.max(0, autoClose - (Date.now() - createdAt)),
    );
    onCleanup(() => clearTimeout(timeout));
  });

  return (
    <article
      class="workbench-toast"
      role={kind() === "error" ? "alert" : "status"}
      aria-busy={props.notification.loading}
    >
      <div class="workbench-toast-header">
        <WorkbenchIcon
          name={severityIcon[kind()]}
          size="toast"
          class={`workbench-toast-icon--${kind()}`}
        />
        <Show when={props.notification.loading}>
          <span
            class="workbench-toast-spinner"
            aria-label="Loading"
            role="progressbar"
          />
        </Show>
        <strong class="workbench-toast-title">
          {props.notification.title}
        </strong>
        <Show when={props.notification.withCloseButton}>
          <HoverTooltip text="Close notification" popup>
            <button
              type="button"
              class="workbench-icon-button"
              aria-label="Close notification"
              onClick={() => props.onHide(props.notification.id)}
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
            classList={{
              primary: action().variant === "filled",
              outline: action().variant === "outline",
            }}
            onClick={() => {
              action().onClick();
              props.onHide(props.notification.id);
            }}
          >
            <WorkbenchIcon name="download" />
            {action().label}
          </button>
        )}
      </Show>
    </article>
  );
}

export function NotificationContainer() {
  const { notifications, hide } = useNotifications();

  return (
    <div class="workbench-toast-stack">
      <For each={notifications}>
        {(notification) => (
          <NotificationItem notification={notification} onHide={hide} />
        )}
      </For>
    </div>
  );
}
