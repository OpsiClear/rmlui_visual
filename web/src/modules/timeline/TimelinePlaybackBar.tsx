/**
 * Top transport bar for {@link TimelineBar}.
 *
 * Hosts the step / play / pause buttons, the optional binding picker, record
 * mode toggle, keyframe value editor, and the fps / speed / playhead inputs.
 */

import { type Component, Index, Show } from "solid-js";
import { DropdownMenu } from "@kobalte/core/dropdown-menu";

import HoverTooltip from "../../workbench/ui/HoverTooltip.tsx";
import { t } from "../../workbench/locale.ts";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";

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
  const addKeyLabel = () => ctx.cameraEditorMode() ? t("Add camera key at playhead") : t("Add key at playhead");
  const overwriteKeyLabel = () => ctx.cameraEditorMode()
    ? t("Overwrite camera key at playhead")
    : t("Overwrite key at playhead");
  const deleteKeyLabel = () => ctx.cameraEditorMode()
    ? t("Delete camera key at playhead")
    : t("Delete key at playhead");

  return (
    <div class="rvis-timeline-main-row">
      <div class="rvis-timeline-actions" role="group" aria-label={t("Playback")}>
        <Show
          when={props.jumpToPreviousMarker !== undefined &&
            ctx.markerPositions().length > 0}
        >
          <HoverTooltip text={t("Previous key")} popup>
            <button
              type="button"
              class="rvis-toolbar-button"
              onClick={() => props.jumpToPreviousMarker?.()}
              aria-label={t("Previous key")}
            >
              <WorkbenchIcon name="skip_previous" size="sm" />
            </button>
          </HoverTooltip>
        </Show>

        <HoverTooltip text={t("Step backward [Left Arrow]")} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() => ctx.stepByFrames(-1, 1)}
            aria-label={t("Step backward")}
          >
            <WorkbenchIcon name="chevron_left" size="sm" />
          </button>
        </HoverTooltip>

        <HoverTooltip text={ctx.displayPlaying() ? t("Pause") : t("Play")} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() => ctx.requestPlayback(!ctx.displayPlaying())}
            disabled={!ctx.displayPlaying() && props.canPlay?.() === false}
            data-active={ctx.displayPlaying() || undefined}
            aria-pressed={ctx.displayPlaying()}
            aria-label={ctx.displayPlaying() ? t("Pause") : t("Play")}
          >
            <WorkbenchIcon name={ctx.displayPlaying() ? "pause" : "play_arrow"} />
          </button>
        </HoverTooltip>

        <HoverTooltip text={t("Step forward [Right Arrow]")} popup>
          <button
            type="button"
            class="rvis-toolbar-button"
            onClick={() => ctx.stepByFrames(1, 1)}
            aria-label={t("Step forward")}
          >
            <WorkbenchIcon name="chevron_right" size="sm" />
          </button>
        </HoverTooltip>

        <Show
          when={props.jumpToNextMarker !== undefined &&
            ctx.markerPositions().length > 0}
        >
          <HoverTooltip text={t("Next key")} popup>
            <button
              type="button"
              class="rvis-toolbar-button"
              onClick={() => props.jumpToNextMarker?.()}
              aria-label={t("Next key")}
            >
              <WorkbenchIcon name="skip_next" size="sm" />
            </button>
          </HoverTooltip>
        </Show>

        <Show when={props.toggleLoop}>
          <HoverTooltip text={t("Loop playback")} popup>
            <button
              type="button"
              class="rvis-toolbar-button"
              onClick={() => props.toggleLoop?.()}
              data-active={props.loop() || undefined}
              aria-pressed={props.loop()}
              aria-label={t("Loop playback")}
            >
              <WorkbenchIcon name="repeat" />
            </button>
          </HoverTooltip>
        </Show>
      </div>

      <PlaybackFields />

      <Show
        when={props.addKey || props.overwriteKey || props.deleteKey ||
          (!ctx.cameraEditorMode() &&
            (props.activeBindingLabel?.() || props.selectSceneTimeTarget ||
              props.selectBindingOption || props.toggleRecordArmed ||
              props.setKeyframeValue || props.setKeyframeInterpolation))}
      >
        <div class="rvis-timeline-editing" role="group" aria-label={t("Keyframes")}>
          <Show when={!ctx.cameraEditorMode()}>
            <Show
              when={props.bindingOptions === undefined &&
                props.selectSceneTimeTarget !== undefined}
            >
              <HoverTooltip text={t("Select scene time target")} popup>
                <button
                  type="button"
                  class="rvis-toolbar-button"
                  onClick={() => props.selectSceneTimeTarget?.()}
                  aria-label={t("Select scene time target")}
                >
                  <WorkbenchIcon name="history" />
                </button>
              </HoverTooltip>
            </Show>
            <Show
              when={props.selectBindingOption && props.bindingOptions &&
                (props.activeBindingLabel?.() || props.bindingOptions().length)}
              fallback={
                <Show when={props.activeBindingLabel?.()}>
                  <span
                    class="rvis-timeline-label rvis-timeline-target"
                    title={props.activeBindingLabel?.() ?? undefined}
                  >
                    {props.activeBindingLabel?.()}
                  </span>
                </Show>
              }
            >
              <BindingTreeDropdown />
            </Show>
          </Show>

          <div class="rvis-timeline-actions">
            <Show when={!ctx.cameraEditorMode() && props.toggleRecordArmed}>
              <HoverTooltip
                text={ctx.recordHint() ?? (ctx.recordArmed()
                  ? t("Disarm record mode")
                  : t("Arm record mode to key value edits at the playhead"))}
                popup
              >
                <button
                  type="button"
                  class="rvis-toolbar-button rvis-timeline-record"
                  data-active={ctx.recordArmed() || undefined}
                  onClick={() => props.toggleRecordArmed?.()}
                  aria-pressed={ctx.recordArmed()}
                  aria-label={ctx.recordArmed()
                    ? t("Disarm record mode")
                    : t("Arm record mode")}
                >
                  {t("REC")}
                </button>
              </HoverTooltip>
            </Show>
            <Show when={props.addKey}>
              <HoverTooltip text={addKeyLabel()} popup>
                <button
                  type="button"
                  class="rvis-toolbar-button"
                  onClick={() => props.addKey?.()}
                  disabled={props.canAddKey?.() === false}
                  aria-label={addKeyLabel()}
                >
                  <WorkbenchIcon name="add" />
                </button>
              </HoverTooltip>
            </Show>

            <Show when={props.overwriteKey}>
              <HoverTooltip text={overwriteKeyLabel()} popup>
                <button
                  type="button"
                  class="rvis-toolbar-button"
                  onClick={() => props.overwriteKey?.()}
                  disabled={props.canOverwriteKey?.() === false}
                  aria-label={overwriteKeyLabel()}
                >
                  <WorkbenchIcon name="edit" />
                </button>
              </HoverTooltip>
            </Show>

            <Show
              when={props.deleteKey &&
                (!ctx.cameraEditorMode() || props.canDeleteKey?.() !== false)}
            >
              <HoverTooltip text={deleteKeyLabel()} popup>
                <button
                  type="button"
                  class="rvis-toolbar-button"
                  onClick={() => props.deleteKey?.()}
                  disabled={props.canDeleteKey?.() === false}
                  aria-label={deleteKeyLabel()}
                >
                  <WorkbenchIcon name="delete" />
                </button>
              </HoverTooltip>
            </Show>
          </div>

          <Show when={!ctx.cameraEditorMode()}>
            <Show
              when={props.setKeyframeValue !== undefined &&
                ctx.activeBindingEditorKind() !== null}
            >
              <Show
                when={ctx.canSetKeyframeValue() ||
                  ctx.activeBindingValue() !== null ||
                  ctx.activeBindingEnumValue() !== null}
                fallback={
                  <span class="rvis-timeline-hint">{t("No key at playhead")}</span>
                }
              >
                <Show
                  when={ctx.activeBindingEditorKind() === "enum" &&
                    ctx.enumValueTriggerLabel() !== null}
                >
                  <EnumValueDropdown />
                </Show>
                <Show when={ctx.activeBindingEditorKind() === "boolean"}>
                  <BoolValueDropdown />
                </Show>
                <Show when={ctx.valueEditorHasInlineInputs()}>
                  <ValueEditorInline />
                </Show>
              </Show>
            </Show>

            <Show
              when={props.setKeyframeInterpolation !== undefined &&
                ctx.activeKeyframeInterpolation() !== null &&
                ctx.activeKeyframeInterpolationOptions().length > 1}
            >
              <InterpolationDropdown />
            </Show>
            <Show when={ctx.recordHint()}>
              <span class="rvis-timeline-hint">{ctx.recordHint()}</span>
            </Show>
          </Show>
        </div>
      </Show>
    </div>
  );
};

const ValueEditorInline: Component = () => {
  const ctx = useTimelineBarContext();
  return (
    <div class="rvis-timeline-values">
      <Show when={ctx.valueEditorUsesColorChannels()}>
        <input
          type="color"
          disabled={!ctx.canSetKeyframeValue()}
          aria-label={t("Set keyframe color")}
          value={ctx.colorEditorHexValue()}
          onInput={(event) => {
            const rgb = parseColorHexValue(event.currentTarget.value);
            if (rgb === null) {
              return;
            }
            ctx.setValueDraft(rgb.map((item) => `${item}`));
          }}
        />
      </Show>
      <Index each={ctx.valueEditorDraft()}>
        {(value, index) => (
          <label class="rvis-timeline-field">
            {ctx.valueEditorFieldSet()[index] ?? t("Value")}
            <input
              class="wb-timeline-input"
              type={ctx.valueEditorUsesTextInput() ? "text" : "number"}
              inputMode={ctx.valueEditorUsesTextInput() ? "text" : "decimal"}
              aria-label={ctx.valueEditorFieldSet()[index]
                ? t("Keyframe value {component}", { component: ctx.valueEditorFieldSet()[index] })
                : t("Keyframe value")}
              step={ctx.valueEditorUsesColorChannels() ? 1 : "any"}
              min={ctx.valueEditorUsesColorChannels() ? 0 : undefined}
              max={ctx.valueEditorUsesColorChannels() ? 255 : undefined}
              disabled={!ctx.canSetKeyframeValue()}
              value={value()}
              onInput={(event) =>
                ctx.updateValueDraftEntry(index, event.currentTarget.value)}
              onKeyDown={(event) =>
                handleDraftKeyDown(
                  event,
                  ctx.commitValueDraft,
                  ctx.cancelValueDraft,
                )}
              style={{
                width: valueEditorInputWidth(ctx.activeBindingEditorKind()),
                "text-align": ctx.valueEditorUsesTextInput() ? "left" : "right",
              }}
            />
          </label>
        )}
      </Index>
      <HoverTooltip text={t("Set keyframe value")} popup>
        <button
          type="button"
          class="rvis-toolbar-button"
          onClick={ctx.commitValueDraft}
          disabled={!ctx.canSetKeyframeValue()}
          aria-label={t("Set keyframe value")}
        >
          <WorkbenchIcon name="check" size="sm" />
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
        class="rvis-toolbar-button rvis-timeline-picker"
        data-active={ctx.boolMenuOpen() || undefined}
        disabled={!ctx.canSetKeyframeValue()}
        aria-label={t("Set keyframe boolean value")}
        title={ctx.boolValueTriggerLabel()}
      >
        <span>{ctx.boolValueTriggerLabel()}</span>
        <WorkbenchIcon name="expand_more" size="sm" />
      </DropdownMenu.Trigger>

      <DropdownMenu.Portal mount={ctx.ownerDocument().body}>
        <DropdownMenu.Content
          class="vscode-menu-content rvis-timeline-menu"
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
                    width: "var(--rvis-component-toolbar-iconSize)",
                    display: "flex",
                    "justify-content": "center",
                  }}
                >
                  <Show when={ctx.activeBindingValue() === value()}>
                    <WorkbenchIcon name="check" size="sm" />
                  </Show>
                </span>
                <span class="vscode-menu-item-label">
                  {value() ? t("True") : t("False")}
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
        class="rvis-toolbar-button rvis-timeline-picker"
        data-active={ctx.enumMenuOpen() || undefined}
        disabled={!ctx.canSetKeyframeValue()}
        aria-label={t("Set keyframe value")}
        title={ctx.enumValueTriggerLabel() ?? undefined}
      >
        <span>{ctx.enumValueTriggerLabel()}</span>
        <WorkbenchIcon name="expand_more" size="sm" />
      </DropdownMenu.Trigger>

      <DropdownMenu.Portal mount={ctx.ownerDocument().body}>
        <DropdownMenu.Content
          class="vscode-menu-content rvis-timeline-menu"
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
                    width: "var(--rvis-component-toolbar-iconSize)",
                    display: "flex",
                    "justify-content": "center",
                  }}
                >
                  <Show when={ctx.activeBindingEnumValue() === value()}>
                    <WorkbenchIcon name="check" size="sm" />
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
        class="rvis-toolbar-button rvis-timeline-picker"
        data-active={ctx.interpolationMenuOpen() || undefined}
        aria-label={t("Set keyframe interpolation")}
        title={t("Set keyframe interpolation")}
      >
        <span>{ctx.interpolationTriggerLabel()}</span>
        <WorkbenchIcon name="expand_more" size="sm" />
      </DropdownMenu.Trigger>

      <DropdownMenu.Portal mount={ctx.ownerDocument().body}>
        <DropdownMenu.Content
          class="vscode-menu-content rvis-timeline-menu"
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
                    width: "var(--rvis-component-toolbar-iconSize)",
                    display: "flex",
                    "justify-content": "center",
                  }}
                >
                  <Show
                    when={ctx.activeKeyframeInterpolation() === interpolation()}
                  >
                    <WorkbenchIcon name="check" size="sm" />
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
    <>
      <label class="rvis-timeline-field">
        {ctx.timeDisplayMode() === "frames" ? t("Frame") : t("Time")}
        <input
          class="wb-timeline-input"
          type="text"
          aria-label={t("Set timeline playhead")}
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
          style={{ width: ctx.playheadInputWidth() }}
        />
        <span class="rvis-timeline-hint">/ {ctx.totalDisplayLabel()}</span>
      </label>

      <div class="rvis-timeline-fields">
        <Show
          when={ctx.props.setFps}
          fallback={<span>{t("{rate} fps", { rate: formatFpsValue(ctx.displayFps()) })}</span>}
        >
          <label class="rvis-timeline-field">
            <input
              class="wb-timeline-input"
              type="number"
              aria-label={t("Set timeline frames per second")}
              aria-invalid={ctx.fpsInputInvalid()}
              value={ctx.fpsInputDraft() ?? formatFpsValue(ctx.displayFps())}
              step={0.001}
              min={0.001}
              onFocus={() =>
                ctx.setFpsInputDraft(formatFpsValue(ctx.displayFps()))}
              onInput={(event) => {
                ctx.setFpsInputInvalid(false);
                ctx.setFpsInputDraft(event.currentTarget.value);
              }}
              onKeyDown={(event) =>
                handleDraftKeyDown(
                  event,
                  ctx.commitFpsInput,
                  ctx.cancelFpsInput,
                )}
              onBlur={ctx.commitFpsInput}
            />
            {t("fps")}
          </label>
        </Show>
        <Show
          when={ctx.props.setSpeed}
          fallback={
            <Show when={ctx.displaySpeed() !== 1}>
              <span>{formatSpeedValue(ctx.displaySpeed())}×</span>
            </Show>
          }
        >
          <label class="rvis-timeline-field" title={t("Playback speed")}>
            <input
              class="wb-timeline-input"
              type="number"
              aria-label={t("Set timeline playback speed")}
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
            />
            ×
          </label>
        </Show>
      </div>
    </>
  );
};
