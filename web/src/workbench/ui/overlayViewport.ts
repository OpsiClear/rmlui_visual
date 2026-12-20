import { onCleanup, onMount } from "solid-js";

export function observeViewport(view: Window, place: () => void) {
  const viewport = view.visualViewport;
  view.addEventListener("resize", place);
  viewport?.addEventListener("resize", place);
  viewport?.addEventListener("scroll", place);
  onCleanup(() => {
    view.removeEventListener("resize", place);
    viewport?.removeEventListener("resize", place);
    viewport?.removeEventListener("scroll", place);
  });
}

// A software keyboard or pinch zoom can move and shrink the visible part of a fixed overlay.
export function fitOverlay(element: HTMLElement, place?: () => void) {
  onMount(() => {
    const view = element.ownerDocument.defaultView!;
    const viewport = view.visualViewport;
    if (!viewport && !place) return;
    const fit = () => {
      if (viewport) {
        const style = element.style;
        const constrained = viewport.offsetTop || viewport.offsetLeft ||
          viewport.width !== view.innerWidth || viewport.height !== view.innerHeight;
        style.inset = constrained ? `${viewport.offsetTop}px auto auto ${viewport.offsetLeft}px` : "";
        style.width = constrained ? `${viewport.width}px` : "";
        style.height = constrained ? `${viewport.height}px` : "";
      }
      place?.();
    };
    observeViewport(view, fit);
    fit();
  });
}
