import type {
  AnimationCameraBundle,
  AnimationDocument,
  AnimationRegistrySpec,
  AnimationSequenceAsset,
} from "../stores/animationStore.ts";
import type {
  AnimationEditorBinding,
  AnimationEditorSceneNodeTarget,
} from "../stores/animationEditorStore.ts";
import type { SceneNodeMessage } from "../WebsocketMessages.ts";
import {
  collectTimelineBindingOptions,
  getTimelineBindingId,
  type TimelineBindingOption,
} from "./timeline/timelineBindingOptions.ts";
import {
  collectBindingMarkers,
  collectSequenceAssetTimelineRanges,
  findNextTimelineMarker,
  findPreviousTimelineMarker,
  hasTimelineMarkerAtTime,
} from "./timeline/timelineMarkers.ts";

export interface CameraAuthoringMenuItem {
  id: string;
  label: string;
  selectable: boolean;
}

export interface CameraAuthoringMenuSection {
  id: string;
  label: string;
  items: CameraAuthoringMenuItem[];
}

export interface CameraAuthoringRowItem extends CameraAuthoringMenuItem {
  rowKind: "binding" | "camera_bundle" | "camera_output_track";
  selected: boolean;
  markers: readonly number[];
  markerCount: number;
  rangeBoundaries?: readonly number[];
  hasKeyAtCurrentTime: boolean;
  canJumpToPreviousKey: boolean;
  canJumpToNextKey: boolean;
  canAddKey: boolean;
  canOverwriteKey: boolean;
  canDeleteKey: boolean;
  statusText: string | null;
  createTargets: readonly CameraAuthoringRowCreateTarget[];
  cameraBundleOptions?: readonly CameraAuthoringBundleOption[];
  laneSegments: readonly CameraAuthoringLaneSegment[];
}

export interface CameraAuthoringRowSection {
  id: string;
  label: string;
  items: CameraAuthoringRowItem[];
}

export type CameraAuthoringLaneSegmentKind =
  | "sequence_section"
  | "camera_output_section";

export interface CameraAuthoringLaneSegment {
  kind: CameraAuthoringLaneSegmentKind;
  assetId: string;
  trackId: string;
  sectionId: string;
  startTime: number;
  endTime: number;
  sourceStartTime: number;
  sourceEndTime: number;
  label: string;
  active: boolean;
  enabled: boolean;
  loopMode: "none" | "loop" | null;
  cameraBundleId?: string;
}

interface CameraAuthoringRowCreateTargetBase {
  assetId: string;
  trackId: string;
  label: string;
  availableAtCurrentTime: boolean;
}

export interface CameraAuthoringSequenceTrackCreateTarget
  extends CameraAuthoringRowCreateTargetBase {
  kind: "sequence_track";
}

export interface CameraAuthoringCameraOutputTrackCreateTarget
  extends CameraAuthoringRowCreateTargetBase {
  kind: "camera_output_track";
  cameraBundleId: string;
  sequenceDuration: number;
  sourceStartTime: number;
  sourceEndTime: number;
}

export type CameraAuthoringRowCreateTarget =
  | CameraAuthoringSequenceTrackCreateTarget
  | CameraAuthoringCameraOutputTrackCreateTarget;

export interface CameraAuthoringBundleOption {
  id: string;
  label: string;
}

const SECTION_ORDER = [
  "timing",
  "transform",
  "lens",
  "output",
  "post_fx",
  "scene",
  "viewport",
  "object",
] as const;

type SectionId = (typeof SECTION_ORDER)[number] | string;

interface CollectCameraAuthoringMenuSectionsArgs {
  registry: readonly AnimationRegistrySpec[];
  activeSceneId: string;
  activeBinding: AnimationEditorBinding | null;
  sceneNodeTarget: AnimationEditorSceneNodeTarget | null;
  sceneNodeMessageType: SceneNodeMessage["type"] | null;
  sequenceAssets: readonly AnimationSequenceAsset[];
  cameraBundles: readonly AnimationCameraBundle[];
}

interface CollectCameraAuthoringRowSectionsArgs
  extends CollectCameraAuthoringMenuSectionsArgs {
  document: AnimationDocument | undefined;
  currentTime: number;
}

function compareSectionId(a: SectionId, b: SectionId) {
  const aFamily = a.includes(":") ? a.split(":", 1)[0] : a;
  const bFamily = b.includes(":") ? b.split(":", 1)[0] : b;
  const aIndex = SECTION_ORDER.indexOf(
    aFamily as (typeof SECTION_ORDER)[number],
  );
  const bIndex = SECTION_ORDER.indexOf(
    bFamily as (typeof SECTION_ORDER)[number],
  );
  if (aIndex === -1 && bIndex === -1) {
    return a.localeCompare(b);
  }
  if (aIndex === -1) {
    return 1;
  }
  if (bIndex === -1) {
    return -1;
  }
  return aIndex - bIndex;
}

function sectionInfoForSpec(
  spec: AnimationRegistrySpec,
): { id: SectionId; label: string } {
  if (spec.owner_kind === "scene" && spec.property_id === "time") {
    return { id: "timing", label: "Timing" };
  }
  if (spec.owner_kind === "viewport") {
    if (
      spec.property_id === "camera.position" ||
      spec.property_id === "camera.wxyz"
    ) {
      return { id: "transform", label: "Transform" };
    }
    if (spec.property_id.startsWith("camera.")) {
      return { id: "lens", label: "Lens" };
    }
    if (spec.property_id.startsWith("post_fx.")) {
      return { id: "post_fx", label: "Post-FX" };
    }
    const viewportLabel = spec.group ?? "Viewport";
    return { id: `viewport:${viewportLabel}`, label: viewportLabel };
  }
  if (spec.owner_kind === "scene_node") {
    const objectLabel = spec.group ?? "Object";
    return { id: `object:${objectLabel}`, label: objectLabel };
  }
  const sceneLabel = spec.group ?? "Scene";
  return { id: `scene:${sceneLabel}`, label: sceneLabel };
}

function summarizeOutputTrack(
  asset: AnimationSequenceAsset,
  track: AnimationSequenceAsset["camera_output_tracks"][number],
  cameraBundleById: ReadonlyMap<string, AnimationCameraBundle>,
): string {
  const bundleNames = [
    ...new Set(
      track.sections.map((section) =>
        cameraBundleById.get(section.camera_bundle_id)?.name ??
          section.camera_bundle_id
      ),
    ),
  ];
  const cutCount = track.sections.length;
  const countLabel = `${cutCount} ${cutCount === 1 ? "cut" : "cuts"}`;
  if (bundleNames.length === 0) {
    return `Track | ${asset.name} | ${countLabel}`;
  }
  return `Track | ${asset.name} | ${countLabel} | ${bundleNames.join(" / ")}`;
}

interface CameraOutputTrackSectionUsage extends CameraAuthoringLaneSegment {}

function sortUsageByStartTime(
  left: { startTime: number; endTime: number; label: string },
  right: { startTime: number; endTime: number; label: string },
) {
  return left.startTime - right.startTime ||
    left.endTime - right.endTime ||
    left.label.localeCompare(right.label);
}

function hasActiveUsageAtTime(
  usages: readonly { active: boolean; enabled: boolean }[],
) {
  return usages.some((usage) => usage.active && usage.enabled);
}

function rangeOverlapsSections(
  startTime: number,
  endTime: number,
  sections: readonly {
    sequence_start_time: number;
    sequence_end_time: number;
  }[],
) {
  const epsilon = 1e-9;
  return sections.some((section) =>
    Math.min(section.sequence_end_time, endTime) -
        Math.max(section.sequence_start_time, startTime) > epsilon
  );
}

function getBindingHandleKey(binding: {
  owner_kind: string;
  target_ref: string;
  property_id: string;
}) {
  return [
    binding.owner_kind,
    binding.target_ref,
    binding.property_id,
  ].join("|");
}

function getBindingRowKey(binding: AnimationEditorBinding) {
  return [
    binding.ownerKind,
    binding.targetRef,
    binding.propertyId,
  ].join("|");
}

function outputRowStatusText(
  cutCount: number,
  activeLabel: string | null,
  enabled: boolean,
) {
  const cutLabel = `${cutCount} ${cutCount === 1 ? "cut" : "cuts"}`;
  if (!enabled) {
    return `${cutLabel} | Track disabled`;
  }
  if (activeLabel !== null) {
    return `${cutLabel} | Active ${activeLabel}`;
  }
  return cutLabel;
}

function bundleRowStatusText(
  usageCount: number,
  active: boolean,
) {
  if (usageCount <= 0) {
    return "Unused by output tracks";
  }
  const cutLabel = `${usageCount} ${usageCount === 1 ? "cut" : "cuts"}`;
  return active ? `${cutLabel} | Active output` : cutLabel;
}

function collectAssetRangeBoundaries(asset: AnimationSequenceAsset) {
  return [
    ...new Set(
      collectSequenceAssetTimelineRanges(asset).flatMap((range) => [
        range.startTime,
        range.endTime,
      ]),
    ),
  ].sort((a, b) => a - b);
}

function sectionRowStatusText(
  sectionCount: number,
  activeLabel: string | null,
  enabled: boolean,
) {
  const sectionLabel = `${sectionCount} ${
    sectionCount === 1 ? "section" : "sections"
  }`;
  if (!enabled) {
    return `${sectionLabel} | Disabled`;
  }
  if (activeLabel !== null) {
    return `${sectionLabel} | Active ${activeLabel}`;
  }
  return sectionLabel;
}

export function collectCameraAuthoringMenuSections(
  args: CollectCameraAuthoringMenuSectionsArgs,
): CameraAuthoringMenuSection[] {
  const bindingOptions = collectTimelineBindingOptions(
    args.registry,
    args.activeSceneId,
    args.activeBinding,
    args.sceneNodeTarget,
    args.sceneNodeMessageType,
  );
  const specByKey = new Map(
    args.registry.map((spec) => [
      `${spec.owner_kind}|${spec.property_id}`,
      spec,
    ]),
  );

  const sectionMap = new Map<SectionId, CameraAuthoringMenuSection>();
  const getOrCreateSection = (id: SectionId, label: string) => {
    let section = sectionMap.get(id);
    if (section === undefined) {
      section = { id, label, items: [] };
      sectionMap.set(id, section);
    }
    return section;
  };

  for (const option of bindingOptions) {
    const spec = specByKey.get(
      `${option.binding.ownerKind}|${option.binding.propertyId}`,
    );
    if (spec === undefined) {
      continue;
    }
    const { id, label } = sectionInfoForSpec(spec);
    getOrCreateSection(id, label).items.push({
      id: option.id,
      label: option.label,
      selectable: true,
    });
  }

  if (
    args.cameraBundles.length > 0 ||
    args.sequenceAssets.some((asset) => asset.camera_output_tracks.length > 0)
  ) {
    const outputSection = getOrCreateSection("output", "Output");
    for (
      const bundle of [...args.cameraBundles].sort((a, b) =>
        a.name.localeCompare(b.name) || a.id.localeCompare(b.id)
      )
    ) {
      outputSection.items.push({
        id: `bundle:${bundle.id}`,
        label: `Bundle | ${bundle.name}`,
        selectable: false,
      });
    }

    const cameraBundleById = new Map(
      args.cameraBundles.map((bundle) => [bundle.id, bundle]),
    );
    for (
      const asset of [...args.sequenceAssets].sort((a, b) =>
        a.name.localeCompare(b.name) || a.id.localeCompare(b.id)
      )
    ) {
      for (const track of asset.camera_output_tracks) {
        outputSection.items.push({
          id: `output:${asset.id}:${track.id}`,
          label: summarizeOutputTrack(asset, track, cameraBundleById),
          selectable: false,
        });
      }
    }
  }

  return [...sectionMap.values()]
    .filter((section) => section.items.length > 0)
    .sort((a, b) => compareSectionId(a.id, b.id));
}

export function flattenSelectableCameraAuthoringItems(
  sections: readonly CameraAuthoringMenuSection[],
): TimelineBindingOption["id"][] {
  return sections.flatMap((section) =>
    section.items.filter((item) => item.selectable).map((item) => item.id)
  );
}

export function collectCameraAuthoringRowSections(
  args: CollectCameraAuthoringRowSectionsArgs,
): CameraAuthoringRowSection[] {
  const sections = collectCameraAuthoringMenuSections(args);
  const bindingOptions = collectTimelineBindingOptions(
    args.registry,
    args.activeSceneId,
    args.activeBinding,
    args.sceneNodeTarget,
    args.sceneNodeMessageType,
  );
  const bindingOptionById = new Map(
    bindingOptions.map((option) => [option.id, option]),
  );
  const bindingRowIdByHandleKey = new Map(
    bindingOptions.map((
      option,
    ) => [getBindingRowKey(option.binding), option.id]),
  );
  const selectedBindingId = args.activeBinding === null
    ? null
    : getTimelineBindingId(args.activeBinding);
  const cameraBundleById = new Map(
    args.cameraBundles.map((bundle) => [bundle.id, bundle]),
  );
  const assetById = new Map(args.sequenceAssets.map((asset) => [asset.id, asset]));
  const rangeBoundariesByAssetId = new Map(
    args.sequenceAssets.map((
      asset,
    ) => [asset.id, collectAssetRangeBoundaries(asset)]),
  );
  const sequenceUsagesByRowId = new Map<string, CameraAuthoringLaneSegment[]>();
  const sequenceCreateTargetsByRowId = new Map<
    string,
    CameraAuthoringRowCreateTarget[]
  >();
  const outputBundleOptionsByRowId = new Map<
    string,
    readonly CameraAuthoringBundleOption[]
  >();
  const outputCreateTargetsByRowId = new Map<
    string,
    CameraAuthoringRowCreateTarget[]
  >();
  const outputUsagesByBundleId = new Map<
    string,
    CameraOutputTrackSectionUsage[]
  >();
  const outputUsagesByRowId = new Map<
    string,
    CameraOutputTrackSectionUsage[]
  >();
  const collectRangeBoundariesForAssetIds = (assetIds: readonly string[]) =>
    [
      ...new Set(assetIds.flatMap((assetId) =>
        rangeBoundariesByAssetId.get(assetId) ?? []
      )),
    ].sort((a, b) =>
      a - b
    );
  for (const asset of args.sequenceAssets) {
    for (const track of asset.tracks) {
      const rowId = bindingRowIdByHandleKey.get(
        getBindingHandleKey(track.binding),
      );
      if (rowId === undefined) {
        continue;
      }
      const usages = sequenceUsagesByRowId.get(rowId) ?? [];
      for (const section of track.sections) {
        usages.push({
          kind: "sequence_section",
          assetId: asset.id,
          trackId: track.id,
          sectionId: section.id,
          startTime: section.sequence_start_time,
          endTime: section.sequence_end_time,
          sourceStartTime: section.source_start_time,
          sourceEndTime: section.source_end_time,
          label: asset.name,
          active: args.currentTime >= section.sequence_start_time &&
            args.currentTime <= section.sequence_end_time,
          enabled: track.enabled && section.enabled,
          loopMode: section.loop_mode,
        });
      }
      usages.sort(sortUsageByStartTime);
      sequenceUsagesByRowId.set(rowId, usages);
      const createTargets = sequenceCreateTargetsByRowId.get(rowId) ?? [];
      const defaultSectionStartTime = args.currentTime;
      const defaultSectionEndTime = defaultSectionStartTime +
        (1.0 / Math.max(asset.time_settings.display_rate, 1));
      createTargets.push({
        kind: "sequence_track",
        assetId: asset.id,
        trackId: track.id,
        label: asset.name,
        availableAtCurrentTime: !rangeOverlapsSections(
          defaultSectionStartTime,
          defaultSectionEndTime,
          track.sections,
        ),
      });
      sequenceCreateTargetsByRowId.set(rowId, createTargets);
    }

    for (const track of asset.camera_output_tracks) {
      const rowId = `output:${asset.id}:${track.id}`;
      const compatibleBundles = [...args.cameraBundles]
        .filter((bundle) => bundle.output_kind === track.output_kind)
        .sort((a, b) =>
          a.name.localeCompare(b.name) || a.id.localeCompare(b.id)
        );
      outputBundleOptionsByRowId.set(
        rowId,
        compatibleBundles.map((bundle) => ({
          id: bundle.id,
          label: bundle.name,
        })),
      );
      const frameDuration = 1.0 / Math.max(asset.time_settings.display_rate, 1);
      const createTargets = compatibleBundles.map((bundle) => {
        const bundleAssetDuration =
          assetById.get(bundle.asset_id)?.duration ?? 0.0;
        const sequenceDuration = Math.max(bundleAssetDuration, frameDuration);
        return {
          kind: "camera_output_track" as const,
          assetId: asset.id,
          trackId: track.id,
          cameraBundleId: bundle.id,
          label: bundle.name,
          sequenceDuration,
          sourceStartTime: 0.0,
          sourceEndTime: bundleAssetDuration,
          availableAtCurrentTime: !rangeOverlapsSections(
            args.currentTime,
            args.currentTime + sequenceDuration,
            track.sections,
          ),
        };
      });
      outputCreateTargetsByRowId.set(rowId, createTargets);
      const usages = track.sections.map((section) => {
        const label = cameraBundleById.get(section.camera_bundle_id)?.name ??
          section.camera_bundle_id;
        const active = args.currentTime >= section.sequence_start_time &&
          args.currentTime <= section.sequence_end_time;
        return {
          kind: "camera_output_section" as const,
          assetId: asset.id,
          trackId: track.id,
          sectionId: section.id,
          startTime: section.sequence_start_time,
          endTime: section.sequence_end_time,
          sourceStartTime: section.source_start_time,
          sourceEndTime: section.source_end_time,
          label,
          active,
          enabled: track.enabled && section.enabled,
          loopMode: null,
          cameraBundleId: section.camera_bundle_id,
        };
      }).sort(sortUsageByStartTime);
      outputUsagesByRowId.set(rowId, usages);
      for (const section of track.sections) {
        const usagesForBundle =
          outputUsagesByBundleId.get(section.camera_bundle_id) ??
            [];
        usagesForBundle.push({
          kind: "camera_output_section",
          assetId: asset.id,
          trackId: track.id,
          sectionId: section.id,
          startTime: section.sequence_start_time,
          endTime: section.sequence_end_time,
          sourceStartTime: section.source_start_time,
          sourceEndTime: section.source_end_time,
          label: asset.name,
          active: args.currentTime >= section.sequence_start_time &&
            args.currentTime <= section.sequence_end_time,
          enabled: track.enabled && section.enabled,
          loopMode: null,
          cameraBundleId: section.camera_bundle_id,
        });
        outputUsagesByBundleId.set(section.camera_bundle_id, usagesForBundle);
      }
    }
  }
  for (const usages of outputUsagesByBundleId.values()) {
    usages.sort(sortUsageByStartTime);
  }

  return sections.map((section) => ({
    id: section.id,
    label: section.label,
    items: section.items.map((item) => {
      const option = item.selectable
        ? bindingOptionById.get(item.id)
        : undefined;
      if (!item.selectable || option === undefined) {
        const bundleUsages = item.id.startsWith("bundle:")
          ? outputUsagesByBundleId.get(item.id.slice("bundle:".length)) ?? []
          : [];
        const outputUsages = item.id.startsWith("output:")
          ? outputUsagesByRowId.get(item.id) ?? []
          : [];
        const cameraBundleOptions = item.id.startsWith("output:")
          ? outputBundleOptionsByRowId.get(item.id) ?? []
          : undefined;
        const createTargets = item.id.startsWith("output:")
          ? outputCreateTargetsByRowId.get(item.id) ?? []
          : [];
        const markers = item.id.startsWith("bundle:")
          ? bundleUsages.map((usage) => usage.startTime)
          : outputUsages.map((usage) => usage.startTime);
        const rangeBoundaries = collectRangeBoundariesForAssetIds(
          item.id.startsWith("bundle:")
            ? bundleUsages.map((usage) => usage.assetId)
            : [
              ...outputUsages.map((usage) => usage.assetId),
              ...createTargets.map((target) => target.assetId),
            ],
        );
        const markerCount = markers.length;
        const hasCurrentKey = item.id.startsWith("bundle:")
          ? hasActiveUsageAtTime(bundleUsages)
          : hasActiveUsageAtTime(outputUsages);
        const activeOutputLabel = outputUsages.find((usage) =>
          usage.active && usage.enabled
        )?.label ?? null;
        return {
          ...item,
          rowKind: item.id.startsWith("bundle:")
            ? "camera_bundle"
            : item.id.startsWith("output:")
            ? "camera_output_track"
            : "binding",
          selected: false,
          markers,
          markerCount,
          hasKeyAtCurrentTime: hasCurrentKey,
          canJumpToPreviousKey:
            findPreviousTimelineMarker(markers, args.currentTime) !== null,
          canJumpToNextKey:
            findNextTimelineMarker(markers, args.currentTime) !== null,
          canAddKey: false,
          canOverwriteKey: false,
          canDeleteKey: false,
          statusText: item.id.startsWith("bundle:")
            ? bundleRowStatusText(bundleUsages.length, hasCurrentKey)
            : item.id.startsWith("output:")
            ? outputRowStatusText(
              outputUsages.length,
              activeOutputLabel,
              outputUsages.some((usage) => usage.enabled),
            )
            : null,
          createTargets,
          ...(rangeBoundaries.length > 0 ? { rangeBoundaries } : {}),
          ...(cameraBundleOptions === undefined ? {} : { cameraBundleOptions }),
          laneSegments: item.id.startsWith("output:") ? outputUsages : [],
        };
      }

      const sequenceUsages = sequenceUsagesByRowId.get(item.id) ?? [];
      const createTargets = sequenceCreateTargetsByRowId.get(item.id) ?? [];
      const rangeBoundaries = collectRangeBoundariesForAssetIds([
        ...sequenceUsages.map((usage) => usage.assetId),
        ...createTargets.map((target) => target.assetId),
      ]);
      const markers = collectBindingMarkers(args.document, option.binding);
      const hasCurrentKey = hasTimelineMarkerAtTime(markers, args.currentTime);
      const canCaptureKey = option.implemented && option.captureSupported;
      const activeSectionLabel = sequenceUsages.find((usage) =>
        usage.active && usage.enabled
      )?.label ?? null;

      return {
        ...item,
        rowKind: "binding",
        selected: item.id === selectedBindingId,
        markers,
        markerCount: markers.length,
        hasKeyAtCurrentTime: hasCurrentKey,
        canJumpToPreviousKey:
          findPreviousTimelineMarker(markers, args.currentTime) !== null,
        canJumpToNextKey:
          findNextTimelineMarker(markers, args.currentTime) !== null,
        canAddKey: canCaptureKey && !hasCurrentKey,
        canOverwriteKey: canCaptureKey && hasCurrentKey,
        canDeleteKey: hasCurrentKey,
        statusText: markers.length === 0 && sequenceUsages.length > 0
          ? sectionRowStatusText(
            sequenceUsages.length,
            activeSectionLabel,
            sequenceUsages.some((usage) => usage.enabled),
          )
          : null,
        ...(rangeBoundaries.length > 0 ? { rangeBoundaries } : {}),
        createTargets,
        laneSegments: sequenceUsages,
      };
    }),
  }));
}
