import {
  assert,
  assertEquals,
  assertFalse,
  assertMatch,
  assertNotMatch,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createWorkbenchStore } from "../workbenchStore.ts";
import { helpSections } from "./helpDialog.ts";

Deno.test("Bare and 2D workbenches show current shortcuts, not scene gestures or host data", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  store.addAction({ id: "export", title: "Private document", shortcut: "Alt+X", placements: [] });
  for (const live of [false, true]) {
    if (live) store.setViewKinds({ image: "viewport2d" });
    const sections = helpSections(store, live);
    assertEquals(sections.map(({ title }) => title), ["Workbench", "Keyboard", "Accessibility"]);
    const rows = sections.flatMap((section) => section.rows);
    assertNotMatch(JSON.stringify(rows), /camera|3D|timeline|gizmo|Private document|Alt\+X/i);
    assert(rows.some(({ keys }) => keys === "F6"));
    assert(rows.some(({ keys }) => keys === "Shift + F6"));
    assert(rows.some(({ keys }) => keys === "Esc"));
    assert(rows.some(({ action, keys }) => action === "Command Palette" && keys.includes("F1")));
    assert(rows.some(({ action, keys }) => action === "Quick Open" && keys.includes("Ctrl+P")));
  }
});

Deno.test("The reference follows registered bindings, remaps, unassignments and action availability", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  store.configureLayout([{ id: "output", title: "Output", defaultArea: "Panel" }]);
  const unregister = store.registerLocalAction({
    id: "local.chrome.help", title: "Help", shortcut: "Shift+/", placements: [],
  }, () => store.setContextKey("helpOpen", true));
  const prefs = store.preferences;
  prefs.setShortcut("workbench.action.showCommands", "Alt+P");
  prefs.setShortcut("workbench.action.togglePanel", "Alt+J");
  prefs.setShortcut("local.chrome.help", null);
  prefs.setShortcut("local.accessibleView", "Alt+F9");
  prefs.setShortcut("local.lockHover", null);
  const rows = helpSections(store, false).flatMap((section) => section.rows);
  assertEquals(rows.filter((row) => row.action === "Command Palette"), [
    { action: "Command Palette", keys: "Alt+P" },
  ]);
  assertEquals(rows.find((row) => row.action === "Toggle Panel")?.keys, "Alt+J");
  assertEquals(rows.find((row) => row.action.startsWith("Read"))?.keys, "Alt+F9");
  assertEquals(rows.find((row) => row.action.startsWith("Lock"))?.keys, "Unassigned");
  assertEquals(rows.filter((row) => row.action === "Open this Help dialog"), [
    { keys: "Unassigned", action: "Open this Help dialog" },
  ]);
  unregister();
  store.setRemoteActionStatuses({ "workbench.action.togglePanel": { enabled: false } });
  const updated = helpSections(store, true).flatMap((section) => section.rows);
  assertFalse(updated.some((row) => row.action === "Open this Help dialog" || row.keys === "Alt+J"));
});

Deno.test("Editor shortcuts describe available navigation, not the names of recent editors", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  store.preferences.setShortcut("local.editor.switchRecent", "Alt+R");
  store.preferences.setShortcut("local.editor.switchRecentReverse", "Alt+Shift+R");
  assertNotMatch(JSON.stringify(helpSections(store, false)), /Alt\+(Shift\+)?R/);
  for (const id of ["first", "second", "third"]) {
    store.openEditorTab({ id, title: `Private editor ${id}`, kind: "custom" });
  }
  const rows = helpSections(store, false).flatMap((section) => section.rows);
  assert(rows.some(({ keys }) => keys === "Alt+R"));
  assert(rows.some(({ keys }) => keys === "Alt+Shift+R"));
  assertNotMatch(JSON.stringify(rows), /Private editor/);
});

Deno.test("Camera movement yields to live gizmos and follows their current assignments", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: true });
  const standalone = helpSections(store, false);
  assert(standalone.some((section) => section.title === "Mouse"));
  assert(standalone.some((section) => section.title === "Touch"));
  const camera = standalone.find((section) => section.title === "Focused 3D view")!.rows;
  for (const keys of ["W / A / S / D", "Q / E", "Arrow keys"]) {
    assert(camera.some((row) => row.keys === keys));
  }
  assertNotMatch(JSON.stringify(standalone), /live|gizmo|timeline|key transform/i);
  const live = helpSections(store, true).flatMap((section) => section.rows);
  assert(live.some(({ keys, action }) => keys === "W" && action === "Move Gizmo"));
  assert(live.some(({ keys }) => keys === "A / S / D"));
  assertFalse(live.some(({ keys }) => keys === "Q / E"));
  store.preferences.setShortcut("local.gizmo.translate", "Alt+M");
  store.preferences.setShortcut("local.gizmo.rotate", null);
  store.addAction({ id: "edit.undo", title: "Undo private change", shortcut: "Alt+U", placements: [] });
  store.setRemoteActionStatuses({ "edit.undo": { visible: false } });
  const changed = helpSections(store, true).flatMap((section) => section.rows);
  assertEquals(changed.find((row) => row.action === "Move Gizmo")?.keys, "Alt+M");
  assertEquals(changed.find((row) => row.action === "Rotate Gizmo")?.keys, "Unassigned");
  assert(changed.some(({ keys }) => keys === "W / A / S / D"));
  assert(changed.some(({ keys }) => keys === "Q / E"));
  assertNotMatch(JSON.stringify(changed), /timeline|undo|Alt\+U/i);
});

Deno.test("Timeline hints follow transport bindings and require segment deletion support", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const playback = helpSections(store, true, "playback").find((section) => section.title === "Timeline")!.rows;
  assert(playback.some(({ keys }) => keys === "Space"));
  for (const key of ["ArrowLeft", "ArrowRight"]) {
    assertMatch(playback.find((row) => row.keys === key)!.action, /Shift.*ten frames/);
  }
  assertFalse(playback.some(({ keys }) => keys.includes("Delete")));
  store.addAction({ id: "timeline.previous_frame", title: "Previous", shortcut: "ArrowLeft", placements: [] });
  store.preferences.setShortcut("timeline.previous_frame", "Alt+B");
  store.preferences.setShortcut("timeline.play_pause", null);
  const edited = helpSections(store, true, "segments").find((section) => section.title === "Timeline")!.rows;
  assertFalse(edited.some(({ keys }) => keys === "ArrowLeft" || keys === "Space"));
  assertNotMatch(edited.find((row) => row.keys === "Alt+B")!.action, /Shift/);
  assertMatch(edited.find((row) => row.keys.includes("Delete"))!.action, /selected timeline lane segment.*focus/);
});
