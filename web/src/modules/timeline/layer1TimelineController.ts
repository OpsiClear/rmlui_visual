import { type Accessor, createSignal } from "solid-js";
import type {
  TimelineBindingOption,
  TimelineBindingRow,
  TimelineBindingRowSection,
  TimelineBindingSection,
  TimelineController,
  TimelineInterpolation,
  TimelineKeyframeValue,
} from "../../session/timelineTypes.ts";
import { type DocumentStore, sameMembers } from "../../protocol/documentStore.ts";
import type {
  Layer1BridgeState,
  Layer1Sender,
} from "../../protocol/layer1Handler.ts";
import type {
  DocumentObjectJson,
  DocumentValueJson,
} from "../../protocol/layer1Messages.ts";
import { createLayer1Animation, timelineField } from "./layer1Animation.ts";
import {
  componentName,
  type Graph,
  insideClip,
  projectAnimation,
  readTracks,
  type Track,
  validTime,
} from "./layer1AnimationGraph.ts";
import { t } from "../../workbench/locale.ts";

export const FLICKS_PER_SECOND = 705_600_000;

// Older hosts send only the rational rate. Match exact(FrameRate), including its int64 product limit.
function legacyExactRate(numerator: number, denominator: number) {
  if (!Number.isSafeInteger(numerator) || !Number.isSafeInteger(denominator)) return false;
  const flicks = BigInt(FLICKS_PER_SECOND) * BigInt(denominator);
  return flicks < (1n << 63n) && flicks % BigInt(numerator) === 0n;
}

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

export function formatLayer1ChannelLabel(
  property: string,
  component: string,
): string {
  if (!component) return property;
  return componentName(component) ?? `${property} · ${component}`;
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
  return bindingChannels(readTracks(objects, sequenceId, true), startFlicks);
}

function bindingChannels(tracks: readonly Track[], startFlicks: number) {
  const channels: Layer1TimelineChannel[] = [];
  for (const track of tracks) {
    if (track.muted) continue;
    for (const { clip, channels: source } of track.clips) {
      for (const channel of source) {
        const keys: Layer1TimelineKeyInfo[] = [];
        for (const key of channel.keys) {
          if (!insideClip(clip, key.time)) continue;
          keys.push({
            id: key.id,
            seqFlicks: key.time,
            timeSeconds: (key.time - startFlicks) / FLICKS_PER_SECOND,
            value: key.value,
            interpolation: toWebInterpolation(key.interpolation),
          });
        }
        keys.sort((a, b) => a.seqFlicks - b.seqFlicks);
        channels.push({
          ...channel,
          label: formatLayer1ChannelLabel(channel.property, channel.component),
          keys,
        });
      }
    }
  }
  return channels;
}

interface DocumentGraph {
  objects: Record<string, DocumentObjectJson>;
  roots: readonly string[];
  sequenceId: string;
  capable: boolean;
  tracks: Track[];
  animation?: Graph;
}

const empty: readonly never[] = [];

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

  const activeState = timelineField(() => {
    if (!deps.websocketConnected() || !deps.layer1State.hasLayer1Session()) {
      return null;
    }
    const tl = deps.documentStore.timelineState();
    if (
      !tl ||
      tl.sequenceId === "" ||
      !validTime(tl.startFlicks) ||
      !validTime(tl.durationFlicks) ||
      tl.durationFlicks <= 0 ||
      !validTime(tl.startFlicks + tl.durationFlicks) ||
      tl.rateNumerator <= 0 ||
      tl.rateDenominator <= 0
    ) {
      return null;
    }
    return tl;
  });

  const canPlay = timelineField(() => {
    const tl = activeState();
    return tl !== null && (tl.canPlay ?? legacyExactRate(tl.rateNumerator, tl.rateDenominator));
  });

  // Document snapshots/patches replace the graph. Playback and selection
  // messages replace only timeline state and must not rebuild the editor.
  const sequence = timelineField(() => activeState()?.sequenceId);
  const hasSelection = timelineField(() => !!activeState()?.selection);
  const startFlicks = timelineField(() => activeState()?.startFlicks ?? 0);
  let cached: DocumentGraph | undefined;
  const graph = () => {
    const sequenceId = sequence();
    if (!sequenceId) {
      cached = undefined;
      return;
    }
    const objects = deps.documentStore.objects();
    const roots = deps.documentStore.roots();
    const capable = hasSelection();
    if (
      cached?.objects !== objects || cached.roots !== roots ||
      cached.sequenceId !== sequenceId || cached.capable !== capable
    ) {
      const editable = capable && Object.hasOwn(objects, sequenceId) &&
        objects[sequenceId].type === "sequence" && !objects[sequenceId].parent &&
        roots.includes(sequenceId);
      const tracks = readTracks(objects, sequenceId, !editable);
      cached = {
        objects,
        roots,
        sequenceId,
        capable,
        tracks,
        animation: editable ? projectAnimation(objects, roots, tracks) : undefined,
      };
    }
    return cached;
  };

  const animation = createLayer1Animation(
    deps.documentStore,
    deps.layer1Sender,
    () => graph()?.animation,
  );

  let source: Track[] | undefined;
  let start = 0;
  let bindings: readonly Layer1TimelineChannel[] = empty;
  let rows: TimelineBindingRowSection[] | undefined;
  let sections: TimelineBindingSection[] | undefined;
  let options: TimelineBindingOption[] | undefined;
  const channels = () => {
    const tracks = graph()?.tracks;
    const from = startFlicks();
    if (source !== tracks || from !== start) {
      source = tracks;
      start = from;
      bindings = tracks ? bindingChannels(tracks, from) : empty;
      rows = sections = options = undefined;
    }
    return bindings;
  };

  const activeChannel = timelineField((): Layer1TimelineChannel | null => {
    const list = channels();
    const explicit = selectedChannelId();
    const primary = deps.documentStore.selectedObjectId();
    let selected: Layer1TimelineChannel | undefined;
    for (const channel of list) {
      if (channel.id === explicit) return channel;
      if (!selected && channel.targetId === primary) selected = channel;
    }
    return selected ?? list[0] ?? null;
  });

  const keyAtPlayhead = (channel: Layer1TimelineChannel | null) => {
    const tl = activeState();
    if (!tl || !channel) return null;
    if (tl.selection && !animation.keyAtPlayhead(channel.id)) return null;
    for (const key of channel.keys) {
      if (key.seqFlicks === tl.timeFlicks) return key;
      if (key.seqFlicks > tl.timeFlicks) break;
    }
    return null;
  };

  const deletableKey = () => {
    const channel = activeChannel();
    const key = keyAtPlayhead(channel);
    if (!key || !graph()?.animation) return key;
    const explicit = selectedChannelId();
    if (explicit !== null) return explicit === channel?.id ? key : null;
    return animation.keyAtPlayhead()?.id === key.id ? key : null;
  };

  const edit = (id: string, params: Record<string, DocumentValueJson>) => {
    const tl = activeState();
    if (tl) {
      deps.layer1Sender.invokeOperator(
        id,
        params,
        tl.selection ? { view: "timeline", scope: tl.sequenceId } : undefined,
      );
    }
  };

  const keyProperty = (channel: Layer1TimelineChannel | null) => {
    const tl = activeState();
    if (!tl || !channel) return;
    edit("animation.key_property", {
      object: channel.targetId,
      property: channel.property,
      ...(channel.component ? { component: channel.component } : {}),
      time: { $type: "time", flicks: tl.timeFlicks },
    });
  };
  const keyBinding = (id: string) =>
    keyProperty(channels().find((item) => item.id === id) ?? null);

  let markerStart = 0;
  let markerFlicks: readonly number[] = empty;
  let markerSeconds: readonly number[] = empty;

  const controller: TimelineController = {
    get animation() {
      return graph()?.animation ? animation : undefined;
    },
    duration: timelineField(() =>
      (activeState()?.durationFlicks ?? 0) / FLICKS_PER_SECOND
    ),
    fps: timelineField(() => {
      const tl = activeState();
      return tl ? tl.rateNumerator / tl.rateDenominator : 24;
    }),
    loop: timelineField(() => activeState()?.loop ?? true),
    toggleLoop: () => deps.layer1Sender.timelineCommand("toggleLoop"),
    speed: () => 1,
    visible: () => sequence() !== undefined,
    time: () => {
      const tl = activeState();
      return tl ? (tl.timeFlicks - tl.startFlicks) / FLICKS_PER_SECOND : 0;
    },
    playing: timelineField(() => activeState()?.playing ?? false),
    canPlay,
    extrapolateTime: () => false,
    markers: timelineField(() => {
      const tl = activeState();
      if (!tl) {
        markerFlicks = markerSeconds = empty;
        return empty;
      }
      if (
        markerStart !== tl.startFlicks ||
        !sameMembers(markerFlicks, tl.keyTimesFlicks)
      ) {
        markerStart = tl.startFlicks;
        markerSeconds = tl.keyTimesFlicks.map((f) =>
          (f - markerStart) / FLICKS_PER_SECOND
        );
      }
      markerFlicks = tl.keyTimesFlicks;
      return markerSeconds;
    }),
    activeBindingLabel: timelineField(() => {
      const ch = activeChannel();
      return ch ? `${ch.targetLabel} · ${ch.label}` : null;
    }),
    activeBindingValueType: () => (activeChannel() ? "float" : null),
    activeBindingEditorKind: () => (activeChannel() ? "number" : null),
    activeBindingValue: () => keyAtPlayhead(activeChannel())?.value ?? null,
    activeKeyframeInterpolation: () =>
      keyAtPlayhead(activeChannel())?.interpolation ?? null,
    activeKeyframeInterpolationOptions: () =>
      keyAtPlayhead(activeChannel()) ? INTERPOLATION_OPTIONS : empty,
    bindingOptions: () => {
      const list = channels();
      return options ??= list.map((ch) => ({
        id: ch.id,
        label: `${ch.targetLabel} · ${ch.label}`,
      }));
    },
    bindingSections: () => {
      const list = channels();
      if (sections) return sections;
      const grouped = new Map<string, TimelineBindingSection>();
      for (const ch of list) {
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
      return sections = Array.from(grouped.values());
    },
    bindingRowSections: () => {
      const list = channels();
      if (rows) return rows;
      const grouped = new Map<string, TimelineBindingRowSection>();
      for (const ch of list) {
        let section = grouped.get(ch.targetId);
        if (!section) {
          section = { id: ch.targetId, label: ch.targetLabel, items: [] };
          grouped.set(ch.targetId, section);
        }
        const row: TimelineBindingRow = {
          id: ch.id,
          label: ch.label,
          selectable: true,
          rowKind: "binding",
          get selected() {
            return activeChannel() === ch;
          },
          markers: ch.keys.map((k) => k.timeSeconds),
          markerCount: ch.keys.length,
          get hasKeyAtCurrentTime() {
            return keyAtPlayhead(ch) !== null;
          },
          get canJumpToPreviousKey() {
            return ch.keys.length > 0 &&
              ch.keys[0].seqFlicks < (activeState()?.timeFlicks ?? -Infinity);
          },
          get canJumpToNextKey() {
            return ch.keys.length > 0 &&
              ch.keys[ch.keys.length - 1].seqFlicks >
                (activeState()?.timeFlicks ?? Infinity);
          },
          canAddKey: true,
          get canOverwriteKey() {
            return this.hasKeyAtCurrentTime;
          },
          get canDeleteKey() {
            return this.hasKeyAtCurrentTime;
          },
          get statusText() {
            const count = ch.keys.length;
            return count === 1 ? t("{count} key", { count }) : t("{count} keys", { count });
          },
          createTargets: [],
          laneSegments: [],
        };
        (section.items as TimelineBindingRow[]).push(row);
      }
      return rows = Array.from(grouped.values());
    },
    selectedBindingOptionId: () => activeChannel()?.id ?? null,
    selectBindingOption: (id: string) => setSelectedChannelId(id),
    canAddKey: () => deps.documentStore.selectedObjectIds().length > 0,
    canOverwriteKey: () => keyAtPlayhead(activeChannel()) !== null,
    canDeleteKey: () => deletableKey() !== null,
    canSetKeyframeValue: () => keyAtPlayhead(activeChannel()) !== null,
    setKeyframeValue: (value: TimelineKeyframeValue) => {
      const key = keyAtPlayhead(activeChannel());
      if (!key || typeof value !== "number" || !Number.isFinite(value)) return;
      edit("key.set_value", {
        key: key.id,
        value,
      });
    },
    setKeyframeInterpolation: (interpolation: TimelineInterpolation) => {
      const key = keyAtPlayhead(activeChannel());
      if (!key) return;
      edit("key.set_interpolation", {
        key: key.id,
        interpolation: toCppInterpolation(interpolation),
      });
    },
    addBindingKey: keyBinding,
    overwriteBindingKey: keyBinding,
    overwriteKey: () => {
      const channel = activeChannel();
      if (keyAtPlayhead(channel)) keyProperty(channel);
    },
    deleteBindingKey: (id: string) => {
      const ch = channels().find((item) => item.id === id) ?? null;
      const key = keyAtPlayhead(ch);
      if (!key) return;
      edit("timeline.delete", { item: key.id });
    },
    deleteKey: () => {
      const key = deletableKey();
      if (key) edit("timeline.delete", { item: key.id });
    },
    jumpToPreviousBindingMarker: (id: string) => {
      const tl = activeState();
      const ch = channels().find((item) => item.id === id);
      if (!tl || !ch) return;
      const prev = ch.keys.findLast((k) => k.seqFlicks < tl.timeFlicks);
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
    play: () => {
      if (canPlay()) deps.layer1Sender.timelineCommand("play");
    },
    pause: () => {
      if (activeState()) deps.layer1Sender.timelineCommand("pause");
    },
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
  };

  return () => sequence() === undefined ? null : controller;
}
