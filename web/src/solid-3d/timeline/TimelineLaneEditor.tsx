/**
 * Per-binding lane editor for {@link TimelineBar}.
 *
 * Renders collapsible sections containing rows for each binding. Each row
 * surfaces:
 * - row metadata (label, status, key marker indicator)
 * - row-level action buttons (create section, jump to keys, retarget camera
 *   bundles, enable / disable / split / duplicate / delete sections, add /
 *   overwrite / delete the row's own key)
 * - the lane visualizer with draggable / resizable section blocks, frame
 *   markers, playhead indicator, and an inline summary editor.
 */

import { type Component, For, Index, Show } from "solid-js";
import { DropdownMenu } from "@kobalte/core/dropdown-menu";

import HoverTooltip from "../../solid-components/HoverTooltip.tsx";
import { LucideIcon } from "../../utils/LucideIcon.tsx";
import { COLORS, SIZES } from "../../solid-components/StyleConstants.ts";
import { toolbarButton } from "../../solid-components/ComponentStyles.css.ts";

import type {
  TimelineBindingRow,
  TimelineBindingRowSection,
  TimelineCameraBundleOption,
  TimelineLaneSegment,
} from "./TimelineBar.tsx";
import { TimelineSegmentEditor } from "./TimelineSegmentEditor.tsx";
import { useTimelineBarContext } from "./TimelineBarContext.ts";
import {
  formatBindingRowStatus,
  laneSegmentKey,
  laneSegmentsForLane,
  type LaneSegmentWithLayout,
  markerPercentsForLane,
} from "./timelineBarHelpers.ts";
import type { TimelineLaneEditResult } from "./timelineLaneEditing.ts";
import { formatTimelineFrameCount } from "./timelineDisplay.ts";

export const TimelineLaneEditor: Component = () => {
  const ctx = useTimelineBarContext();
  return (
    <Show when={!ctx.cameraEditorMode() && ctx.hasBindingRowSections()}>
      <div
        style={{
          border: `1px solid ${COLORS.border}`,
          "border-radius": SIZES.radiusXs,
          "background-color":
            "color-mix(in srgb, var(--vscode-input-background) 88%, transparent)",
          overflow: "hidden",
        }}
      >
        <div
          style={{
            "max-height": "8.25rem",
            overflow: "auto",
          }}
        >
          <For each={ctx.bindingRowSections()}>
            {(section, sectionIndex) => (
              <BindingSection
                section={section}
                sectionIndex={sectionIndex()}
              />
            )}
          </For>
        </div>
      </div>
    </Show>
  );
};

const BindingSection: Component<{
  section: TimelineBindingRowSection;
  sectionIndex: number;
}> = (props) => {
  const ctx = useTimelineBarContext();
  return (
    <div
      style={{
        "border-top": props.sectionIndex === 0
          ? "none"
          : `1px solid ${COLORS.border}`,
      }}
    >
      <button
        type="button"
        onClick={() =>
          ctx.setExpandedBindingSectionId((current) =>
            current === props.section.id ? null : props.section.id
          )}
        aria-expanded={ctx.expandedBindingSectionId() === props.section.id}
        aria-label={`Toggle ${props.section.label} lanes`}
        style={{
          width: "100%",
          display: "flex",
          "align-items": "center",
          "justify-content": "space-between",
          gap: SIZES.spacingSm,
          padding: "0.38rem 0.5rem",
          border: "none",
          "background-color": "transparent",
          color: COLORS.textDimmed,
          "font-size": "0.66rem",
          "font-weight": "600",
          "letter-spacing": "0.04em",
          "text-transform": "uppercase",
          "text-align": "left",
        }}
      >
        <span
          style={{
            display: "inline-flex",
            "align-items": "center",
            gap: "0.35rem",
            "min-width": "0",
          }}
        >
          <LucideIcon
            name={ctx.expandedBindingSectionId() === props.section.id
              ? "chevron-down"
              : "chevron-right"}
            size={12}
          />
          <span>{props.section.label}</span>
        </span>
        <span
          style={{
            "font-family": "var(--viser-typography-fontFamily-mono)",
          }}
        >
          {formatTimelineFrameCount(props.section.items.length)}
        </span>
      </button>

      <Show when={ctx.expandedBindingSectionId() === props.section.id}>
        <div
          style={{
            display: "grid",
            gap: "1px",
            padding: "0 0.3rem 0.35rem",
          }}
        >
          <For each={props.section.items}>
            {(row) => <BindingRow row={row} />}
          </For>
        </div>
      </Show>
    </div>
  );
};

const BindingRow: Component<{ row: TimelineBindingRow }> = (props) => {
  const ctx = useTimelineBarContext();
  let laneElement: HTMLDivElement | undefined;
  const rowSelectedLaneSegment = () => {
    const selected = ctx.selectedLaneSegment();
    return selected !== null && selected.rowId === props.row.id
      ? selected.segment
      : null;
  };
  const rowCreateTargets = () => props.row.createTargets;
  const availableRowCreateTargets = () =>
    rowCreateTargets().filter((target) => target.availableAtCurrentTime);
  const rowCameraBundleOptions = () => props.row.cameraBundleOptions ?? [];
  const selectedSequenceLaneSegment = () => {
    const segment = rowSelectedLaneSegment();
    return segment?.kind === "sequence_section" ? segment : null;
  };
  const selectedCameraOutputLaneSegment = () => {
    const segment = rowSelectedLaneSegment();
    return segment?.kind === "camera_output_section" ? segment : null;
  };
  const selectedCameraBundleOption = () => {
    const segment = selectedCameraOutputLaneSegment();
    return rowCameraBundleOptions().find((option) =>
      option.id === segment?.cameraBundleId
    ) ?? null;
  };
  const canSplitSelectedSequenceLaneSegment = () => {
    const segment = selectedSequenceLaneSegment();
    if (segment === null || segment.loopMode === "loop") {
      return false;
    }
    const epsilon = 1e-9;
    return ctx.props.time() > segment.startTime + epsilon &&
      ctx.props.time() < segment.endTime - epsilon;
  };
  const rowLaneSegments = () =>
    laneSegmentsForLane(
      ctx.laneSegmentsWithPreview(props.row.laneSegments),
      ctx.props.duration(),
    );
  return (
    <div
      style={{
        display: "grid",
        gap: "0.18rem",
        padding: "0.2rem",
        "border-radius": SIZES.radiusXs,
        "background-color": props.row.selected
          ? "color-mix(in srgb, var(--vscode-focusBorder, #007acc) 18%, var(--vscode-editorWidget-border) 10%)"
          : "color-mix(in srgb, var(--vscode-editorWidget-border) 8%, transparent)",
      }}
    >
      <div
        style={{
          display: "grid",
          "grid-template-columns": "minmax(0, 1fr) auto",
          "align-items": "center",
          gap: SIZES.spacingSm,
        }}
      >
        <button
          type="button"
          disabled={!props.row.selectable}
          onClick={() => {
            if (!props.row.selectable) {
              return;
            }
            ctx.props.selectBindingOption?.(props.row.id);
          }}
          aria-pressed={props.row.selectable && props.row.selected}
          aria-label={props.row.selectable
            ? `Select ${props.row.label}`
            : props.row.label}
          style={{
            display: "grid",
            "grid-template-columns": "auto minmax(0, 1fr) auto",
            "align-items": "center",
            gap: "0.45rem",
            width: "100%",
            padding: "0.2rem 0.35rem",
            border: "none",
            "border-radius": SIZES.radiusXs,
            "background-color": "transparent",
            color: props.row.selectable ? COLORS.text : COLORS.textDimmed,
            "text-align": "left",
            cursor: props.row.selectable ? "pointer" : "default",
          }}
        >
          <span
            style={{
              width: "0.45rem",
              height: "0.45rem",
              "border-radius": SIZES.radiusFull,
              "background-color": props.row.hasKeyAtCurrentTime
                ? COLORS.primary
                : props.row.markerCount > 0
                ? "var(--vscode-inputValidation-infoBorder, #d7ba7d)"
                : "transparent",
              border: props.row.markerCount > 0
                ? "1px solid color-mix(in srgb, var(--vscode-editor-background) 45%, transparent)"
                : `1px solid ${COLORS.border}`,
            }}
          />
          <span
            style={{
              display: "grid",
              gap: "0.08rem",
              "min-width": "0",
            }}
          >
            <span
              style={{
                overflow: "hidden",
                "text-overflow": "ellipsis",
                "white-space": "nowrap",
                "font-size": SIZES.fontXs,
              }}
            >
              {props.row.label}
            </span>
            <span
              style={{
                overflow: "hidden",
                "text-overflow": "ellipsis",
                "white-space": "nowrap",
                "font-size": "0.68rem",
                color: COLORS.textDimmed,
                "font-family": "var(--viser-typography-fontFamily-mono)",
              }}
            >
              {formatBindingRowStatus(props.row)}
            </span>
          </span>
          <Show when={props.row.selected}>
            <span style={{ color: COLORS.primary }}>
              <LucideIcon name="check" size={12} />
            </span>
          </Show>
        </button>

        <Show
          when={props.row.selectable ||
            rowCreateTargets().length > 0 ||
            props.row.canJumpToPreviousKey ||
            props.row.canJumpToNextKey ||
            rowSelectedLaneSegment() !== null}
        >
          <BindingRowActions
            row={props.row}
            rowCreateTargets={rowCreateTargets}
            availableRowCreateTargets={availableRowCreateTargets}
            rowSelectedLaneSegment={rowSelectedLaneSegment}
            rowCameraBundleOptions={rowCameraBundleOptions}
            selectedCameraOutputLaneSegment={selectedCameraOutputLaneSegment}
            selectedCameraBundleOption={selectedCameraBundleOption}
            selectedSequenceLaneSegment={selectedSequenceLaneSegment}
            canSplitSelectedSequenceLaneSegment={canSplitSelectedSequenceLaneSegment}
          />
        </Show>
      </div>

      <Show
        when={props.row.selected ||
          props.row.rowKind === "camera_output_track" ||
          props.row.laneSegments.length > 0}
      >
        <div style={{ padding: "0 0.35rem 0.1rem 1.24rem" }}>
          <div style={{ display: "grid", gap: "0.18rem" }}>
            <div
              style={{
                display: "flex",
                "align-items": "center",
                "justify-content": "space-between",
                gap: SIZES.spacingSm,
                color: COLORS.textDimmed,
                "font-size": "0.64rem",
                "font-family": "var(--viser-typography-fontFamily-mono)",
                "text-transform": "uppercase",
                "letter-spacing": "0.04em",
              }}
            >
              <span>
                {props.row.rowKind === "camera_output_track"
                  ? "Shot Lane"
                  : "Mini Lane"}
              </span>
              <span>
                {props.row.rowKind === "camera_output_track"
                  ? `${formatTimelineFrameCount(props.row.markerCount)} ${
                    props.row.markerCount === 1 ? "cut" : "cuts"
                  }`
                  : props.row.laneSegments.length > 0
                  ? `${
                    formatTimelineFrameCount(props.row.laneSegments.length)
                  } ${
                    props.row.laneSegments.length === 1 ? "section" : "sections"
                  }`
                  : `${formatTimelineFrameCount(props.row.markerCount)} key${
                    props.row.markerCount === 1 ? "" : "s"
                  }`}
              </span>
            </div>
            <div
              ref={laneElement}
              aria-label={`Timeline lane ${props.row.label}`}
              data-timeline-lane="true"
              data-timeline-row-id={props.row.id}
              data-timeline-row-kind={props.row.rowKind}
              data-timeline-row-label={props.row.label}
              onClick={(event) => {
                if (event.target === event.currentTarget) {
                  ctx.setSelectedLaneSegmentKey(null);
                }
              }}
              style={{
                position: "relative",
                height: "1.05rem",
                border: `1px solid ${COLORS.border}`,
                "border-radius": SIZES.radiusXs,
                "background":
                  "color-mix(in srgb, var(--vscode-input-background) 92%, transparent)",
                overflow: "hidden",
              }}
            >
              <div
                style={{
                  position: "absolute",
                  left: "0",
                  top: "0",
                  bottom: "0",
                  width: `${ctx.progressPercent()}%`,
                  "background":
                    "color-mix(in srgb, var(--vscode-button-background) 14%, transparent)",
                }}
              />
              <For each={rowLaneSegments()}>
                {(segment) => (
                  <LaneSegment
                    row={props.row}
                    segment={segment}
                    getLaneElement={() => laneElement}
                  />
                )}
              </For>
              <Index
                each={markerPercentsForLane(
                  props.row.markers,
                  ctx.props.duration(),
                )}
              >
                {(percent) => (
                  <div
                    style={{
                      position: "absolute",
                      left: `${percent()}%`,
                      top: "50%",
                      width: "0.42rem",
                      height: "0.42rem",
                      transform: "translate(-50%, -50%) rotate(45deg)",
                      "border-radius": "1px",
                      "background-color":
                        "var(--vscode-inputValidation-infoBorder, #d7ba7d)",
                      border:
                        "1px solid color-mix(in srgb, var(--vscode-editor-background) 55%, transparent)",
                    }}
                  />
                )}
              </Index>
              <div
                style={{
                  position: "absolute",
                  left: `${ctx.progressPercent()}%`,
                  top: "0",
                  bottom: "0",
                  width: "2px",
                  transform: "translateX(-50%)",
                  "background-color": COLORS.primary,
                  "box-shadow":
                    "0 0 0 1px color-mix(in srgb, var(--vscode-editor-background) 45%, transparent)",
                }}
              />
              <Show
                when={props.row.rowKind !== "camera_output_track" &&
                  props.row.markerCount <= 0 &&
                  props.row.laneSegments.length <= 0}
              >
                <div
                  style={{
                    position: "absolute",
                    inset: "0",
                    display: "flex",
                    "align-items": "center",
                    "justify-content": "center",
                    color: COLORS.textDimmed,
                    "font-size": "0.64rem",
                    "font-family": "var(--viser-typography-fontFamily-mono)",
                    "pointer-events": "none",
                  }}
                >
                  No keys in this lane
                </div>
              </Show>
              <Show
                when={props.row.rowKind === "camera_output_track" &&
                  props.row.markerCount <= 0}
              >
                <div
                  style={{
                    position: "absolute",
                    inset: "0",
                    display: "flex",
                    "align-items": "center",
                    "justify-content": "center",
                    color: COLORS.textDimmed,
                    "font-size": "0.64rem",
                    "font-family": "var(--viser-typography-fontFamily-mono)",
                    "pointer-events": "none",
                  }}
                >
                  No cuts in this shot lane
                </div>
              </Show>
            </div>
            <Show when={rowSelectedLaneSegment()} keyed>
              {(segment) => <TimelineSegmentEditor segment={segment} />}
            </Show>
          </div>
        </div>
      </Show>
    </div>
  );
};

interface BindingRowActionsProps {
  row: TimelineBindingRow;
  rowCreateTargets: () =>
    readonly TimelineBindingRow["createTargets"][number][];
  availableRowCreateTargets: () =>
    readonly TimelineBindingRow["createTargets"][number][];
  rowSelectedLaneSegment: () => TimelineLaneSegment | null;
  rowCameraBundleOptions: () => readonly TimelineCameraBundleOption[];
  selectedCameraOutputLaneSegment: () => TimelineLaneSegment | null;
  selectedCameraBundleOption: () => TimelineCameraBundleOption | null;
  selectedSequenceLaneSegment: () => TimelineLaneSegment | null;
  canSplitSelectedSequenceLaneSegment: () => boolean;
}

const BindingRowActions: Component<BindingRowActionsProps> = (props) => {
  const ctx = useTimelineBarContext();
  const controllerProps = ctx.props;
  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        gap: "0.1rem",
        "flex-wrap": "nowrap",
      }}
    >
      <Show when={props.rowCreateTargets().length === 1}>
        <HoverTooltip
          text={`Create section at playhead | ${props.row.label}`}
          popup
        >
          <button
            type="button"
            class={toolbarButton}
            onClick={() => {
              const target = props.rowCreateTargets()[0];
              if (target === undefined || !target.availableAtCurrentTime) {
                return;
              }
              controllerProps.createLaneSection?.(target);
            }}
            disabled={props.availableRowCreateTargets().length === 0 ||
              controllerProps.createLaneSection === undefined}
            aria-label={`Create section for ${props.row.label}`}
            style={{ color: COLORS.text }}
          >
            <LucideIcon name="plus" size={SIZES.iconSizeMd} />
          </button>
        </HoverTooltip>
      </Show>

      <Show when={props.rowCreateTargets().length > 1}>
        <DropdownMenu>
          <DropdownMenu.Trigger
            as="button"
            class={toolbarButton}
            disabled={props.availableRowCreateTargets().length === 0 ||
              controllerProps.createLaneSection === undefined}
            aria-label={`Create section for ${props.row.label}`}
            style={{ color: COLORS.text }}
          >
            <LucideIcon name="plus" size={SIZES.iconSizeMd} />
          </DropdownMenu.Trigger>
          <DropdownMenu.Portal>
            <DropdownMenu.Content class="vscode-menu-content">
              <For each={props.rowCreateTargets()}>
                {(target) => (
                  <DropdownMenu.Item
                    class="vscode-menu-item"
                    disabled={!target.availableAtCurrentTime ||
                      controllerProps.createLaneSection === undefined}
                    onSelect={() => controllerProps.createLaneSection?.(target)}
                  >
                    <span class="vscode-menu-item-icon">
                      <LucideIcon name="plus" size={14} />
                    </span>
                    <span class="vscode-menu-item-label">{target.label}</span>
                  </DropdownMenu.Item>
                )}
              </For>
            </DropdownMenu.Content>
          </DropdownMenu.Portal>
        </DropdownMenu>
      </Show>

      <HoverTooltip text={`Previous key | ${props.row.label}`} popup>
        <button
          type="button"
          class={toolbarButton}
          onClick={() =>
            controllerProps.jumpToPreviousBindingMarker?.(props.row.id)}
          disabled={!props.row.canJumpToPreviousKey}
          aria-label={`Previous marker for ${props.row.label}`}
          style={{ color: COLORS.text }}
        >
          <LucideIcon name="chevrons-left" size={SIZES.iconSizeMd} />
        </button>
      </HoverTooltip>

      <HoverTooltip text={`Next key | ${props.row.label}`} popup>
        <button
          type="button"
          class={toolbarButton}
          onClick={() =>
            controllerProps.jumpToNextBindingMarker?.(props.row.id)}
          disabled={!props.row.canJumpToNextKey}
          aria-label={`Next marker for ${props.row.label}`}
          style={{ color: COLORS.text }}
        >
          <LucideIcon name="chevrons-right" size={SIZES.iconSizeMd} />
        </button>
      </HoverTooltip>

      <Show
        when={props.rowCreateTargets().length > 0 ||
          props.rowSelectedLaneSegment() !== null}
      >
        <div
          style={{
            width: "1px",
            height: "1rem",
            "background-color": COLORS.border,
            margin: "0 0.08rem",
          }}
        />
      </Show>

      <Show
        when={props.selectedCameraOutputLaneSegment() !== null &&
          props.rowCameraBundleOptions().length > 0}
      >
        <DropdownMenu>
          <HoverTooltip
            text={`Retarget shot bundle | ${props.row.label}`}
            popup
          >
            <DropdownMenu.Trigger
              as="button"
              class={toolbarButton}
              disabled={controllerProps.updateLaneSegment === undefined}
              aria-label={`Retarget bundle for ${props.row.label}`}
              style={{
                width: "auto",
                "max-width": "10rem",
                gap: "0.3rem",
                padding: "0 0.45rem",
                color: COLORS.text,
              }}
            >
              <LucideIcon name="camera" size={SIZES.iconSizeMd} />
              <span
                style={{
                  overflow: "hidden",
                  "text-overflow": "ellipsis",
                  "white-space": "nowrap",
                  "font-size": SIZES.fontXs,
                  "max-width": "7rem",
                }}
              >
                {props.selectedCameraBundleOption()?.label ??
                  props.selectedCameraOutputLaneSegment()?.label}
              </span>
              <LucideIcon name="chevron-down" size={12} />
            </DropdownMenu.Trigger>
          </HoverTooltip>
          <DropdownMenu.Portal>
            <DropdownMenu.Content class="vscode-menu-content">
              <For each={props.rowCameraBundleOptions()}>
                {(option) => (
                  <DropdownMenu.Item
                    class="vscode-menu-item"
                    disabled={controllerProps.updateLaneSegment === undefined}
                    onSelect={() => {
                      const segment = props.selectedCameraOutputLaneSegment();
                      if (
                        segment === null ||
                        controllerProps.updateLaneSegment === undefined
                      ) {
                        return;
                      }
                      controllerProps.updateLaneSegment(segment, {
                        cameraBundleId: option.id,
                      });
                    }}
                  >
                    <span class="vscode-menu-item-icon">
                      <Show
                        when={props.selectedCameraOutputLaneSegment()
                          ?.cameraBundleId === option.id}
                      >
                        <LucideIcon name="check" size={14} />
                      </Show>
                    </span>
                    <span class="vscode-menu-item-label">{option.label}</span>
                  </DropdownMenu.Item>
                )}
              </For>
            </DropdownMenu.Content>
          </DropdownMenu.Portal>
        </DropdownMenu>
      </Show>

      <Show
        when={props.rowSelectedLaneSegment() !== null &&
          controllerProps.updateLaneSegment !== undefined}
      >
        <HoverTooltip
          text={`${
            props.rowSelectedLaneSegment()?.enabled ? "Disable" : "Enable"
          } section | ${props.row.label}`}
          popup
        >
          <button
            type="button"
            class={toolbarButton}
            onClick={() => {
              const segment = props.rowSelectedLaneSegment();
              if (
                segment === null ||
                controllerProps.updateLaneSegment === undefined
              ) {
                return;
              }
              controllerProps.updateLaneSegment(segment, {
                enabled: !segment.enabled,
              });
            }}
            aria-label={`${
              props.rowSelectedLaneSegment()?.enabled ? "Disable" : "Enable"
            } section for ${props.row.label}`}
            style={{ color: COLORS.text }}
          >
            <LucideIcon
              name={props.rowSelectedLaneSegment()?.enabled ? "eye-off" : "eye"}
              size={SIZES.iconSizeMd}
            />
          </button>
        </HoverTooltip>
      </Show>

      <Show when={props.selectedSequenceLaneSegment() !== null}>
        <HoverTooltip text={`Duplicate section | ${props.row.label}`} popup>
          <button
            type="button"
            class={toolbarButton}
            onClick={() => {
              const segment = props.selectedSequenceLaneSegment();
              if (
                segment === null ||
                controllerProps.duplicateLaneSegment === undefined
              ) {
                return;
              }
              controllerProps.duplicateLaneSegment(segment);
            }}
            disabled={controllerProps.duplicateLaneSegment === undefined}
            aria-label={`Duplicate section for ${props.row.label}`}
            style={{ color: COLORS.text }}
          >
            <LucideIcon name="copy" size={SIZES.iconSizeMd} />
          </button>
        </HoverTooltip>
      </Show>

      <Show when={props.selectedSequenceLaneSegment() !== null}>
        <HoverTooltip
          text={props.canSplitSelectedSequenceLaneSegment()
            ? `Split section at playhead | ${props.row.label}`
            : `Playhead must be inside a non-looping section | ${props.row.label}`}
          popup
        >
          <button
            type="button"
            class={toolbarButton}
            onClick={() => {
              const segment = props.selectedSequenceLaneSegment();
              if (
                segment === null ||
                controllerProps.splitLaneSegment === undefined ||
                !props.canSplitSelectedSequenceLaneSegment()
              ) {
                return;
              }
              controllerProps.splitLaneSegment(segment);
            }}
            disabled={controllerProps.splitLaneSegment === undefined ||
              !props.canSplitSelectedSequenceLaneSegment()}
            aria-label={`Split section for ${props.row.label}`}
            style={{ color: COLORS.text }}
          >
            <LucideIcon name="split" size={SIZES.iconSizeMd} />
          </button>
        </HoverTooltip>
      </Show>

      <Show when={props.rowSelectedLaneSegment() !== null}>
        <HoverTooltip text={`Delete section | ${props.row.label}`} popup>
          <button
            type="button"
            class={toolbarButton}
            onClick={() => {
              const segment = props.rowSelectedLaneSegment();
              if (
                segment === null ||
                controllerProps.deleteLaneSegment === undefined
              ) {
                return;
              }
              controllerProps.deleteLaneSegment(segment);
            }}
            aria-label={`Delete section for ${props.row.label}`}
            style={{ color: COLORS.text }}
          >
            <LucideIcon name="trash-2" size={SIZES.iconSizeMd} />
          </button>
        </HoverTooltip>
      </Show>

      <Show
        when={props.row.selectable &&
          (props.rowCreateTargets().length > 0 ||
            props.rowSelectedLaneSegment() !== null)}
      >
        <div
          style={{
            width: "1px",
            height: "1rem",
            "background-color": COLORS.border,
            margin: "0 0.08rem",
          }}
        />
      </Show>

      <Show when={props.row.selectable}>
        <HoverTooltip text={`Add key | ${props.row.label}`} popup>
          <button
            type="button"
            class={toolbarButton}
            onClick={() => controllerProps.addBindingKey?.(props.row.id)}
            disabled={!props.row.canAddKey}
            aria-label={`Add key for ${props.row.label}`}
            style={{ color: COLORS.text }}
          >
            <LucideIcon name="plus" size={SIZES.iconSizeMd} />
          </button>
        </HoverTooltip>

        <HoverTooltip text={`Overwrite key | ${props.row.label}`} popup>
          <button
            type="button"
            class={toolbarButton}
            onClick={() => controllerProps.overwriteBindingKey?.(props.row.id)}
            disabled={!props.row.canOverwriteKey}
            aria-label={`Overwrite key for ${props.row.label}`}
            style={{ color: COLORS.text }}
          >
            <LucideIcon name="pencil" size={SIZES.iconSizeMd} />
          </button>
        </HoverTooltip>

        <HoverTooltip text={`Delete key | ${props.row.label}`} popup>
          <button
            type="button"
            class={toolbarButton}
            onClick={() => controllerProps.deleteBindingKey?.(props.row.id)}
            disabled={!props.row.canDeleteKey}
            aria-label={`Delete key for ${props.row.label}`}
            style={{ color: COLORS.text }}
          >
            <LucideIcon name="trash-2" size={SIZES.iconSizeMd} />
          </button>
        </HoverTooltip>
      </Show>
    </div>
  );
};

const LaneSegment: Component<{
  row: TimelineBindingRow;
  segment: LaneSegmentWithLayout;
  getLaneElement: () => HTMLDivElement | undefined;
}> = (props) => {
  const ctx = useTimelineBarContext();
  const controllerProps = ctx.props;
  const segmentKey = laneSegmentKey(props.segment);
  const segmentSelected = () => ctx.selectedLaneSegmentKey() === segmentKey;
  const activeLaneEditState = () => {
    const result = ctx.laneEditResult();
    const edit = ctx.activeLaneEdit();
    if (
      result === null ||
      edit === null ||
      laneSegmentKey(edit.segment) !== segmentKey
    ) {
      return null;
    }
    return result;
  };
  const segmentEditing = () => activeLaneEditState() !== null;
  const segmentBlocked = () => activeLaneEditState()?.blocked ?? false;
  const segmentSnapped = () => activeLaneEditState()?.snapped ?? false;
  const segmentEditMode = () =>
    segmentEditing() ? ctx.activeLaneEdit()?.mode ?? null : null;
  return (
    <div
      role="group"
      tabIndex={0}
      aria-roledescription="timeline section"
      aria-label={`Timeline section ${props.segment.label} for ${props.row.label}${
        segmentSelected() ? ", selected" : ""
      }`}
      data-selected={segmentSelected() || undefined}
      data-timeline-segment="true"
      data-timeline-row-id={props.row.id}
      data-timeline-row-label={props.row.label}
      data-timeline-segment-kind={props.segment.kind}
      data-timeline-segment-label={props.segment.label}
      data-timeline-track-id={props.segment.trackId}
      data-timeline-section-id={props.segment.sectionId}
      onClick={(event) => {
        event.stopPropagation();
        ctx.selectLaneSegment(props.segment);
        if (props.row.selectable) {
          controllerProps.selectBindingOption?.(props.row.id);
        }
      }}
      onKeyDown={(event) => {
        ctx.handleLaneSegmentKeyDown(
          event,
          props.row,
          props.segment,
          segmentSelected(),
        );
      }}
      onPointerDown={(event) =>
        ctx.beginLaneEdit(
          event,
          props.row,
          props.segment,
          props.getLaneElement(),
          "move",
        )}
      style={{
        position: "absolute",
        left: `${props.segment.leftPercent}%`,
        top: "0.14rem",
        height: "calc(100% - 0.28rem)",
        width: `${props.segment.widthPercent}%`,
        "min-width": "0.55rem",
        overflow: "hidden",
        "border-radius": "0.18rem",
        "z-index": segmentEditing() ? "2" : segmentSelected() ? "1" : "0",
        cursor: controllerProps.updateLaneSegment !== undefined
          ? segmentEditMode() === "move"
            ? "grabbing"
            : segmentEditMode() !== null
            ? "ew-resize"
            : "grab"
          : "default",
        "background-color": segmentBlocked()
          ? "color-mix(in srgb, var(--vscode-inputValidation-errorBorder, #f48771) 20%, transparent)"
          : segmentSnapped()
          ? "color-mix(in srgb, var(--vscode-focusBorder, #007acc) 26%, transparent)"
          : props.segment.active
          ? "color-mix(in srgb, var(--vscode-button-background) 44%, transparent)"
          : props.segment.enabled
          ? "color-mix(in srgb, var(--vscode-inputValidation-infoBorder, #d7ba7d) 22%, transparent)"
          : "color-mix(in srgb, var(--vscode-editorWidget-border) 12%, transparent)",
        outline: segmentBlocked()
          ? "1px solid var(--vscode-inputValidation-errorBorder, #f48771)"
          : segmentSelected()
          ? `1px solid var(--vscode-focusBorder, ${COLORS.primary})`
          : segmentSnapped()
          ? "1px solid var(--vscode-focusBorder, #007acc)"
          : props.segment.active
          ? `1px solid ${COLORS.primary}`
          : props.segment.enabled
          ? `1px solid ${COLORS.border}`
          : `1px dashed ${COLORS.border}`,
        "box-shadow": segmentBlocked()
          ? "0 0 0 1px color-mix(in srgb, var(--vscode-editor-background) 25%, transparent)"
          : segmentSelected() || segmentSnapped()
          ? "0 0 0 1px color-mix(in srgb, var(--vscode-editor-background) 35%, transparent)"
          : "none",
      }}
      title={`${props.segment.label} | ${
        ctx.formatSegmentTime(props.segment.startTime)
      } - ${ctx.formatSegmentTime(props.segment.endTime)}${
        segmentBlocked()
          ? " | Overlaps another section"
          : activeLaneEditState()?.snapTarget != null
          ? ` | Snapped to ${
            activeLaneEditState()!.snapTarget!.source.replaceAll("_", " ")
          }`
          : ""
      }${
        controllerProps.updateLaneSegment === undefined
          ? ""
          : " | Arrow keys move; Alt+right trims start; Ctrl+left trims end"
      }`}
    >
      <Show
        when={segmentSelected() &&
          controllerProps.updateLaneSegment !== undefined}
      >
        <button
          type="button"
          aria-label={`Trim start for ${props.segment.label} in ${props.row.label}`}
          data-timeline-trim-handle="start"
          onClick={(event) => event.stopPropagation()}
          onKeyDown={(event) =>
            ctx.handleLaneTrimHandleKeyDown(
              event,
              props.row,
              props.segment,
              "trim_start",
            )}
          onPointerDown={(event) =>
            ctx.beginLaneEdit(
              event,
              props.row,
              props.segment,
              props.getLaneElement(),
              "trim_start",
            )}
          style={{
            position: "absolute",
            left: "0",
            top: "0",
            bottom: "0",
            width: segmentEditMode() === "trim_start" ? "0.28rem" : "0.22rem",
            border: "none",
            "border-radius": "0",
            cursor: "ew-resize",
            "background-color": segmentEditMode() === "trim_start"
              ? "color-mix(in srgb, var(--vscode-focusBorder, #007acc) 68%, transparent)"
              : "color-mix(in srgb, var(--vscode-focusBorder, #007acc) 22%, transparent)",
            "box-shadow": segmentEditMode() === "trim_start"
              ? "inset -1px 0 0 color-mix(in srgb, var(--vscode-editor-background) 45%, transparent)"
              : "none",
            padding: "0",
            "z-index": "3",
          }}
        />
        <button
          type="button"
          aria-label={`Trim end for ${props.segment.label} in ${props.row.label}`}
          data-timeline-trim-handle="end"
          onClick={(event) => event.stopPropagation()}
          onKeyDown={(event) =>
            ctx.handleLaneTrimHandleKeyDown(
              event,
              props.row,
              props.segment,
              "trim_end",
            )}
          onPointerDown={(event) =>
            ctx.beginLaneEdit(
              event,
              props.row,
              props.segment,
              props.getLaneElement(),
              "trim_end",
            )}
          style={{
            position: "absolute",
            right: "0",
            top: "0",
            bottom: "0",
            width: segmentEditMode() === "trim_end" ? "0.28rem" : "0.22rem",
            border: "none",
            "border-radius": "0",
            cursor: "ew-resize",
            "background-color": segmentEditMode() === "trim_end"
              ? "color-mix(in srgb, var(--vscode-focusBorder, #007acc) 68%, transparent)"
              : "color-mix(in srgb, var(--vscode-focusBorder, #007acc) 22%, transparent)",
            "box-shadow": segmentEditMode() === "trim_end"
              ? "inset 1px 0 0 color-mix(in srgb, var(--vscode-editor-background) 45%, transparent)"
              : "none",
            padding: "0",
            "z-index": "3",
          }}
        />
      </Show>
      <Show when={props.segment.widthPercent >= 8}>
        <span
          style={{
            position: "absolute",
            inset: "0",
            display: "flex",
            "align-items": "center",
            padding: "0 0.25rem",
            overflow: "hidden",
            "text-overflow": "ellipsis",
            "white-space": "nowrap",
            "pointer-events": "none",
            color: segmentBlocked()
              ? COLORS.text
              : segmentSelected() || segmentSnapped()
              ? COLORS.text
              : props.segment.active
              ? COLORS.text
              : COLORS.textDimmed,
            "font-size": "0.62rem",
            "font-family": "var(--viser-typography-fontFamily-mono)",
          }}
        >
          {props.segment.label}
        </span>
      </Show>
    </div>
  );
};
