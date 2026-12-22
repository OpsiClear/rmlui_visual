/** Interactive keys on the shared ruler, above the playhead hit area. */
import { type Component, Index } from "solid-js";

import { useTimelineBarContext } from "./TimelineBarContext.ts";
import { t } from "../../workbench/locale.ts";

export const TimelineKeyframeOverlays: Component = () => {
  const ctx = useTimelineBarContext();
  return (
    <Index each={ctx.markerPositions()}>
      {(marker) => {
        const selected = () => ctx.isTimelineMarkerSelected(marker().time);
        return (
          <button
            type="button"
            class="rvis-timeline-marker"
            data-selected={selected() || undefined}
            aria-label={t("Seek to key at {time}", { time: ctx.markerDisplayLabel(marker().time) })}
            aria-current={selected() ? "time" : undefined}
            title={t("Key at {time}", { time: ctx.markerDisplayLabel(marker().time) })}
            onClick={(event) => {
              event.stopPropagation();
              ctx.seekToTimelineMarker(marker().time);
            }}
            onFocus={() => ctx.setSelectedTimelineMarkerTime(marker().time)}
            style={{ left: `${marker().percent}%` }}
          />
        );
      }}
    </Index>
  );
};
