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

import HoverTooltip from "../../workbench/ui/HoverTooltip.tsx";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { COLORS } from "../../workbench/ui/StyleConstants.ts";
import { t } from "../../workbench/locale.ts";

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
import { formatTimelineFrameCount } from "./timelineDisplay.ts";

export const TimelineLaneEditor: Component = () => {
  const ctx = useTimelineBarContext();
  return (
    <Show when={!ctx.cameraEditorMode() && ctx.hasBindingRowSections()}>
      <Index each={ctx.bindingRowSections()}>
        {(section) => <BindingSection section={section()} />}
      </Index>
    </Show>
  );
};

const BindingSection: Component<{
  section: TimelineBindingRowSection;
}> = (props) => {
  const ctx = useTimelineBarContext();
  const expanded = () => ctx.expandedBindingSectionId() === props.section.id;
  return (
    <>
      <button
        type="button"
        class="rvis-timeline-section"
        onClick={() =>
          ctx.setExpandedBindingSectionId((current) =>
            current === props.section.id ? null : props.section.id
          )}
        aria-expanded={expanded()}
        aria-label={t("Toggle {section} lanes", { section: props.section.label })}
        title={props.section.label}
      >
        <span class="rvis-timeline-section-label">
          <WorkbenchIcon name={expanded() ? "expand_more" : "chevron_right"} />
          <span class="rvis-timeline-label">{props.section.label}</span>
          <span class="rvis-timeline-count">
            {formatTimelineFrameCount(props.section.items.length)}
          </span>
        </span>
        <span class="rvis-timeline-lane" aria-hidden="true" />
      </button>

      <Show when={expanded()}>
        <Index each={props.section.items}>
          {(row) => <BindingRow row={row()} />}
        </Index>
      </Show>
    </>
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
      class="rvis-timeline-track-row"
      data-selected={props.row.selected || undefined}
      data-passive={(props.row.selectable &&
        ctx.props.selectBindingOption !== undefined &&
        !props.row.selected && rowSelectedLaneSegment() === null) || undefined}
    >
      <div class="rvis-timeline-heading">
        <button
          type="button"
          class="rvis-timeline-track-label"
          data-key={props.row.hasKeyAtCurrentTime || undefined}
          disabled={!props.row.selectable || !ctx.props.selectBindingOption}
          onClick={() => ctx.props.selectBindingOption?.(props.row.id)}
          aria-pressed={props.row.selectable && props.row.selected}
          aria-label={props.row.selectable
            ? t("Select {track}", { track: props.row.label })
            : props.row.label}
          title={`${props.row.label} · ${formatBindingRowStatus(props.row)}`}
        >
          <span class="rvis-timeline-label">{props.row.label}</span>
        </button>
        <span class="rvis-timeline-label rvis-timeline-status">
          {formatBindingRowStatus(props.row)}
        </span>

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

      <div
        ref={laneElement}
        class="rvis-timeline-lane"
        aria-label={t("Timeline lane {track}", { track: props.row.label })}
        data-timeline-lane="true"
        data-timeline-row-id={props.row.id}
        data-timeline-row-kind={props.row.rowKind}
        data-timeline-row-label={props.row.label}
        onClick={(event) => {
          if (event.target === event.currentTarget) {
            ctx.setSelectedLaneSegmentKey(null);
          }
        }}
      >
        <Index each={rowLaneSegments()}>
          {(segment) => (
            <LaneSegment
              row={props.row}
              segment={segment()}
              getLaneElement={() => laneElement}
            />
          )}
        </Index>
        <Index
          each={markerPercentsForLane(props.row.markers, ctx.props.duration())}
        >
          {(percent) => (
            <span
              class="rvis-timeline-key"
              style={{ left: `${percent()}%` }}
            />
          )}
        </Index>
      </div>
      <Show when={rowSelectedLaneSegment()} keyed>
        {(segment) => <TimelineSegmentEditor segment={segment} />}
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
      class="rvis-timeline-actions"
      role="group"
      aria-label={t("{track} actions", { track: props.row.label })}
    >
      <Show when={props.rowCreateTargets().length === 1}>
        <HoverTooltip
          text={t("Create section at playhead | {track}", { track: props.row.label })}
          popup
        >
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() => {
              const target = props.rowCreateTargets()[0];
              if (target === undefined || !target.availableAtCurrentTime) {
                return;
              }
              controllerProps.createLaneSection?.(target);
            }}
            disabled={props.availableRowCreateTargets().length === 0 ||
              controllerProps.createLaneSection === undefined}
            aria-label={t("Create section for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon name="add" size="sm" />
          </button>
        </HoverTooltip>
      </Show>

      <Show when={props.rowCreateTargets().length > 1}>
        <DropdownMenu>
          <DropdownMenu.Trigger
            as="button"
            class="rvis-toolbar-button"
            disabled={props.availableRowCreateTargets().length === 0 ||
              controllerProps.createLaneSection === undefined}
            aria-label={t("Create section for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon name="add" size="sm" />
          </DropdownMenu.Trigger>
          <DropdownMenu.Portal mount={ctx.ownerDocument().body}>
            <DropdownMenu.Content class="vscode-menu-content rvis-timeline-menu">
              <For each={props.rowCreateTargets()}>
                {(target) => (
                  <DropdownMenu.Item
                    class="vscode-menu-item"
                    disabled={!target.availableAtCurrentTime ||
                      controllerProps.createLaneSection === undefined}
                    onSelect={() => controllerProps.createLaneSection?.(target)}
                  >
                    <span class="vscode-menu-item-icon">
                      <WorkbenchIcon name="add" size="sm" />
                    </span>
                    <span class="vscode-menu-item-label">{target.label}</span>
                  </DropdownMenu.Item>
                )}
              </For>
            </DropdownMenu.Content>
          </DropdownMenu.Portal>
        </DropdownMenu>
      </Show>

      <Show when={controllerProps.jumpToPreviousBindingMarker}>
        <HoverTooltip text={t("Previous key | {track}", { track: props.row.label })} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() =>
              controllerProps.jumpToPreviousBindingMarker?.(props.row.id)}
            disabled={!props.row.canJumpToPreviousKey}
            aria-label={t("Previous marker for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon name="skip_previous" />
          </button>
        </HoverTooltip>
      </Show>

      <Show when={controllerProps.jumpToNextBindingMarker}>
        <HoverTooltip text={t("Next key | {track}", { track: props.row.label })} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() =>
              controllerProps.jumpToNextBindingMarker?.(props.row.id)}
            disabled={!props.row.canJumpToNextKey}
            aria-label={t("Next marker for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon name="skip_next" />
          </button>
        </HoverTooltip>
      </Show>

      <Show
        when={props.selectedCameraOutputLaneSegment() !== null &&
          props.rowCameraBundleOptions().length > 0}
      >
        <DropdownMenu>
          <HoverTooltip
            text={t("Retarget shot bundle | {track}", { track: props.row.label })}
            popup
          >
            <DropdownMenu.Trigger
              as="button"
              class="rvis-toolbar-button rvis-timeline-picker"
              disabled={controllerProps.updateLaneSegment === undefined}
              aria-label={t("Retarget bundle for {track}", { track: props.row.label })}
            >
              <WorkbenchIcon name="view_in_ar" size="sm" />
              <span class="rvis-timeline-label">
                {props.selectedCameraBundleOption()?.label ??
                  props.selectedCameraOutputLaneSegment()?.label}
              </span>
              <WorkbenchIcon name="expand_more" size="sm" />
            </DropdownMenu.Trigger>
          </HoverTooltip>
          <DropdownMenu.Portal mount={ctx.ownerDocument().body}>
            <DropdownMenu.Content class="vscode-menu-content rvis-timeline-menu">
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
                        <WorkbenchIcon name="check" size="sm" />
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
          text={props.rowSelectedLaneSegment()?.enabled
            ? t("Disable section | {track}", { track: props.row.label })
            : t("Enable section | {track}", { track: props.row.label })}
          popup
        >
          <button
            type="button"
            class="rvis-toolbar-button"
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
            aria-label={props.rowSelectedLaneSegment()?.enabled
              ? t("Disable section for {track}", { track: props.row.label })
              : t("Enable section for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon
              name={props.rowSelectedLaneSegment()?.enabled
                ? "visibility_off"
                : "visibility"}
              size="sm"
            />
          </button>
        </HoverTooltip>
      </Show>

      <Show when={props.selectedSequenceLaneSegment() !== null}>
        <HoverTooltip text={t("Duplicate section | {track}", { track: props.row.label })} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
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
            aria-label={t("Duplicate section for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon name="content_copy" size="sm" />
          </button>
        </HoverTooltip>
      </Show>

      <Show when={props.selectedSequenceLaneSegment() !== null}>
        <HoverTooltip
          text={props.canSplitSelectedSequenceLaneSegment()
            ? t("Split section at playhead | {track}", { track: props.row.label })
            : t("Playhead must be inside a non-looping section | {track}", { track: props.row.label })}
          popup
        >
          <button
            type="button"
            class="rvis-toolbar-button"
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
            aria-label={t("Split section for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon name="splitscreen" size="sm" />
          </button>
        </HoverTooltip>
      </Show>

      <Show when={props.rowSelectedLaneSegment() !== null}>
        <HoverTooltip text={t("Delete section | {track}", { track: props.row.label })} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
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
            disabled={controllerProps.deleteLaneSegment === undefined}
            aria-label={t("Delete section for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon name="delete" size="sm" />
          </button>
        </HoverTooltip>
      </Show>

      <Show when={props.row.selectable && controllerProps.addBindingKey}>
        <HoverTooltip text={t("Add key | {track}", { track: props.row.label })} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() => controllerProps.addBindingKey?.(props.row.id)}
            disabled={!props.row.canAddKey}
            aria-label={t("Add key for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon name="add" size="sm" />
          </button>
        </HoverTooltip>
      </Show>
      <Show when={props.row.selectable && controllerProps.overwriteBindingKey}>
        <HoverTooltip text={t("Overwrite key | {track}", { track: props.row.label })} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() => controllerProps.overwriteBindingKey?.(props.row.id)}
            disabled={!props.row.canOverwriteKey}
            aria-label={t("Overwrite key for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon name="edit" size="sm" />
          </button>
        </HoverTooltip>
      </Show>
      <Show when={props.row.selectable && controllerProps.deleteBindingKey}>
        <HoverTooltip text={t("Delete key | {track}", { track: props.row.label })} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() => controllerProps.deleteBindingKey?.(props.row.id)}
            disabled={!props.row.canDeleteKey}
            aria-label={t("Delete key for {track}", { track: props.row.label })}
          >
            <WorkbenchIcon name="delete" size="sm" />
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
  const segmentSelected = () =>
    ctx.selectedLaneSegmentKey() === laneSegmentKey(props.segment);
  const activeLaneEditState = () => {
    const result = ctx.laneEditResult();
    const edit = ctx.activeLaneEdit();
    if (
      result === null ||
      edit === null ||
      laneSegmentKey(edit.segment) !== laneSegmentKey(props.segment)
    ) {
      return null;
    }
    return result;
  };
  const segmentEditing = () => activeLaneEditState() !== null;
  const segmentBlocked = () => activeLaneEditState()?.blocked ?? false;
  const segmentSnapped = () => activeLaneEditState()?.snapped ?? false;
  const snapHint = () => {
    switch (activeLaneEditState()?.snapTarget?.source) {
      case "frame": return t("Snapped to frame");
      case "marker": return t("Snapped to marker");
      case "section_boundary": return t("Snapped to section boundary");
      case "range_boundary": return t("Snapped to range boundary");
      case "timeline_boundary": return t("Snapped to timeline boundary");
    }
  };
  const segmentEditMode = () =>
    segmentEditing() ? ctx.activeLaneEdit()?.mode ?? null : null;
  return (
    <div
      role="group"
      tabIndex={0}
      aria-roledescription={t("timeline section")}
      aria-label={segmentSelected()
        ? t("Timeline section {section} for {track}, selected", { section: props.segment.label, track: props.row.label })
        : t("Timeline section {section} for {track}", { section: props.segment.label, track: props.row.label })}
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
        left: `min(${props.segment.leftPercent}%, calc(100% - var(--size-swatch)))`,
        top: "var(--space-1)",
        bottom: "var(--space-1)",
        width: `${props.segment.widthPercent}%`,
        "min-width": "var(--size-swatch)",
        overflow: "hidden",
        "border-radius": "var(--radius-s)",
        "touch-action": "none",
        "z-index": segmentEditing() ? "2" : segmentSelected() ? "1" : "0",
        cursor: controllerProps.updateLaneSegment !== undefined
          ? segmentEditMode() === "move"
            ? "grabbing"
            : segmentEditMode() !== null
            ? "ew-resize"
            : "grab"
          : "default",
        "background-color": segmentBlocked()
          ? "var(--vscode-inputValidation-errorBackground)"
          : segmentSelected() || segmentSnapped() || props.segment.active
          ? "color-mix(in srgb, var(--timeline-cursor) 24%, var(--vscode-panel-background))"
          : "var(--vscode-input-background)",
        outline: segmentBlocked()
          ? "var(--border-width) solid var(--vscode-inputValidation-errorBorder)"
          : segmentSelected() || segmentSnapped() || props.segment.active
          ? "var(--border-width) solid var(--timeline-cursor)"
          : props.segment.enabled
          ? "var(--border-width) solid var(--timeline-border)"
          : "var(--border-width) dashed var(--vscode-descriptionForeground)",
      }}
      title={[
        props.segment.label,
        `${ctx.formatSegmentTime(props.segment.startTime)} - ${ctx.formatSegmentTime(props.segment.endTime)}`,
        segmentBlocked() ? t("Overlaps another section") : snapHint(),
        controllerProps.updateLaneSegment &&
        t("Arrow keys move; Alt+right trims start; Ctrl+left trims end"),
      ].filter((part) => part !== undefined).join(" | ")}
    >
      <Show
        when={segmentSelected() &&
          controllerProps.updateLaneSegment !== undefined}
      >
        <button
          type="button"
          aria-label={t("Trim start for {section} in {track}", { section: props.segment.label, track: props.row.label })}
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
            width: "min(var(--space-icon), 35%)",
            cursor: "ew-resize",
            "background-color": "var(--timeline-cursor)",
            opacity: segmentEditMode() === "trim_start" ? 1 : 0.65,
            "z-index": "3",
          }}
        />
        <button
          type="button"
          aria-label={t("Trim end for {section} in {track}", { section: props.segment.label, track: props.row.label })}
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
            width: "min(var(--space-icon), 35%)",
            cursor: "ew-resize",
            "background-color": "var(--timeline-cursor)",
            opacity: segmentEditMode() === "trim_end" ? 1 : 0.65,
            "z-index": "3",
          }}
        />
      </Show>
      <Show when={props.segment.widthPercent >= 8}>
        <span
          class="rvis-timeline-label"
          style={{
            position: "absolute",
            top: "50%",
            left: "var(--space-3)",
            right: "var(--space-3)",
            transform: "translateY(-50%)",
            "pointer-events": "none",
            color: props.segment.enabled ? COLORS.text : COLORS.textDimmed,
            "font-size": "var(--font-small)",
          }}
        >
          {props.segment.label}
        </span>
      </Show>
    </div>
  );
};
