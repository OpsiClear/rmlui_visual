/**
 * Time ruler, range bar, scrubber, and range-asset selector for
 * {@link TimelineBar}.
 *
 * Renders the labelled time ticks above the scrubber, the optional
 * preview / work range bar with edge handles, plus the native range slider
 * that drives playhead position.
 */

import {
    type Component,
    createMemo,
    createSignal,
    For,
    Index,
    onCleanup,
    Show,
} from "solid-js";
import { DropdownMenu } from "@kobalte/core/dropdown-menu";

import HoverTooltip from "../../workbench/ui/HoverTooltip.tsx";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { COLORS } from "../../workbench/ui/StyleConstants.ts";
import { message, t } from "../../workbench/locale.ts";

import { TimelineKeyframeOverlays } from "./TimelineKeyframeOverlays.tsx";
import { useTimelineBarContext } from "./TimelineBarContext.ts";
import {
    timelineRangePercent,
    type TimelineSequenceRangeEdge,
    type TimelineSequenceRangeKind,
} from "./timelineRangeEditing.ts";

export interface TimelineRulerHeaderProps {
  readonly setRangeRulerElement: (
    element: HTMLDivElement | undefined,
  ) => void;
}

export const TimelineRulerHeader: Component<TimelineRulerHeaderProps> = (
  props,
) => {
  const ctx = useTimelineBarContext();
  const controllerProps = ctx.props;

  let rangeRulerElement: HTMLDivElement | undefined;
  const [rulerWidth, setRulerWidth] = createSignal(0);
  const visibleLabels = createMemo(() => {
    const labels = ctx.rulerLabels();
    const width = rulerWidth();
    // Reserve room for the end label first: the last interval can be
    // much shorter than the regular ticks, even on a wide timeline.
    const end = labels[labels.length - 1];
    if (!end) return [];
    const endLeft = width - end.label.length * 8;
    let nextLeft = 0;
    return labels.filter((tick) => {
      const size = tick.label.length * 8;
      if (tick.percent === 100) return endLeft >= nextLeft;
      const left = tick.percent === 0 ? 0 : width * tick.percent / 100 - size / 2;
      const right = left + size;
      if (
        left < nextLeft || right > width ||
        (tick.percent !== 0 && right + 8 > endLeft)
      ) return false;
      nextLeft = right + 8;
      return true;
    });
  });

  return (
    <>
      <Show when={!ctx.cameraEditorMode() && ctx.rangeAssets().length > 0}>
        <RangeAssetSelector />
      </Show>

      <div class="rvis-timeline-ruler">
        <Show when={!ctx.cameraEditorMode() && ctx.hasBindingRowSections()}>
          <div class="rvis-timeline-corner">{t("Tracks")}</div>
        </Show>
        <div class="rvis-timeline-axis">
          <div
            class="rvis-timeline-scale"
            ref={(element) => {
              const observer = new ResizeObserver(([entry]) =>
                setRulerWidth(entry.contentRect.width)
              );
              observer.observe(element);
              onCleanup(() => observer.disconnect());
            }}
          >
            <Index each={visibleLabels()}>
              {(label) => (
                <span
                  class="rvis-timeline-ruler-label"
                  style={{
                    left: `${label().percent}%`,
                    transform: label().percent === 0
                      ? "none"
                      : label().percent === 100
                      ? "translateX(-100%)"
                      : "translateX(-50%)",
                  }}
                >
                  {label().label}
                </span>
              )}
            </Index>
            <input
              type="range"
              class="rvis-timeline-scrubber"
              aria-label={t("Timeline playhead")}
              aria-valuetext={t("{time} of {total}", { time: ctx.currentDisplayLabel(), total: ctx.totalDisplayLabel() })}
              min={0}
              max={controllerProps.duration()}
              step={1 / ctx.playbackFps()}
              value={ctx.displayTime()}
              onPointerDown={(event) => {
                if (event.button !== 0) return;
                event.currentTarget.setPointerCapture(event.pointerId);
                ctx.setIsDragging(true);
              }}
              onPointerUp={() => {
                ctx.setIsDragging(false);
                ctx.flushSliderSeek();
              }}
              onPointerCancel={() => {
                ctx.setIsDragging(false);
                ctx.flushSliderSeek();
              }}
              onLostPointerCapture={() => {
                ctx.setIsDragging(false);
                ctx.flushSliderSeek();
              }}
              onBlur={() => {
                ctx.setIsDragging(false);
                ctx.flushSliderSeek();
              }}
              onInput={(event) => {
                const value = parseFloat(event.currentTarget.value);
                if (!Number.isNaN(value)) {
                  ctx.scheduleSliderSeek(value);
                }
              }}
              onChange={() => {
                ctx.setIsDragging(false);
                ctx.flushSliderSeek();
              }}
            />
            <TimelineKeyframeOverlays />
          </div>
          <Show
            when={ctx.displayedPreviewRange() !== null ||
              ctx.displayedWorkRange() !== null}
          >
            <div
              ref={(element) => {
                rangeRulerElement = element;
                props.setRangeRulerElement(element);
              }}
              style={{ position: "relative", height: "var(--size-control)" }}
            >
              <Index each={["work", "preview"] as const}>
                {(kind) => (
                  <RangeBar
                    kind={kind()}
                    getRulerElement={() => rangeRulerElement}
                  />
                )}
              </Index>
            </div>
          </Show>
        </div>
      </div>
    </>
  );
};

const RangeAssetSelector: Component = () => {
  const ctx = useTimelineBarContext();
  return (
    <div class="rvis-timeline-ranges">
      <Show
        when={ctx.rangeAssets().length > 1}
        fallback={
          <div
            class="rvis-timeline-label"
            title={ctx.activeRangeAsset()?.label ?? ctx.rangeAssets()[0]?.label}
          >
            {ctx.activeRangeAsset()?.label ?? ctx.rangeAssets()[0]?.label}
          </div>
        }
      >
        <DropdownMenu
          open={ctx.rangeAssetMenuOpen()}
          onOpenChange={ctx.setRangeAssetMenuOpen}
        >
          <DropdownMenu.Trigger
            as="button"
            class="rvis-toolbar-button rvis-timeline-picker"
            data-active={ctx.rangeAssetMenuOpen() || undefined}
            aria-label={t("Select sequence range asset")}
            title={ctx.activeRangeAsset()?.label}
          >
            <span>{ctx.activeRangeAsset()?.label ?? t("Select asset")}</span>
            <WorkbenchIcon name="expand_more" size="sm" />
          </DropdownMenu.Trigger>
          <DropdownMenu.Portal mount={ctx.ownerDocument().body}>
            <DropdownMenu.Content
              class="vscode-menu-content rvis-timeline-menu"
              style={{ "min-width": "180px" }}
            >
              <For each={ctx.rangeAssets()}>
                {(asset) => (
                  <DropdownMenu.Item
                    class="vscode-menu-item"
                    onSelect={() => {
                      ctx.setSelectedRangeAssetId(asset.assetId);
                      ctx.setRangeAssetMenuOpen(false);
                    }}
                  >
                    <span
                      class="vscode-menu-item-icon"
                      style={{
                        width: "var(--rvis-component-toolbar-iconSize)",
                        display: "flex",
                        "justify-content": "center",
                      }}
                    >
                      <Show
                        when={ctx.selectedRangeAssetId() === asset.assetId}
                      >
                        <WorkbenchIcon name="check" size="sm" />
                      </Show>
                    </span>
                    <span class="vscode-menu-item-label">
                      {asset.label}
                    </span>
                  </DropdownMenu.Item>
                )}
              </For>
            </DropdownMenu.Content>
          </DropdownMenu.Portal>
        </DropdownMenu>
      </Show>

      <Index each={["preview", "work"] as const}>
        {(kind) => <RangeKindBadge kind={kind()} />}
      </Index>
    </div>
  );
};

const rangeText = {
  preview: {
    name: message("Preview"),
    create: message("Create preview range"),
    clear: message("Clear preview range"),
    start: message("Adjust preview range start"),
    end: message("Adjust preview range end"),
  },
  work: {
    name: message("Work"),
    create: message("Create work range"),
    clear: message("Clear work range"),
    start: message("Adjust work range start"),
    end: message("Adjust work range end"),
  },
};

const RangeKindBadge: Component<{ kind: TimelineSequenceRangeKind }> = (
  badgeProps,
) => {
  const ctx = useTimelineBarContext();
  const controllerProps = ctx.props;
  const range = () => ctx.displayedRangeForKind(badgeProps.kind);
  return (
    <div class="rvis-timeline-field">
      <span>{t(rangeText[badgeProps.kind].name)}</span>
      <Show
        when={range() !== null}
        fallback={
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() => ctx.createOrResetRange(badgeProps.kind)}
            disabled={ctx.activeRangeAsset() === null ||
              controllerProps.setSequenceRange === undefined}
            aria-label={t(rangeText[badgeProps.kind].create)}
            style={{ width: "auto", padding: "0 var(--space-2)" }}
          >
            <WorkbenchIcon name="add" size="sm" />
            {t("Set")}
          </button>
        }
      >
        <span
          class="rvis-timeline-label"
          title={ctx.formatRangeSummary(range())}
          style={{ color: COLORS.text }}
        >
          {ctx.formatRangeSummary(range())}
        </span>
        <HoverTooltip text={t(rangeText[badgeProps.kind].clear)} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() => ctx.clearRange(badgeProps.kind)}
            disabled={controllerProps.clearSequenceRange === undefined}
            aria-label={t(rangeText[badgeProps.kind].clear)}
            style={{ color: COLORS.textDimmed }}
          >
            <WorkbenchIcon name="close" size="sm" />
          </button>
        </HoverTooltip>
      </Show>
    </div>
  );
};

const RangeBar: Component<{
  kind: TimelineSequenceRangeKind;
  getRulerElement: () => HTMLDivElement | undefined;
}> = (barProps) => {
  const ctx = useTimelineBarContext();
  const range = () => ctx.displayedRangeForKind(barProps.kind);
  const active = () => ctx.activeRangeEdit()?.kind === barProps.kind;
  const edgeActive = (edge: TimelineSequenceRangeEdge) =>
    active() && ctx.activeRangeEdit()?.edge === edge;
  return (
    <Show when={range() !== null}>
      <div
        style={{
          position: "absolute",
          left: `${
            timelineRangePercent(range()!.startTime, ctx.rangeEditDuration())
          }%`,
          top: barProps.kind === "preview" ? "var(--space-2)" : "65%",
          width: `${
            Math.max(
              timelineRangePercent(range()!.endTime, ctx.rangeEditDuration()) -
                timelineRangePercent(
                  range()!.startTime,
                  ctx.rangeEditDuration(),
                ),
              0.5,
            )
          }%`,
          height: "var(--space-2)",
          "background-color": barProps.kind === "preview"
            ? "var(--timeline-cursor)"
            : "var(--vscode-descriptionForeground)",
        }}
      >
        <RangeEdgeHandle
          kind={barProps.kind}
          edge="start"
          getRulerElement={barProps.getRulerElement}
          active={edgeActive("start")}
          getRange={() => range()!}
        />
        <RangeEdgeHandle
          kind={barProps.kind}
          edge="end"
          getRulerElement={barProps.getRulerElement}
          active={edgeActive("end")}
          getRange={() => range()!}
        />
      </div>
    </Show>
  );
};

const RangeEdgeHandle: Component<{
  kind: TimelineSequenceRangeKind;
  edge: TimelineSequenceRangeEdge;
  getRulerElement: () => HTMLDivElement | undefined;
  active: boolean;
  getRange: () => ReturnType<
    ReturnType<typeof useTimelineBarContext>["displayedRangeForKind"]
  > extends infer R ? NonNullable<R> : never;
}> = (handleProps) => {
  const ctx = useTimelineBarContext();
  const controllerProps = ctx.props;
  return (
    <div
      role="slider"
      tabIndex={controllerProps.setSequenceRange === undefined ? undefined : 0}
      data-timeline-range-handle={handleProps.edge}
      onPointerDown={(event) =>
        ctx.beginRangeEdit(
          event,
          handleProps.kind,
          handleProps.edge,
          handleProps.getRange(),
          handleProps.getRulerElement(),
        )}
      onKeyDown={(event) =>
        ctx.handleRangeHandleKeyDown(
          event,
          handleProps.kind,
          handleProps.edge,
          handleProps.getRange(),
        )}
      aria-label={t(rangeText[handleProps.kind][handleProps.edge])}
      aria-disabled={controllerProps.setSequenceRange === undefined
        ? true
        : undefined}
      aria-valuemin={0}
      aria-valuemax={ctx.rangeEditDuration()}
      aria-valuenow={handleProps.edge === "start"
        ? handleProps.getRange().startTime
        : handleProps.getRange().endTime}
      aria-valuetext={ctx.markerDisplayLabel(
        handleProps.edge === "start"
          ? handleProps.getRange().startTime
          : handleProps.getRange().endTime,
      )}
      style={{
        position: "absolute",
        ...(handleProps.edge === "start"
          ? { left: "calc(-1 * var(--space-2))" }
          : { right: "calc(-1 * var(--space-2))" }),
        top: "50%",
        transform: "translateY(-50%)",
        width: "var(--size-swatch)",
        height: "var(--size-scrollbar)",
        "border-radius": "var(--radius-s)",
        "background-color": handleProps.active ? COLORS.text : "inherit",
        cursor: controllerProps.setSequenceRange ? "ew-resize" : "default",
        "touch-action": "none",
      }}
    />
  );
};
