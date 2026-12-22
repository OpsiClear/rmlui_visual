import { createEffect, createMemo, createSignal, type JSX, onCleanup, Show } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { hasOpenKeyboardDialog } from "../../utils/keyboardEventUtils.ts";
import { isHorizontalPanel, panelResizeBounds } from "../layout/shellLayoutState.ts";
import { t } from "../locale.ts";
import { ToolButton, toolHint } from "../ui/HoverTooltip.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { createAreaTabs, SideBarTabs, WorkbenchViewContainer } from "./WorkbenchViewContainer.tsx";

export function WorkbenchPanelArea(
  props: {
    store: WorkbenchStore;
    /** A contributed visibility toggle may own the close button. */
    closeAction?: string;
    workAreaWidth?: number;
    renderView?: (id: string) => JSX.Element;
  },
) {
  const tabs = createAreaTabs(props.store, "Panel");
  const position = createMemo(props.store.panelPosition);
  const horizontal = createMemo(() => isHorizontalPanel(position()));
  const activity = createMemo(props.store.activityBarPosition);
  const direction = () => position() === "Top" || position() === "Left" ? 1 : -1;
  const extent = createMemo(props.store.panelExtent);
  const maximized = () => extent().maximized;
  const [available, setAvailable] = createSignal(0);
  let panel!: HTMLElement;
  let drag: {
    pointerId: number;
    origin: number;
    size: number;
    initialFraction: number;
    available: number;
    position: ReturnType<typeof position>;
    sash: HTMLDivElement;
  } | undefined;
  let dragCleanup: (() => void) | undefined;
  function clearPanelDrag(revert = false) {
    dragCleanup?.();
    dragCleanup = undefined;
    if (!drag) return;
    const { pointerId, initialFraction, sash } = drag;
    drag = undefined;
    if (sash.hasPointerCapture?.(pointerId)) sash.releasePointerCapture(pointerId);
    if (revert) resize(initialFraction);
  }
  onCleanup(() => clearPanelDrag(false));
  createEffect(() => {
    position();
    if (drag && drag.position !== position()) clearPanelDrag(false);
  });
  createEffect(() => {
    if (drag && maximized()) clearPanelDrag(false);
  });

  createEffect(() => {
    const workspace = panel.closest<HTMLElement>(".app-workspace-area");
    if (!workspace) return;
    const row = horizontal();
    if (!row && props.workAreaWidth !== undefined) {
      setAvailable(props.workAreaWidth);
      return;
    }
    const strip = row ? activity() === "Top" || activity() === "Bottom" : activity() === "Side";
    const rail = strip && workspace.querySelector<HTMLElement>(".app-activity-bar-area");
    const axis = row ? "height" : "width";
    const measure = () => setAvailable(
      workspace.getBoundingClientRect()[axis] - (rail ? rail.getBoundingClientRect()[axis] : 0),
    );
    const observer = new ResizeObserver(measure);
    observer.observe(workspace);
    if (rail) observer.observe(rail);
    measure();
    onCleanup(() => observer.disconnect());
  });

  const bounds = createMemo(() => {
    const { zoom, density, textSize } = props.store.preferences.values();
    return panelResizeBounds(Math.max(0, available()), zoom, horizontal(), density, textSize);
  });
  createEffect(() => {
    if (!horizontal()) return;
    const workspace = panel.closest<HTMLElement>(".app-workspace-area");
    if (!workspace) return;
    const { style } = workspace;
    createEffect(() => {
      const { minimum, maximum, maximized } = bounds();
      style.setProperty("--workbench-panel-min", `${minimum}px`);
      style.setProperty("--workbench-panel-max", `${maximum}px`);
      style.setProperty("--workbench-panel-maximized", `${maximized}px`);
    });
    onCleanup(() => {
      style.removeProperty("--workbench-panel-min");
      style.removeProperty("--workbench-panel-max");
      style.removeProperty("--workbench-panel-maximized");
    });
  });
  const limits = createMemo(() => {
    const size = available();
    if (size <= 0) return { minimum: 0, maximum: 1 };
    const { minimum, maximum } = bounds();
    return { minimum: minimum / size, maximum: maximum / size };
  });
  const clamp = (value: number) => Math.min(limits().maximum, Math.max(limits().minimum, value));
  const fraction = () => clamp(extent().fraction);
  function resize(value: number) {
    const next = clamp(value);
    if (next !== fraction()) props.store.resizePanel(next);
  }

  function closePanel() {
    const doc = panel.ownerDocument;
    const shell = panel.contains(doc.activeElement) && panel.closest(".app-shell");
    if (props.closeAction) {
      if (!props.store.invokeAction(props.closeAction, {}, "click")) return;
    } else props.store.setAreaCollapsed("Panel", true);
    if (
      !shell || props.store.quickPick() || props.store.dialog()?.open ||
      hasOpenKeyboardDialog(doc)
    ) return;

    const toggle = shell.querySelector<HTMLButtonElement>(
      '.workbench-titlebar button[data-dock-toggle="Panel"]:enabled',
    );
    toggle?.focus({ preventScroll: true });
    if (doc.activeElement !== toggle) {
      shell.querySelector<HTMLElement>(
        ".workbench-editor-group.active .workbench-editor-body",
      )?.focus({ preventScroll: true });
    }
  }

  const close = createMemo(() => props.closeAction ? props.store.describeAction(props.closeAction) : undefined);
  const closeReason = () => {
    const reason = close()?.status.disabledReason;
    return reason && t(reason);
  };
  const actions = () => (
    <div class="workbench-header-actions">
      <ToolButton
        class="workbench-icon-button workbench-panel-maximize"
        aria-label={maximized() ? t("Restore Panel") : t("Maximize Panel")}
        onClick={() => props.store.setPanelMaximized(!maximized())}
      >
        <WorkbenchIcon name={props.store.insetSidebars()
          ? maximized() ? "filter_none" : "crop_square"
          : maximized() ? "expand_more" : "expand_less"} />
      </ToolButton>
      <Show when={!props.closeAction || close()?.status.visible}>
        <ToolButton
          class="workbench-icon-button"
          aria-label={t("Close Panel")}
          aria-description={closeReason()}
          aria-keyshortcuts={close()?.definition.shortcut?.replace("Ctrl+", "Control+")}
          hint={toolHint(t("Close Panel"), close()?.definition.shortcut, closeReason())}
          disabled={close()?.status.enabled === false}
          onClick={closePanel}
        >
          <WorkbenchIcon name="close" />
        </ToolButton>
      </Show>
    </div>
  );

  return (
    <section
      ref={panel}
      aria-label={t("Panel")}
      class={`workbench-panel-area workbench-panel-area--${position().toLowerCase()}`}
    >
      <header class="workbench-panel-header">
        <Show when={tabs.ids().length} fallback={<><span>{t("Panel")}</span>{actions()}</>}>
          <SideBarTabs tabs={tabs}>{actions()}</SideBarTabs>
        </Show>
      </header>
      <div class="workbench-panel-content">
        <WorkbenchViewContainer tabs={tabs} renderView={props.renderView} />
      </div>
      <Show when={!maximized()}>
        <div
          class={`workbench-sash workbench-panel-sash workbench-sash--${
            horizontal() ? "horizontal" : "vertical"
          }`}
          role="separator"
          aria-label={t("Resize Panel")}
          aria-orientation={horizontal() ? "horizontal" : "vertical"}
          aria-valuemin={Math.round(limits().minimum * 100)}
          aria-valuemax={Math.round(limits().maximum * 100)}
          aria-valuenow={Math.round(fraction() * 100)}
          tabIndex={0}
          onKeyDown={(event) => {
            if (event.key === "Escape" && drag) {
              event.preventDefault();
              event.stopPropagation();
              clearPanelDrag(true);
              return;
            }
            const forward = horizontal() ? "ArrowDown" : "ArrowRight";
            const backward = horizontal() ? "ArrowUp" : "ArrowLeft";
            const step = (event.shiftKey ? 0.01 : 0.05) * direction();
            let next: number;
            if (event.key === forward) next = fraction() + step;
            else if (event.key === backward) next = fraction() - step;
            else if (event.key === "Home") next = limits().minimum;
            else if (event.key === "End") next = limits().maximum;
            else return;
            event.preventDefault();
            resize(next);
          }}
          onPointerDown={(event) => {
            if (event.button !== 0 || available() <= 0 || drag || event.ctrlKey || event.metaKey || event.altKey) return;
            const box = panel.getBoundingClientRect();
            const sashEl = event.currentTarget;
            drag = {
              pointerId: event.pointerId,
              origin: horizontal() ? event.clientY : event.clientX,
              size: horizontal() ? box.height : box.width,
              initialFraction: fraction(),
              available: available(),
              position: position(),
              sash: sashEl,
            };
            const view = sashEl.ownerDocument.defaultView;
            const onBlur = () => clearPanelDrag(true);
            const onEsc = (keyEvent: KeyboardEvent) => {
              if (keyEvent.key !== "Escape" || !drag) return;
              keyEvent.preventDefault();
              keyEvent.stopPropagation();
              clearPanelDrag(true);
            };
            view?.addEventListener("blur", onBlur);
            view?.addEventListener("keydown", onEsc, true);
            dragCleanup = () => {
              view?.removeEventListener("blur", onBlur);
              view?.removeEventListener("keydown", onEsc, true);
            };
            sashEl.focus({ preventScroll: true });
            sashEl.setPointerCapture(event.pointerId);
            event.preventDefault();
          }}
          onPointerMove={(event) => {
            if (
              drag?.pointerId !== event.pointerId ||
              drag.position !== position()
            ) return;
            const pointer = horizontal() ? event.clientY : event.clientX;
            resize((drag.size + (pointer - drag.origin) * direction()) / drag.available);
          }}
          onPointerUp={(event) => {
            if (drag?.pointerId === event.pointerId) clearPanelDrag(false);
          }}
          onPointerCancel={(event) => {
            if (drag?.pointerId === event.pointerId) clearPanelDrag(true);
          }}
          onLostPointerCapture={() => clearPanelDrag(false)}
        />
      </Show>
    </section>
  );
}
