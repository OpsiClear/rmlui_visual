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
 * - {@link AnimationEditor} — sequence, tracks and selected keys for animation controllers.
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

import { type Component, Show, useContext } from "solid-js";
import { ViewerContext } from "../../session/ViewerContext.tsx";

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

import { AnimationEditor } from "./AnimationEditor.tsx";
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
    workbenchStore: useContext(ViewerContext)?.workbenchStore,
    props: ctx.props,
    timelineRootElement: () => timelineRootElement,
    selectedLaneSegment: ctx.selectedLaneSegment,
    displayPlaying: ctx.displayPlaying,
    requestPlayback: ctx.requestPlayback,
    stepByFrames: ctx.stepByFrames,
  }, ctx.ownerDocument);

  return (
    <Show when={ctx.props.visible() && ctx.props.duration() > 0}>
      <div
        ref={(element) => {
          timelineRootElement = element;
          ctx.attachSurface(element);
        }}
        class="rvis-timeline-root"
        onClick={(event) => event.stopPropagation()}
        onPointerDown={(event) => event.stopPropagation()}
        style={{
          "--timeline-playhead": `${ctx.progressPercent()}%`,
          "--timeline-interval": ctx.props.animation ? undefined : `${ctx.rulerLabels()[1]?.percent ?? 100}%`,
        }}
      >
        <Show
          when={ctx.props.animation}
          keyed
          fallback={
            <div
              class="rvis-timeline-content"
              data-tracks={(!ctx.cameraEditorMode() && ctx.hasBindingRowSections()) ||
                undefined}
            >
              <TimelinePlaybackBar />
              <TimelineRulerHeader setRangeRulerElement={ctx.setRangeRulerElement} />
              <TimelineLaneEditor />
            </div>
          }
        >
          {(animation) => <AnimationEditor animation={animation} />}
        </Show>
      </div>

      <style>{TIMELINE_BAR_STYLES}</style>
    </Show>
  );
};

const TIMELINE_BAR_STYLES = `
  .workbench-timeline-panel {
    container: timeline-panel / size;
    flex: 1 1 auto;
    width: 100%;
    height: 100%;
    min-width: 0;
    min-height: 0;
    overflow: hidden;
  }

  .rvis-timeline-root {
    --timeline-border: var(--vscode-editorWidget-border, var(--vscode-panel-border));
    --timeline-tick: color-mix(in srgb, var(--vscode-foreground) 12%, transparent);
    --timeline-key: var(--vscode-charts-yellow, var(--vscode-foreground));
    --timeline-cursor: var(--vscode-focusBorder);
    position: absolute;
    inset: auto 0 0;
    z-index: 180;
    max-height: min(100%, var(--rvis-timeline-safe-area, min(48vh, 16rem)));
    overflow: auto;
    container: timeline / inline-size;
    pointer-events: auto;
    background: var(--vscode-panel-background);
    color: var(--vscode-foreground);
    border-top: var(--border-width) solid var(--timeline-border);
    font-size: var(--font-body);
    line-height: var(--line-body);
    font-variant-numeric: tabular-nums;
  }

  .workbench-timeline-panel .rvis-timeline-root {
    position: static;
    z-index: auto;
    height: 100%;
    max-height: none;
    border: none;
  }

  .vscode-menu-content.rvis-timeline-menu {
    min-width: min(var(--size-menu-min), 100vw);
    max-width: calc(100vw - var(--space-5));
    max-height: min(45vh, var(--size-popup-max));
    overflow-y: auto;
  }

  .rvis-timeline-root .rvis-toolbar-button {
    flex: none;
    width: var(--size-control);
    height: var(--size-control);
    padding: 0;
    color: var(--vscode-icon-foreground);
    border: var(--border-width) solid transparent;
    border-radius: var(--radius-hover);
  }

  .rvis-timeline-root button:is(:hover, [data-active]):not(:disabled) {
    border-color: var(--vscode-contrastActiveBorder, transparent);
  }

  :root:is(.contrast, .hc-black, .hc-light) .rvis-timeline-root {
    --timeline-border: var(--vscode-contrastBorder);
  }

  .rvis-timeline-root :is(button, input, [tabindex]):where(
    :focus-visible, [data-workbench-focus="keyboard"]
  ):not([data-workbench-focus="pointer"]) {
    outline: var(--border-width) solid var(--vscode-focusBorder);
    outline-offset: calc(-1 * var(--border-width));
  }

  .rvis-timeline-root .rvis-toolbar-button:disabled {
    opacity: var(--opacity-disabled);
  }

  .rvis-timeline-root .rvis-timeline-picker {
    width: auto;
    min-width: 0;
    max-width: min(100%, var(--size-menu-min));
    padding: 0 var(--space-2);
    gap: var(--space-2);
    border-color: var(--vscode-dropdown-border, var(--timeline-border));
    border-radius: var(--radius-s);
    background: var(--vscode-dropdown-background);
    color: var(--vscode-dropdown-foreground);
  }

  .rvis-timeline-picker > span:first-child,
  .rvis-timeline-label {
    min-width: 0;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }

  .rvis-timeline-picker .workbench-icon {
    flex: none;
  }

  .rvis-timeline-root .rvis-timeline-target {
    flex: 1 1 var(--size-menu-min);
    max-width: calc(2 * var(--size-editor-tab));
    justify-content: space-between;
  }

  .rvis-timeline-main-row,
  .rvis-timeline-editing,
  .rvis-timeline-fields,
  .rvis-timeline-actions,
  .rvis-timeline-values,
  .rvis-timeline-ranges,
  .rvis-timeline-summary {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    min-width: 0;
    gap: var(--space-2) var(--space-3);
  }

  .rvis-timeline-main-row,
  .rvis-timeline-ranges {
    min-height: var(--size-header);
    padding: var(--space-icon) var(--space-3);
    border-bottom: var(--border-width) solid var(--timeline-border);
  }

  .rvis-timeline-actions {
    gap: 0;
  }

  .rvis-timeline-editing {
    flex: 1 1 max-content;
  }

  .rvis-timeline-fields,
  .rvis-timeline-values,
  .rvis-timeline-ranges,
  .rvis-timeline-summary,
  .rvis-timeline-hint {
    color: var(--vscode-descriptionForeground);
  }

  .rvis-timeline-hint,
  .rvis-timeline-summary {
    font-size: var(--font-small);
    overflow-wrap: anywhere;
  }

  .rvis-timeline-field {
    display: inline-flex;
    align-items: center;
    gap: var(--space-2);
    min-width: 0;
    white-space: nowrap;
  }

  .rvis-timeline-root .wb-timeline-input {
    min-width: 0;
    width: calc(6ch + var(--space-4));
    height: var(--size-control);
    border: var(--border-width) solid var(--vscode-input-border, transparent);
    border-radius: var(--radius-s);
    padding: 0 var(--space-2);
    font: inherit;
    font-variant-numeric: tabular-nums;
    text-align: right;
    color: var(--vscode-input-foreground);
    background: var(--vscode-input-background);
  }

  .rvis-timeline-root .wb-timeline-input:focus {
    outline: none;
    border-color: var(--vscode-focusBorder);
  }

  .rvis-timeline-root .wb-timeline-input[aria-invalid="true"] {
    border-color: var(--vscode-inputValidation-errorBorder);
  }

  .rvis-timeline-root .wb-timeline-input:disabled {
    color: var(--vscode-disabledForeground);
  }

  .rvis-timeline-values .wb-timeline-input[type="number"]:not([max]) {
    min-width: calc(8ch + var(--space-4));
  }

  .rvis-timeline-values input[type="color"] {
    width: var(--size-control);
    height: var(--size-control);
    padding: 0;
    border: 0;
    background: transparent;
  }

  .rvis-timeline-root .rvis-timeline-record {
    width: auto;
    gap: var(--space-2);
    padding: 0 var(--space-2);
    font-size: var(--font-small);
  }

  .rvis-timeline-record::before {
    content: "";
    width: var(--size-swatch);
    height: var(--size-swatch);
    border-radius: 50%;
    border: var(--border-width) solid var(--vscode-errorForeground);
  }

  .rvis-timeline-record[data-active]::before {
    background: var(--vscode-errorForeground);
  }

  .rvis-timeline-content[data-tracks] {
    --timeline-heading: clamp(calc(2 * var(--size-editor-tab)), 34%, 24em);
  }

  .rvis-timeline-ruler,
  .rvis-timeline-section,
  .rvis-timeline-track-row {
    display: grid;
    grid-template-columns: var(--timeline-heading, 0px) minmax(0, 1fr);
    border-bottom: var(--border-width) solid var(--timeline-border);
  }

  .rvis-timeline-ruler {
    position: relative;
    isolation: isolate;
    background: var(--vscode-panel-background);
  }

  @container timeline-panel (min-height: 160px) {
    .rvis-timeline-root {
      scroll-padding-top: calc(var(--size-header) + var(--size-row));
    }

    .rvis-timeline-ruler {
      position: sticky;
      top: 0;
      z-index: 5;
    }
  }

  .rvis-timeline-corner,
  .rvis-timeline-section-label,
  .rvis-timeline-heading {
    display: flex;
    align-items: center;
    min-width: 0;
    border-right: var(--border-width) solid var(--timeline-border);
  }

  .rvis-timeline-corner {
    padding: 0 var(--space-3);
    font-weight: 600;
  }

  .rvis-timeline-axis,
  .rvis-timeline-lane {
    position: relative;
    grid-column: 2;
    grid-row: 1;
    margin-inline: var(--space-3);
  }

  .rvis-timeline-scale {
    position: relative;
    height: var(--line-header);
    color: var(--vscode-descriptionForeground);
    font-size: var(--font-small);
    font-family: "JetBrains Mono", "Fira Code", "SF Mono", Consolas, monospace;
    line-height: var(--line-body);
  }

  .rvis-timeline-scale::before,
  .rvis-timeline-lane {
    background-image: linear-gradient(to right, var(--timeline-tick) var(--border-width), transparent var(--border-width));
    background-size: var(--timeline-interval) 100%;
  }

  .rvis-timeline-scale::before {
    content: "";
    position: absolute;
    inset: var(--line-body) 0 0;
    border-right: var(--border-width) solid var(--timeline-tick);
    border-bottom: var(--border-width) solid var(--timeline-tick);
  }

  .rvis-timeline-ruler-label {
    position: absolute;
    white-space: nowrap;
    pointer-events: none;
  }

  .rvis-timeline-axis::after,
  .rvis-timeline-lane::after {
    content: "";
    position: absolute;
    top: 0;
    bottom: 0;
    left: var(--timeline-playhead);
    border-left: var(--border-width) solid var(--timeline-cursor);
    z-index: 3;
    pointer-events: none;
  }

  .rvis-timeline-axis::after {
    top: var(--line-body);
  }

  .rvis-timeline-scrubber {
    position: absolute;
    inset: 0 auto 0 calc(var(--size-badge-s) / -2);
    width: calc(100% + var(--size-badge-s));
    height: 100%;
    appearance: none;
    margin: 0;
    padding: 0;
    background: transparent;
    border: 0;
    cursor: pointer;
  }

  .rvis-timeline-scrubber::-webkit-slider-thumb {
    appearance: none;
    width: var(--size-badge-s);
    height: var(--size-swatch);
    background: var(--timeline-cursor);
    clip-path: polygon(0 0, 100% 0, 50% 100%);
    transform: translateY(var(--space-2));
  }

  .rvis-timeline-scrubber::-moz-range-thumb {
    width: var(--size-badge-s);
    height: var(--size-swatch);
    background: var(--timeline-cursor);
    border: 0;
    border-radius: 0;
    clip-path: polygon(0 0, 100% 0, 50% 100%);
    transform: translateY(var(--space-2));
  }

  .rvis-timeline-marker,
  .rvis-timeline-key {
    position: absolute;
    display: grid;
    place-items: center;
    transform: translateX(-50%);
    width: var(--size-badge-s);
    height: var(--size-badge-s);
    bottom: 0;
    z-index: 4;
  }

  .rvis-timeline-key {
    top: 50%;
    transform: translate(-50%, -50%);
    pointer-events: none;
    z-index: 2;
  }

  .rvis-timeline-marker::before,
  .rvis-timeline-key::before {
    content: "";
    width: var(--size-swatch);
    height: var(--size-swatch);
    background: var(--timeline-key);
    border: var(--border-width) solid var(--vscode-panel-background);
    transform: rotate(45deg);
  }

  .rvis-timeline-marker:is(:hover, :focus-visible, [data-selected])::before {
    background: var(--timeline-cursor);
    border-color: var(--vscode-foreground);
  }

  .rvis-timeline-section {
    width: 100%;
    height: var(--size-row);
    font-weight: 600;
    background: var(--vscode-sideBarSectionHeader-background);
  }

  .rvis-timeline-section-label {
    gap: var(--space-2);
    padding: 0 var(--space-2);
  }

  .rvis-timeline-count {
    font-size: var(--font-small);
    font-weight: normal;
    color: var(--vscode-descriptionForeground);
    margin-left: var(--space-2);
  }

  .rvis-timeline-track-row {
    position: relative;
    min-height: var(--size-row);
    border-bottom: none;
  }

  .rvis-timeline-track-row::after {
    content: "";
    position: absolute;
    inset: auto 0 0;
    border-bottom: var(--border-width) solid var(--timeline-border);
    pointer-events: none;
  }

  .rvis-timeline-track-row:hover,
  .rvis-timeline-section:hover {
    background: var(--vscode-list-hoverBackground);
  }

  .rvis-timeline-heading {
    position: relative;
    flex-wrap: wrap;
  }

  .rvis-timeline-status {
    display: none;
    color: var(--vscode-descriptionForeground);
    font-size: var(--font-small);
    pointer-events: none;
  }

  @media (hover: hover) {
    @container timeline (width > 500px) {
      .rvis-timeline-track-row[data-passive]:not(:hover, :focus-within) .rvis-timeline-actions {
        opacity: 0;
      }
      .rvis-timeline-track-row[data-passive]:not(:hover, :focus-within) .rvis-timeline-status {
        display: block;
        position: absolute;
        right: var(--space-3);
        max-width: calc(4 * var(--size-control));
      }
    }
  }

  .rvis-timeline-track-label {
    flex: 1 1 calc(var(--size-editor-tab) - var(--space-3));
    display: flex;
    align-items: center;
    gap: var(--space-3);
    height: var(--line-row);
    min-width: 0;
    padding: 0 var(--space-2) 0 var(--space-4);
    text-align: left;
  }

  .rvis-timeline-track-label::before {
    flex: none;
    content: "";
    width: var(--size-swatch);
    height: var(--size-swatch);
    border: var(--border-width) solid var(--vscode-descriptionForeground);
    transform: rotate(45deg);
  }

  .rvis-timeline-track-label[data-key]::before {
    background: var(--timeline-key);
    border-color: var(--vscode-panel-background);
  }

  .rvis-timeline-track-row[data-selected] {
    background: color-mix(in srgb, var(--timeline-cursor) 11%, transparent);
    box-shadow: inset var(--border-indicator) 0 var(--timeline-cursor);
  }

  .rvis-timeline-track-row[data-selected] .rvis-timeline-track-label {
    font-weight: 600;
  }

  .rvis-timeline-lane {
    min-height: var(--line-row);
  }

  .rvis-timeline-summary {
    grid-column: 1 / -1;
    padding: var(--space-1) var(--space-3);
  }

  .rvis-timeline-root [data-timeline-trim-handle] {
    touch-action: none;
  }

  .rvis-timeline-root :is([data-timeline-range-handle], [data-timeline-trim-handle]):focus-visible {
    outline-color: var(--vscode-foreground);
  }

  @container timeline (max-width: 840px) {
    .rvis-timeline-editing { flex-basis: 100%; }
  }

  @container timeline (max-width: 500px) {
    .rvis-timeline-content[data-tracks] {
      --timeline-heading: min(40%, var(--size-menu-min));
    }

    .rvis-timeline-heading { display: contents; }
    .rvis-timeline-track-label {
      border-right: var(--border-width) solid var(--timeline-border);
      padding-left: var(--space-3);
    }
    .rvis-timeline-track-row[data-passive]:not(:focus-within) .rvis-timeline-actions {
      display: none;
    }
    .rvis-timeline-track-row .rvis-timeline-actions {
      grid-column: 1 / -1;
      grid-row: 2;
      justify-content: flex-end;
      padding-inline: var(--space-2);
    }

    .rvis-timeline-main-row {
      column-gap: var(--space-2);
      padding-inline: var(--space-2);
    }
  }
`;
