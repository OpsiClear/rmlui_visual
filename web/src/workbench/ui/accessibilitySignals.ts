import { type Accessor, createEffect, onCleanup } from "solid-js";
import type { CollectionSnapshot, JobsSnapshot } from "../types.ts";
import { stripIcons } from "../../icons/iconNames.ts";

export interface AccessibleNotice {
  id: string;
  title: string;
  message: string;
  color: string;
  loading: boolean;
  action?: { label: string };
}

export function noticeText(notice: AccessibleNotice) {
  const kind = notice.color === "red" ? "Error" : notice.loading ? "Progress"
    : notice.color === "yellow" || notice.color === "orange" ? "Warning"
    : notice.color === "green" || notice.color === "teal" || notice.color === "lime" ? "Success"
    : "Notification";
  const action = notice.action && `Action: ${stripIcons(notice.action.label)}`;
  return [`${kind}: ${notice.title}`, notice.message, action].filter(Boolean).join("\n");
}

export type Cue = "progress" | "error";
interface Activity {
  kind: Cue;
  text: string;
  milestone?: number;
  progressLabel?: string;
}
export type Activities = Map<string, Activity>;

function progress(label: string, fraction: number): Activity {
  const percent = Math.round(Math.max(0, Math.min(1, fraction)) * 100);
  return {
    kind: "progress",
    text: `Progress: ${label} — ${percent}%`,
    progressLabel: label,
    // Preserve the exact text in Accessible View, but don't chime on every frame.
    milestone: Math.floor(percent / 10),
  };
}

export function jobActivity(jobs: Readonly<Record<string, JobsSnapshot>>) {
  const result: Activities = new Map();
  for (const { viewId, entries } of Object.values(jobs)) {
    for (const job of entries) {
      const key = JSON.stringify([viewId, job.id]);
      const label = job.label || job.id;
      if (job.error) {
        result.set(key, { kind: "error", text: `Error: ${label} — ${job.error}` });
      } else if (job.cancelled || job.finished) {
        result.set(key, { kind: "progress", text: `${job.cancelled ? "Cancelled" : "Completed"}: ${label}` });
      } else if (job.running) {
        const phase = job.phase ? `${label} — ${job.phase}` : label;
        result.set(key, progress(phase, Number.isFinite(job.fraction) ? job.fraction : 0));
      }
    }
  }
  return result;
}

export function collectionActivity(collections: Readonly<Record<string, CollectionSnapshot>>) {
  const result: Activities = new Map();
  for (const collection of Object.values(collections)) {
    const { id, state, message, label } = collection;
    if (state === "Error" || state === "Loading") {
      result.set(JSON.stringify([id]), {
        kind: state === "Error" ? "error" : "progress",
        text: `${state}: ${label}${message ? ` — ${message}` : ""}`,
      });
    } else if (state === "Ready") {
      for (const row of collection.rows) {
        if (!row.progress) continue;
        const { completed, total } = row.progress;
        const title = stripIcons(row.title) || label;
        result.set(JSON.stringify([id, row.id]), total
          ? progress(title, completed / total)
          : { kind: "progress", text: `In progress: ${title}` });
      }
    }
  }
  return result;
}

export function noticeActivity(visible: readonly AccessibleNotice[]) {
  const result: Activities = new Map();
  for (const notice of visible) {
    const error = notice.color === "red";
    if (!error && !notice.loading) continue;
    result.set(notice.id, {
      kind: error ? "error" : "progress",
      text: noticeText(notice),
      milestone: error ? undefined : 0,
    });
  }
  return result;
}

/** Coalesce simultaneous updates, preferring an error tone to progress. */
export function activityChanges(previous: Activities | undefined, current: Activities, audible: boolean, quiet = false) {
  let sound: Cue | undefined;
  const changes: string[] = [];
  for (const [id, item] of current) {
    if (quiet && item.kind !== "error") continue;
    const last = previous?.get(id);
    if (last?.kind === item.kind && last.progressLabel === item.progressLabel &&
      (last.milestone ?? last.text) === (item.milestone ?? item.text)) {
      continue;
    }
    changes.push(item.text);
    if (audible && sound !== "error") sound = item.kind;
  }
  return { sound, announcement: changes.join("\n") };
}

/** Audio must be unlocked by a user gesture, including after restoring a profile. */
export function createSignalPlayer(enabled: Accessor<boolean>) {
  let audio: AudioContext | undefined;
  createEffect(() => {
    if (!enabled() || typeof AudioContext === "undefined") return;
    const unlock = () => {
      if (!audio) {
        try {
          audio = new AudioContext();
        } catch (error) {
          if (error instanceof DOMException && error.name === "NotSupportedError") return;
          throw error;
        }
      }
      if (audio.state === "suspended") void audio.resume();
    };
    if (navigator.userActivation?.hasBeenActive) unlock();
    document.addEventListener("keydown", unlock, true);
    document.addEventListener("pointerdown", unlock, true);
    onCleanup(() => {
      document.removeEventListener("keydown", unlock, true);
      document.removeEventListener("pointerdown", unlock, true);
      if (audio) void audio.close();
      audio = undefined;
    });
  });

  return (kind: Cue) => {
    if (audio?.state !== "running") return;
    const oscillator = audio.createOscillator();
    const gain = audio.createGain();
    const start = audio.currentTime;
    const error = kind === "error";
    const end = start + (error ? 0.24 : 0.13);
    oscillator.frequency.setValueAtTime(error ? 440 : 660, start);
    oscillator.frequency.exponentialRampToValueAtTime(error ? 180 : 880, end);
    gain.gain.setValueAtTime(0, start);
    gain.gain.linearRampToValueAtTime(0.08, start + 0.01);
    gain.gain.linearRampToValueAtTime(0, end);
    oscillator.connect(gain).connect(audio.destination);
    oscillator.start(start);
    oscillator.stop(end);
  };
}
