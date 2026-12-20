import { accessibleIconName } from "../../icons/iconNames.ts";
import { quickPickActions } from "../quickPickProviders.ts";
import { shortcutIndex } from "../shortcutDispatcher.ts";
import { sceneShortcuts } from "../shortcutKeys.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { accessibilityRows } from "./accessibilityHelp.ts";

export interface HelpShortcutRow {
  /** Key combo as a string, e.g. "Drag", "Space", "W / A / S / D". */
  keys: string;
  /** Human-readable description of the action. */
  action: string;
}

interface HelpSection {
  title: string;
  rows: readonly HelpShortcutRow[];
  gestures?: boolean;
}

const workbenchCommands = [
  quickPickActions[">"], quickPickActions[""], "local.settings",
  "workbench.action.toggleSidebarVisibility", "workbench.action.togglePanel",
  "workbench.action.toggleAuxiliaryBar", "local.layout.zen",
  "local.editor.back", "local.editor.forward", "local.editor.switchRecent",
  "local.editor.switchRecentReverse", "local.editor.reopenClosed",
];

const mouse: HelpSection = {
  title: "Mouse",
  gestures: true,
  rows: [
    { keys: "Drag", action: "Orbit camera around the scene" },
    { keys: "Right-drag / Shift-drag", action: "Pan camera" },
    { keys: "Middle-drag", action: "Roll camera" },
    { keys: "Scroll", action: "Zoom in / out" },
    { keys: "Double-click", action: "Recenter camera on clicked point" },
  ],
};

const touch: HelpSection = {
  title: "Touch",
  gestures: true,
  rows: [
    { keys: "One-finger drag", action: "Orbit camera" },
    { keys: "Two-finger pinch", action: "Zoom in / out" },
    { keys: "Two-finger drag", action: "Pan camera" },
  ],
};

const cameraMoves = [
  [["W", "forward"], ["A", "left"], ["S", "back"], ["D", "right"]],
  [["Q", "down"], ["E", "up"]],
] as const;

function cameraRows(store: WorkbenchStore, live: boolean, timeline: boolean) {
  const rows: HelpShortcutRow[] = [];
  const { byKey } = shortcutIndex(store, live);
  // The focused camera listens last, after commands and live gizmos.
  for (const movement of cameraMoves) {
    const keys: string[] = [];
    const directions: string[] = [];
    for (const [key, direction] of movement) {
      if (byKey.get(key)?.some(({ id, scene }) => store.describeAction(id)?.status.enabled ?? scene)) continue;
      keys.push(key);
      directions.push(direction);
    }
    if (keys.length) rows.push({ keys: keys.join(" / "), action: `Move camera ${directions.join(" / ")}` });
  }
  rows.push({
    keys: "Arrow keys",
    action: timeline ? "Orbit camera when not stepping the timeline" : "Orbit camera",
  }, { keys: "+ / -", action: "Zoom in / out" });
  return rows;
}

export type TimelineHelp = "playback" | "segments";

function timelineRows(store: WorkbenchStore, timeline: TimelineHelp) {
  const rows: HelpShortcutRow[] = [];
  function transport(id: string, code: string, action: string) {
    const command = store.describeAction(id);
    if (command && !command.status.enabled) return;
    // Without a host command, TimelineKeyboard only listens for the physical transport key.
    const keys = store.preferences.keys(id, command?.definition.shortcut || code);
    const physical = keys.includes(code);
    if (!command && !physical) return;
    if (physical && code !== "Space") action += " (Shift: ten frames)";
    rows.push({ keys: keys.join(" / ") || "Unassigned", action });
  }
  transport("timeline.play_pause", "Space", "Play / pause the visible timeline");
  transport("timeline.previous_frame", "ArrowLeft", "Step one frame back");
  transport("timeline.next_frame", "ArrowRight", "Step one frame forward");
  if (timeline === "segments") {
    rows.push({
      keys: "Delete / Backspace",
      action: "Delete the selected timeline lane segment when the timeline has focus",
    });
  }
  return rows;
}

export function helpSections(store: WorkbenchStore, live: boolean, timeline?: TimelineHelp) {
  const sections: HelpSection[] = [];
  const { preferences } = store;
  function add(title: string, rows: HelpShortcutRow[]) {
    if (rows.length) sections.push({ title, rows });
  }
  function command(rows: HelpShortcutRow[], id: string, description?: string) {
    const item = store.describeAction(id);
    if (!item?.status.enabled || (!live && !id.startsWith("local.") && !store.isBuiltInAction(id))) return;
    const keys = preferences.keys(id, item.definition.shortcut);
    if (!keys.length && !preferences.isBound(id)) return;
    rows.push({
      keys: keys.join(" / ") || "Unassigned",
      action: description ?? accessibleIconName(item.definition.title),
    });
  }

  const workbench: HelpShortcutRow[] = [];
  for (const id of workbenchCommands) command(workbench, id);
  add("Workbench", workbench);
  const keyboard = [
    { keys: "F6", action: "Focus the next workbench region" },
    { keys: "Shift + F6", action: "Focus the previous workbench region" },
    { keys: "Esc", action: "Cancel active selection mode or close dialogs" },
  ];
  command(keyboard, "local.chrome.help", "Open this Help dialog");
  add("Keyboard", keyboard);
  add("Accessibility", accessibilityRows(preferences.shortcut));

  if (store.primaryViewportEnabled()) {
    add("Focused 3D view", cameraRows(store, live, !!timeline));
    sections.push(mouse, touch);
    if (live) {
      const scene: HelpShortcutRow[] = [];
      for (const { id, title, shortcut } of sceneShortcuts) {
        if (id === "timeline.key_transform" && !timeline) continue;
        const item = store.describeAction(id);
        if (item && !item.status.enabled) continue;
        const keys = preferences.keys(id, item?.definition.shortcut ?? shortcut);
        scene.push({ keys: keys.join(" / ") || "Unassigned", action: title });
      }
      add("Live 3D session", scene);
    }
  }
  if (timeline) add("Timeline", timelineRows(store, timeline));
  return sections;
}
