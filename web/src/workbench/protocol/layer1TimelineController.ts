import { type Accessor, createSignal } from "solid-js";
import type {
  TimelineBindingOption,
  TimelineBindingRow,
  TimelineBindingRowSection,
  TimelineBindingSection,
  TimelineController,
} from "../../solid-3d/timeline/TimelineBar.tsx";
import type {
  TimelineInterpolation,
  TimelineKeyframeValue,
} from "../../solid-3d/timeline/timelineValueEditor.ts";
import type { DocumentStore } from "./documentStore.ts";
import type { Layer1BridgeState, Layer1Sender } from "./layer1Handler.ts";
import type {
  DocumentObjectJson,
  DocumentValueJson,
} from "./layer1Messages.ts";

export const FLICKS_PER_SECOND = 705_600_000;

export interface Layer1TimelineKeyInfo {
  id: string;
  seqFlicks: number;
  timeSeconds: number;
  value: number;
  interpolation: TimelineInterpolation;
}

export interface Layer1TimelineChannel {
  id: string;
  targetId: string;
  targetLabel: string;
  property: string;
  component: string;
  label: string;
  keys: Layer1TimelineKeyInfo[];
}

function readInt(value: DocumentValueJson | undefined): number | null {
  if (typeof value === "number" && Number.isInteger(value)) return value;
  if (value && typeof value === "object" && !Array.isArray(value)) {
    if (value.$type === "time" && Number.isInteger(value.flicks)) {
      return value.flicks;
    }
    if (value.$type === "int" && Number.isInteger(value.value)) {
      return value.value;
    }
  }
  return null;
}

function readNum(value: DocumentValueJson | undefined): number | null {
  if (typeof value === "number" && Number.isFinite(value)) return value;
  return null;
}

function readString(value: DocumentValueJson | undefined): string {
  return typeof value === "string" ? value : "";
}

function readRef(value: DocumentValueJson | undefined): string {
  if (
    value && typeof value === "object" && !Array.isArray(value) &&
    value.$type === "ref"
  ) {
    return value.id;
  }
  return typeof value === "string" ? value : "";
}

export function formatLayer1ChannelLabel(
  property: string,
  component: string,
): string {
  switch (component) {
    case "translation.x":
      return "Location X";
    case "translation.y":
      return "Location Y";
    case "translation.z":
      return "Location Z";
    case "rotation_degrees.x":
      return "Rotation X";
    case "rotation_degrees.y":
      return "Rotation Y";
    case "rotation_degrees.z":
      return "Rotation Z";
    case "scale.x":
      return "Scale X";
    case "scale.y":
      return "Scale Y";
    case "scale.z":
      return "Scale Z";
    case "r":
      return "Red";
    case "g":
      return "Green";
    case "b":
      return "Blue";
    case "a":
      return "Alpha";
  }
  return component ? `${property} · ${component}` : property;
}

function toWebInterpolation(
  raw: string,
): TimelineInterpolation {
  switch (raw) {
    case "constant":
      return "step";
    case "bezier":
      return "cubic";
    default:
      return "linear";
  }
}

function toCppInterpolation(
  interpolation: TimelineInterpolation,
): "constant" | "linear" | "bezier" {
  switch (interpolation) {
    case "step":
      return "constant";
    case "cubic":
      return "bezier";
    default:
      return "linear";
  }
}

export function collectLayer1TimelineChannels(
  objects: Record<string, DocumentObjectJson>,
  sequenceId: string,
  startFlicks: number,
): Layer1TimelineChannel[] {
  if (!sequenceId || !Object.hasOwn(objects, sequenceId)) return [];
  const sequence = objects[sequenceId];
  const channels: Layer1TimelineChannel[] = [];

  for (const trackId of sequence.children) {
    if (!Object.hasOwn(objects, trackId)) continue;
    const track = objects[trackId];
    if (track.type !== "track") continue;
    const kind = readString(track.properties.kind);
    if (kind && kind !== "animation") continue;
    if (track.properties.mute === true) continue;

    for (const clipId of track.children) {
      if (!Object.hasOwn(objects, clipId)) continue;
      const clip = objects[clipId];
      if (clip.type !== "clip") continue;
      const clipStart = readInt(clip.properties.start);
      const clipDuration = readInt(clip.properties.duration);
      if (clipStart === null || clipDuration === null || clipDuration <= 0) {
        continue;
      }
      const clipOffset = readInt(clip.properties.offset) ?? 0;
      const clipEnd = clipStart + clipDuration;

      for (const channelId of clip.children) {
        if (!Object.hasOwn(objects, channelId)) continue;
        const channel = objects[channelId];
        if (channel.type !== "channel") continue;
        const targetId = readRef(channel.properties.target);
        const property = readString(channel.properties.property);
        const component = readString(channel.properties.component);
        if (!targetId || !property) continue;

        const targetObj = Object.hasOwn(objects, targetId)
          ? objects[targetId]
          : undefined;
        const targetName = targetObj
          ? readString(targetObj.properties.name)
          : "";
        const targetLabel = targetName || targetId;
        const keys: Layer1TimelineKeyInfo[] = [];

        for (const keyId of channel.children) {
          if (!Object.hasOwn(objects, keyId)) continue;
          const keyObj = objects[keyId];
          if (keyObj.type !== "key") continue;
          const keyTime = readInt(keyObj.properties.time);
          const value = readNum(keyObj.properties.value);
          if (keyTime === null || value === null) continue;
          const seqFlicks = keyTime - clipOffset + clipStart;
          if (seqFlicks < clipStart || seqFlicks >= clipEnd) continue;
          keys.push({
            id: keyId,
            seqFlicks,
            timeSeconds: (seqFlicks - startFlicks) / FLICKS_PER_SECOND,
            value,
            interpolation: toWebInterpolation(
              readString(keyObj.properties.interpolation),
            ),
          });
        }

        keys.sort((a, b) => a.seqFlicks - b.seqFlicks);
        channels.push({
          id: channelId,
          targetId,
          targetLabel,
          property,
          component,
          label: formatLayer1ChannelLabel(property, component),
          keys,
        });
      }
    }
  }

  return channels;
}

const INTERPOLATION_OPTIONS: readonly TimelineInterpolation[] = [
  "step",
  "linear",
  "cubic",
];

export function createLayer1TimelineController(
  deps: {
    documentStore: DocumentStore;
    layer1State: Layer1BridgeState;
    layer1Sender: Layer1Sender;
    websocketConnected: Accessor<boolean>;
  },
  primitives: { createSignal: typeof createSignal } = { createSignal },
): Accessor<TimelineController | null> {
  const [selectedChannelId, setSelectedChannelId] = primitives.createSignal<
    string | null
  >(null);

  const activeState = () => {
    if (!deps.websocketConnected() || !deps.layer1State.hasLayer1Session()) {
      return null;
    }
    const tl = deps.documentStore.timelineState();
    if (
      !tl ||
      tl.sequenceId === "" ||
      tl.durationFlicks <= 0 ||
      tl.rateNumerator <= 0 ||
      tl.rateDenominator <= 0
    ) {
      return null;
    }
    return tl;
  };

  const channels = (): Layer1TimelineChannel[] => {
    const tl = activeState();
    if (!tl) return [];
    return collectLayer1TimelineChannels(
      deps.documentStore.objects(),
      tl.sequenceId,
      tl.startFlicks,
    );
  };

  const activeChannel = (): Layer1TimelineChannel | null => {
    const list = channels();
    if (list.length === 0) return null;
    const explicit = selectedChannelId();
    if (explicit !== null) {
      const found = list.find((item) => item.id === explicit);
      if (found) return found;
    }
    const primary = deps.documentStore.selectedObjectId();
    if (primary !== null) {
      const forSelected = list.find((item) => item.targetId === primary);
      if (forSelected) return forSelected;
    }
    return list[0];
  };

  const keyAtPlayhead = (channel: Layer1TimelineChannel | null) => {
    const tl = activeState();
    if (!tl || !channel) return null;
    return channel.keys.find((key) => key.seqFlicks === tl.timeFlicks) ?? null;
  };

  const controller: TimelineController = {
    duration: () => {
      const tl = activeState();
      return tl ? tl.durationFlicks / FLICKS_PER_SECOND : 0;
    },
    fps: () => {
      const tl = activeState();
      return tl ? tl.rateNumerator / tl.rateDenominator : 24;
    },
    loop: () => activeState()?.loop ?? true,
    speed: () => 1,
    visible: () => activeState() !== null,
    time: () => {
      const tl = activeState();
      return tl ? (tl.timeFlicks - tl.startFlicks) / FLICKS_PER_SECOND : 0;
    },
    playing: () => activeState()?.playing ?? false,
    extrapolateTime: () => false,
    markers: () => {
      const tl = activeState();
      return tl
        ? tl.keyTimesFlicks.map((f) => (f - tl.startFlicks) / FLICKS_PER_SECOND)
        : [];
    },
    activeBindingLabel: () => {
      const ch = activeChannel();
      return ch ? `${ch.targetLabel} · ${ch.label}` : null;
    },
    activeBindingValueType: () => (activeChannel() ? "float" : null),
    activeBindingEditorKind: () => (activeChannel() ? "number" : null),
    activeBindingValue: () => keyAtPlayhead(activeChannel())?.value ?? null,
    activeKeyframeInterpolation: () =>
      keyAtPlayhead(activeChannel())?.interpolation ?? null,
    activeKeyframeInterpolationOptions: () =>
      keyAtPlayhead(activeChannel()) ? INTERPOLATION_OPTIONS : [],
    bindingOptions: (): readonly TimelineBindingOption[] =>
      channels().map((ch) => ({
        id: ch.id,
        label: `${ch.targetLabel} · ${ch.label}`,
      })),
    bindingSections: (): readonly TimelineBindingSection[] => {
      const grouped = new Map<string, TimelineBindingSection>();
      for (const ch of channels()) {
        let section = grouped.get(ch.targetId);
        if (!section) {
          section = { id: ch.targetId, label: ch.targetLabel, items: [] };
          grouped.set(ch.targetId, section);
        }
        (section.items as { id: string; label: string; selectable: boolean }[])
          .push({
            id: ch.id,
            label: ch.label,
            selectable: true,
          });
      }
      return Array.from(grouped.values());
    },
    bindingRowSections: (): readonly TimelineBindingRowSection[] => {
      const tl = activeState();
      if (!tl) return [];
      const currentChannel = activeChannel();
      const grouped = new Map<string, TimelineBindingRowSection>();
      for (const ch of channels()) {
        let section = grouped.get(ch.targetId);
        if (!section) {
          section = { id: ch.targetId, label: ch.targetLabel, items: [] };
          grouped.set(ch.targetId, section);
        }
        const keyAtTime = ch.keys.find((k) => k.seqFlicks === tl.timeFlicks) ??
          null;
        const canPrev = ch.keys.some((k) => k.seqFlicks < tl.timeFlicks);
        const canNext = ch.keys.some((k) => k.seqFlicks > tl.timeFlicks);
        const row: TimelineBindingRow = {
          id: ch.id,
          label: ch.label,
          selectable: true,
          rowKind: "binding",
          selected: currentChannel?.id === ch.id,
          markers: ch.keys.map((k) => k.timeSeconds),
          markerCount: ch.keys.length,
          hasKeyAtCurrentTime: keyAtTime !== null,
          canJumpToPreviousKey: canPrev,
          canJumpToNextKey: canNext,
          canAddKey: true,
          canOverwriteKey: keyAtTime !== null,
          canDeleteKey: keyAtTime !== null,
          statusText: `${ch.keys.length} key${ch.keys.length === 1 ? "" : "s"}`,
          createTargets: [],
          laneSegments: [],
        };
        (section.items as TimelineBindingRow[]).push(row);
      }
      return Array.from(grouped.values());
    },
    selectedBindingOptionId: () => activeChannel()?.id ?? null,
    selectBindingOption: (id: string) => setSelectedChannelId(id),
    canAddKey: () => deps.documentStore.selectedObjectIds().length > 0,
    canOverwriteKey: () => keyAtPlayhead(activeChannel()) !== null,
    canDeleteKey: () => keyAtPlayhead(activeChannel()) !== null,
    canSetKeyframeValue: () => keyAtPlayhead(activeChannel()) !== null,
    setKeyframeValue: (value: TimelineKeyframeValue) => {
      const key = keyAtPlayhead(activeChannel());
      if (!key || typeof value !== "number" || !Number.isFinite(value)) return;
      deps.layer1Sender.invokeOperator("key.set_value", {
        key: key.id,
        value,
      });
    },
    setKeyframeInterpolation: (interpolation: TimelineInterpolation) => {
      const key = keyAtPlayhead(activeChannel());
      if (!key) return;
      deps.layer1Sender.invokeOperator("key.set_interpolation", {
        key: key.id,
        interpolation: toCppInterpolation(interpolation),
      });
    },
    addBindingKey: (id: string) => {
      const tl = activeState();
      const ch = channels().find((item) => item.id === id);
      if (!tl || !ch) return;
      deps.layer1Sender.invokeOperator("animation.key_property", {
        object: ch.targetId,
        property: ch.property,
        ...(ch.component ? { component: ch.component } : {}),
        time: { $type: "time", flicks: tl.timeFlicks },
      });
    },
    overwriteBindingKey: (id: string) => {
      const tl = activeState();
      const ch = channels().find((item) => item.id === id);
      if (!tl || !ch) return;
      deps.layer1Sender.invokeOperator("animation.key_property", {
        object: ch.targetId,
        property: ch.property,
        ...(ch.component ? { component: ch.component } : {}),
        time: { $type: "time", flicks: tl.timeFlicks },
      });
    },
    deleteBindingKey: (id: string) => {
      const ch = channels().find((item) => item.id === id) ?? null;
      const key = keyAtPlayhead(ch);
      if (!key) return;
      deps.layer1Sender.invokeOperator("timeline.delete", { item: key.id });
    },
    deleteKey: () => {
      const key = keyAtPlayhead(activeChannel());
      if (!key) return;
      deps.layer1Sender.invokeOperator("timeline.delete", { item: key.id });
    },
    jumpToPreviousBindingMarker: (id: string) => {
      const tl = activeState();
      const ch = channels().find((item) => item.id === id);
      if (!tl || !ch) return;
      const prev = [...ch.keys].reverse().find((k) =>
        k.seqFlicks < tl.timeFlicks
      );
      if (prev) {
        deps.layer1Sender.timelineCommand("seek", {
          timeFlicks: prev.seqFlicks,
        });
      }
    },
    jumpToNextBindingMarker: (id: string) => {
      const tl = activeState();
      const ch = channels().find((item) => item.id === id);
      if (!tl || !ch) return;
      const next = ch.keys.find((k) => k.seqFlicks > tl.timeFlicks);
      if (next) {
        deps.layer1Sender.timelineCommand("seek", {
          timeFlicks: next.seqFlicks,
        });
      }
    },
    play: () => deps.layer1Sender.timelineCommand("play"),
    pause: () => deps.layer1Sender.timelineCommand("pause"),
    seek: (seconds: number) => {
      const tl = activeState();
      if (!tl || !Number.isFinite(seconds)) return;
      const clamped = Math.max(
        0,
        Math.min(tl.durationFlicks, Math.round(seconds * FLICKS_PER_SECOND)),
      );
      deps.layer1Sender.timelineCommand("seek", {
        timeFlicks: tl.startFlicks + clamped,
      });
    },
    stepForward: () =>
      deps.layer1Sender.timelineCommand("step", { frames: 1 }),
    stepBackward: () =>
      deps.layer1Sender.timelineCommand("step", { frames: -1 }),
    jumpToPreviousMarker: () =>
      deps.layer1Sender.timelineCommand("previousKey"),
    jumpToNextMarker: () => deps.layer1Sender.timelineCommand("nextKey"),
    addKey: () => deps.layer1Sender.timelineCommand("keyTransform"),
    setFps: () => {},
    setSpeed: () => {},
  };

  return () => (activeState() !== null ? controller : null);
}
