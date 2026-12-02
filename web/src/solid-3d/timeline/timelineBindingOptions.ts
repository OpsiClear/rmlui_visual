import type {
  AnimationEditorBinding,
  AnimationEditorSceneNodeTarget,
} from "../../stores/animationEditorStore.ts";
import type { AnimationRegistrySpec } from "../../stores/animationStore.ts";
import type { SceneNodeMessage } from "../../WebsocketMessages.ts";

export interface TimelineBindingOption {
  id: string;
  binding: AnimationEditorBinding;
  label: string;
  chipLabel: string;
  implemented: boolean;
  captureSupported: boolean;
}

export function getTimelineBindingId(binding: AnimationEditorBinding): string {
  return [
    binding.sceneId,
    binding.ownerKind,
    binding.targetRef,
    binding.propertyId,
  ].join("|");
}

function isVisibleKeyableSpec(spec: AnimationRegistrySpec): boolean {
  return spec.visible_in_editor && spec.keyable;
}

function compareSpecUiOrder(
  a: AnimationRegistrySpec,
  b: AnimationRegistrySpec,
): number {
  return a.ui_order - b.ui_order ||
    a.display_name.localeCompare(b.display_name) ||
    a.property_id.localeCompare(b.property_id);
}

function getBindingStatusSuffix(spec: AnimationRegistrySpec): string {
  if (spec.implemented) {
    return "";
  }
  if (spec.status === "unsupported") {
    return " (Unsupported)";
  }
  return " (Reserved)";
}

function formatBindingChipLabel(
  binding: AnimationEditorBinding,
  spec: AnimationRegistrySpec,
): string {
  const statusSuffix = getBindingStatusSuffix(spec);
  if (binding.ownerKind === "scene") {
    return `${spec.display_name}${statusSuffix}`;
  }
  if (binding.ownerKind === "scene_node") {
    return `${binding.targetRef} | ${spec.display_name}${statusSuffix}`;
  }
  return `Viewport | ${spec.display_name}${statusSuffix}`;
}

function formatBindingMenuLabel(
  binding: AnimationEditorBinding,
  spec: AnimationRegistrySpec,
): string {
  const statusSuffix = getBindingStatusSuffix(spec);
  if (binding.ownerKind === "scene") {
    return `Scene | ${spec.display_name}${statusSuffix}`;
  }
  if (binding.ownerKind === "scene_node") {
    return `${binding.targetRef} | ${spec.display_name}${statusSuffix}`;
  }
  return `Viewport | ${spec.display_name}${statusSuffix}`;
}

export function collectTimelineBindingOptions(
  registry: readonly AnimationRegistrySpec[],
  activeSceneId: string,
  activeBinding: AnimationEditorBinding | null,
  sceneNodeTarget: AnimationEditorSceneNodeTarget | null,
  sceneNodeMessageType: SceneNodeMessage["type"] | null,
): TimelineBindingOption[] {
  const options: TimelineBindingOption[] = [];
  const seen = new Set<string>();
  const currentSceneId = activeBinding?.sceneId ?? activeSceneId;

  const pushOption = (
    binding: AnimationEditorBinding,
    spec: AnimationRegistrySpec,
  ) => {
    const id = getTimelineBindingId(binding);
    if (seen.has(id)) {
      return;
    }
    seen.add(id);
    options.push({
      id,
      binding,
      label: formatBindingMenuLabel(binding, spec),
      chipLabel: formatBindingChipLabel(binding, spec),
      implemented: spec.implemented,
      captureSupported: spec.capture_supported,
    });
  };

  for (
    const spec of registry
      .filter((spec) =>
        spec.owner_kind === "scene" && isVisibleKeyableSpec(spec)
      )
      .sort(compareSpecUiOrder)
  ) {
    pushOption(
      {
        sceneId: currentSceneId,
        ownerKind: "scene",
        targetRef: "",
        propertyId: spec.property_id,
      },
      spec,
    );
  }

  const currentSceneNodeTarget = activeBinding?.ownerKind === "scene_node"
    ? {
      sceneId: activeBinding.sceneId,
      targetRef: activeBinding.targetRef,
    }
    : sceneNodeTarget;

  if (
    currentSceneNodeTarget !== null &&
    currentSceneNodeTarget.targetRef !== ""
  ) {
    for (
      const spec of registry
        .filter((spec) =>
          spec.owner_kind === "scene_node" &&
          isVisibleKeyableSpec(spec) &&
          (
            spec.applicable_message_types === null ||
            spec.applicable_message_types.includes(sceneNodeMessageType ?? "")
          )
        )
        .sort(compareSpecUiOrder)
    ) {
      pushOption(
        {
          sceneId: currentSceneNodeTarget.sceneId,
          ownerKind: "scene_node",
          targetRef: currentSceneNodeTarget.targetRef,
          propertyId: spec.property_id,
        },
        spec,
      );
    }
  }

  for (
    const spec of registry
      .filter((spec) =>
        spec.owner_kind === "viewport" && isVisibleKeyableSpec(spec)
      )
      .sort(compareSpecUiOrder)
  ) {
    pushOption(
      {
        sceneId: currentSceneId,
        ownerKind: "viewport",
        targetRef: "",
        propertyId: spec.property_id,
      },
      spec,
    );
  }

  return options;
}

export function findTimelineBindingOption(
  options: readonly TimelineBindingOption[],
  binding: AnimationEditorBinding,
): TimelineBindingOption | undefined {
  const id = getTimelineBindingId(binding);
  return options.find((option) => option.id === id);
}
