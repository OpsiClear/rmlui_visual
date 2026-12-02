/**
 * Time ruler, range bar, scrubber, and range-asset selector for
 * {@link TimelineBar}.
 *
 * Renders the labelled time ticks above the scrubber, the optional
 * preview / work range bar with edge handles, plus the native range slider
 * that drives playhead position.
 */

import { type Component, For, Index, Show } from "solid-js";
import { DropdownMenu } from "@kobalte/core/dropdown-menu";

import HoverTooltip from "../../solid-components/HoverTooltip.tsx";
import { LucideIcon } from "../../utils/LucideIcon.tsx";
import { COLORS, SIZES } from "../../solid-components/StyleConstants.ts";
import { toolbarButton } from "../../solid-components/ComponentStyles.css.ts";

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

  return (
    <>
      <Show when={!ctx.cameraEditorMode() && ctx.rangeAssets().length > 0}>
        <RangeAssetSelector />
      </Show>

      <div
        style={{
          position: "relative",
          padding: "0.15rem 0.45rem 0.4rem",
          border: `1px solid ${COLORS.border}`,
          "border-radius": SIZES.radiusXs,
          "background-color":
            "color-mix(in srgb, var(--vscode-input-background) 85%, transparent)",
        }}
      >
        <div
          style={{
            position: "relative",
            height: "1rem",
            "margin-bottom": "0.2rem",
          }}
        >
          <Index each={ctx.rulerLabels()}>
            {(label) => (
              <span
                class="viser-timeline-ruler-label"
                style={{
                  position: "absolute",
                  left: `${label().percent}%`,
                  top: "0",
                  transform: "translateX(-50%)",
                  "font-size": "0.68rem",
                  "font-family": "monospace",
                  color: COLORS.textDimmed,
                  "pointer-events": "none",
                }}
              >
                {label().label}
              </span>
            )}
          </Index>

          <div
            style={{
              position: "absolute",
              left: `clamp(${
                ctx.playheadBadgeWidthRem() / 2
              }rem, ${ctx.playheadPercent()}%, calc(100% - ${
                ctx.playheadBadgeWidthRem() / 2
              }rem))`,
              top: "-0.08rem",
              transform: "translateX(-50%)",
              "min-width": `${ctx.playheadBadgeWidthRem()}rem`,
              padding: "0.08rem 0.25rem",
              "text-align": "center",
              "border-radius": SIZES.radiusXs,
              "font-size": "0.7rem",
              "font-family": "monospace",
              color: "var(--vscode-button-foreground, #ffffff)",
              "background-color": COLORS.primary,
              "pointer-events": "none",
            }}
          >
            {ctx.currentDisplayLabel()}
          </div>

          <TimelineKeyframeOverlays variant="ruler" />
        </div>

        <div style={{ position: "relative" }}>
          <Show when={ctx.activeRangeAsset() !== null}>
            <div
              ref={(element) => {
                rangeRulerElement = element;
                props.setRangeRulerElement(element);
              }}
              style={{
                position: "relative",
                height: "0.8rem",
                margin: "0 0 0.24rem",
                overflow: "visible",
              }}
            >
              <div
                style={{
                  position: "absolute",
                  left: "0",
                  right: "0",
                  top: "50%",
                  height: "1px",
                  transform: "translateY(-50%)",
                  "background-color":
                    "color-mix(in srgb, var(--vscode-editorWidget-border) 55%, transparent)",
                }}
              />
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

          <TimelineKeyframeOverlays variant="scrubber" />

          <input
            type="range"
            class="viser-timeline-scrubber"
            aria-label="Timeline playhead"
            aria-valuetext={`${ctx.currentDisplayLabel()} of ${ctx.totalDisplayLabel()}`}
            min={0}
            max={controllerProps.duration()}
            step={1 / ctx.playbackFps()}
            value={ctx.displayTime()}
            onPointerDown={() => ctx.setIsDragging(true)}
            onPointerUp={() => {
              ctx.setIsDragging(false);
              ctx.flushSliderSeek();
            }}
            onPointerCancel={() => {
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
              ctx.flushSliderSeek();
            }}
            style={{
              position: "relative",
              width: "100%",
              height: "0.35rem",
              "-webkit-appearance": "none",
              appearance: "none",
              background: ctx.sliderTrackBackground(),
              "border-radius": SIZES.radiusFull,
              border: "none",
            }}
          />
        </div>
      </div>
    </>
  );
};

const RangeAssetSelector: Component = () => {
  const ctx = useTimelineBarContext();
  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        gap: SIZES.spacingXs,
        "flex-wrap": "wrap",
      }}
    >
      <Show
        when={ctx.rangeAssets().length > 1}
        fallback={
          <div
            style={{
              height: "1.55rem",
              display: "inline-flex",
              "align-items": "center",
              padding: "0 0.55rem",
              border: `1px solid ${COLORS.border}`,
              "border-radius": SIZES.radiusXs,
              "background-color":
                "color-mix(in srgb, var(--vscode-editorWidget-border) 10%, transparent)",
              color: COLORS.textDimmed,
              "font-size": SIZES.fontXs,
              "font-family": "var(--viser-typography-fontFamily-mono)",
            }}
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
            class={toolbarButton}
            data-active={ctx.rangeAssetMenuOpen() || undefined}
            aria-label="Select sequence range asset"
            style={{
              width: "auto",
              "max-width": "12rem",
              gap: "0.35rem",
              padding: "0 0.55rem",
              border: `1px solid ${COLORS.border}`,
              "background-color":
                "color-mix(in srgb, var(--vscode-editorWidget-border) 10%, transparent)",
              color: COLORS.textDimmed,
              "font-size": SIZES.fontXs,
              "font-family": "var(--viser-typography-fontFamily-mono)",
            }}
          >
            <span
              style={{
                "min-width": "0",
                overflow: "hidden",
                "text-overflow": "ellipsis",
                "white-space": "nowrap",
              }}
            >
              {ctx.activeRangeAsset()?.label ?? "Select asset"}
            </span>
            <LucideIcon name="chevron-down" size={12} />
          </DropdownMenu.Trigger>
          <DropdownMenu.Portal>
            <DropdownMenu.Content
              class="vscode-menu-content"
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
                        width: "var(--viser-component-toolbar-iconSize)",
                        display: "flex",
                        "justify-content": "center",
                      }}
                    >
                      <Show
                        when={ctx.selectedRangeAssetId() === asset.assetId}
                      >
                        <LucideIcon name="check" size={14} />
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

const RangeKindBadge: Component<{ kind: TimelineSequenceRangeKind }> = (
  badgeProps,
) => {
  const ctx = useTimelineBarContext();
  const controllerProps = ctx.props;
  const label = badgeProps.kind === "preview" ? "Preview" : "Work";
  const range = () => ctx.displayedRangeForKind(badgeProps.kind);
  return (
    <div
      style={{
        height: "1.55rem",
        display: "inline-flex",
        "align-items": "center",
        gap: "0.35rem",
        padding: "0 0.35rem 0 0.45rem",
        border: `1px solid ${COLORS.border}`,
        "border-radius": SIZES.radiusXs,
        "background-color": badgeProps.kind === "preview"
          ? "color-mix(in srgb, var(--vscode-focusBorder, #007acc) 10%, transparent)"
          : "color-mix(in srgb, var(--vscode-editorWidget-border) 12%, transparent)",
        color: COLORS.text,
      }}
    >
      <span
        style={{
          "font-size": "0.66rem",
          "font-weight": "600",
          color: COLORS.textDimmed,
          "letter-spacing": "0.04em",
          "text-transform": "uppercase",
        }}
      >
        {label}
      </span>
      <Show
        when={range() !== null}
        fallback={
          <button
            type="button"
            class={toolbarButton}
            onClick={() => ctx.createOrResetRange(badgeProps.kind)}
            disabled={ctx.activeRangeAsset() === null ||
              controllerProps.setSequenceRange === undefined}
            aria-label={`Create ${badgeProps.kind} range`}
            style={{
              width: "auto",
              gap: "0.3rem",
              padding: "0 0.45rem",
              color: COLORS.textDimmed,
            }}
          >
            <LucideIcon name="plus" size={12} />
            <span
              style={{
                "font-size": SIZES.fontXs,
                "font-family": "var(--viser-typography-fontFamily-mono)",
              }}
            >
              Set
            </span>
          </button>
        }
      >
        <span
          style={{
            "font-size": SIZES.fontXs,
            "font-family": "var(--viser-typography-fontFamily-mono)",
            color: badgeProps.kind === "preview"
              ? COLORS.text
              : COLORS.textDimmed,
          }}
        >
          {ctx.formatRangeSummary(range())}
        </span>
        <HoverTooltip text={`Clear ${badgeProps.kind} range`} popup>
          <button
            type="button"
            class={toolbarButton}
            onClick={() => ctx.clearRange(badgeProps.kind)}
            disabled={controllerProps.clearSequenceRange === undefined}
            aria-label={`Clear ${badgeProps.kind} range`}
            style={{ color: COLORS.textDimmed }}
          >
            <LucideIcon name="x" size={12} />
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
  const controllerProps = ctx.props;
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
          top: barProps.kind === "preview" ? "0.08rem" : "0.44rem",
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
          height: "0.22rem",
          transform: "translateX(0)",
          "border-radius": SIZES.radiusFull,
          "background-color": barProps.kind === "preview"
            ? active()
              ? "color-mix(in srgb, var(--vscode-focusBorder, #007acc) 45%, transparent)"
              : "color-mix(in srgb, var(--vscode-focusBorder, #007acc) 25%, transparent)"
            : active()
            ? "color-mix(in srgb, var(--vscode-editorWidget-border) 48%, transparent)"
            : "color-mix(in srgb, var(--vscode-editorWidget-border) 26%, transparent)",
          border: barProps.kind === "preview"
            ? "1px solid var(--vscode-focusBorder, #007acc)"
            : `1px solid ${COLORS.border}`,
          "z-index": barProps.kind === "preview" ? "2" : "1",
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
      aria-label={`Adjust ${handleProps.kind} range ${handleProps.edge}`}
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
          ? { left: "-0.2rem" }
          : { right: "-0.2rem" }),
        top: "-0.12rem",
        width: handleProps.active ? "0.42rem" : "0.34rem",
        height: "0.46rem",
        border: "none",
        "border-radius": SIZES.radiusXs,
        "background-color": handleProps.active
          ? "var(--vscode-focusBorder, #007acc)"
          : "color-mix(in srgb, var(--vscode-editor-background) 55%, var(--vscode-focusBorder, #007acc) 45%)",
        cursor: "ew-resize",
        padding: "0",
      }}
    />
  );
};
