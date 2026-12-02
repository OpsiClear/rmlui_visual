import { For, onCleanup, onMount, Show } from "solid-js";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "./HoverTooltip.tsx";
import {
  type Notification,
  useNotifications,
} from "../stores/NotificationProvider.tsx";
import {
  COLORS,
  INTERACTIVE_STYLES,
  SIZES,
  SPACING,
} from "./StyleConstants.ts";

// Color mapping from notification colors to CSS colors
const colorMap: Record<Notification["color"], string> = {
  dark: COLORS.gray9,
  gray: COLORS.gray6,
  red: COLORS.red6,
  pink: COLORS.pink6,
  grape: COLORS.grape6,
  violet: COLORS.violet6,
  indigo: COLORS.indigo6,
  blue: COLORS.blue6,
  cyan: COLORS.cyan6,
  green: COLORS.green6,
  yellow: COLORS.yellow6,
  lime: COLORS.lime6,
  orange: COLORS.orange6,
  teal: COLORS.teal6,
};

function NotificationItem(props: {
  notification: Notification;
  onHide: (id: string) => void;
}) {
  let timeout: number | undefined;

  onMount(() => {
    // Handle auto-close
    if (props.notification.autoClose !== false) {
      const elapsed = Date.now() - props.notification.createdAt;
      const remaining = props.notification.autoClose - elapsed;
      if (remaining > 0) {
        timeout = globalThis.setTimeout(() => {
          props.onHide(props.notification.id);
        }, remaining);
      }
    }
  });

  onCleanup(() => {
    if (timeout !== undefined) {
      clearTimeout(timeout);
    }
  });

  const handleClose = () => {
    props.onHide(props.notification.id);
  };

  const accentColor = () => colorMap[props.notification.color] || COLORS.blue6;

  return (
    <div
      style={{
        display: "flex",
        "flex-direction": "column",
        gap: SIZES.spacingSm,
        padding: SIZES.spacingMd,
        "background-color": COLORS.gray8,
        border: `1px solid ${COLORS.gray7}`,
        "border-left": `4px solid ${accentColor()}`,
        "border-radius": SIZES.radiusMd,
        "box-shadow": "var(--viser-shadow-notification)",
        "min-width": "18rem",
        "max-width": "25rem",
        animation: `${INTERACTIVE_STYLES.animationSlideIn} 0.3s ease-out`,
      }}
    >
      <div
        style={{
          display: "flex",
          "justify-content": "space-between",
          "align-items": "flex-start",
          gap: SIZES.spacingSm,
        }}
      >
        <div
          style={{
            display: "flex",
            gap: SIZES.spacingSm,
            "align-items": "center",
            "flex-grow": "1",
          }}
        >
          <Show when={props.notification.loading}>
            <div
              style={{
                width: SIZES.iconSizeMd,
                height: SIZES.iconSizeMd,
                border: `2px solid ${COLORS.gray6}`,
                "border-top-color": accentColor(),
                "border-radius": SIZES.radiusCircle,
                animation:
                  `${INTERACTIVE_STYLES.animationSpin} 0.6s linear infinite`,
              }}
            />
          </Show>
          <div style={{ "flex-grow": "1" }}>
            <div
              style={{
                "font-weight": SIZES.fontWeightBold,
                color: COLORS.text,
                "font-size": SIZES.fontMd,
                "line-height": SIZES.lineHeightNormal,
              }}
            >
              {props.notification.title}
            </div>
            <Show when={props.notification.message}>
              <div
                style={{
                  color: COLORS.textDimmed,
                  "font-size": SIZES.fontSm,
                  "line-height": SIZES.lineHeightNormal,
                  "margin-top": SIZES.spacingXs,
                }}
              >
                {props.notification.message}
              </div>
            </Show>
            <Show when={props.notification.action}>
              <button
                type="button"
                onClick={() => {
                  props.notification.action!.onClick();
                  props.onHide(props.notification.id);
                }}
                style={{
                  padding: `${SIZES.spacingXs} ${SIZES.spacingSm}`,
                  "border-radius": SIZES.radiusSm,
                  cursor: "pointer",
                  "font-size": SIZES.fontSm,
                  "font-weight": SIZES.fontWeightBold,
                  "margin-top": SIZES.spacingXs,
                  width: "100%",
                  display: "flex",
                  "align-items": "center",
                  "justify-content": "center",
                  gap: SIZES.spacingXs,
                  border: props.notification.action!.variant === "outline"
                    ? `1px solid ${accentColor()}`
                    : "none",
                  "background-color":
                    props.notification.action!.variant === "filled"
                      ? accentColor()
                      : props.notification.action!.variant === "outline"
                      ? "transparent"
                      : `${accentColor()}20`,
                  color: props.notification.action!.variant === "filled"
                    ? COLORS.white
                    : accentColor(),
                }}
              >
                <LucideIcon
                  name="download"
                  size={SIZES.iconSizeSm}
                  stroke-width={SIZES.strokeWidthNormal}
                />
                {props.notification.action!.label}
              </button>
            </Show>
          </div>
        </div>
        <Show when={props.notification.withCloseButton}>
          <HoverTooltip text="Close notification" popup>
            <button
              type="button"
              onClick={handleClose}
              style={{
                background: "none",
                border: "none",
                cursor: "pointer",
                color: COLORS.gray5,
                padding: "0",
                display: "flex",
                "align-items": "center",
                "justify-content": "center",
                width: SIZES.iconSizeSm,
                height: SIZES.iconSizeSm,
                "flex-shrink": "0",
              }}
              aria-label="Close notification"
            >
              <LucideIcon name="x" size={SIZES.iconSizeSm} stroke-width={SIZES.strokeWidthNormal} />
            </button>
          </HoverTooltip>
        </Show>
      </div>
    </div>
  );
}

export function NotificationContainer() {
  const { notifications, hide } = useNotifications();

  return (
    <div
      style={{
        position: "fixed",
        top: SPACING.notificationTop,
        right: SPACING.notificationRight,
        "z-index": "var(--viser-zIndex-notification)",
        display: "flex",
        "flex-direction": "column",
        gap: SIZES.spacingMd,
        "pointer-events": "none",
      }}
    >
      <For each={notifications}>
        {(notification) => (
          <div style={{ "pointer-events": "auto" }}>
            <NotificationItem notification={notification} onHide={hide} />
          </div>
        )}
      </For>
    </div>
  );
}
