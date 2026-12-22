import { type Accessor, createEffect, onCleanup } from "solid-js";
import type { CollectionSnapshot, JobsSnapshot } from "../types.ts";
import { stripIcons } from "../../icons/iconNames.ts";
import { t } from "../locale.ts";

export interface AccessibleNotice {
  id: string;
  title: string;
  message: string;
  color: string;
  loading: boolean;
  action?: { label: string };
}

export function noticeText(notice: AccessibleNotice) {
  const { color, title } = notice;
  const heading = color === "red" ? t("Error: {title}", { title })
    : notice.loading ? t("Progress: {title}", { title })
    : color === "yellow" || color === "orange" ? t("Warning: {title}", { title })
    : color === "green" || color === "teal" || color === "lime" ? t("Success: {title}", { title })
    : t("Notification: {title}", { title });
  const action = notice.action && t("Action: {action}", { action: stripIcons(notice.action.label) });
  return [heading, notice.message, action].filter(Boolean).join("\n");
}

export type Cue = "progress" | "error";
interface Activity {
  kind: Cue;
  text: string;
  /** The host's data behind `text`. A language switch changes the text, not the activity. */
  data: string;
  milestone?: number;
  progressLabel?: string;
}
export type Activities = Map<string, Activity>;

function progress(label: string, fraction: number): Activity {
  const percent = Math.round(Math.max(0, Math.min(1, fraction)) * 100);
  return {
    kind: "progress",
    text: t("Progress: {title} — {percent}%", { title: label, percent }),
    data: label,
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
        result.set(key, {
          kind: "error", data: JSON.stringify([label, job.error]),
          text: t("Error: {title} — {message}", { title: label, message: job.error }),
        });
      } else if (job.cancelled || job.finished) {
        result.set(key, {
          kind: "progress", data: JSON.stringify([label, job.cancelled]),
          text: job.cancelled ? t("Cancelled: {title}", { title: label }) : t("Completed: {title}", { title: label }),
        });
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
      const values = { title: label, message: message ?? "" };
      result.set(JSON.stringify([id]), {
        kind: state === "Error" ? "error" : "progress",
        data: JSON.stringify([label, message]),
        text: state === "Error"
          ? message ? t("Error: {title} — {message}", values) : t("Error: {title}", values)
          : message ? t("Loading: {title} — {message}", values) : t("Loading: {title}", values),
      });
    } else if (state === "Ready") {
      for (const row of collection.rows) {
        if (!row.progress) continue;
        const { completed, total } = row.progress;
        const title = stripIcons(row.title) || label;
        result.set(JSON.stringify([id, row.id]), total
          ? progress(title, completed / total)
          : { kind: "progress", text: t("In progress: {title}", { title }), data: title });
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
      data: JSON.stringify([notice.title, notice.message, notice.action?.label]),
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
      (last.milestone ?? last.data) === (item.milestone ?? item.data)) {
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
