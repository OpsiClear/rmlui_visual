import {
  assertEquals,
  assertMatch,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { selectPseudoLocale } from "../locale.ts";
import {
  activityChanges,
  collectionActivity,
  jobActivity,
  noticeActivity,
} from "./accessibilitySignals.ts";

Deno.test("Progress cues are milestone-based, independent across views and not replayed on unmute", () => {
  const job = {
    id: "task", label: "Render", running: true, cancelled: false, finished: false,
    phase: "Drawing", fraction: 0.23, error: "", cancellable: true,
  };
  const view = { viewId: "preview", entries: [job], revision: 1 };
  const early = jobActivity({ preview: view });
  assertEquals(activityChanges(undefined, early, true).sound, "progress");
  const later = jobActivity({ preview: { ...view, entries: [{ ...job, fraction: 0.27 }] } });
  assertEquals(activityChanges(early, later, true).sound, undefined);
  const next = jobActivity({ preview: { ...view, entries: [{ ...job, fraction: 0.47 }] } });
  const muted = activityChanges(later, next, false);
  assertEquals(muted.sound, undefined);
  assertMatch(muted.announcement, /Render.*47%/);
  assertEquals(activityChanges(next, next, true).sound, undefined);
  const concurrent = jobActivity({ preview: view, output: { ...view, viewId: "output", entries: [
    { ...job, error: "Missing asset" },
  ] } });
  const both = activityChanges(next, concurrent, true);
  assertEquals(both.sound, "error");
  assertMatch(both.announcement, /Missing asset/);
});

Deno.test("A phase change within a milestone is readable; Do Not Disturb filters progress but not errors", () => {
  const activity = (phase: string, error = "") => jobActivity({
    render: { viewId: "render", revision: 1, entries: [{
      id: "frame", label: "Render", running: !error, cancelled: false, finished: !!error,
      phase, fraction: 0.23, error, cancellable: false,
    }] },
  });
  const drawing = activity("Drawing");
  const saving = activity("Saving");
  const failure = activity("Saving", "Disk full");
  assertMatch(activityChanges(drawing, saving, false).announcement, /Saving.*23%/);
  assertEquals(activityChanges(drawing, saving, true, true), { announcement: "", sound: undefined });
  const urgent = activityChanges(saving, failure, true, true);
  assertMatch(urgent.announcement, /Error: Render.*Disk full/);
  assertEquals(urgent.sound, "error");
  assertEquals(activityChanges(failure, failure, true).announcement, "");
});

Deno.test("A language switch translates activity without announcing or sounding it again", () => {
  const read = () => jobActivity({
    render: { viewId: "render", revision: 1, entries: [{
      id: "frame", label: "Render", running: false, cancelled: false, finished: true,
      phase: "", fraction: 1, error: "Disk full", cancellable: false,
    }] },
  });
  const english = read();
  try {
    selectPseudoLocale((source) => source.replace("Error", "Fehler"));
    const german = read();
    assertEquals([...german.values()][0].text, "Fehler: Render — Disk full");
    assertEquals(activityChanges(english, german, true), { announcement: "", sound: undefined });
  } finally {
    selectPseudoLocale();
  }
});

Deno.test("An error replaces a loading notification even with the same ID; removing it is silent", () => {
  const notice = { id: "sync", title: "Sync", message: "Uploading", color: "blue", loading: true };
  const loading = noticeActivity([notice]);
  const error = noticeActivity([{ ...notice, color: "red", message: "Offline" }]);
  assertEquals(activityChanges(undefined, loading, true).sound, "progress");
  assertEquals(activityChanges(loading, error, true).sound, "error");
  assertEquals(activityChanges(loading, error, false).sound, undefined);
  assertMatch(activityChanges(loading, error, false).announcement, /Offline/);
  assertEquals(activityChanges(error, noticeActivity([]), true).sound, undefined);
});

Deno.test("Indeterminate collections and row progress are readable even with audio off", () => {
  const base = { id: "scene", label: "Scene", rows: [] };
  const loading = collectionActivity({ scene: { ...base, state: "Loading" } });
  const rows = collectionActivity({ scene: {
    ...base, state: "Ready", rows: [
      { id: "tiles", title: "Tiles", depth: 0, progress: { completed: 1, total: 4 } },
      { id: "index", title: "Index", depth: 0, progress: { completed: 1, total: 0 } },
    ],
  } });
  const changes = activityChanges(loading, rows, false);
  assertEquals(changes.sound, undefined);
  assertMatch(changes.announcement, /Tiles.*25%/);
  assertMatch(changes.announcement, /In progress: Index/);
  const failure = collectionActivity({ scene: { ...base, state: "Error", message: "Read failed" } });
  assertEquals(activityChanges(rows, failure, true).sound, "error");
});
