import { type Accessor, createMemo, createSignal, getOwner } from "solid-js";
import {
  type DocumentStore,
  sameMembers,
  type TimelineSelection,
} from "../../protocol/documentStore.ts";
import type { Layer1Sender } from "../../protocol/layer1Handler.ts";
import type { DocumentValueJson } from "../../protocol/layer1Messages.ts";
import type {
  AnimationKey,
  TimelineAnimation,
} from "../../session/animationTimeline.ts";
import {
  type Graph,
  insideClip,
  validTime,
} from "./layer1AnimationGraph.ts";

const empty: readonly never[] = [];
const time = (flicks: number) => ({ $type: "time", flicks } as const);
const handleFields = {
  leftTime: "left_time",
  leftValue: "left_value",
  rightTime: "right_time",
  rightValue: "right_value",
};

interface Selection {
  primary: string;
  objects: readonly string[];
}

const none: Selection = { primary: "", objects: empty };

// Mounted controls subscribe to individual fields, not every playback packet.
// Headless callers outside a Solid owner read on demand without subscriptions.
export function timelineField<T>(read: Accessor<T>): Accessor<T> {
  return getOwner() ? createMemo(read) : read;
}

function hasItem(graph: Graph, id: string) {
  return graph.keys.has(id) || graph.clips.has(id) ||
    graph.tracks.some((track) => track.id === id);
}

function validSelection(graph: Graph, { primary, objects }: Selection) {
  if (!objects.length) return !primary;
  return objects.includes(primary) && objects.every((id) => hasItem(graph, id)) &&
    (objects.length === 1 || new Set(objects).size === objects.length);
}

function sameSelection(a: Selection, b: Selection) {
  return a.primary === b.primary && sameMembers(a.objects, b.objects);
}

export function createLayer1Animation(
  store: DocumentStore,
  sender: Layer1Sender,
  graph: () => Graph | undefined,
): TimelineAnimation {
  const state = () => graph() ? store.timelineState() : null;
  // Later gestures act on the last pick, even before the host echoes it.
  // Playback can repeat a selection, and a batch can skip intermediate picks.
  const pending: Selection[] = [];
  const [pickRevision, picked] = createSignal(0);
  let lastPick: TimelineSelection | undefined;
  let confirmed = none;
  let shown = none;
  let validated: Graph | undefined;
  const choice = timelineField(() => {
    pickRevision();
    const current = graph();
    const incoming = current && store.timelineSelection();
    if (incoming !== lastPick) {
      const echo = incoming && incoming.sequenceId === lastPick?.sequenceId
        ? pending.findLastIndex((item) => sameSelection(item, incoming))
        : -1;
      if (echo < 0) {
        pending.length = 0;
        confirmed = incoming ?? none;
      } else {
        confirmed = pending[echo];
        pending.splice(0, echo + 1);
      }
      lastPick = incoming;
    }
    const next = pending.at(-1) ?? confirmed;
    if (validated !== current || shown !== next) {
      validated = current;
      if (!current || !validSelection(current, next)) {
        // A removal can precede its selection packet. Do not fall back to the
        // previous key while a destructive shortcut is still in flight.
        pending.length = 0;
        confirmed = shown = none;
      } else shown = next;
    }
    return shown;
  });
  const selected = () => choice().objects;

  const select = (ids: readonly string[], primary = ids.at(-1) ?? "") => {
    const current = graph();
    const selection = { primary, objects: ids };
    if (!current) return false;
    if (sameSelection(choice(), selection)) return true;
    if (!validSelection(current, selection)) return false;
    if (sender.timelineCommand("selectItems", {
      sequenceId: store.timelineState()!.sequenceId,
      selection,
    }) === false) return false;
    while (pending.length >= 32) pending.shift();
    pending.push(selection);
    picked((revision) => revision + 1);
    return true;
  };

  const invoke = (
    id: string,
    params: Record<string, DocumentValueJson>,
    items?: readonly string[],
  ) => {
    const tl = state();
    if (!tl) return;
    const context = { view: "timeline", scope: tl.sequenceId };
    if (!items) return sender.invokeOperator(id, params, context);
    // The operator consumes the host's selection. Bind it to the ordered IDs so
    // a refused selection cannot move or delete whatever was selected before.
    const { objects, primary } = choice();
    if (
      !sameMembers(objects, items) &&
      !select(items, items.includes(primary) ? primary : undefined)
    ) return;
    sender.invokeOperator(id, params, { ...context, item: JSON.stringify(items) });
  };

  function move(kind: "clip" | "key", ids: readonly string[], delta: number) {
    const current = graph();
    if (!current || !ids.length || !delta || !validTime(delta)) return;
    for (const id of ids) {
      if (kind === "clip") {
        if (!current.clips.has(id)) return;
      } else {
        const key = current.keys.get(id);
        if (!key || !insideClip(key.clip, key.time + delta)) return;
      }
    }
    const params = { delta: time(delta) };
    if (ids.length === 1) return invoke(`${kind}.move`, { ...params, [kind]: ids[0] });

    // Native move operators filter by type. Guard the entire ordered pick,
    // including tracks and other items that are not part of this drag.
    const members = kind === "key" ? current.keys : current.clips;
    const objects = selected();
    const wanted = new Set(ids);
    if (wanted.size !== ids.length) return;
    if (objects.every((id) => !members.has(id) || wanted.delete(id)) && !wanted.size) {
      return invoke(`${kind}.move`, params, objects);
    }
    const keep = objects.filter((id) => !members.has(id));
    invoke(`${kind}.move`, params, keep.length ? [...keep, ...ids] : ids);
  }

  return {
    sequenceId: timelineField(() => state()?.sequenceId ?? ""),
    sequences: () => graph()?.sequences ?? empty,
    start: timelineField(() => state()?.startFlicks ?? 0),
    duration: timelineField(() => state()?.durationFlicks ?? 0),
    time: () => state()?.timeFlicks ?? 0,
    rateNumerator: timelineField(() => state()?.rateNumerator ?? 0),
    rateDenominator: timelineField(() => state()?.rateDenominator ?? 0),
    tracks: () => graph()?.tracks ?? empty,
    selected,
    primary: () => choice().primary,
    key: (id) => graph()?.keys.get(id),
    keyGroup: (id) => graph()?.groups.get(id) ?? empty,
    keyAtPlayhead(channel) {
      const keys = graph()?.unmuted.get(store.timelineState()!.timeFlicks);
      if (!keys) return;
      if (channel === undefined) return keys.length === 1 ? keys[0] : undefined;
      let found: AnimationKey | undefined;
      for (const key of keys) {
        if (key.channel !== channel) continue;
        if (found) return;
        found = key;
      }
      return found;
    },
    trimTargets: (clip) => graph()?.trimTargets(clip) ?? empty,
    select,
    selectObject(id) {
      if (
        graph()?.tracks.some((track) => track.targets.some((t) => t.id === id)) &&
        Object.hasOwn(store.objects(), id)
      ) sender.updateSelection(id, [id]);
    },
    chooseSequence(id) {
      if (graph()?.sequences.some((sequence) => sequence.id === id)) {
        sender.timelineCommand("chooseSequence", { sequenceId: id });
      }
    },
    addSequence: () => invoke("sequence.add", {}),
    addTrack() {
      const tl = state();
      if (tl) invoke("track.add", { sequence: tl.sequenceId });
    },
    addClip() {
      const tl = state();
      const tracks = graph()?.tracks;
      if (!tl || !tracks?.length) return;
      let track = tracks[0].id;
      for (const id of selected()) {
        if (tracks.some((candidate) => candidate.id === id)) track = id;
      }
      const duration = tl.startFlicks + tl.durationFlicks - tl.timeFlicks;
      if (duration > 0) {
        invoke("clip.add", { track, start: time(tl.timeFlicks), duration: time(duration) });
      }
    },
    mute(track, mute) {
      if (graph()?.tracks.some((candidate) => candidate.id === track)) {
        invoke("track.set_mute", { track, mute });
      }
    },
    moveKeys: (ids, delta) => move("key", ids, delta),
    moveClips: (ids, delta) => move("clip", ids, delta),
    setClipRange(clip, start, duration, offset) {
      if (
        !graph()?.clips.has(clip) || !validTime(start) || !validTime(duration) ||
        duration <= 0 || !validTime(start + duration) || !validTime(offset)
      ) return;
      invoke("clip.set_range", {
        clip,
        start: time(start),
        duration: time(duration),
        offset: time(offset),
      });
    },
    setKeyValue(key, value) {
      if (graph()?.keys.has(key) && Number.isFinite(value)) {
        invoke("key.set_value", { key, value });
      }
    },
    setKeyInterpolation(key, interpolation) {
      if (
        graph()?.keys.has(key) &&
        (interpolation === "constant" || interpolation === "linear" ||
          interpolation === "bezier")
      ) invoke("key.set_interpolation", { key, interpolation });
    },
    setKeyTime(key, at) {
      const clip = graph()?.keys.get(key)?.clip;
      if (!clip || !validTime(at) || !insideClip(clip, at)) return;
      const local = at - clip.start + clip.offset;
      if (validTime(local)) invoke("key.set_time", { key, time: time(local) });
    },
    setKeyHandle(key, field, value) {
      if (!graph()?.keys.has(key) || !Number.isFinite(value)) return;
      const isTime = field === "leftTime" || field === "rightTime";
      if (isTime && (!validTime(value) || (field === "leftTime" ? value > 0 : value < 0))) return;
      invoke("key.set_handles", {
        key,
        [handleFields[field]]: isTime ? time(value) : value,
      });
    },
    remove(ids) {
      const current = graph();
      if (!current || !ids.length) return;
      if (ids.length > 1) invoke("timeline.delete", {}, ids);
      else if (hasItem(current, ids[0])) invoke("timeline.delete", { item: ids[0] });
    },
    first() {
      if (state()) sender.timelineCommand("first");
    },
    last() {
      if (state()) sender.timelineCommand("last");
    },
    undo() {
      if (state()) sender.undoRedo("undo");
    },
    redo() {
      if (state()) sender.undoRedo("redo");
    },
  };
}
