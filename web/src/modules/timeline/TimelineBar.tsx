/**
 * Shared timeline control surface for playback and server-driven timelines.
 *
 * The component is intentionally controlled: callers own the state, while the
 * bar handles presentation, keyboard shortcuts, and local slider smoothing.
 *
 * Composition root: this module wires the subcomponents inside
 * `modules/timeline/` using the {@link TimelineController} contract defined
 * in `../../session/timelineTypes.ts`:
 *
 * - {@link TimelinePlaybackBar} — transport buttons, value editor, fps/speed.
 * - {@link TimelineRulerHeader} — ruler, range bar, scrubber.
 * - {@link TimelineKeyframeOverlays} — keyframe markers (rendered inside the
 *   ruler).
 * - {@link TimelineLaneEditor} — per-binding lane editor with sections.
 * - {@link TimelineSegmentEditor} — inline summary for the selected segment.
 * - {@link useTimelineKeyboard} — global keyboard contract.
 *
 * The reactive state lives in {@link createTimelineBarSharedState} (sibling
 * module) and is exposed to subcomponents through {@link TimelineBarContext}.
 */

import { type Component, Show } from "solid-js";

import {
  COLORS,
  PLAYBACK,
  SIZES,
} from "../../workbench/ui/StyleConstants.ts";
import type {
  TimelineBindingOption,
  TimelineBindingRow,
  TimelineBindingRowSection,
  TimelineBindingSection,
  TimelineBindingSectionItem,
  TimelineCameraBundleOption,
  TimelineCameraOutputTrackCreateTarget,
  TimelineController,
  TimelineEditorMode,
  TimelineLaneCreateTarget,
  TimelineLaneSegment,
  TimelineLaneSegmentUpdate,
  TimelineSequenceTrackCreateTarget,
} from "../../session/timelineTypes.ts";

export type {
  TimelineBindingOption,
  TimelineBindingRow,
  TimelineBindingRowSection,
  TimelineBindingSection,
  TimelineBindingSectionItem,
  TimelineCameraBundleOption,
  TimelineCameraOutputTrackCreateTarget,
  TimelineController,
  TimelineEditorMode,
  TimelineLaneCreateTarget,
  TimelineLaneSegment,
  TimelineLaneSegmentUpdate,
  TimelineSequenceTrackCreateTarget,
};

import { createTimelineBarSharedState } from "./createTimelineBarSharedState.ts";
import {
  TimelineBarContext,
  useTimelineBarContext,
} from "./TimelineBarContext.ts";
import { TimelineLaneEditor } from "./TimelineLaneEditor.tsx";
import { TimelinePlaybackBar } from "./TimelinePlaybackBar.tsx";
import { TimelineRulerHeader } from "./TimelineRulerHeader.tsx";
import { useTimelineKeyboard } from "./TimelineKeyboard.ts";

export const TimelineBar: Component<TimelineController> = (props) => {
  const shared = createTimelineBarSharedState(props);

  return (
    <TimelineBarContext.Provider value={shared}>
      <TimelineBarRoot />
    </TimelineBarContext.Provider>
  );
};

const TimelineBarRoot: Component = () => {
  const ctx = useTimelineBarContext();
  let timelineRootElement: HTMLDivElement | undefined;

  useTimelineKeyboard({
    props: ctx.props,
    timelineRootElement: () => timelineRootElement,
    selectedLaneSegment: ctx.selectedLaneSegment,
    displayPlaying: ctx.displayPlaying,
    requestPlayback: ctx.requestPlayback,
    stepByFrames: ctx.stepByFrames,
  });

  return (
    <Show when={ctx.props.visible() && ctx.props.duration() > 0}>
      <div
        ref={timelineRootElement}
        class="viser-timeline-root"
        onClick={(event) => event.stopPropagation()}
        onPointerDown={(event) => event.stopPropagation()}
        style={{
          position: "absolute",
          left: "0",
          right: "0",
          bottom: "0",
          "z-index": "180",
          display: "grid",
          gap: "0",
          "max-height": "var(--viser-timeline-safe-area, min(48vh, 16rem))",
          overflow: "auto",
          "background-color":
            "var(--vscode-editorWidget-background, var(--vscode-sideBar-background))",
          "border-top":
            "1px solid var(--vscode-editorWidget-border, rgba(255,255,255,0.1))",
          "box-shadow": "none",
          "backdrop-filter": "none",
          "pointer-events": "auto",
        }}
      >
        <div
          class="viser-timeline-content"
          style={{
            display: "grid",
            gap: SIZES.spacingXs,
            padding:
              `var(--viser-spacing-xs, 4px) var(--viser-spacing-sm, 8px)`,
          }}
        >
          <TimelinePlaybackBar />
          <TimelineRulerHeader
            setRangeRulerElement={ctx.setRangeRulerElement}
          />
          <TimelineLaneEditor />
        </div>
      </div>

      <style>{TIMELINE_BAR_STYLES}</style>
    </Show>
  );
};

const TIMELINE_BAR_STYLES = `
  .viser-timeline-scrubber:focus-visible {
    outline: 2px solid var(--vscode-focusBorder, ${COLORS.primary});
    outline-offset: 4px;
  }

  .viser-timeline-marker:focus-visible {
    outline: 2px solid var(--vscode-focusBorder, ${COLORS.primary});
    outline-offset: 4px;
  }

  [data-timeline-segment="true"]:focus-visible,
  [data-timeline-range-handle]:focus-visible {
    outline: 2px solid var(--vscode-focusBorder, ${COLORS.primary}) !important;
    outline-offset: 3px;
  }

  .viser-timeline-main-row {
    grid-template-columns: auto auto minmax(0, 1fr) auto;
  }

  .viser-timeline-main-row[data-camera-mode="true"] {
    grid-template-columns: auto auto minmax(0, 1fr);
  }

  @media (max-width: 768px) {
    .viser-timeline-root {
      max-height: min(52vh, var(--viser-timeline-safe-area, 18rem));
    }

    .viser-timeline-content {
      min-width: 0;
    }

    .viser-timeline-main-row,
    .viser-timeline-main-row[data-camera-mode="true"] {
      grid-template-columns: minmax(0, 1fr);
      align-items: stretch;
    }

    .viser-timeline-fields {
      justify-content: flex-start !important;
      overflow-x: auto !important;
      padding-bottom: 2px;
    }

    .viser-timeline-ruler-label:nth-of-type(even) {
      display: none;
    }
  }

  @media (max-width: 420px) {
    .viser-timeline-ruler-label:nth-of-type(4n + 3) {
      display: none;
    }
  }

  .viser-timeline-scrubber::-webkit-slider-thumb {
    -webkit-appearance: none;
    appearance: none;
    width: calc(${PLAYBACK.thumbSize} + 2px);
    height: calc(${PLAYBACK.thumbSize} + 2px);
    border-radius: 50%;
    background: ${COLORS.primary};
    cursor: pointer;
    border: 2px solid var(--vscode-editor-background);
    box-shadow: 0 2px 10px rgba(0, 0, 0, 0.3);
  }

  .viser-timeline-scrubber::-moz-range-thumb {
    width: calc(${PLAYBACK.thumbSize} + 2px);
    height: calc(${PLAYBACK.thumbSize} + 2px);
    border-radius: 50%;
    background: ${COLORS.primary};
    cursor: pointer;
    border: 2px solid var(--vscode-editor-background);
    box-shadow: 0 2px 10px rgba(0, 0, 0, 0.3);
  }
`;
