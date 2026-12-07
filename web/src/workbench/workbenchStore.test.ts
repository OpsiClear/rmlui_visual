import {
  assertEquals,
  assertStrictEquals,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
// @deno-types="npm:solid-js@^1.9.10"
import {
  createMemo,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import { createWorkbenchStore } from "./workbenchStore.ts";
import type { ActionContext } from "./types.ts";

Deno.test("workbench layout getters react to mutations and publish coherent snapshots", () => {
  createRoot((dispose: () => void) => {
    try {
      const snapshots: string[] = [];
      const workbench = createWorkbenchStore({
        onLayoutChange: (snapshot) => snapshots.push(snapshot),
      }, { createSignal });
      const selection = createMemo(() =>
        workbench.selectedContainer("PrimarySideBar")
      );
      const width = createMemo(() => workbench.primarySideBarWidthPx());
      const panel = createMemo(() => workbench.panelPosition());
      workbench.configureLayout([{
        id: "scene",
        defaultArea: "PrimarySideBar",
      }]);
      assertEquals(selection(), "scene");
      workbench.toggleArea("PrimarySideBar");
      assertEquals(selection(), "");
      workbench.revealView("scene");
      assertEquals(selection(), "scene");
      workbench.resizeSideBar("PrimarySideBar", 240, 800);
      assertEquals(width(), 240);
      assertEquals(workbench.primarySideBarWidthPx(1000), 300);
      workbench.resizePanel(200, 500);
      workbench.setPanelMaximized(true);
      workbench.setPanelPosition("Right");
      assertEquals(workbench.panelExtent(), { fraction: 0.4, maximized: true });
      assertEquals(panel(), "Right");
      const snapshot = workbench.serializeLayout();
      assertEquals(snapshots.length, 7);
      assertEquals(snapshots.at(-1), snapshot);
      assertEquals(workbench.restoreLayout("truncated"), false);
      assertEquals(workbench.layoutVersion(), 7);
      assertEquals(workbench.serializeLayout(), snapshot);
      assertEquals(workbench.restoreLayout(snapshots[0]), true);
      assertEquals(panel(), "Bottom");
      assertEquals(workbench.layoutVersion(), 8);
    } finally {
      dispose();
    }
  });
});

Deno.test("workbench restores dormant contributions across configuration updates", () => {
  const workbench = createWorkbenchStore();
  const views = [{ id: "logs", defaultArea: "Panel" as const }];
  workbench.configureLayout(views);
  workbench.configureLayout((layout) => {
    layout.moveContainer("logs", "SecondarySideBar");
    layout.reveal("logs");
  });
  workbench.configureLayout([]);
  assertEquals(workbench.containersInArea("SecondarySideBar"), []);
  workbench.configureLayout({ views });
  assertEquals(workbench.selectedContainer("SecondarySideBar"), "logs");
  workbench.viewLayout().close("logs");
  assertEquals(workbench.selectedContainer("SecondarySideBar"), "logs");
});

Deno.test("workbench actions react to context, order placements, and dispatch only enabled actions", () => {
  createRoot((dispose: () => void) => {
    try {
      const invoked: [string, ActionContext][] = [];
      const workbench = createWorkbenchStore({}, { createSignal });
      const unsubscribe = workbench.onActionInvoke((id, ctx) =>
        invoked.push([id, ctx])
      );
      const result = createMemo(() => workbench.actionsAt("viewport"));
      const definition = {
        id: "inspect",
        title: "Inspect",
        placements: [{ surface: "viewport", group: 1, order: 1 }],
        when: "hasSelection",
        enablement: "!locked",
      };
      let handled: ActionContext | undefined;
      workbench.addAction(definition, (ctx) => {
        handled = ctx;
      });
      workbench.addAction({
        id: "open",
        title: "Open",
        placements: [{ surface: "viewport", group: 0, order: 2 }],
      });
      assertThrows(() => workbench.addAction(definition));
      assertEquals(result().map(({ definition }) => definition.id), ["open"]);
      workbench.setContextKeys({ hasSelection: true, locked: true });
      assertEquals(result().map(({ status }) => status.enabled), [true, false]);
      assertEquals(workbench.invokeAction("inspect"), false);
      workbench.setContextKey("locked", false);
      const ctx = { view: "scene", item: "node" };
      assertEquals(workbench.invokeAction("inspect", ctx), true);
      assertStrictEquals(handled, ctx);
      assertEquals(invoked, [["inspect", ctx]]);
      unsubscribe();
      assertEquals(workbench.invokeAction("open"), true);
      assertEquals(invoked.length, 1);
      assertEquals(workbench.removeAction("inspect"), true);
      assertEquals(result().map(({ definition }) => definition.id), ["open"]);
    } finally {
      dispose();
    }
  });
});

Deno.test("workbench built-ins open the command picker, change chrome and split editors", () => {
  const workbench = createWorkbenchStore();
  const prefix = "workbench.action.";
  assertEquals(workbench.allActions().length, 11);
  assertEquals(workbench.invokeAction(prefix + "showCommands"), true);
  workbench.setQuickPickQuery("move panel left");
  assertEquals(
    workbench.quickPick()?.results[0].item.id,
    prefix + "positionPanelLeft",
  );
  assertEquals(workbench.acceptQuickPick(), true);
  assertEquals(workbench.quickPick(), null);
  assertEquals(workbench.panelPosition(), "Left");
  assertEquals(
    workbench.describeAction(prefix + "positionPanelLeft")?.status.checked,
    true,
  );
  workbench.invokeAction(prefix + "togglePanel");
  assertEquals(workbench.panelCollapsed(), true);
  workbench.invokeAction(prefix + "splitEditorRight");
  assertEquals(workbench.editorGroups().kind, "split");
  assertEquals(workbench.activeEditorGroupId(), "group-1");
  workbench.invokeAction(prefix + "resetLayout");
  assertEquals(workbench.panelCollapsed(), false);
  assertEquals(workbench.panelPosition(), "Bottom");
});

Deno.test("workbench quick pick skips disabled entries and dismisses once", () => {
  const workbench = createWorkbenchStore();
  const dismissed: string[] = [];
  workbench.showQuickPick({
    placeholder: "Choose",
    empty: "No choices",
    presentation: "Menu",
    items: [{ id: "a", title: "A", enabled: false }, { id: "b", title: "B" }, {
      id: "c",
      title: "C",
    }],
    onAccept: (id) => dismissed.push(id),
    onDismiss: () => dismissed.push("dismiss"),
  });
  assertEquals(workbench.quickPick()?.selectedIndex, 1);
  assertEquals(workbench.acceptQuickPick(0), false);
  workbench.navigateQuickPick(1);
  assertEquals(workbench.quickPick()?.selectedIndex, 2);
  workbench.dismissQuickPick();
  workbench.dismissQuickPick();
  assertEquals(dismissed, ["dismiss"]);
});
