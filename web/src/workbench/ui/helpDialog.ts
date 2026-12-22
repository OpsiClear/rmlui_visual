import { accessibleIconName } from "../../icons/iconNames.ts";
import { message, t } from "../locale.ts";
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

function gestureSections(): HelpSection[] {
  return [{
    title: t("Mouse"),
    gestures: true,
    rows: [
      { keys: t("Drag"), action: t("Orbit camera around the scene") },
      { keys: t("Right-drag / Shift-drag"), action: t("Pan camera") },
      { keys: t("Middle-drag"), action: t("Roll camera") },
      { keys: t("Scroll"), action: t("Zoom in / out") },
      { keys: t("Double-click"), action: t("Recenter camera on clicked point") },
    ],
  }, {
    title: t("Touch"),
    gestures: true,
    rows: [
      { keys: t("One-finger drag"), action: t("Orbit camera") },
      { keys: t("Two-finger pinch"), action: t("Zoom in / out") },
      { keys: t("Two-finger drag"), action: t("Pan camera") },
    ],
  }];
}

const cameraMoves = [
  [
    ["W", message("direction|forward")], ["A", message("direction|left")],
    ["S", message("direction|back")], ["D", message("direction|right")],
  ],
  [["Q", message("direction|down")], ["E", message("direction|up")]],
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
      directions.push(t(direction));
    }
    if (keys.length) {
      rows.push({
        keys: keys.join(" / "), action: t("Move camera {directions}", { directions: directions.join(" / ") }),
      });
    }
  }
  rows.push({
    keys: t("Arrow keys"),
    action: timeline ? t("Orbit camera when not stepping the timeline") : t("Orbit camera"),
  }, { keys: "+ / -", action: t("Zoom in / out") });
  return rows;
}

export type TimelineHelp = "playback" | "segments";

function timelineRows(store: WorkbenchStore, timeline: TimelineHelp) {
  const rows: HelpShortcutRow[] = [];
  function transport(id: string, code: string, action: string, physicalAction = action) {
    const command = store.describeAction(id);
    if (command && !command.status.enabled) return;
    // Without a host command, TimelineKeyboard only listens for the physical transport key.
    const keys = store.preferences.keys(id, command?.definition.shortcut || code);
    const physical = keys.includes(code);
    if (!command && !physical) return;
    rows.push({ keys: keys.join(" / ") || t("Unassigned"), action: physical ? physicalAction : action });
  }
  transport("timeline.play_pause", "Space", t("Play / pause the visible timeline"));
  transport("timeline.previous_frame", "ArrowLeft", t("Step one frame back"),
    t("Step one frame back (Shift: ten frames)"));
  transport("timeline.next_frame", "ArrowRight", t("Step one frame forward"),
    t("Step one frame forward (Shift: ten frames)"));
  if (timeline === "segments") {
    rows.push({
      keys: "Delete / Backspace",
      action: t("Delete the selected timeline lane segment when the timeline has focus"),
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
      keys: keys.join(" / ") || t("Unassigned"),
      action: description ?? accessibleIconName(t(item.definition.title)),
    });
  }

  const workbench: HelpShortcutRow[] = [];
  for (const id of workbenchCommands) command(workbench, id);
  add(t("Workbench"), workbench);
  const keyboard = [
    { keys: "F6", action: t("Focus the next workbench region") },
    { keys: "Shift + F6", action: t("Focus the previous workbench region") },
    { keys: "Esc", action: t("Cancel active selection mode or close dialogs") },
  ];
  command(keyboard, "local.chrome.help", t("Open this Help dialog"));
  add(t("Keyboard"), keyboard);
  add(t("Accessibility"), accessibilityRows(preferences.shortcut));

  if (store.primaryViewportEnabled()) {
    add(t("Focused 3D view"), cameraRows(store, live, !!timeline));
    sections.push(...gestureSections());
    if (live) {
      const scene: HelpShortcutRow[] = [];
      for (const { id, title, shortcut } of sceneShortcuts) {
        if (id === "timeline.key_transform" && !timeline) continue;
        const item = store.describeAction(id);
        if (item && !item.status.enabled) continue;
        const keys = preferences.keys(id, item?.definition.shortcut ?? shortcut);
        scene.push({ keys: keys.join(" / ") || t("Unassigned"), action: t(title) });
      }
      add(t("Live 3D session"), scene);
    }
  }
  if (timeline) add(t("Timeline"), timelineRows(store, timeline));
  return sections;
}
