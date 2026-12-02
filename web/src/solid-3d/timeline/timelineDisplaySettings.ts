import type { AnimationEditorBinding } from "../../stores/animationEditorStore.ts";
import type {
  AnimationDocument,
  AnimationRegistrySpec,
  AnimationSequenceAsset,
} from "../../stores/animationStore.ts";
import type { TimelineDisplayMode } from "./timelineDisplay.ts";
import { normalizeTimelineDisplayRate } from "./timelineDisplay.ts";

export interface TimelineDisplaySettings {
  mode: TimelineDisplayMode;
  rate: number;
}

function sequenceAssetContainsBinding(
  asset: AnimationSequenceAsset,
  binding: AnimationEditorBinding,
) {
  return asset.tracks.some((track) =>
    track.binding.owner_kind === binding.ownerKind &&
    track.binding.target_ref === binding.targetRef &&
    track.binding.property_id === binding.propertyId
  );
}

export function resolveTimelineDisplaySettings(options: {
  activeBinding: AnimationEditorBinding;
  activeSpec: AnimationRegistrySpec | null;
  animationDocument: AnimationDocument | undefined;
  sequenceAssets: readonly AnimationSequenceAsset[];
  fallbackFps: number;
}): TimelineDisplaySettings {
  const mode = options.activeSpec?.time_display_preference ?? "frames";
  const sequenceAssetById = new Map(
    options.sequenceAssets.map((asset) => [asset.id, asset]),
  );
  const enabledAssets = (options.animationDocument?.sequence_instances ?? [])
    .filter((instance) => instance.enabled)
    .map((instance) => sequenceAssetById.get(instance.asset_id) ?? null)
    .filter((asset): asset is AnimationSequenceAsset => asset !== null);
  const matchingEnabledAsset =
    enabledAssets.find((asset) =>
      sequenceAssetContainsBinding(asset, options.activeBinding)
    ) ?? null;
  const matchingLibraryAsset =
    options.sequenceAssets.find((asset) =>
      sequenceAssetContainsBinding(asset, options.activeBinding)
    ) ?? null;
  const displaySequenceAsset = matchingEnabledAsset ??
    matchingLibraryAsset ??
    enabledAssets[0] ??
    options.sequenceAssets[0] ??
    null;

  return {
    mode,
    rate: normalizeTimelineDisplayRate(
      displaySequenceAsset?.time_settings.display_rate ?? options.fallbackFps,
    ),
  };
}
