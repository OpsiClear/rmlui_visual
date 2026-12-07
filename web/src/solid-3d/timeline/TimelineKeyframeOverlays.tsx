/**
 * Marker / gizmo overlays painted on top of {@link TimelineBar}.
 *
 * `variant="ruler"` renders interactive diamond markers on the ruler header,
 * `variant="scrubber"` paints non-interactive ticks beneath the scrubber to
 * keep the marker positions visually aligned with the playhead bar.
 */

import { type Component, For } from "solid-js";

import { useTimelineBarContext } from "./TimelineBarContext.ts";

export interface TimelineKeyframeOverlaysProps {
  readonly variant: "ruler" | "scrubber";
}

export const TimelineKeyframeOverlays: Component<
  TimelineKeyframeOverlaysProps
> = (
  props,
) => {
  const ctx = useTimelineBarContext();
  return (
    <For each={ctx.markerPositions()}>
      {(marker) => {
        if (props.variant === "ruler") {
          const selected = () => ctx.isTimelineMarkerSelected(marker.time);
          return (
            <button
              type="button"
              class="viser-timeline-marker"
              data-selected={selected() || undefined}
              aria-label={`Seek to key at ${
                ctx.markerDisplayLabel(marker.time)
              }`}
              aria-current={selected() ? "time" : undefined}
              title={`Key at ${ctx.markerDisplayLabel(marker.time)}`}
              onClick={(event) => {
                event.stopPropagation();
                ctx.seekToTimelineMarker(marker.time);
              }}
              onFocus={() => ctx.setSelectedTimelineMarkerTime(marker.time)}
              style={{
                position: "absolute",
                left: `${marker.percent}%`,
                top: "0.72rem",
                width: selected() ? "0.56rem" : "0.45rem",
                height: selected() ? "0.56rem" : "0.45rem",
                transform: "translateX(-50%) rotate(45deg)",
                "border-radius": "1px",
                "background-color": selected()
                  ? "var(--vscode-focusBorder, #007acc)"
                  : "var(--vscode-inputValidation-infoBorder, #d7ba7d)",
                border: selected()
                  ? "1px solid var(--vscode-button-foreground, #ffffff)"
                  : "1px solid color-mix(in srgb, var(--vscode-editor-background) 55%, transparent)",
                "box-shadow": selected()
                  ? "0 0 0 2px color-mix(in srgb, var(--vscode-focusBorder, #007acc) 30%, transparent)"
                  : "none",
                padding: "0",
                cursor: "pointer",
                "z-index": selected() ? "6" : "4",
                opacity: 0.95,
              }}
            />
          );
        }
        return (
          <div
            style={{
              position: "absolute",
              left: `${marker.percent}%`,
              top: "50%",
              width: "2px",
              height: "0.7rem",
              transform: "translate(-50%, -50%)",
              "background-color":
                "color-mix(in srgb, var(--vscode-inputValidation-infoBorder, #d7ba7d) 85%, transparent)",
              "pointer-events": "none",
              "z-index": "1",
            }}
          />
        );
      }}
    </For>
  );
};
