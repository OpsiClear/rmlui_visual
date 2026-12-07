/**
 * Inline segment summary rendered below a lane when a section is selected.
 *
 * Surfaces the segment label, sequence span, source span, and the editing
 * affordances so users have at-a-glance context for keyboard adjustments.
 */

import { type Component } from "solid-js";

import { COLORS, SIZES } from "../../solid-components/StyleConstants.ts";
import type { TimelineLaneSegment } from "./TimelineBar.tsx";
import { useTimelineBarContext } from "./TimelineBarContext.ts";

export interface TimelineSegmentEditorProps {
  readonly segment: TimelineLaneSegment;
}

export const TimelineSegmentEditor: Component<TimelineSegmentEditorProps> = (
  props,
) => {
  const ctx = useTimelineBarContext();
  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        "justify-content": "space-between",
        gap: SIZES.spacingSm,
        "flex-wrap": "wrap",
        color: COLORS.textDimmed,
        "font-size": "0.62rem",
        "font-family": "var(--viser-typography-fontFamily-mono)",
      }}
    >
      <span>{props.segment.label}</span>
      <span>
        {ctx.formatSegmentTime(props.segment.startTime)} -{" "}
        {ctx.formatSegmentTime(props.segment.endTime)}
      </span>
      <span>
        src {ctx.formatSegmentTime(props.segment.sourceStartTime)}
        {" - "}
        {ctx.formatSegmentTime(props.segment.sourceEndTime)}
      </span>
      <span>{props.segment.enabled ? "Enabled" : "Disabled"}</span>
      <span>Drag to move, drag edges to trim inward</span>
    </div>
  );
};
