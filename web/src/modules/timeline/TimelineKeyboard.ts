/**
 * Keyboard contract for the timeline bar.
 *
 * Hosted as a separate module so the `helpDialog.ts` keyboard reference and
 * any future extraction can read the shortcut list without depending on the
 * Solid JSX in {@link TimelineBar.tsx}.
 *
 * Implements the following shortcuts when {@link TimelineKeyboardContext.visible}
 * is true and a non-zero duration is configured:
 * - `Space` toggles play / pause.
 * - `ArrowLeft` / `ArrowRight` step one frame; with `Shift` step ten frames.
 * - `Delete` / `Backspace` (with a selected lane segment) deletes that segment
 *   when the focused element is inside the timeline root.
 */

import { type Accessor, createEffect, onCleanup } from "solid-js";
import type { WorkbenchStore } from "../../workbench/workbenchStore.ts";

import {
  isPlainKeyboardShortcut,
  shouldHandlePlaybackTransportKey,
  shouldHandleTimelineDeleteKey,
} from "../../utils/keyboardEventUtils.ts";
import type {
  TimelineController,
  TimelineLaneSegment,
} from "../../session/timelineTypes.ts";

export interface TimelineKeyboardContext {
  readonly workbenchStore?: WorkbenchStore;
  readonly props: Pick<
    TimelineController,
    "visible" | "duration" | "canPlay" | "deleteLaneSegment"
  >;
  readonly timelineRootElement: () => HTMLDivElement | undefined;
  readonly selectedLaneSegment: Accessor<
    {
      rowId: string;
      rowLabel: string;
      segment: TimelineLaneSegment;
    } | null
  >;
  readonly displayPlaying: Accessor<boolean>;
  readonly requestPlayback: (playing: boolean) => void;
  readonly stepByFrames: (direction: -1 | 1, frameCount: number) => void;
}

export function useTimelineKeyboard(
  ctx: TimelineKeyboardContext,
  ownerDocument: Accessor<Document>,
): void {
  createEffect(() => {
    const unbind = bindTimelineKeyboard(ctx, ownerDocument());
    if (unbind) onCleanup(unbind);
  });
}

export function bindTimelineKeyboard(ctx: TimelineKeyboardContext, doc: Document) {
  if (!ctx.props.visible() || ctx.props.duration() <= 0) return;

  const handleKeyDown = (event: KeyboardEvent) => {
    const arrow = event.code === "ArrowLeft" || event.code === "ArrowRight";
    const deleting = event.key === "Delete" || event.key === "Backspace";
    if (!arrow && !deleting && event.code !== "Space") return;
    if (!isPlainKeyboardShortcut(event, arrow)) return;

    // Parked tabs keep their live sequence and listeners, but not the transport keys.
    const timelineRoot = ctx.timelineRootElement();
    if (timelineRoot?.closest("[hidden], [inert]")) return;
    const target = event.target as HTMLElement | null;
    const activeElement = doc.activeElement;
    if (deleting) {
      if (
        !ctx.props.deleteLaneSegment ||
        !shouldHandleTimelineDeleteKey({
          activeElement,
          key: event.key,
          target,
          timelineRoot,
        })
      ) return;
      const selected = ctx.selectedLaneSegment();
      if (!selected) return;
      event.preventDefault();
      event.stopPropagation();
      ctx.props.deleteLaneSegment(selected.segment);
      return;
    }

    if (
      !shouldHandlePlaybackTransportKey({
        activeElement,
        code: event.code,
        target,
      })
    ) return;
    if (event.code === "Space" && !ctx.displayPlaying() && ctx.props.canPlay?.() === false) return;
    const store = ctx.workbenchStore;
    if (store) {
      if (store.quickPick() || store.dialog()?.open) return;
      const id = event.code === "Space"
        ? "timeline.play_pause"
        : event.code === "ArrowLeft" ? "timeline.previous_frame" : "timeline.next_frame";
      const action = store.describeAction(id);
      // Shift steps ten frames only while the underlying transport key is assigned.
      if (
        action?.status.enabled === false ||
        !store.preferences.matches(id, {
          key: event.code, ctrlKey: false, metaKey: false, altKey: false, shiftKey: false,
        }, action?.definition.shortcut || event.code)
      ) return;
    }
    event.preventDefault();
    event.stopPropagation();
    if (event.code === "Space") {
      if (!event.repeat) ctx.requestPlayback(!ctx.displayPlaying());
    } else {
      ctx.stepByFrames(
        event.code === "ArrowLeft" ? -1 : 1,
        event.shiftKey ? 10 : 1,
      );
    }
  };

  doc.addEventListener("keydown", handleKeyDown);
  return () => doc.removeEventListener("keydown", handleKeyDown);
}
