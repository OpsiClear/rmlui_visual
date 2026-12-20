import {
  type Component,
  createRoot,
  createSelector,
  createSignal,
  createUniqueId,
  type JSX,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { Portal } from "solid-js/web";
import { observeViewport } from "./overlayViewport.ts";

interface HoverSource {
  wrapper: HTMLSpanElement;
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
  if (active()?.wrapper.contains(target)) setActive(undefined);
}

export interface HoverContent {
  anchor: Element;
  text: string;
}

/** Include native title hints on controls which don't need a custom popup. */
export function currentHover(focus: Element | null): HoverContent | undefined {
  const source = active();
  const anchor = source?.wrapper.firstElementChild;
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
export function anchorHover(anchor: Element, popup: HTMLElement) {
  const doc = popup.ownerDocument;
  const view = doc.defaultView!;
  const viewport = view.visualViewport;
  const style = popup.style;
  function place() {
    if (!popup.isConnected || anchor.ownerDocument !== doc) return;
    const x = viewport?.offsetLeft ?? 0;
    const y = viewport?.offsetTop ?? 0;
    const right = x + (viewport?.width ?? view.innerWidth);
    const bottom = y + (viewport?.height ?? view.innerHeight);
    const rect = anchor.getBoundingClientRect();
    // Leave the next rail destination clickable when the hover accepts pointer input.
    const rail = anchor.closest(".workbench-activity-bar");
    const side = rail && !rail.classList.contains("workbench-activity-bar--horizontal");
    const toRight = right - rect.right >= rect.left - x;
    const above = rect.top - y, below = bottom - rect.bottom;
    const activity = rail && popup.classList.contains("workbench-hover-popup");
    // Transparent padding bridges the gap so the pointer can enter and read the hint.
    if (activity) {
      const edge = side ? (toRight ? "left" : "right") : below >= above ? "top" : "bottom";
      if (popup.dataset.activityEdge !== edge) popup.dataset.activityEdge = edge;
    }
    const room = side ? Math.max(right - rect.right, rect.left - x) : right - x;
    style.setProperty("--hover-width", `${Math.max(0, room)}px`);
    style.setProperty("--hover-height", `${Math.max(0, side ? bottom - y : Math.max(above, below))}px`);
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

function Popup(props: {
  anchor: Element;
  text: string;
  hide: () => void;
  leave: (event: MouseEvent) => void;
}) {
  const id = createUniqueId();
  let popup!: HTMLDivElement;
  onMount(() => {
    const anchor = props.anchor;
    anchorHover(anchor, popup);
    const doc = anchor.ownerDocument;
    const view = doc.defaultView!;
    const dismiss = (event: KeyboardEvent) => {
      if (event.key !== "Escape" || event.isComposing || event.defaultPrevented) return;
      event.preventDefault();
      event.stopPropagation();
      props.hide();
    };
    const outside = (event: Event) => {
      const target = event.target as Node;
      if (!anchor.contains(target) && !popup.contains(target)) props.hide();
    };
    // A pointer hover need not own keyboard focus. Escape dismisses only the top layer.
    view.addEventListener("keydown", dismiss, true);
    view.addEventListener("blur", props.hide);
    view.addEventListener("pagehide", props.hide);
    doc.addEventListener("focusin", outside);
    doc.addEventListener("pointerdown", outside, true);
    const previous = anchor.getAttribute("aria-describedby");
    anchor.setAttribute("aria-describedby", previous ? `${previous} ${id}` : id);
    onCleanup(() => {
      view.removeEventListener("keydown", dismiss, true);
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
      <div id={id} class="workbench-tooltip" role="tooltip" tabIndex={-1}>
        {props.text}
      </div>
    </div>
  );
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
    get popupOnly() { return props.popup === "only"; },
    get text() { return props.disabled ? undefined : props.text || undefined; },
  };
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
  const overlay = '[role="dialog"], [role="alertdialog"], [role="menu"]';
  const show = (event: MouseEvent | FocusEvent) => {
    // display:contents has no own box. Only the innermost trigger owns the hint.
    const target = event.target as Element;
    if (!source.text || target.closest("[data-workbench-hover]") !== ref) return;
    const openOverlay = ref.ownerDocument.querySelector(overlay);
    if (openOverlay && !openOverlay.contains(ref)) return;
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
    if (to?.nodeType && (ref.contains(to) || to.closest?.(".workbench-hover-popup"))) return;
    if (event.type === "focusout" && to?.closest?.(overlay)) return suspend();
    if (event.type === "mouseout" && ref.querySelector(":focus-visible")) return;
    hide();
  };
  onCleanup(hide);

  return (
    <span
      ref={ref}
      data-workbench-hover={source.text}
      on:mouseover={show}
      on:mousemove={(event) => {
        if (activated && !event.buttons && (event.movementX || event.movementY)) show(event);
      }}
      on:mouseout={leave}
      on:pointerdown={suspend}
      on:click={suspend}
      on:contextmenu={suspend}
      on:focusin={show}
      on:focusout={leave}
      on:keydown={(event) => {
        if (event.key === "Escape" && !event.isComposing) hide();
      }}
      style={{ display: "contents" }}
    >
      {props.children}
      <Show when={isActive(source) && props.popup && source.text}>
        {(text) => (
          <Portal mount={ref.ownerDocument.body}>
            <Popup anchor={ref.firstElementChild!} text={text()} hide={hide} leave={leave} />
          </Portal>
        )}
      </Show>
    </span>
  );
};

export default HoverTooltip;
