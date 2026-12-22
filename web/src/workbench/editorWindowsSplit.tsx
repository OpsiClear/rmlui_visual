import { onCleanup } from "solid-js";
import { t } from "./locale.ts";
import type { SplitOrientation } from "./types.ts";

export function splitTracks(orientation: SplitOrientation, ratio: number) {
  const sash = "var(--workbench-border-width, var(--border-width))";
  // Snap one shared edge. Independent fractional tracks can put a canvas and
  // its navigator on opposite sides of a half-pixel after a split or restore.
  const tracks = globalThis.CSS?.supports("width", "round(nearest, 50%, 1px)")
    ? `round(nearest, (100% - ${sash}) * ${ratio}, 1px) ${sash} minmax(0, 1fr)`
    : `minmax(0, ${ratio}fr) ${sash} minmax(0, ${1 - ratio}fr)`;
  return { [orientation === "horizontal" ? "grid-template-columns" : "grid-template-rows"]: tracks };
}

export function EditorSash(props: {
  orientation: SplitOrientation;
  ratio: number;
  resize: (ratio: number) => void;
  label?: string;
}) {
  const horizontal = () => props.orientation === "horizontal";
  const resize = (value: number) => props.resize(Math.max(0.15, Math.min(0.85, value)));
  let drag: { pointerId: number; initial: number; sash: HTMLDivElement } | undefined;
  let dragCleanup: (() => void) | undefined;
  function endDrag(revert = false) {
    dragCleanup?.();
    dragCleanup = undefined;
    if (!drag) return;
    const { pointerId, initial, sash } = drag;
    drag = undefined;
    if (sash.hasPointerCapture?.(pointerId)) sash.releasePointerCapture(pointerId);
    if (revert) resize(initial);
  }
  onCleanup(() => endDrag(false));
  return (
    <div
      class={`workbench-sash workbench-sash--${horizontal() ? "vertical" : "horizontal"}`}
      role="separator"
      aria-label={props.label ?? t("Resize Editor Groups")}
      aria-orientation={horizontal() ? "vertical" : "horizontal"}
      aria-valuemin={15}
      aria-valuemax={85}
      aria-valuenow={Math.round(props.ratio * 100)}
      tabIndex={0}
      onDblClick={() => resize(0.5)}
      onKeyDown={(event) => {
        if (event.key === "Escape" && drag) {
          event.preventDefault();
          event.stopPropagation();
          endDrag(true);
          return;
        }
        const increase = horizontal() ? "ArrowRight" : "ArrowDown";
        const decrease = horizontal() ? "ArrowLeft" : "ArrowUp";
        if (event.key !== increase && event.key !== decrease) return;
        event.preventDefault();
        event.stopPropagation();
        const step = event.shiftKey ? 0.01 : 0.05;
        resize(props.ratio + (event.key === increase ? step : -step));
      }}
      onPointerDown={(event) => {
        if (event.button !== 0 || drag || event.ctrlKey || event.metaKey || event.altKey) return;
        const sashEl = event.currentTarget;
        drag = { pointerId: event.pointerId, initial: props.ratio, sash: sashEl };
        const view = sashEl.ownerDocument.defaultView;
        const onBlur = () => endDrag(true);
        const onEsc = (keyEvent: KeyboardEvent) => {
          if (keyEvent.key !== "Escape" || !drag) return;
          keyEvent.preventDefault();
          keyEvent.stopPropagation();
          endDrag(true);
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
        if (drag?.pointerId !== event.pointerId || !event.currentTarget.hasPointerCapture(event.pointerId)) return;
        const bounds = event.currentTarget.parentElement!.getBoundingClientRect();
        const fraction = horizontal() ? (event.clientX - bounds.left) / bounds.width
          : (event.clientY - bounds.top) / bounds.height;
        if (Number.isFinite(fraction)) resize(fraction);
      }}
      onPointerUp={(event) => {
        if (drag?.pointerId === event.pointerId) endDrag(false);
      }}
      onPointerCancel={(event) => {
        if (drag?.pointerId === event.pointerId) endDrag(true);
      }}
      onLostPointerCapture={() => endDrag(false)}
    />
  );
}
