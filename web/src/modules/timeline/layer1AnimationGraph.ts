import type {
  DocumentObjectJson,
  DocumentValueJson,
} from "../../protocol/layer1Messages.ts";
import type {
  AnimationClip,
  AnimationKey,
  AnimationMarker,
  AnimationTarget,
  AnimationTrack,
} from "../../session/animationTimeline.ts";
import { t } from "../../workbench/locale.ts";

type Objects = Record<string, DocumentObjectJson>;
type Field = DocumentValueJson | undefined;

export function validTime(value: number): boolean {
  return Number.isInteger(value) && Math.abs(value) <= 2 ** 52;
}

function time(value: Field, legacy: boolean): number | undefined {
  if (value && typeof value === "object" && !Array.isArray(value)) {
    if (value.$type === "time") return value.flicks;
    if (legacy && value.$type === "int") return value.value;
  }
  if (legacy && typeof value === "number") return value;
}

function target(value: Field, legacy: boolean): string {
  if (value && typeof value === "object" && !Array.isArray(value)) {
    if (value.$type === "ref") return value.id;
  }
  return legacy && typeof value === "string" ? value : "";
}

function nameOf(objects: Objects, id: string): string {
  const name = Object.hasOwn(objects, id) && objects[id].properties.name;
  return typeof name === "string" && name ? name : id;
}

function propertyLabel(property: string): string {
  return property.replace(/^[a-z]/, (letter) => letter.toUpperCase());
}

function axis(name: string): string {
  return /^[xyz]$/.test(name) ? name.toUpperCase() : name;
}

/** The interface's name for a transform or color component, or undefined for any other component. */
export function componentName(component: string): string | undefined {
  if (component.startsWith("translation.")) {
    return t("Location {axis}", { axis: axis(component.slice("translation.".length)) });
  }
  if (component.startsWith("rotation_degrees.")) {
    return t("Rotation {axis}", { axis: axis(component.slice("rotation_degrees.".length)) });
  }
  if (component.startsWith("scale.")) {
    return t("Scale {axis}", { axis: axis(component.slice("scale.".length)) });
  }
  switch (component) {
    case "r": return t("Red");
    case "g": return t("Green");
    case "b": return t("Blue");
    case "a": return t("Alpha");
  }
}

interface Channel {
  id: string;
  targetId: string;
  targetLabel: string;
  property: string;
  component: string;
  keys: AnimationKey[];
}

interface Clip {
  clip: AnimationClip;
  channels: Channel[];
}

export interface Track {
  id: string;
  label: string;
  muted: boolean;
  animation: boolean;
  clips: Clip[];
}

export function insideClip(clip: AnimationClip, at: number) {
  return at >= clip.start && at < clip.start + clip.duration;
}

function readClip(objects: Objects, id: string, legacy: boolean): Clip | undefined {
  const source = objects[id];
  const start = time(source.properties.start, legacy);
  const duration = time(source.properties.duration, legacy);
  const offset = time(source.properties.offset, legacy) ?? 0;
  if (
    start === undefined || duration === undefined || duration <= 0 ||
    !validTime(start) || !validTime(duration) || !validTime(start + duration) ||
    !validTime(offset)
  ) return;
  const clip = { id, label: nameOf(objects, id), start, duration, offset };
  const channels: Channel[] = [];
  for (const channel of source.children) {
    if (!Object.hasOwn(objects, channel)) continue;
    const child = objects[channel];
    if (child.type !== "channel") continue;
    const targetId = target(child.properties.target, legacy);
    const property = child.properties.property;
    if (!targetId || typeof property !== "string" || !property) continue;
    const targetLabel = nameOf(objects, targetId);
    const component = typeof child.properties.component === "string"
      ? child.properties.component
      : "";
    const title = propertyLabel(property);
    const label = component ? componentName(component) ?? axis(component) : title;
    const caption = `${targetLabel} · ${title}${component ? ` · ${label}` : ""}`;
    const keys: AnimationKey[] = [];
    for (const key of child.children) {
      if (!Object.hasOwn(objects, key) || objects[key].type !== "key") continue;
      const fields = objects[key].properties;
      const local = time(fields.time, legacy);
      const { value, interpolation, left_value, right_value } = fields;
      const leftValue = typeof left_value === "number" ? left_value : 0;
      const rightValue = typeof right_value === "number" ? right_value : 0;
      if (
        local === undefined || !validTime(local) || typeof value !== "number" ||
        !Number.isFinite(value) || !Number.isFinite(leftValue) ||
        !Number.isFinite(rightValue)
      ) continue;
      const at = local - offset + start;
      if (!validTime(at) || (legacy && !insideClip(clip, at))) continue;
      keys.push({
        id: key,
        channel,
        label,
        caption,
        clip,
        time: at,
        value,
        interpolation: interpolation === "bezier" || interpolation === "constant"
          ? interpolation
          : "linear",
        leftTime: time(fields.left_time, legacy) ?? 0,
        rightTime: time(fields.right_time, legacy) ?? 0,
        leftValue,
        rightValue,
      });
    }
    channels.push({ id: channel, targetId, targetLabel, property, component, keys });
  }
  return { clip, channels };
}

// Both the flat binding API and the editor walk the same document children, not
// the order of the snapshot dictionary or the evaluation order of the clips.
export function readTracks(objects: Objects, sequenceId: string, legacy: boolean) {
  const tracks: Track[] = [];
  if (!sequenceId || !Object.hasOwn(objects, sequenceId)) return tracks;
  for (const id of objects[sequenceId].children) {
    if (!Object.hasOwn(objects, id)) continue;
    const track = objects[id];
    if (track.type !== "track") continue;
    const { kind, mute } = track.properties;
    const animation = typeof kind !== "string" || kind === "animation" ||
      (legacy && !kind);
    const muted = mute === true;
    if (legacy && (!animation || muted)) continue;
    const clips: Clip[] = [];
    if (animation) {
      for (const child of track.children) {
        if (!Object.hasOwn(objects, child) || objects[child].type !== "clip") continue;
        const clip = readClip(objects, child, legacy);
        if (clip) clips.push(clip);
      }
    }
    tracks.push({ id, label: nameOf(objects, id), muted, animation, clips });
  }
  return tracks;
}

type Times = Map<number, AnimationKey[]>;

function append(times: Times, key: AnimationKey): AnimationKey[] {
  let members = times.get(key.time);
  if (!members) times.set(key.time, members = []);
  members.push(key);
  return members;
}

function markers(times: Times): AnimationMarker[] {
  return Array.from(times, ([time, keys]) => ({ time, keys }))
    .sort((a, b) => a.time - b.time);
}

interface Index {
  keys: Map<string, AnimationKey>;
  groups: Map<string, AnimationKey[]>;
  unmuted: Times;
}

function targetRows(clips: Clip[], index?: Index, muted = false): AnimationTarget[] {
  const targets = new Map<string, {
    label: string;
    properties: Map<string, Times>;
    summary: Times;
  }>();
  for (const { channels, clip } of clips) {
    for (const { targetId, targetLabel, property, keys } of channels) {
      let row = targets.get(targetId);
      if (!row) {
        row = { label: targetLabel, properties: new Map(), summary: new Map() };
        targets.set(targetId, row);
      }
      let times = row.properties.get(property);
      if (!times) row.properties.set(property, times = new Map());
      for (const key of keys) {
        // Trim previews have no index and include the clip's hidden keys.
        if (index) {
          index.keys.set(key.id, key);
          if (!insideClip(clip, key.time)) continue;
          if (!muted) append(index.unmuted, key);
        }
        const group = append(times, key);
        index?.groups.set(key.id, group);
        append(row.summary, key);
      }
    }
  }
  return Array.from(targets, ([id, row]) => ({
    id,
    label: row.label,
    markers: markers(row.summary),
    properties: Array.from(row.properties, ([property, times]) => ({
      property,
      label: propertyLabel(property),
      markers: markers(times),
    })),
  }));
}

export interface Graph extends Index {
  sequences: { id: string; label: string }[];
  tracks: AnimationTrack[];
  clips: Map<string, Clip>;
  trimTargets(id: string): readonly AnimationTarget[];
}

export function projectAnimation(
  objects: Objects,
  roots: readonly string[],
  source: Track[],
): Graph {
  const sequences: { id: string; label: string }[] = [];
  for (const id of roots) {
    if (Object.hasOwn(objects, id) && objects[id].type === "sequence") {
      sequences.push({ id, label: nameOf(objects, id) });
    }
  }
  const index: Index = { keys: new Map(), groups: new Map(), unmuted: new Map() };
  const clips = new Map<string, Clip>();
  const tracks: AnimationTrack[] = [];
  // Later siblings win and appear on top; clip and channel order is unchanged.
  for (let i = source.length - 1; i >= 0; i--) {
    const track = source[i];
    for (const entry of track.clips) clips.set(entry.clip.id, entry);
    tracks.push({
      id: track.id,
      label: track.label,
      animation: track.animation,
      muted: track.muted,
      clips: track.clips.map(({ clip }) => clip),
      targets: targetRows(track.clips, index, track.muted),
    });
  }
  let trim: { id: string; targets: AnimationTarget[] } | undefined;
  return {
    sequences,
    tracks,
    clips,
    ...index,
    trimTargets(id: string) {
      if (trim?.id !== id) {
        const clip = clips.get(id);
        trim = { id, targets: clip ? targetRows([clip]) : [] };
      }
      return trim.targets;
    },
  };
}
