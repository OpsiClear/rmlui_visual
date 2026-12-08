import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  batch,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import { createWorkbenchStore } from "../workbench/workbenchStore.ts";
import { createDocumentStore } from "./documentStore.ts";
import {
  createLayer1BridgeState,
  createLayer1Sender,
} from "./layer1Handler.ts";
import type { Layer1OutboundMessage } from "./layer1Messages.ts";
import { handleLayer1KeyDown } from "./layer1Shortcuts.ts";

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
      assertEquals(gizmoMode, "rotate");

      const scaleEv = makeKeyEvent("r");
      assertEquals(handleLayer1KeyDown(scaleEv.event, deps), true);
      assertEquals(gizmoMode, "scale");

      const moveEv = makeKeyEvent("w");
      assertEquals(handleLayer1KeyDown(moveEv.event, deps), true);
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
      assertEquals(outgoing, []);

      connected = false;
    } finally {
      dispose();
    }
  });
});
