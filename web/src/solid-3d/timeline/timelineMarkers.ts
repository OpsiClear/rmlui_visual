import type {
  AnimationCameraBundle,
  AnimationDocument,
  AnimationSequenceAsset,
} from "../../stores/animationStore.ts";
import type { AnimationEditorBinding } from "../../stores/animationEditorStore.ts";

export type AnimationTrackKeyframe =
  AnimationDocument["clips"][number]["tracks"][number]["keyframes"][number];
export type AnimationSequenceSection =
  AnimationSequenceAsset["tracks"][number]["sections"][number];
export type AnimationCameraBundleTrack =
  AnimationSequenceAsset["tracks"][number];

export interface SequenceTimelineMarker {
  time: number;
  label: string;
  kind: "sequence_marker" | "section_marker" | "section_event";
  sourceId: string;
  enabled: boolean;
}

export interface SequenceTimelineRange {
  kind: "preview" | "work";
  startTime: number;
  endTime: number;
}

export function collectTimelineMarkers(
  document: AnimationDocument | undefined,
): number[] {
  if (!document) {
    return [];
  }

  const markers = new Set<number>();
  for (const clip of document.clips) {
    for (const track of clip.tracks) {
      if (!track.enabled) {
        continue;
      }
      for (const keyframe of track.keyframes) {
        markers.add(keyframe.time);
      }
    }
  }

  return [...markers].sort((a, b) => a - b);
}

export function collectBindingMarkers(
  document: AnimationDocument | undefined,
  binding: AnimationEditorBinding | null,
): number[] {
  if (!document || binding === null) {
    return [];
  }

  const markers = new Set<number>();
  for (const clip of document.clips) {
    for (const track of clip.tracks) {
      if (
        !track.enabled ||
        track.binding.owner_kind !== binding.ownerKind ||
        track.binding.scene_id !== binding.sceneId ||
        track.binding.target_ref !== binding.targetRef ||
        track.binding.property_id !== binding.propertyId
      ) {
        continue;
      }
      for (const keyframe of track.keyframes) {
        markers.add(keyframe.time);
      }
    }
  }

  return [...markers].sort((a, b) => a - b);
}

export function collectCameraBundleMarkers(
  sequenceAssets: readonly AnimationSequenceAsset[],
  bundle: AnimationCameraBundle | null,
): number[] {
  if (bundle === null) {
    return [];
  }

  const asset = sequenceAssets.find((candidate) =>
    candidate.id === bundle.asset_id
  );
  if (asset === undefined) {
    return [];
  }

  const trackIds = new Set(
    [
      bundle.position_track_id,
      bundle.wxyz_track_id,
      bundle.fov_track_id,
      bundle.scene_time_track_id,
    ].filter((trackId): trackId is string => trackId !== null),
  );
  const markers = new Set<number>();
  for (const track of asset.tracks) {
    if (!track.enabled || !trackIds.has(track.id)) {
      continue;
    }
    for (const section of track.sections) {
      if (!section.enabled) {
        continue;
      }
      for (const channel of section.channels) {
        for (const keyframe of channel.keyframes) {
          const time = section.sequence_start_time +
            (keyframe.time - section.source_start_time);
          if (Number.isFinite(time)) {
            markers.add(time);
          }
        }
      }
    }
  }

  return [...markers].sort((a, b) => a - b);
}

export function collectSequenceAssetTimelineMarkers(
  asset: AnimationSequenceAsset | undefined,
): SequenceTimelineMarker[] {
  if (!asset) {
    return [];
  }

  const markers: SequenceTimelineMarker[] = asset.markers.map((marker) => ({
    time: marker.time,
    label: marker.label,
    kind: "sequence_marker",
    sourceId: marker.id,
    enabled: true,
  }));

  for (const track of asset.tracks) {
    for (const section of track.sections) {
      const enabled = track.enabled && section.enabled;
      for (const marker of section.markers) {
        for (
          const time of resolveSectionMarkerTimes(section, marker.local_time)
        ) {
          markers.push({
            time,
            label: marker.label,
            kind: "section_marker",
            sourceId: marker.id,
            enabled,
          });
        }
      }
      for (const event of section.events) {
        for (
          const time of resolveSectionMarkerTimes(section, event.local_time)
        ) {
          markers.push({
            time,
            label: event.event_name,
            kind: "section_event",
            sourceId: event.id,
            enabled,
          });
        }
      }
    }
  }

  return markers.sort((a, b) =>
    a.time - b.time ||
    a.kind.localeCompare(b.kind) ||
    a.label.localeCompare(b.label) ||
    a.sourceId.localeCompare(b.sourceId)
  );
}

export function collectSequenceAssetTimelineRanges(
  asset: AnimationSequenceAsset | undefined,
): SequenceTimelineRange[] {
  if (!asset) {
    return [];
  }

  const ranges: SequenceTimelineRange[] = [];
  if (asset.preview_range !== null) {
    ranges.push({
      kind: "preview",
      startTime: asset.preview_range.start_time,
      endTime: asset.preview_range.end_time,
    });
  }
  if (asset.work_range !== null) {
    ranges.push({
      kind: "work",
      startTime: asset.work_range.start_time,
      endTime: asset.work_range.end_time,
    });
  }
  return ranges;
}

export function findBindingKeyframeAtTime(
  document: AnimationDocument | undefined,
  binding: AnimationEditorBinding | null,
  time: number,
  epsilon = 1e-6,
): AnimationTrackKeyframe | null {
  if (!document || binding === null) {
    return null;
  }

  for (const clip of document.clips) {
    for (const track of clip.tracks) {
      if (
        !track.enabled ||
        track.binding.owner_kind !== binding.ownerKind ||
        track.binding.scene_id !== binding.sceneId ||
        track.binding.target_ref !== binding.targetRef ||
        track.binding.property_id !== binding.propertyId
      ) {
        continue;
      }
      for (const keyframe of track.keyframes) {
        if (Math.abs(keyframe.time - time) <= epsilon) {
          return keyframe;
        }
      }
    }
  }

  return null;
}

export function hasTimelineMarkerAtTime(
  markers: readonly number[],
  time: number,
  epsilon = 1e-6,
): boolean {
  return markers.some((marker) => Math.abs(marker - time) <= epsilon);
}

export function findPreviousTimelineMarker(
  markers: readonly number[],
  time: number,
  epsilon = 1e-6,
): number | null {
  for (let index = markers.length - 1; index >= 0; index -= 1) {
    if (markers[index] < time - epsilon) {
      return markers[index];
    }
  }
  return null;
}

export function findNextTimelineMarker(
  markers: readonly number[],
  time: number,
  epsilon = 1e-6,
): number | null {
  for (const marker of markers) {
    if (marker > time + epsilon) {
      return marker;
    }
  }
  return null;
}

function resolveSectionMarkerTimes(
  section: AnimationSequenceSection,
  localTime: number,
): number[] {
  const absoluteLocalTime = section.source_start_time + localTime;
  const times: number[] = [];
  let repeatIndex = 0;

  while (true) {
    const sequenceTime = resolveSectionOccurrenceTime(
      section,
      absoluteLocalTime,
      repeatIndex,
    );
    if (sequenceTime === null) {
      return times;
    }
    times.push(sequenceTime);
    if (section.loop_mode !== "loop") {
      return times;
    }
    repeatIndex += 1;
  }
}

function resolveSectionOccurrenceTime(
  section: AnimationSequenceSection,
  absoluteLocalTime: number,
  repeatIndex: number,
): number | null {
  const epsilon = 1e-9;
  const sourceDuration = section.source_end_time - section.source_start_time;
  if (repeatIndex < 0) {
    return null;
  }
  if (absoluteLocalTime < section.source_start_time - epsilon) {
    return null;
  }
  if (absoluteLocalTime > section.source_end_time + epsilon) {
    return null;
  }

  if (sourceDuration <= epsilon) {
    return Math.abs(absoluteLocalTime - section.source_start_time) <= epsilon &&
        repeatIndex === 0
      ? section.sequence_start_time
      : null;
  }

  const offset = Math.min(
    Math.max(absoluteLocalTime - section.source_start_time, 0),
    sourceDuration,
  );
  if (section.loop_mode === "loop") {
    const sequenceTime = section.sequence_start_time + offset +
      repeatIndex * sourceDuration;
    if (sequenceTime > section.sequence_end_time + epsilon) {
      return null;
    }
    return Math.min(sequenceTime, section.sequence_end_time);
  }

  if (repeatIndex !== 0) {
    return null;
  }
  const sequenceTime = section.sequence_start_time + offset;
  if (sequenceTime > section.sequence_end_time + epsilon) {
    return null;
  }
  return Math.min(sequenceTime, section.sequence_end_time);
}
