/**
 * Active binding value editor, interpolation/enum/bool/menu state, and editor
 * mode flags for {@link createTimelineBarSharedState}.
 */

import { createEffect, createMemo, createSignal } from "solid-js";

import type { TimelineController } from "../../../session/timelineTypes.ts";
import { t } from "../../../workbench/locale.ts";
import {
  colorHexFromValue,
  formatInterpolationLabel,
  isVec3Value,
  parseDraftKeyframeValue,
  valueDraftFromKeyframeValue,
  valueEditorFieldLabels,
} from "../timelineValueEditor.ts";

export function createValueEditorState(props: TimelineController) {
  const [bindingMenuOpen, setBindingMenuOpen] = createSignal(false);
  const [rangeAssetMenuOpen, setRangeAssetMenuOpen] = createSignal(false);
  const [enumMenuOpen, setEnumMenuOpen] = createSignal(false);
  const [boolMenuOpen, setBoolMenuOpen] = createSignal(false);
  const [interpolationMenuOpen, setInterpolationMenuOpen] = createSignal(false);
  const [valueDraft, setValueDraft] = createSignal<string[] | null>(null);

  let previousValueEditorResetKey: string | null = null;

  const activeBindingValueType = () => props.activeBindingValueType?.() ?? null;
  const activeBindingEditorKind = () =>
    props.activeBindingEditorKind?.() ?? null;
  const activeBindingComponentLabels = () =>
    props.activeBindingComponentLabels?.() ?? null;
  const activeBindingValue = () => props.activeBindingValue?.() ?? null;
  const activeKeyframeInterpolation = () =>
    props.activeKeyframeInterpolation?.() ?? null;
  const activeKeyframeInterpolationOptions = () =>
    props.activeKeyframeInterpolationOptions?.() ?? [];
  const activeBindingEnumValues = () =>
    props.activeBindingEnumValues?.() ?? null;
  const activeBindingEnumValue = () => props.activeBindingEnumValue?.() ?? null;
  const recordArmed = () => props.recordArmed?.() ?? false;
  const recordHint = () => props.recordHint?.() ?? null;
  const editorMode = () => props.editorMode?.() ?? "advanced";
  const cameraEditorMode = () => editorMode() === "camera";
  const canSetKeyframeValue = () =>
    props.canSetKeyframeValue?.() ?? (props.setKeyframeValue !== undefined);

  const enumValueTriggerLabel = () => {
    const currentValue = activeBindingEnumValue();
    if (currentValue !== null) {
      return currentValue;
    }
    if ((activeBindingEnumValues()?.length ?? 0) > 0) {
      return t("Set key value");
    }
    return null;
  };
  const boolValueTriggerLabel = () => {
    const currentValue = activeBindingValue();
    if (typeof currentValue === "boolean") {
      return currentValue ? t("True") : t("False");
    }
    return t("Set key value");
  };
  const interpolationTriggerLabel = () => {
    const interpolation = activeKeyframeInterpolation();
    return interpolation === null
      ? null
      : formatInterpolationLabel(interpolation);
  };
  const valueEditorDraft = () =>
    valueDraft() ??
      valueDraftFromKeyframeValue(
        activeBindingValueType(),
        activeBindingValue(),
      );
  const valueEditorFieldSet = createMemo(() =>
    valueEditorFieldLabels(activeBindingComponentLabels())
  );
  const valueEditorHasInlineInputs = () => {
    const editorKind = activeBindingEditorKind();
    return editorKind !== null && editorKind !== "boolean" &&
      editorKind !== "enum";
  };
  const valueEditorUsesTextInput = () => activeBindingEditorKind() === "string";
  const valueEditorUsesColorChannels = () =>
    activeBindingEditorKind() === "color";
  const colorEditorHexValue = () => {
    const parsed = parseDraftKeyframeValue("color", valueEditorDraft());
    return isVec3Value(parsed) ? colorHexFromValue(parsed) : "#000000";
  };
  const updateValueDraftEntry = (index: number, nextText: string) => {
    const nextDraft = [...valueEditorDraft()];
    while (nextDraft.length <= index) {
      nextDraft.push("");
    }
    nextDraft[index] = nextText;
    setValueDraft(nextDraft);
  };
  const commitValueDraft = () => {
    const valueType = activeBindingValueType();
    if (
      valueType === null ||
      props.setKeyframeValue === undefined ||
      !canSetKeyframeValue()
    ) {
      return;
    }
    const parsed = parseDraftKeyframeValue(valueType, valueEditorDraft());
    if (parsed === null) {
      return;
    }
    props.setKeyframeValue(parsed);
    setValueDraft(null);
  };
  const cancelValueDraft = () => setValueDraft(null);

  createEffect(() => {
    const nextResetKey = JSON.stringify({
      binding: props.activeBindingLabel?.() ?? null,
      editorKind: activeBindingEditorKind(),
      valueType: activeBindingValueType(),
      value: activeBindingValue(),
      interpolation: activeKeyframeInterpolation(),
    });
    if (nextResetKey === previousValueEditorResetKey) {
      return;
    }
    previousValueEditorResetKey = nextResetKey;
    setValueDraft(null);
    setEnumMenuOpen(false);
    setBoolMenuOpen(false);
    setInterpolationMenuOpen(false);
  });

  return {
    bindingMenuOpen,
    setBindingMenuOpen,
    rangeAssetMenuOpen,
    setRangeAssetMenuOpen,
    enumMenuOpen,
    setEnumMenuOpen,
    boolMenuOpen,
    setBoolMenuOpen,
    interpolationMenuOpen,
    setInterpolationMenuOpen,
    valueDraft,
    setValueDraft,
    activeBindingValueType,
    activeBindingEditorKind,
    activeBindingComponentLabels,
    activeBindingValue,
    activeKeyframeInterpolation,
    activeKeyframeInterpolationOptions,
    activeBindingEnumValues,
    activeBindingEnumValue,
    recordArmed,
    recordHint,
    editorMode,
    cameraEditorMode,
    canSetKeyframeValue,
    enumValueTriggerLabel,
    boolValueTriggerLabel,
    interpolationTriggerLabel,
    valueEditorDraft,
    valueEditorFieldSet,
    valueEditorHasInlineInputs,
    valueEditorUsesTextInput,
    valueEditorUsesColorChannels,
    colorEditorHexValue,
    updateValueDraftEntry,
    commitValueDraft,
    cancelValueDraft,
  };
}
