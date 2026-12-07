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

import {
  shouldHandlePlaybackTransportKey,
  shouldHandleTimelineDeleteKey,
} from "../../utils/keyboardEventUtils.ts";
import type {
  TimelineController,
  TimelineLaneSegment,
} from "./TimelineBar.tsx";

export interface TimelineKeyboardContext {
  readonly props: Pick<
    TimelineController,
    "visible" | "duration" | "deleteLaneSegment"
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

export function useTimelineKeyboard(ctx: TimelineKeyboardContext): void {
  createEffect(() => {
    if (!ctx.props.visible() || ctx.props.duration() <= 0) {
      return;
    }

    const handleKeyDown = (event: KeyboardEvent) => {
      const targetElement = event.target as HTMLElement | null;
      if (
        (event.key === "Delete" || event.key === "Backspace") &&
        ctx.props.deleteLaneSegment !== undefined &&
        ctx.selectedLaneSegment() !== null &&
        shouldHandleTimelineDeleteKey({
          activeElement: document.activeElement as HTMLElement | null,
          key: event.key,
          target: targetElement,
          timelineRoot: ctx.timelineRootElement(),
        })
      ) {
        event.preventDefault();
        ctx.props.deleteLaneSegment(ctx.selectedLaneSegment()!.segment);
        return;
      }

      if (
        !shouldHandlePlaybackTransportKey({
          activeElement: document.activeElement as HTMLElement | null,
          code: event.code,
          target: targetElement,
        })
      ) {
        return;
      }

      if (event.code === "Space") {
        event.preventDefault();
        if (ctx.displayPlaying()) {
          ctx.requestPlayback(false);
        } else {
          ctx.requestPlayback(true);
        }
        return;
      }

      const frameCount = event.shiftKey ? 10 : 1;
      event.preventDefault();
      if (event.code === "ArrowLeft") {
        ctx.stepByFrames(-1, frameCount);
      } else if (event.code === "ArrowRight") {
        ctx.stepByFrames(1, frameCount);
      }
    };

    globalThis.addEventListener("keydown", handleKeyDown);
    onCleanup(() => globalThis.removeEventListener("keydown", handleKeyDown));
  });
}
