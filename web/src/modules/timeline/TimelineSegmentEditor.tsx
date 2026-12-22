/**
 * Inline segment summary rendered below a lane when a section is selected.
 *
 * Surfaces the segment label, sequence span, source span, and the editing
 * affordances so users have at-a-glance context for keyboard adjustments.
 */

import { type Component } from "solid-js";

import type { TimelineLaneSegment } from "./TimelineBar.tsx";
import { useTimelineBarContext } from "./TimelineBarContext.ts";
import { t } from "../../workbench/locale.ts";

export interface TimelineSegmentEditorProps {
  readonly segment: TimelineLaneSegment;
}

export const TimelineSegmentEditor: Component<TimelineSegmentEditorProps> = (
  props,
) => {
  const ctx = useTimelineBarContext();
  return (
    <div class="rvis-timeline-summary">
      <span>{props.segment.label}</span>
      <span>
        {ctx.formatSegmentTime(props.segment.startTime)} -{" "}
        {ctx.formatSegmentTime(props.segment.endTime)}
      </span>
      <span>
        {t("src {start} - {end}", {
          start: ctx.formatSegmentTime(props.segment.sourceStartTime),
          end: ctx.formatSegmentTime(props.segment.sourceEndTime),
        })}
      </span>
      <span>{props.segment.enabled ? t("Enabled") : t("Disabled")}</span>
      {ctx.props.updateLaneSegment && (
        <span>{t("Drag to move, drag edges to trim inward")}</span>
      )}
    </div>
  );
};
