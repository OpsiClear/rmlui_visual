import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { Window as BrowserWindow } from "npm:happy-dom@20.8.9";
import { bindWorkbenchShortcuts, shortcutIndex } from "../workbench/shortcutDispatcher.ts";
import { bindTimelineKeyboard } from "../modules/timeline/TimelineKeyboard.ts";
import {
  batch,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import { createWorkbenchStore } from "../workbench/workbenchStore.ts";
import { createDocumentStore } from "./documentStore.ts";
import {
  bindLayer1Workbench,
  createLayer1BridgeState,
  createLayer1Sender,
} from "./layer1Handler.ts";
import type { Layer1OutboundMessage } from "./layer1Messages.ts";
import { bindLayer1Shortcuts, handleLayer1KeyDown } from "./layer1Shortcuts.ts";

function makeKeyEvent(
  key: string,
  opts: {
    ctrlKey?: boolean;
    metaKey?: boolean;
    shiftKey?: boolean;
    altKey?: boolean;
    target?: EventTarget | null;
  } = {},
) {
  let prevented = false;
  return {
    event: {
      key,
      ctrlKey: opts.ctrlKey ?? false,
      metaKey: opts.metaKey ?? false,
      shiftKey: opts.shiftKey ?? false,
      altKey: opts.altKey ?? false,
      target: opts.target ?? null,
      preventDefault: () => {
        prevented = true;
      },
    },
    wasPrevented: () => prevented,
  };
}

Deno.test("saved bindings replace Layer 1 aliases, honor host defaults and send exactly once", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const doc = win.document;
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const documentStore = createDocumentStore();
  const layer1State = createLayer1BridgeState();
  layer1State.setLayer1Active(true);
  const messages: unknown[] = [];
  const layer1Sender = createLayer1Sender((message) => messages.push(message));
  const connected = () => true;
  const modes: string[] = [];
  const playback: boolean[] = [];
  const steps: number[] = [];
  const cleanup = [
    bindLayer1Workbench(store, layer1State, layer1Sender, connected, documentStore),
    bindLayer1Shortcuts({
      workbenchStore: store, layer1State, layer1Sender, documentStore, connected,
      setGizmoMode: (mode) => modes.push(mode),
    }, doc),
    bindWorkbenchShortcuts(store, doc, connected),
    bindTimelineKeyboard({
      workbenchStore: store,
      props: { visible: () => true, duration: () => 1 },
      timelineRootElement: () => undefined,
      displayPlaying: () => false,
      selectedLaneSegment: () => null,
      requestPlayback: (next) => playback.push(next),
      stepByFrames: (direction, count) => steps.push(direction * count),
    }, doc)!,
  ];
  function press(key: string, options: KeyboardEventInit = {}) {
    const code = key === " " ? "Space" : key;
    const event = new win.KeyboardEvent("keydown", { bubbles: true, cancelable: true, key, code, ...options });
    doc.body.dispatchEvent(event);
    return event.defaultPrevented;
  }
  try {
    store.addAction({ id: "edit.undo", title: "Undo", shortcut: "Ctrl+U", when: "ready", placements: [] });
    store.addAction({ id: "timeline.play_pause", title: "Play", shortcut: "Space", placements: [] });
    store.addAction({ id: "timeline.next_frame", title: "Next Frame", shortcut: "Right", placements: [] });
    assertEquals(press("u", { ctrlKey: true }), false);
    store.setContextKey("ready", true);
    assertEquals(press("z", { ctrlKey: true }), false);
    assertEquals(press("u", { ctrlKey: true }), true);
    store.preferences.setShortcut("edit.undo", "Alt+K");
    assertEquals(press("u", { ctrlKey: true }), false);
    assertEquals(press("k", { altKey: true }), true);
    store.setRemoteActionStatuses({ "edit.undo": { enabled: false } });
    assertEquals(press("k", { altKey: true }), false);
    store.preferences.setShortcut("edit.redo", null);
    assertEquals(press("y", { ctrlKey: true }), false);
    assertEquals(press("z", { metaKey: true, shiftKey: true }), false);
    store.preferences.resetShortcut("edit.redo");
    assertEquals(press("y", { ctrlKey: true }), true);
    store.addAction({ id: "timeline.key_transform", title: "Key Transform", shortcut: "I", placements: [] });
    store.preferences.setShortcut("local.gizmo.rotate", "Alt+R");
    assertEquals(press("r", { altKey: true }), false);
    assertEquals(press("i"), false);
    assertEquals(shortcutIndex(store, true).byKey.has("W"), false);
    store.setPrimaryViewportEnabled(true);
    assertEquals(press("e"), false);
    assertEquals(press("r", { altKey: true }), true);
    assertEquals(modes, ["rotate"]);
    store.setPrimaryViewportEnabled(false);
    assertEquals(press("r", { altKey: true }), false);
    assertEquals(shortcutIndex(store, true).byKey.has("Alt+R"), false);
    assertEquals(press(" "), true);
    assertEquals(press("ArrowRight", { shiftKey: true }), true);
    store.preferences.setShortcut("timeline.play_pause", "Ctrl+Alt+M");
    store.preferences.setShortcut("timeline.next_frame", null);
    assertEquals(press(" "), false);
    assertEquals(press("ArrowRight", { shiftKey: true }), false);
    assertEquals(press("m", { ctrlKey: true, altKey: true }), true);
    store.preferences.setShortcut("timeline.next_frame", "Shift+ArrowRight");
    assertEquals(press("ArrowRight", { shiftKey: true }), true);
    assertEquals(playback, [true]);
    assertEquals(steps, [10]);
    assertEquals(messages, [
      { type: "WorkbenchUndoRedoMessage", operation: "undo" },
      { type: "WorkbenchUndoRedoMessage", operation: "undo" },
      { type: "WorkbenchUndoRedoMessage", operation: "redo" },
      { type: "WorkbenchActionInvokeMessage", id: "timeline.play_pause", context: {} },
      { type: "WorkbenchActionInvokeMessage", id: "timeline.next_frame", context: {} },
    ]);
  } finally {
    for (const dispose of cleanup) dispose();
    await browser.happyDOM.close();
  }
});

Deno.test("Layer 1 shortcuts dispatch undo, redo, keyframe, delete, and gizmo mode", () => {
  createRoot((dispose: () => void) => {
    try {
      const workbenchStore = createWorkbenchStore({}, { createSignal });
      const documentStore = createDocumentStore({ batch, createSignal });
      const layer1State = createLayer1BridgeState();
      const outgoing: Layer1OutboundMessage[] = [];
      const layer1Sender = createLayer1Sender((msg) =>
        outgoing.push(msg as Layer1OutboundMessage)
      );
      let connected = true;
      let gizmoMode: "translate" | "rotate" | "scale" = "translate";
      const deps = {
        workbenchStore,
        documentStore,
        layer1State,
        layer1Sender,
        connected: () => connected,
        setGizmoMode: (mode: "translate" | "rotate" | "scale") => {
          gizmoMode = mode;
        },
      };

      // Inactive before session starts.
      const beforeSession = makeKeyEvent("z", { ctrlKey: true });
      assertEquals(handleLayer1KeyDown(beforeSession.event, deps), false);

      layer1State.setLayer1Active(true);
      documentStore.applySnapshot({
        type: "DocumentSnapshotMessage",
        revision: 1,
        roots: ["cube-1"],
        objects: {
          "cube-1": {
            id: "cube-1",
            type: "cube",
            parent: "",
            children: [],
            properties: {},
          },
        },
      });

      // Repeats target the editor body after the focused tab disappears.
      const tab = { tagName: "BUTTON" };
      const editor = { tagName: "DIV" };
      for (const key of ["Delete", "Backspace"]) {
        assertEquals(handleLayer1KeyDown(makeKeyEvent(key).event, deps, tab), false);
        const held = { ...makeKeyEvent(key).event, repeat: true };
        assertEquals(handleLayer1KeyDown(held, deps, editor), false);
      }
      assertEquals(outgoing, []);

      const undoEv = makeKeyEvent("z", { ctrlKey: true });
      assertEquals(handleLayer1KeyDown(undoEv.event, deps), true);
      assertEquals(undoEv.wasPrevented(), true);

      const redoEv = makeKeyEvent("Z", { ctrlKey: true, shiftKey: true });
      assertEquals(handleLayer1KeyDown(redoEv.event, deps), true);

      const redoYEv = makeKeyEvent("y", { ctrlKey: true });
      assertEquals(handleLayer1KeyDown(redoYEv.event, deps), true);

      const keyEv = makeKeyEvent("i");
      assertEquals(handleLayer1KeyDown(keyEv.event, deps), true);

      const delEv = makeKeyEvent("Delete");
      assertEquals(handleLayer1KeyDown(delEv.event, deps), true);

      const rotEv = makeKeyEvent("e");
      assertEquals(handleLayer1KeyDown(rotEv.event, deps), true);
      assertEquals(rotEv.wasPrevented(), true);
      assertEquals(gizmoMode, "rotate");

      const scaleEv = makeKeyEvent("r");
      assertEquals(handleLayer1KeyDown(scaleEv.event, deps), true);
      assertEquals(scaleEv.wasPrevented(), true);
      assertEquals(gizmoMode, "scale");

      const moveEv = makeKeyEvent("w");
      assertEquals(handleLayer1KeyDown(moveEv.event, deps), true);
      assertEquals(moveEv.wasPrevented(), true);
      assertEquals(gizmoMode, "translate");

      assertEquals(outgoing, [
        { type: "WorkbenchUndoRedoMessage", operation: "undo" },
        { type: "WorkbenchUndoRedoMessage", operation: "redo" },
        { type: "WorkbenchUndoRedoMessage", operation: "redo" },
        { type: "WorkbenchTimelineCommandMessage", command: "keyTransform" },
        { type: "WorkbenchActionInvokeMessage", id: "object.delete" },
      ]);

      // Editable inputs and Quick Pick suppress Layer 1 shortcuts.
      outgoing.length = 0;
      const inputEv = makeKeyEvent("i", {
        target: { tagName: "INPUT" } as unknown as EventTarget,
      });
      assertEquals(handleLayer1KeyDown(inputEv.event, deps), false);

      for (const event of [
        { ...makeKeyEvent("e").event, defaultPrevented: true },
        { ...makeKeyEvent("Delete").event, isComposing: true },
        makeKeyEvent("Delete", { shiftKey: true }).event,
        makeKeyEvent("z", { metaKey: true, ctrlKey: true }).event,
        makeKeyEvent("E", { shiftKey: true }).event,
      ]) {
        assertEquals(handleLayer1KeyDown(event, deps), false);
      }
      const dialogChild = {
        parentElement: {
          getAttribute: (name: string) => name === "role" ? "dialog" : null,
        },
      };
      for (const key of ["Delete", "Backspace", "w", "e", "i", "z"]) {
        const event = makeKeyEvent(key, { ctrlKey: key === "z" });
        assertEquals(handleLayer1KeyDown(event.event, deps, dialogChild), false);
        assertEquals(event.wasPrevented(), false);
      }
      const lane = {
        tagName: "DIV",
        closest: (selector: string) =>
          selector === ".rvis-timeline-root" ? {} : null,
      };
      assertEquals(
        handleLayer1KeyDown(makeKeyEvent("Delete").event, deps, lane),
        false,
      );
      assertEquals(gizmoMode, "translate");
      assertEquals(outgoing, []);

      workbenchStore.showQuickPick({
        placeholder: "Search",
        empty: "None",
        presentation: "Picker",
        items: [],
        onAccept: () => {},
      });
      assertEquals(
        handleLayer1KeyDown(makeKeyEvent("z", { ctrlKey: true }).event, deps),
        false,
      );
      workbenchStore.dismissQuickPick();

      // Open modal dialog suppresses all shortcuts.
      workbenchStore.setDialog({
        id: "confirm",
        kind: "confirm",
        title: "Confirm",
        message: "Sure?",
        promptValue: "",
        placeholder: "",
        filters: "",
        defaultPath: "",
        fileMode: "openFile",
        actions: [],
        revision: 1,
        open: true,
      });
      assertEquals(
        handleLayer1KeyDown(makeKeyEvent("z", { ctrlKey: true }).event, deps),
        false,
      );
      workbenchStore.setDialog(null);

      // In 2D-only mode (primaryViewportEnabled = false), 3D shortcuts w/e/r/i are suppressed
      // while object.delete still fires on Delete when selection exists.
      workbenchStore.setPrimaryViewportEnabled(false);
      gizmoMode = "translate";
      assertEquals(handleLayer1KeyDown(makeKeyEvent("w").event, deps), false);
      assertEquals(handleLayer1KeyDown(makeKeyEvent("e").event, deps), false);
      assertEquals(handleLayer1KeyDown(makeKeyEvent("r").event, deps), false);
      assertEquals(handleLayer1KeyDown(makeKeyEvent("i").event, deps), false);
      assertEquals(gizmoMode, "translate");
      assertEquals(handleLayer1KeyDown(makeKeyEvent("Delete").event, deps), true);
      assertEquals(outgoing, [{ type: "WorkbenchActionInvokeMessage", id: "object.delete" }]);
      outgoing.length = 0;

      connected = false;
      workbenchStore.setPrimaryViewportEnabled(true);
      const disconnected = makeKeyEvent("e");
      assertEquals(handleLayer1KeyDown(disconnected.event, deps), false);
      assertEquals(disconnected.wasPrevented(), false);
    } finally {
      dispose();
    }
  });
});
