/**
 * Top transport bar for {@link TimelineBar}.
 *
 * Hosts the step / play / pause buttons, the optional binding picker, record
 * mode toggle, keyframe value editor, and the fps / speed / playhead inputs.
 */

import { type Component, For, Index, Show } from "solid-js";
import { DropdownMenu } from "@kobalte/core/dropdown-menu";

import HoverTooltip from "../../solid-components/HoverTooltip.tsx";
import { LucideIcon } from "../../utils/LucideIcon.tsx";
import { COLORS, SIZES } from "../../solid-components/StyleConstants.ts";
import { toolbarButton } from "../../solid-components/ComponentStyles.css.ts";

import { BindingTreeDropdown } from "./BindingTreeDropdown.tsx";
import { useTimelineBarContext } from "./TimelineBarContext.ts";
import {
  formatFpsValue,
  formatSpeedValue,
  handleDraftKeyDown,
} from "./timelineBarHelpers.ts";
import {
  formatInterpolationLabel,
  parseColorHexValue,
  valueEditorInputWidth,
} from "./timelineValueEditor.ts";

export const TimelinePlaybackBar: Component = () => {
  const ctx = useTimelineBarContext();
  const props = ctx.props;

  return (
    <div
      class="viser-timeline-main-row"
      data-camera-mode={ctx.cameraEditorMode() ? "true" : undefined}
      style={{
        display: "grid",
        "align-items": "center",
        gap: SIZES.spacingSm,
      }}
    >
      <div
        style={{
          display: "flex",
          "align-items": "center",
          gap: SIZES.spacingXxs,
          padding: "2px",
          "background-color":
            "color-mix(in srgb, var(--vscode-editorWidget-border) 18%, transparent)",
          border: `1px solid ${COLORS.border}`,
          "border-radius": SIZES.radiusSm,
        }}
      >
        <HoverTooltip text="Step backward  [left arrow]" popup>
          <button
            type="button"
            class={toolbarButton}
            onClick={() => ctx.stepByFrames(-1, 1)}
            style={{ color: COLORS.text }}
            aria-label="Step backward"
          >
            <LucideIcon name="chevron-left" size={SIZES.iconSizeMd} />
          </button>
        </HoverTooltip>

        <Show
          when={props.jumpToPreviousMarker !== undefined &&
            ctx.markerPositions().length > 0}
        >
          <HoverTooltip text="Previous key" popup>
            <button
              type="button"
              class={toolbarButton}
              onClick={() => props.jumpToPreviousMarker?.()}
              style={{ color: COLORS.text }}
              aria-label="Previous key"
            >
              <LucideIcon name="chevrons-left" size={SIZES.iconSizeMd} />
            </button>
          </HoverTooltip>
        </Show>

        <HoverTooltip text={ctx.displayPlaying() ? "Pause" : "Play"} popup>
          <button
            type="button"
            class={toolbarButton}
            onClick={() => ctx.requestPlayback(!ctx.displayPlaying())}
            data-active={ctx.displayPlaying() || undefined}
            aria-pressed={ctx.displayPlaying()}
            style={{ color: COLORS.text }}
            aria-label={ctx.displayPlaying() ? "Pause" : "Play"}
          >
            <Show
              when={ctx.displayPlaying()}
              fallback={<LucideIcon name="play" size={SIZES.iconSizeMd} />}
            >
              <LucideIcon name="pause" size={SIZES.iconSizeMd} />
            </Show>
          </button>
        </HoverTooltip>

        <Show
          when={props.jumpToNextMarker !== undefined &&
            ctx.markerPositions().length > 0}
        >
          <HoverTooltip text="Next key" popup>
            <button
              type="button"
              class={toolbarButton}
              onClick={() => props.jumpToNextMarker?.()}
              style={{ color: COLORS.text }}
              aria-label="Next key"
            >
              <LucideIcon name="chevrons-right" size={SIZES.iconSizeMd} />
            </button>
          </HoverTooltip>
        </Show>

        <HoverTooltip text="Step forward  [right arrow]" popup>
          <button
            type="button"
            class={toolbarButton}
            onClick={() => ctx.stepByFrames(1, 1)}
            style={{ color: COLORS.text }}
            aria-label="Step forward"
          >
            <LucideIcon name="chevron-right" size={SIZES.iconSizeMd} />
          </button>
        </HoverTooltip>
      </div>

      <Show when={!ctx.cameraEditorMode()}>
        <div
          style={{
            display: "flex",
            "align-items": "center",
            gap: "0.45rem",
            "min-width": "0",
            overflow: "hidden",
            color: COLORS.text,
            "white-space": "nowrap",
          }}
        >
          <span style={{ "font-size": SIZES.fontSm, "font-weight": "600" }}>
            {ctx.currentDisplayLabel()}
          </span>
          <span style={{ "font-size": SIZES.fontXs, color: COLORS.textDimmed }}>
            / {ctx.totalDisplayLabel()}
          </span>
        </div>
      </Show>

      <Show
        when={!ctx.cameraEditorMode() &&
          (props.activeBindingLabel !== undefined ||
            props.selectSceneTimeTarget !== undefined ||
            props.addKey !== undefined ||
            props.overwriteKey !== undefined)}
      >
        <div
          style={{
            display: "flex",
            "align-items": "center",
            gap: SIZES.spacingXxs,
            "min-width": "0",
            overflow: "hidden",
          }}
        >
          <Show
            when={props.bindingOptions === undefined &&
              props.selectSceneTimeTarget !== undefined}
          >
            <HoverTooltip text="Select scene time target" popup>
              <button
                type="button"
                class={toolbarButton}
                onClick={() => props.selectSceneTimeTarget?.()}
                aria-label="Select scene time target"
                style={{ color: COLORS.text }}
              >
                <LucideIcon name="clock" size={SIZES.iconSizeMd} />
              </button>
            </HoverTooltip>
          </Show>

          <Show
            when={props.bindingOptions !== undefined &&
              props.selectBindingOption !== undefined &&
              props.activeBindingLabel?.()}
            fallback={
              <Show when={props.activeBindingLabel?.()}>
                <div
                  style={{
                    "min-width": "0",
                    "max-width": "18rem",
                    height: "var(--viser-component-toolbar-buttonSize)",
                    display: "inline-flex",
                    "align-items": "center",
                    padding: "0 0.55rem",
                    border: `1px solid ${COLORS.border}`,
                    "border-radius": SIZES.radiusSm,
                    "background-color":
                      "color-mix(in srgb, var(--vscode-editorWidget-border) 10%, transparent)",
                    color: COLORS.textDimmed,
                    "font-size": SIZES.fontXs,
                    "font-family": "var(--viser-typography-fontFamily-mono)",
                    overflow: "hidden",
                    "text-overflow": "ellipsis",
                    "white-space": "nowrap",
                  }}
                  title={props.activeBindingLabel?.() ?? undefined}
                >
                  {props.activeBindingLabel?.()}
                </div>
              </Show>
            }
          >
            <BindingTreeDropdown />
          </Show>

          <Show when={props.toggleRecordArmed !== undefined}>
            <HoverTooltip
              text={ctx.recordArmed()
                ? "Record mode armed. Value edits add or overwrite keys at the playhead."
                : "Arm record mode to let value edits create a key at the playhead."}
              popup
            >
              <button
                type="button"
                class={toolbarButton}
                data-active={ctx.recordArmed() || undefined}
                onClick={() => props.toggleRecordArmed?.()}
                aria-pressed={ctx.recordArmed()}
                aria-label={ctx.recordArmed()
                  ? "Disarm record mode"
                  : "Arm record mode"}
                style={{
                  width: "auto",
                  gap: "0.4rem",
                  padding: "0 0.55rem",
                  border: `1px solid ${
                    ctx.recordArmed()
                      ? "color-mix(in srgb, var(--vscode-errorForeground) 65%, transparent)"
                      : COLORS.border
                  }`,
                  "background-color": ctx.recordArmed()
                    ? "color-mix(in srgb, var(--vscode-errorForeground) 16%, transparent)"
                    : "color-mix(in srgb, var(--vscode-editorWidget-border) 10%, transparent)",
                  color: ctx.recordArmed()
                    ? "var(--vscode-errorForeground)"
                    : COLORS.textDimmed,
                  "font-size": SIZES.fontXs,
                  "font-family": "var(--viser-typography-fontFamily-mono)",
                }}
                title={ctx.recordHint() ?? undefined}
              >
                <span
                  style={{
                    width: "0.46rem",
                    height: "0.46rem",
                    "border-radius": SIZES.radiusFull,
                    "background-color": ctx.recordArmed()
                      ? "var(--vscode-errorForeground)"
                      : "color-mix(in srgb, var(--vscode-errorForeground) 22%, transparent)",
                    "box-shadow": ctx.recordArmed()
                      ? "0 0 0 1px color-mix(in srgb, var(--vscode-editor-background) 55%, transparent)"
                      : "none",
                  }}
                />
                <span>REC</span>
              </button>
            </HoverTooltip>
          </Show>

          <Show when={ctx.recordHint() !== null}>
            <div
              style={{
                height: "var(--viser-component-toolbar-buttonSize)",
                display: "inline-flex",
                "align-items": "center",
                padding: "0 0.5rem",
                border: `1px solid ${COLORS.border}`,
                "border-radius": SIZES.radiusSm,
                "background-color":
                  "color-mix(in srgb, var(--vscode-editorWidget-border) 8%, transparent)",
                color: COLORS.textDimmed,
                "font-size": "0.68rem",
                "font-family": "var(--viser-typography-fontFamily-mono)",
                "white-space": "nowrap",
              }}
              title={ctx.recordHint() ?? undefined}
            >
              {ctx.recordHint()}
            </div>
          </Show>

          <Show
            when={props.setKeyframeValue !== undefined &&
              ctx.activeBindingEditorKind() !== null}
          >
            <Show
              when={ctx.activeBindingEditorKind() === "enum" &&
                ctx.enumValueTriggerLabel() !== null}
              fallback={
                <Show
                  when={ctx.activeBindingEditorKind() === "boolean"}
                  fallback={
                    <Show when={ctx.valueEditorHasInlineInputs()}>
                      <ValueEditorInline />
                    </Show>
                  }
                >
                  <BoolValueDropdown />
                </Show>
              }
            >
              <EnumValueDropdown />
            </Show>
          </Show>

          <Show
            when={props.setKeyframeInterpolation !== undefined &&
              ctx.activeKeyframeInterpolation() !== null &&
              ctx.activeKeyframeInterpolationOptions().length > 1 &&
              ctx.interpolationTriggerLabel() !== null}
          >
            <InterpolationDropdown />
          </Show>

          <Show when={props.addKey !== undefined}>
            <HoverTooltip text="Add key at playhead" popup>
              <button
                type="button"
                class={toolbarButton}
                onClick={() => props.addKey?.()}
                disabled={props.canAddKey !== undefined && !props.canAddKey()}
                aria-label="Add key at playhead"
                style={{ color: COLORS.text }}
              >
                <LucideIcon name="plus" size={SIZES.iconSizeMd} />
              </button>
            </HoverTooltip>
          </Show>

          <Show when={props.overwriteKey !== undefined}>
            <HoverTooltip text="Overwrite key at playhead" popup>
              <button
                type="button"
                class={toolbarButton}
                onClick={() => props.overwriteKey?.()}
                disabled={props.canOverwriteKey !== undefined &&
                  !props.canOverwriteKey()}
                aria-label="Overwrite key at playhead"
                style={{ color: COLORS.text }}
              >
                <LucideIcon name="pencil" size={SIZES.iconSizeMd} />
              </button>
            </HoverTooltip>
          </Show>

          <Show when={props.deleteKey !== undefined}>
            <HoverTooltip text="Delete key at playhead" popup>
              <button
                type="button"
                class={toolbarButton}
                onClick={() => props.deleteKey?.()}
                disabled={props.canDeleteKey !== undefined &&
                  !props.canDeleteKey()}
                aria-label="Delete key at playhead"
                style={{ color: COLORS.text }}
              >
                <LucideIcon name="trash-2" size={SIZES.iconSizeMd} />
              </button>
            </HoverTooltip>
          </Show>
        </div>
      </Show>

      <Show when={ctx.cameraEditorMode() && props.addKey !== undefined}>
        <div
          style={{
            display: "flex",
            "align-items": "center",
            gap: SIZES.spacingXxs,
            "min-width": "max-content",
          }}
        >
          <HoverTooltip text="Add camera key at playhead" popup>
            <button
              type="button"
              class={toolbarButton}
              onClick={() => props.addKey?.()}
              disabled={props.canAddKey !== undefined && !props.canAddKey()}
              aria-label="Add camera key at playhead"
              style={{ color: COLORS.text }}
            >
              <LucideIcon name="plus" size={SIZES.iconSizeMd} />
            </button>
          </HoverTooltip>

          <Show when={props.overwriteKey !== undefined}>
            <HoverTooltip text="Overwrite camera key at playhead" popup>
              <button
                type="button"
                class={toolbarButton}
                onClick={() => props.overwriteKey?.()}
                disabled={props.canOverwriteKey !== undefined &&
                  !props.canOverwriteKey()}
                aria-label="Overwrite camera key at playhead"
                style={{ color: COLORS.text }}
              >
                <LucideIcon name="pencil" size={SIZES.iconSizeMd} />
              </button>
            </HoverTooltip>
          </Show>

          <Show
            when={props.deleteKey !== undefined &&
              (props.canDeleteKey?.() ?? true)}
          >
            <HoverTooltip text="Delete camera key at playhead" popup>
              <button
                type="button"
                class={toolbarButton}
                onClick={() => props.deleteKey?.()}
                aria-label="Delete camera key at playhead"
                style={{ color: COLORS.text }}
              >
                <LucideIcon name="trash-2" size={SIZES.iconSizeMd} />
              </button>
            </HoverTooltip>
          </Show>
        </div>
      </Show>

      <PlaybackFields />
    </div>
  );
};

const ValueEditorInline: Component = () => {
  const ctx = useTimelineBarContext();
  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        gap: "0.3rem",
        height: "var(--viser-component-toolbar-buttonSize)",
        padding: "0 0.4rem",
        border: `1px solid ${COLORS.border}`,
        "border-radius": SIZES.radiusSm,
        "background-color":
          "color-mix(in srgb, var(--vscode-editorWidget-border) 10%, transparent)",
        opacity: ctx.canSetKeyframeValue() ? 1 : 0.7,
      }}
    >
      <Show when={ctx.valueEditorUsesColorChannels()}>
        <input
          type="color"
          disabled={!ctx.canSetKeyframeValue()}
          aria-label="Set keyframe color"
          value={ctx.colorEditorHexValue()}
          onInput={(event) => {
            const rgb = parseColorHexValue(event.currentTarget.value);
            if (rgb === null) {
              return;
            }
            ctx.setValueDraft(rgb.map((item) => `${item}`));
          }}
          style={{
            width: "1rem",
            height: "1rem",
            padding: "0",
            border: "none",
            "border-radius": SIZES.radiusXs,
            "background-color": "transparent",
          }}
        />
      </Show>
      <Index each={ctx.valueEditorFieldSet()}>
        {(label, index) => (
          <>
            <Show when={ctx.valueEditorFieldSet().length > 0}>
              <span
                style={{
                  "font-size": "0.68rem",
                  "font-family": "var(--viser-typography-fontFamily-mono)",
                  color: COLORS.textDimmed,
                  "text-transform": "uppercase",
                }}
              >
                {label()}
              </span>
            </Show>
            <input
              type={ctx.valueEditorUsesTextInput() ? "text" : "number"}
              inputMode={ctx.valueEditorUsesTextInput() ? "text" : "decimal"}
              step={ctx.valueEditorUsesColorChannels() ? 1 : "any"}
              min={ctx.valueEditorUsesColorChannels() ? 0 : undefined}
              max={ctx.valueEditorUsesColorChannels() ? 255 : undefined}
              disabled={!ctx.canSetKeyframeValue()}
              value={ctx.valueEditorDraft()[index] ?? ""}
              placeholder={label()}
              onInput={(event) =>
                ctx.updateValueDraftEntry(
                  index,
                  event.currentTarget.value,
                )}
              onKeyDown={(event) =>
                handleDraftKeyDown(
                  event,
                  ctx.commitValueDraft,
                  ctx.cancelValueDraft,
                )}
              style={{
                width: ctx.valueEditorFieldSet().length === 0
                  ? valueEditorInputWidth(ctx.activeBindingEditorKind())
                  : valueEditorInputWidth(ctx.activeBindingEditorKind()),
                height: "1.2rem",
                padding: "0 0.2rem",
                border: "none",
                outline: "none",
                "border-radius": SIZES.radiusXs,
                "font-size": SIZES.fontXs,
                "font-family": "var(--viser-typography-fontFamily-mono)",
                "text-align": ctx.valueEditorUsesTextInput() ? "left" : "right",
                "background-color": "var(--vscode-input-background)",
                color: COLORS.text,
              }}
            />
          </>
        )}
      </Index>
      <Show when={ctx.valueEditorFieldSet().length === 0}>
        <input
          type={ctx.valueEditorUsesTextInput() ? "text" : "number"}
          inputMode={ctx.valueEditorUsesTextInput() ? "text" : "decimal"}
          step={ctx.valueEditorUsesColorChannels() ? 1 : "any"}
          min={ctx.valueEditorUsesColorChannels() ? 0 : undefined}
          max={ctx.valueEditorUsesColorChannels() ? 255 : undefined}
          disabled={!ctx.canSetKeyframeValue()}
          value={ctx.valueEditorDraft()[0] ?? ""}
          placeholder="Value"
          onInput={(event) =>
            ctx.updateValueDraftEntry(0, event.currentTarget.value)}
          onKeyDown={(event) =>
            handleDraftKeyDown(
              event,
              ctx.commitValueDraft,
              ctx.cancelValueDraft,
            )}
          style={{
            width: valueEditorInputWidth(ctx.activeBindingEditorKind()),
            height: "1.2rem",
            padding: "0 0.3rem",
            border: "none",
            outline: "none",
            "border-radius": SIZES.radiusXs,
            "font-size": SIZES.fontXs,
            "font-family": "var(--viser-typography-fontFamily-mono)",
            "text-align": ctx.valueEditorUsesTextInput() ? "left" : "right",
            "background-color": "var(--vscode-input-background)",
            color: COLORS.text,
          }}
        />
      </Show>
      <HoverTooltip text="Set keyframe value" popup>
        <button
          type="button"
          class={toolbarButton}
          onClick={ctx.commitValueDraft}
          disabled={!ctx.canSetKeyframeValue()}
          aria-label="Set keyframe value"
          style={{ color: COLORS.text }}
        >
          <LucideIcon name="check" size={SIZES.iconSizeMd} />
        </button>
      </HoverTooltip>
    </div>
  );
};

const BoolValueDropdown: Component = () => {
  const ctx = useTimelineBarContext();
  const props = ctx.props;
  return (
    <DropdownMenu open={ctx.boolMenuOpen()} onOpenChange={ctx.setBoolMenuOpen}>
      <DropdownMenu.Trigger
        as="button"
        class={toolbarButton}
        data-active={ctx.boolMenuOpen() || undefined}
        disabled={!ctx.canSetKeyframeValue()}
        aria-label="Set keyframe boolean value"
        style={{
          width: "auto",
          gap: "0.35rem",
          padding: "0 0.55rem",
          border: `1px solid ${COLORS.border}`,
          "background-color":
            "color-mix(in srgb, var(--vscode-editorWidget-border) 10%, transparent)",
          color: typeof ctx.activeBindingValue() === "boolean"
            ? COLORS.text
            : COLORS.textDimmed,
          "font-size": SIZES.fontXs,
          "font-family": "var(--viser-typography-fontFamily-mono)",
        }}
        title={ctx.boolValueTriggerLabel()}
      >
        <span>{ctx.boolValueTriggerLabel()}</span>
        <LucideIcon name="chevron-down" size={12} />
      </DropdownMenu.Trigger>

      <DropdownMenu.Portal>
        <DropdownMenu.Content
          class="vscode-menu-content"
          style={{ "min-width": "120px" }}
        >
          <Index each={[true, false] as const}>
            {(value) => (
              <DropdownMenu.Item
                class="vscode-menu-item"
                onSelect={() => {
                  props.setKeyframeValue?.(value());
                  ctx.setBoolMenuOpen(false);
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
                  <Show when={ctx.activeBindingValue() === value()}>
                    <LucideIcon name="check" size={14} />
                  </Show>
                </span>
                <span class="vscode-menu-item-label">
                  {value() ? "True" : "False"}
                </span>
              </DropdownMenu.Item>
            )}
          </Index>
        </DropdownMenu.Content>
      </DropdownMenu.Portal>
    </DropdownMenu>
  );
};

const EnumValueDropdown: Component = () => {
  const ctx = useTimelineBarContext();
  const props = ctx.props;
  return (
    <DropdownMenu open={ctx.enumMenuOpen()} onOpenChange={ctx.setEnumMenuOpen}>
      <DropdownMenu.Trigger
        as="button"
        class={toolbarButton}
        data-active={ctx.enumMenuOpen() || undefined}
        disabled={!ctx.canSetKeyframeValue()}
        aria-label="Set keyframe value"
        style={(() => {
          const hasValue = ctx.activeBindingEnumValue() !== null;
          return {
            width: "auto",
            "max-width": "9rem",
            gap: "0.35rem",
            padding: "0 0.55rem",
            border: `1px solid ${COLORS.border}`,
            "background-color":
              "color-mix(in srgb, var(--vscode-editorWidget-border) 10%, transparent)",
            color: hasValue ? COLORS.text : COLORS.textDimmed,
            "font-size": SIZES.fontXs,
            "font-family": "var(--viser-typography-fontFamily-mono)",
          };
        })()}
        title={ctx.enumValueTriggerLabel() ?? undefined}
      >
        <span
          style={{
            "min-width": "0",
            overflow: "hidden",
            "text-overflow": "ellipsis",
            "white-space": "nowrap",
          }}
        >
          {ctx.enumValueTriggerLabel()}
        </span>
        <LucideIcon name="chevron-down" size={12} />
      </DropdownMenu.Trigger>

      <DropdownMenu.Portal>
        <DropdownMenu.Content
          class="vscode-menu-content"
          style={{ "min-width": "160px" }}
        >
          <Index each={ctx.activeBindingEnumValues() ?? []}>
            {(value) => (
              <DropdownMenu.Item
                class="vscode-menu-item"
                onSelect={() => {
                  props.setKeyframeValue?.(value());
                  ctx.setEnumMenuOpen(false);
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
                  <Show when={ctx.activeBindingEnumValue() === value()}>
                    <LucideIcon name="check" size={14} />
                  </Show>
                </span>
                <span class="vscode-menu-item-label">{value()}</span>
              </DropdownMenu.Item>
            )}
          </Index>
        </DropdownMenu.Content>
      </DropdownMenu.Portal>
    </DropdownMenu>
  );
};

const InterpolationDropdown: Component = () => {
  const ctx = useTimelineBarContext();
  const props = ctx.props;
  return (
    <DropdownMenu
      open={ctx.interpolationMenuOpen()}
      onOpenChange={ctx.setInterpolationMenuOpen}
    >
      <DropdownMenu.Trigger
        as="button"
        class={toolbarButton}
        data-active={ctx.interpolationMenuOpen() || undefined}
        aria-label="Set keyframe interpolation"
        style={{
          width: "auto",
          gap: "0.35rem",
          padding: "0 0.55rem",
          border: `1px solid ${COLORS.border}`,
          "background-color":
            "color-mix(in srgb, var(--vscode-editorWidget-border) 10%, transparent)",
          color: COLORS.textDimmed,
          "font-size": SIZES.fontXs,
          "font-family": "var(--viser-typography-fontFamily-mono)",
        }}
        title="Set keyframe interpolation"
      >
        <span>{ctx.interpolationTriggerLabel()}</span>
        <LucideIcon name="chevron-down" size={12} />
      </DropdownMenu.Trigger>

      <DropdownMenu.Portal>
        <DropdownMenu.Content
          class="vscode-menu-content"
          style={{ "min-width": "140px" }}
        >
          <Index each={ctx.activeKeyframeInterpolationOptions()}>
            {(interpolation) => (
              <DropdownMenu.Item
                class="vscode-menu-item"
                onSelect={() => {
                  props.setKeyframeInterpolation?.(interpolation());
                  ctx.setInterpolationMenuOpen(false);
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
                    when={ctx.activeKeyframeInterpolation() === interpolation()}
                  >
                    <LucideIcon name="check" size={14} />
                  </Show>
                </span>
                <span class="vscode-menu-item-label">
                  {formatInterpolationLabel(interpolation())}
                </span>
              </DropdownMenu.Item>
            )}
          </Index>
        </DropdownMenu.Content>
      </DropdownMenu.Portal>
    </DropdownMenu>
  );
};

const PlaybackFields: Component = () => {
  const ctx = useTimelineBarContext();
  return (
    <div
      class="viser-timeline-fields"
      style={{
        display: "flex",
        "align-items": "center",
        gap: SIZES.spacingXs,
        "min-width": "0",
        overflow: "hidden",
        "justify-content": "flex-end",
      }}
    >
      <div
        style={{
          display: "flex",
          "align-items": "center",
          gap: "0.35rem",
          height: "1.55rem",
          padding: "0 0.35rem",
          border: ctx.fpsInputInvalid()
            ? "1px solid var(--vscode-inputValidation-errorBorder, #f48771)"
            : `1px solid ${COLORS.border}`,
          "border-radius": SIZES.radiusXs,
          "background-color": "var(--vscode-input-background)",
        }}
      >
        <input
          type="number"
          aria-label="Set timeline frames per second"
          aria-invalid={ctx.fpsInputInvalid()}
          value={ctx.fpsInputDraft() ?? formatFpsValue(ctx.displayFps())}
          step={0.001}
          min={0.001}
          onFocus={() => ctx.setFpsInputDraft(formatFpsValue(ctx.displayFps()))}
          onInput={(event) => {
            ctx.setFpsInputInvalid(false);
            ctx.setFpsInputDraft(event.currentTarget.value);
          }}
          onKeyDown={(event) =>
            handleDraftKeyDown(event, ctx.commitFpsInput, ctx.cancelFpsInput)}
          onBlur={ctx.commitFpsInput}
          style={{
            width: "3.4rem",
            height: "100%",
            padding: "0",
            border: "none",
            outline: "none",
            "font-family": "monospace",
            "text-align": "right",
            "font-size": SIZES.fontXs,
            "background-color": "transparent",
            color: COLORS.text,
          }}
        />
        <span
          style={{
            "font-size": SIZES.fontXs,
            color: COLORS.textDimmed,
            "font-family": "monospace",
            "white-space": "nowrap",
          }}
        >
          fps
        </span>
      </div>
      <div
        style={{
          display: "flex",
          "align-items": "center",
          gap: "0.35rem",
          height: "1.55rem",
          padding: "0 0.35rem",
          border: ctx.speedInputInvalid()
            ? "1px solid var(--vscode-inputValidation-errorBorder, #f48771)"
            : `1px solid ${COLORS.border}`,
          "border-radius": SIZES.radiusXs,
          "background-color": "var(--vscode-input-background)",
        }}
      >
        <input
          type="number"
          aria-label="Set timeline playback speed"
          aria-invalid={ctx.speedInputInvalid()}
          value={ctx.speedInputDraft() ?? formatSpeedValue(ctx.displaySpeed())}
          step={0.05}
          min={0}
          onFocus={() =>
            ctx.setSpeedInputDraft(formatSpeedValue(ctx.displaySpeed()))}
          onInput={(event) => {
            ctx.setSpeedInputInvalid(false);
            ctx.setSpeedInputDraft(event.currentTarget.value);
          }}
          onKeyDown={(event) =>
            handleDraftKeyDown(
              event,
              ctx.commitSpeedInput,
              ctx.cancelSpeedInput,
            )}
          onBlur={ctx.commitSpeedInput}
          style={{
            width: "3.4rem",
            height: "100%",
            padding: "0",
            border: "none",
            outline: "none",
            "font-family": "monospace",
            "text-align": "right",
            "font-size": SIZES.fontXs,
            "background-color": "transparent",
            color: COLORS.text,
          }}
        />
        <span
          style={{
            "font-size": SIZES.fontXs,
            color: COLORS.textDimmed,
            "font-family": "monospace",
            "white-space": "nowrap",
          }}
        >
          speed
        </span>
      </div>
      <div
        style={{
          height: "1.55rem",
          display: "flex",
          "align-items": "center",
          gap: "0.35rem",
          padding: "0 0.35rem",
          border: ctx.playheadInputInvalid()
            ? "1px solid var(--vscode-inputValidation-errorBorder, #f48771)"
            : `1px solid ${COLORS.border}`,
          "border-radius": SIZES.radiusXs,
          "background-color": "var(--vscode-input-background)",
        }}
      >
        <input
          type="text"
          aria-label="Set timeline playhead"
          aria-invalid={ctx.playheadInputInvalid()}
          inputMode={ctx.playheadInputMode()}
          value={ctx.playheadInputDraft() ?? ctx.currentDisplayLabel()}
          spellcheck={false}
          onFocus={() => ctx.setPlayheadInputDraft(ctx.currentDisplayLabel())}
          onInput={(event) => {
            ctx.setPlayheadInputInvalid(false);
            ctx.setPlayheadInputDraft(event.currentTarget.value);
          }}
          onKeyDown={(event) =>
            handleDraftKeyDown(
              event,
              ctx.commitPlayheadInput,
              ctx.cancelPlayheadInput,
            )}
          onBlur={ctx.commitPlayheadInput}
          style={{
            width: ctx.playheadInputWidth(),
            height: "100%",
            padding: "0",
            border: "none",
            outline: "none",
            "font-family": "monospace",
            "text-align": "right",
            "font-size": SIZES.fontXs,
            "background-color": "transparent",
            color: COLORS.text,
          }}
        />
        <span
          style={{
            "font-size": SIZES.fontXs,
            color: COLORS.textDimmed,
            "font-family": "monospace",
            "white-space": "nowrap",
          }}
        >
          / {ctx.totalDisplayLabel()}
        </span>
      </div>
    </div>
  );
};
