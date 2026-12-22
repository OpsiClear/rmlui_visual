import {
  type Component,
  createEffect,
  createRenderEffect,
  createRoot,
  createSelector,
  createSignal,
  createUniqueId,
  type JSX,
  onCleanup,
  onMount,
  Show,
  splitProps,
} from "solid-js";
import { Portal, render } from "solid-js/web";
import { card_max_width, text_line } from "../../theme/generated/designScale.ts";
import { t } from "../locale.ts";
import { observeViewport } from "./overlayViewport.ts";

interface HoverSource {
  wrapper: Element;
  anchor: Element;
  text: string | undefined;
  popupOnly: boolean;
}

const [active, setActive] = createSignal<HoverSource>();
const isActive = createRoot(() => createSelector(active));

export function useHoverText(channel?: "status") {
  return () => {
    const source = active();
    return channel === "status" && source?.popupOnly ? null : source?.text ?? null;
  };
}

export function dismissHover(target: Element) {
  const source = active();
  if (source && (source.wrapper.contains(target) || target.contains(source.wrapper))) setActive(undefined);
}

export interface HoverContent {
  anchor: Element;
  text: string;
}

/** Include native title hints on controls which don't need a custom popup. */
export function currentHover(focus: Element | null): HoverContent | undefined {
  const source = active();
  const anchor = source?.anchor;
  if (anchor && source?.text && (!focus || focus.ownerDocument === anchor.ownerDocument)) {
    return { anchor, text: source.text };
  }
  if (!focus) return;
  const text = focus.closest<HTMLElement>("[data-workbench-hover]")?.dataset.workbenchHover ||
    focus.getAttribute("title") || focus.getAttribute("aria-description") ||
    focus.getAttribute("aria-label");
  if (text) return { anchor: focus, text };
}

/** Keep the measured popup on screen, including after text, density or zoom changes. */
export function anchorHover(anchor: Element, popup: HTMLElement, bounds?: () => DOMRectReadOnly) {
  const doc = popup.ownerDocument;
  const view = doc.defaultView!;
  const viewport = view.visualViewport;
  const style = popup.style;
  const rail = anchor.closest(".workbench-activity-bar");
  const activity = rail !== null && popup.classList.contains("workbench-hover-popup");
  const dock = activity ? rail.closest(".app-workspace-area")?.querySelector(":scope > .app-left-panel-area") : null;
  function place() {
    if (!popup.isConnected || anchor.ownerDocument !== doc) return;
    const x = viewport?.offsetLeft ?? 0;
    const y = viewport?.offsetTop ?? 0;
    const right = x + (viewport?.width ?? view.innerWidth);
    const bottom = y + (viewport?.height ?? view.innerHeight);
    const rect = bounds ? bounds() : anchor.getBoundingClientRect();
    // Leave the next rail destination clickable when the hover accepts pointer input.
    const leftRoom = rect.left - x, rightRoom = right - rect.right;
    const above = rect.top - y, below = bottom - rect.bottom;
    const toRight = rightRoom >= leftRoom;
    const horizontalRoom = Math.max(leftRoom, rightRoom);
    const verticalRoom = Math.max(above, below);
    const side = bounds
      ? verticalRoom < 5 * text_line && horizontalRoom >= Math.min(card_max_width, (right - x) / 2)
      : rail && !rail.classList.contains("workbench-activity-bar--horizontal");
    // Transparent padding bridges the gap so the pointer can enter and read the hint.
    if (activity) {
      const edge = side ? (toRight ? "left" : "right") : below >= above ? "top" : "bottom";
      if (popup.dataset.activityEdge !== edge) popup.dataset.activityEdge = edge;
    }
    // Wrap long rail descriptions inside the open primary dock. Focus can move
    // through destinations without covering the adjacent editor's controls.
    const dockWidth = side && dock ? dock.getBoundingClientRect().width : 0;
    const room = side ? Math.min(horizontalRoom, dockWidth || horizontalRoom) : right - x;
    style.setProperty("--hover-width", `${Math.max(0, room)}px`);
    style.setProperty("--hover-height", `${Math.max(0, side ? bottom - y : verticalRoom)}px`);
    const { width, height } = popup.getBoundingClientRect();
    const left = side
      ? (toRight ? rect.right : rect.left - width)
      : activity ? rect.left : rect.left + (rect.width - width) / 2;
    // Use a steady reading position in the header band while arrowing through
    // destinations. Following each icon would cover the sidebar's filter.
    const keyboardRail = side && activity && anchor.closest(".workbench-activity-views") && anchor.matches(
      ':focus-visible:not([data-workbench-focus="pointer"]), [data-workbench-focus="keyboard"]',
    ) ? rail : null;
    const top = keyboardRail ? keyboardRail.getBoundingClientRect().top
      : side ? rect.top + (rect.height - height) / 2
      : below >= above || (!activity && below >= height) ? rect.bottom : rect.top - height;
    style.setProperty("--hover-left", `${Math.max(x, Math.min(left, right - width))}px`);
    style.setProperty("--hover-top", `${Math.max(y, Math.min(top, bottom - height))}px`);
  }
  const observer = new view.ResizeObserver(place);
  observer.observe(anchor);
  observer.observe(popup);
  if (dock) observer.observe(dock);
  observeViewport(view, place);
  doc.addEventListener("scroll", place, true);
  place();
  onCleanup(() => {
    observer.disconnect();
    doc.removeEventListener("scroll", place, true);
    for (const name of ["left", "top", "width", "height"]) style.removeProperty(`--hover-${name}`);
    delete popup.dataset.activityEdge;
  });
}

/** An item painted within a larger surface can supply its own live anchor rectangle. */
export function HoverPopup(props: {
  anchor: Element;
  text: string;
  hide: () => void;
  leave: (event: MouseEvent) => void;
  bounds?: () => DOMRectReadOnly;
  class?: string;
  children?: JSX.Element;
}) {
  const id = createUniqueId();
  let popup!: HTMLDivElement;
  onMount(() => {
    const anchor = props.anchor;
    if (props.bounds) {
      // A painted item has no DOM trigger of its own. Join the same hover and
      // accessible-view channel as native DOM controls for its visible lifetime.
      const source = { wrapper: anchor, anchor, text: props.text, popupOnly: true };
      setActive(source);
      createEffect(() => {
        if (!isActive(source)) props.hide();
      });
      onCleanup(() => {
        if (active() === source) setActive(undefined);
      });
    }
    anchorHover(anchor, popup, props.bounds);
    const doc = anchor.ownerDocument;
    const view = doc.defaultView!;
    const dismiss = (event: KeyboardEvent) => {
      if (event.isComposing || event.defaultPrevented) return;
      if (props.bounds && event.target === anchor && (event.key === "PageDown" || event.key === "PageUp") &&
        !event.altKey && !event.ctrlKey && !event.metaKey && !event.shiftKey) {
        const content = popup.firstElementChild!;
        const height = content.clientHeight;
        if (content.scrollHeight <= height) return;
        content.scrollTop += (event.key === "PageDown" ? 1 : -1) * Math.max(text_line, height - text_line);
      } else if (event.key === "Escape") props.hide();
      else return;
      event.preventDefault();
      event.stopPropagation();
    };
    const outside = (event: Event) => {
      const target = event.target as Node;
      if (!anchor.contains(target) && !popup.contains(target)) props.hide();
    };
    // A pointer hover need not own keyboard focus. Escape dismisses only the top layer.
    view.addEventListener("keydown", dismiss, true);
    view.addEventListener("resize", props.hide);
    view.addEventListener("blur", props.hide);
    view.addEventListener("pagehide", props.hide);
    doc.addEventListener("focusin", outside);
    doc.addEventListener("pointerdown", outside, true);
    const previous = anchor.getAttribute("aria-describedby");
    anchor.setAttribute("aria-describedby", previous ? `${previous} ${id}` : id);
    onCleanup(() => {
      view.removeEventListener("keydown", dismiss, true);
      view.removeEventListener("resize", props.hide);
      view.removeEventListener("blur", props.hide);
      view.removeEventListener("pagehide", props.hide);
      doc.removeEventListener("focusin", outside);
      doc.removeEventListener("pointerdown", outside, true);
      const current = anchor.getAttribute("aria-describedby")?.split(/\s+/);
      if (!current?.includes(id)) return;
      const ids = current.filter((token) => token !== id);
      if (ids.length) anchor.setAttribute("aria-describedby", ids.join(" "));
      else anchor.removeAttribute("aria-describedby");
    });
  });
  return (
    <div ref={popup} class="workbench-hover-popup" on:mouseout={props.leave}>
      <div id={id} class={props.class ? `workbench-tooltip ${props.class}` : "workbench-tooltip"} role="tooltip" tabIndex={-1}>
        {props.children ?? props.text}
      </div>
    </div>
  );
}

const overlay = '[role="dialog"], [role="alertdialog"], [role="menu"]';

/** Some hosts park their inactive dialogs in hidden DOM instead of unmounting. */
export function hoverBlocked(anchor: Element) {
  for (const layer of anchor.ownerDocument.querySelectorAll(overlay)) {
    if (!layer.contains(anchor) && !layer.closest("[hidden], [data-closed]") &&
      layer.checkVisibility?.({ visibilityProperty: true }) !== false) return true;
  }
  return false;
}

function hoverTrigger(source: HoverSource) {
  const hide = () => {
    if (active() === source) setActive(undefined);
  };
  // Closing an overlay can both restore focus and uncover a stationary pointer.
  // Neither indicates a fresh request for help over the underlying controls.
  let activated = false;
  const suspend = () => {
    activated = true;
    hide();
  };
  const show = (event: MouseEvent | FocusEvent) => {
    // display:contents has no own box. Only the innermost trigger owns the hint.
    const target = event.target as Element;
    const ref = source.wrapper;
    if (!source.text || target.closest("[data-workbench-hover]") !== ref) return;
    if (hoverBlocked(ref)) return;
    const from = event.relatedTarget as Element | null;
    if (event.type === "focusin") {
      if (from?.closest?.(overlay) || (activated && !from) || !target.matches(":focus-visible")) return;
    } else if (event.type === "mouseover" && (activated || from?.closest?.("[data-workbench-hover]") === ref)) {
      return;
    }
    activated = false;
    setActive(source);
  };
  const leave = (event: MouseEvent | FocusEvent) => {
    const to = event.relatedTarget as Element | null;
    if (to?.nodeType && (source.wrapper.contains(to) || to.closest?.(".workbench-hover-popup"))) return;
    if (event.type === "focusout" && to?.closest?.(overlay)) return suspend();
    if (event.type === "mouseout" && source.anchor.matches(":focus-visible")) return;
    hide();
  };
  const move = (event: MouseEvent) => {
    if (activated && !event.buttons && (event.movementX || event.movementY)) show(event);
  };
  const key = (event: KeyboardEvent) => {
    if (event.key === "Escape" && !event.isComposing) hide();
  };
  onCleanup(hide);
  const popup = () => (
    <Show when={isActive(source) && source.text}>
      {(text) => (
        <Portal mount={source.wrapper.ownerDocument.body}>
          <HoverPopup anchor={source.anchor} text={text()} hide={hide} leave={leave} />
        </Portal>
      )}
    </Show>
  );
  return { show, move, leave, suspend, key, popup };
}

const HoverTooltip: Component<{
  text: string | null | undefined;
  disabled?: boolean;
  /** "only" keeps the floating and accessible hint without a second copy in the status bar. */
  popup?: boolean | "only";
  children: JSX.Element;
}> = (props) => {
  let ref!: HTMLSpanElement;
  const source: HoverSource = {
    get wrapper() { return ref; },
    get anchor() { return ref.firstElementChild!; },
    get popupOnly() { return props.popup === "only"; },
    get text() { return props.disabled ? undefined : props.text || undefined; },
  };
  const trigger = hoverTrigger(source);
  return (
    <span
      ref={ref}
      data-workbench-hover={source.text}
      on:mouseover={trigger.show}
      on:mousemove={trigger.move}
      on:mouseout={trigger.leave}
      on:pointerdown={trigger.suspend}
      on:click={trigger.suspend}
      on:contextmenu={trigger.suspend}
      on:focusin={trigger.show}
      on:focusout={trigger.leave}
      on:keydown={trigger.key}
      style={{ display: "contents" }}
    >
      {props.children}
      <Show when={props.popup}>{trigger.popup()}</Show>
    </span>
  );
};

/** English text, translated when shown. */
export interface ToolHelp {
  label: string;
  description?: string;
  shortcut?: string;
}

export function toolHint(label: string, shortcut?: string, description?: string) {
  const heading = shortcut ? `${label} (${shortcut})` : label;
  return description && description !== label ? `${heading}\n${description}` : heading;
}

function toolPopup(target: HTMLElement, text: () => string) {
  const trigger = hoverTrigger({ wrapper: target, anchor: target, get text() { return text(); }, popupOnly: true });
  const view = target.ownerDocument.defaultView ?? window;
  const events = new view.AbortController();
  const options = { signal: events.signal };
  target.addEventListener("mouseover", trigger.show, options);
  target.addEventListener("mousemove", trigger.move, options);
  target.addEventListener("mouseout", trigger.leave, options);
  target.addEventListener("pointerdown", trigger.suspend, options);
  target.addEventListener("click", trigger.suspend, options);
  target.addEventListener("contextmenu", trigger.suspend, options);
  target.addEventListener("focusin", trigger.show, options);
  target.addEventListener("focusout", trigger.leave, options);
  target.addEventListener("keydown", trigger.key, options);
  onCleanup(() => events.abort());
  return trigger.popup();
}

/** Keep buttons direct children of measured toolbars, tab strips and dock headers. */
export function ToolButton(props: JSX.ButtonHTMLAttributes<HTMLButtonElement> & {
  "aria-label": string;
  hint?: string;
}) {
  const [local, attributes] = splitProps(props, ["hint"]);
  const text = () => local.hint || attributes["aria-label"];
  const button = <button type="button" {...attributes} data-workbench-hover={text()} /> as HTMLButtonElement;
  return <>{button}{toolPopup(button, text)}</>;
}

/** Give a host-owned icon control the workbench hover and keyboard treatment.
 * The returned disposer restores the original attributes without moving the control. */
export function attachToolHelp(target: HTMLElement, { label, description, shortcut }: ToolHelp) {
  const doc = target.ownerDocument;
  const text = () => toolHint(t(label), shortcut, description && t(description));
  return render(() => {
    const previous = new Map<string, string | null>();
    createRenderEffect(() => {
      for (const [key, value] of Object.entries({
        "aria-label": t(label),
        "aria-description": description && t(description),
        "aria-keyshortcuts": shortcut?.replace("Ctrl+", "Control+"),
        "data-workbench-hover": text(),
        title: null,
      })) {
        if (value === undefined) continue;
        if (!previous.has(key)) previous.set(key, target.getAttribute(key));
        if (value === null) target.removeAttribute(key);
        else target.setAttribute(key, value);
      }
    });
    onCleanup(() => {
      for (const [key, value] of previous) {
        if (value === null) target.removeAttribute(key);
        else target.setAttribute(key, value);
      }
    });
    return toolPopup(target, text);
  }, doc.createDocumentFragment());
}

export default HoverTooltip;
