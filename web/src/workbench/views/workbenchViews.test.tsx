import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { createSignal, type JSX } from "solid-js";
import { render } from "solid-js/web";
import type {
  DialogResponse,
  DialogState,
  JobCommand,
  TableInteraction,
  TableSnapshot,
  Viewport2DCommand,
  Viewport2DState,
} from "../types.ts";
import { GuiFilePicker, GuiScatter } from "../../modules/inspector/GuiDataControls.tsx";
import { Viewport2DView } from "../../modules/viewport2d/Viewport2DView.tsx";
import type { ProjectedGuiNode } from "../../modules/scene/documentSceneProjection.ts";
import type { BlobCache } from "../../protocol/blobCache.ts";
import { ContextMenu } from "./ContextMenu.tsx";
import { DialogModal } from "./DialogModal.tsx";
import { JobsView } from "./JobsView.tsx";
import { TableView } from "./TableView.tsx";

function mount(component: () => JSX.Element) {
  const host = document.createElement("div");
  document.body.append(host);
  const dispose = render(component, host);
  return {
    host,
    cleanup: () => {
      dispose();
      host.remove();
    },
  };
}

Deno.test("TableView renders a scroll window, sorts, filters and emits selection modifiers", () => {
  const snapshot: TableSnapshot = {
    viewId: "records",
    revision: 1,
    totalRows: 1000,
    totalUnfiltered: 1000,
    columns: [{
      id: "name",
      label: "Name",
      sortable: true,
      numeric: false,
      widthDp: 120,
    }],
    rows: Array.from({ length: 100 }, (_, i) => ({
      id: String(i),
      cells: [{ text: "Record " + i }],
      selected: i === 0,
      badge: "",
    })),
    primaryId: "0",
    anchorId: "0",
    selectedIds: ["0"],
    query: {
      offset: 0,
      limit: 100,
      sortColumn: "",
      ascending: true,
      filterText: "",
    },
  };
  const [current, setCurrent] = createSignal(snapshot);
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <TableView
      snapshot={current()}
      interactTable={(value) => events.push(value)}
    />
  ));
  try {
    const viewport = host.querySelector<HTMLElement>('[role="grid"]')!;
    const heading = host.querySelector<HTMLElement>(".wb-table-header")!;
    Object.defineProperty(heading, "offsetHeight", { value: 24 });
    Object.defineProperty(viewport, "clientHeight", { value: 144 });
    viewport.dispatchEvent(new Event("scroll"));
    const rows = host.querySelectorAll(".wb-table-row");
    assert.equal(rows.length, 6);
    assert.equal(rows[0].getAttribute("aria-selected"), "true");
    rows[0].dispatchEvent(
      new MouseEvent("click", { bubbles: true, ctrlKey: true, shiftKey: true }),
    );
    assert.deepEqual(events.at(-1), {
      viewId: "records",
      rowId: "0",
      ctrl: true,
      shift: true,
    });
    viewport.dispatchEvent(
      new KeyboardEvent("keydown", { key: "ArrowDown", bubbles: true }),
    );
    assert.equal(events.at(-1)?.rowId, "1");
    heading.querySelector("button")!.click();
    assert.equal(events.at(-1)?.query?.sortColumn, "name");
    const filter = host.querySelector("input")!;
    filter.value = "test";
    filter.dispatchEvent(new Event("input", { bubbles: true }));
    assert.equal(events.at(-1)?.query?.filterText, "test");
    filter.value = "test more";
    filter.dispatchEvent(new Event("input", { bubbles: true }));
    setCurrent({ ...snapshot, revision: 2, query: { ...snapshot.query, filterText: "test" } });
    assert.equal(filter.value, "test more");
    const button = heading.querySelector("button")!;
    button.focus();
    setCurrent({ ...snapshot, revision: 3, columns: [{ ...snapshot.columns[0], label: "Updated" }],
      query: { ...snapshot.query, filterText: "test more" } });
    assert.equal(heading.querySelector("button"), button);
    assert.equal(document.activeElement, button);
    viewport.scrollTop = 24 * 200;
    viewport.dispatchEvent(new Event("scroll"));
    assert.equal(host.querySelectorAll(".wb-table-row").length, 0);
    assert.ok((events.at(-1)?.query?.offset ?? 0) > 100);
  } finally {
    cleanup();
  }
});

Deno.test("JobsView renders progress, errors and job commands", () => {
  const events: JobCommand[] = [];
  const { host, cleanup } = mount(() => (
    <JobsView
      snapshot={{
        viewId: "tasks",
        revision: 2,
        entries: [
          {
            id: "a",
            label: "Build",
            phase: "Running",
            error: "",
            fraction: 0.42,
            running: true,
            finished: false,
            cancelled: false,
            cancellable: true,
          },
          {
            id: "b",
            label: "Export",
            phase: "Done",
            error: "Unable to export",
            fraction: 1,
            running: false,
            finished: true,
            cancelled: false,
            cancellable: false,
          },
        ],
      }}
      sendJobCommand={(value) => events.push(value)}
    />
  ));
  try {
    assert.equal(
      host.querySelector('[role="progressbar"]')?.getAttribute("aria-valuenow"),
      "42",
    );
    assert.equal(
      host.querySelector(".wb-job-error")?.textContent,
      "Unable to export",
    );
    const [cancel, dismiss] = host.querySelectorAll("button");
    assert.equal(cancel.textContent, "Cancel");
    assert.equal(dismiss.textContent, "Dismiss");
    cancel.click();
    dismiss.click();
    assert.deepEqual(events, [
      { viewId: "tasks", jobId: "a", command: "cancel" },
      { viewId: "tasks", jobId: "b", command: "dismiss" },
    ]);
  } finally {
    cleanup();
  }
});

Deno.test("DialogModal renders prompt and file state and responds once per revision", async () => {
  const initial: DialogState = {
    id: "request",
    kind: "prompt",
    title: "Rename",
    message: "Enter a name",
    promptValue: "Before",
    defaultPath: "",
    placeholder: "Name",
    filters: "",
    fileMode: "openFile",
    revision: 1,
    open: true,
    actions: [{
      id: "apply",
      label: "Apply",
      primary: true,
      destructive: false,
    }],
  };
  const [dialog, setDialog] = createSignal(initial);
  const events: DialogResponse[] = [];
  let connected = false;
  const { cleanup } = mount(() => (
    <DialogModal
      dialog={dialog()}
      respondDialog={(value) => {
        if (!connected) return false;
        events.push(value);
        return true;
      }}
    />
  ));
  try {
    await Promise.resolve();
    const modal = document.querySelector('[role="dialog"]')!;
    assert.ok(modal.textContent?.includes("Enter a name"));
    const input = modal.querySelector("input")!;
    assert.equal(input.value, "Before");
    input.value = "After";
    input.dispatchEvent(
      new KeyboardEvent("keydown", { key: "Enter", bubbles: true }),
    );
    assert.equal(events.length, 0);
    connected = true;
    modal.querySelector<HTMLButtonElement>(".wb-view-primary")!.click();
    modal.querySelector<HTMLButtonElement>(".wb-view-primary")!.click();
    assert.equal(events.length, 1);
    assert.equal(events[0].actionId, "apply");
    assert.equal(events[0].inputText, "After");
    assert.equal(events[0].revision, 1);
    setDialog({
      ...initial,
      revision: 2,
      kind: "file",
      defaultPath: "result.bin",
    });
    assert.equal(modal.querySelector("input")!.value, "result.bin");
    modal.querySelector<HTMLButtonElement>(".viser-dialog-close-button")!
      .click();
    assert.equal(events.length, 2);
    assert.equal(events[1].selectedPath, "result.bin");
    assert.equal(events[1].cancelled, true);
    setDialog({ ...initial, revision: 3, actions: [
      { id: "cancel", label: "Cancel", primary: false, destructive: false },
      { id: "apply", label: "Apply", primary: true, destructive: true },
    ] });
    const cancel = [...modal.querySelectorAll("button")].find((button) => button.textContent === "Cancel")!;
    cancel.focus();
    cancel.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    assert.deepEqual(events[2], { dialogId: initial.id, revision: 3, actionId: "cancel", cancelled: true,
      inputText: initial.promptValue, selectedPath: undefined });
    const reopenedActions = [
      { id: "cancel", label: "Cancel", primary: false, destructive: false },
      { id: "apply", label: "Apply", primary: true, destructive: true },
    ];
    setDialog({ ...initial, open: false, revision: 3, actions: reopenedActions });
    await Promise.resolve();
    setDialog({ ...initial, open: true, revision: 3, actions: reopenedActions });
    await Promise.resolve();
    const reopened = document.querySelector('[role="dialog"]')!;
    reopened.querySelector<HTMLButtonElement>(".wb-view-primary")!.click();
    reopened.querySelector<HTMLButtonElement>(".wb-view-primary")!.click();
    assert.equal(events.length, 4);
    assert.equal(events[3].actionId, "apply");
    assert.equal(events[3].revision, 3);
    assert.equal(events[3].cancelled, false);
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("ContextMenu keyboard navigation skips disabled items and activates the focused item", async () => {
  const invoked: string[] = [];
  const { cleanup } = mount(() => <ContextMenu x={0} y={0}
    items={[{ id: "first", label: "First" }, { id: "disabled", label: "Disabled", enabled: false },
      { id: "last", label: "Last" }]}
    close={() => {}} invokeAction={(id) => invoked.push(id)} />);
  try {
    await Promise.resolve();
    const items = document.querySelectorAll('[role="menuitem"]');
    const key = (value: string) => document.activeElement!.dispatchEvent(
      new KeyboardEvent("keydown", { key: value, bubbles: true }));
    assert.ok(document.activeElement === items[0], "first enabled menu item owns focus");
    key("ArrowUp");
    assert.ok(document.activeElement === items[2], "last enabled menu item owns focus");
    key("ArrowDown");
    assert.ok(document.activeElement === items[0], "first enabled menu item owns focus");
    key("End");
    assert.ok(document.activeElement === items[2], "last enabled menu item owns focus");
    key("Home");
    assert.ok(document.activeElement === items[0], "first enabled menu item owns focus");
    key("Enter");
    assert.deepEqual(invoked, ["first"]);
  } finally {
    cleanup();
  }
});

Deno.test("inspector Browse opens the inline path editor without a handler", () => {
  const node: ProjectedGuiNode = {
    id: "file", type: "gui_file_picker", label: "Output", hint: "", order: 0,
    visible: true, disabled: false, properties: { path: "output.dat" }, children: [],
  };
  const changes: unknown[] = [];
  const { host, cleanup } = mount(() => <GuiFilePicker node={node}
    commit={(property, value) => changes.push([property, value])} />);
  try {
    const input = host.querySelector("input")!;
    host.querySelector("button")!.click();
    assert.ok(document.activeElement === input);
    assert.equal(input.selectionStart, 0);
    assert.equal(input.selectionEnd, "output.dat".length);
    assert.deepEqual(changes, []);
  } finally {
    cleanup();
  }
});

Deno.test("inspector scatter supports Left, Right, Enter and Space", async () => {
  const blob = { $type: "blob" as const, hash: "a".repeat(64), dtype: "uint8" as const, shape: [2], byteSize: 2 };
  const node: ProjectedGuiNode = {
    id: "scatter", type: "gui_scatter", label: "Scatter", hint: "", order: 0,
    visible: true, disabled: false, properties: { x: blob, y: blob, point_ids: "left,right" }, children: [],
  };
  const blobCache = { getTypedArray: () => Promise.resolve(new Uint8Array([0, 1])) } as unknown as BlobCache;
  const changes: unknown[] = [];
  const { host, cleanup } = mount(() => <GuiScatter node={node} blobCache={blobCache}
    commit={(property, value) => changes.push([property, value])} />);
  try {
    await new Promise((resolve) => setTimeout(resolve, 0));
    const points = [...host.querySelectorAll("circle")];
    assert.equal(points.length, 2);
    const key = (point: SVGCircleElement, value: string) => point.dispatchEvent(
      new KeyboardEvent("keydown", { key: value, bubbles: true }));
    points[0].focus();
    key(points[0], "ArrowRight");
    assert.ok(document.activeElement === points[1]);
    key(points[1], "Enter");
    key(points[1], "ArrowLeft");
    assert.ok(document.activeElement === points[0]);
    key(points[0], " ");
    assert.deepEqual(changes, [["selected_ids", "right"], ["selected_ids", "left"]]);
  } finally {
    cleanup();
  }
});

Deno.test("Viewport2DView supports middle-click pan, brush, measure and vertexEdit tools", () => {
  const commands: Viewport2DCommand[] = [];
  const state: Viewport2DState = {
    viewId: "map",
    revision: 1,
    camera: { centerX: 50, centerY: 50, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select",
    unitName: "um",
    unitsPerWorld: 2,
    layers: [],
    vectors: [{
      id: "poly",
      layerId: "ann",
      label: "Poly",
      geometry: {
        kind: "polygon",
        points: [{ x: 10, y: 10 }, { x: 30, y: 10 }, { x: 30, y: 30 }],
        holes: [],
        label: "",
      },
      fill: [0, 0, 0, 0],
      stroke: [255, 255, 255, 255],
      selectedFill: [255, 200, 0, 64],
      selectedStroke: [255, 220, 0, 255],
      strokePx: 1,
      radiusPx: 4,
      selected: false,
      hitTestable: true,
    }],
  };
  const { host, cleanup } = mount(() => (
    <Viewport2DView
      state={state}
      invalidations={{}}
      consumeInvalidations={() => ({})}
      server=""
      sendViewport2DCommand={(command) => commands.push(command)}
    />
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    Object.defineProperty(canvas, "getBoundingClientRect", {
      value: () => ({ left: 0, top: 0, width: 100, height: 100, right: 100, bottom: 100 }),
    });
    const canvasExt = canvas as unknown as Record<string, unknown>;
    if (!canvasExt.setPointerCapture) canvasExt.setPointerCapture = () => {};
    if (!canvasExt.hasPointerCapture) canvasExt.hasPointerCapture = () => false;
    if (!canvasExt.releasePointerCapture) canvasExt.releasePointerCapture = () => {};
    const pointer = (type: string, clientX: number, clientY: number, button = 0) =>
      canvas.dispatchEvent(new PointerEvent(type, { clientX, clientY, button, pointerId: 1, bubbles: true }));
    const buttonByLabel = (label: string) =>
      [...host.querySelectorAll("button")].find((button) => button.textContent === label)!;

    pointer("pointerdown", 50, 50, 1);
    pointer("pointermove", 60, 50, 1);
    pointer("pointerup", 60, 50, 1);
    assert.equal(commands.at(-1)?.command, "setCamera");
    assert.equal(commands.at(-1)?.camera?.centerX, 40);

    buttonByLabel("Measure").click();
    assert.deepEqual(commands.at(-1), { viewId: "map", command: "setTool", tool: "measure" });
    pointer("pointerdown", 50, 50, 0);
    pointer("pointermove", 53, 54, 0);
    pointer("pointerup", 53, 54, 0);
    assert.equal(commands.at(-1)?.command, "createGeometry");
    assert.equal(commands.at(-1)?.tool, "measure");
    assert.equal(commands.at(-1)?.geometry?.kind, "polyline");
    assert.equal(commands.at(-1)?.geometry?.label, "10 um");

    buttonByLabel("Brush").click();
    pointer("pointerdown", 20, 20, 0);
    pointer("pointermove", 25, 25, 0);
    pointer("pointerup", 25, 25, 0);
    assert.equal(commands.at(-1)?.command, "createGeometry");
    assert.equal(commands.at(-1)?.tool, "brush");
    assert.equal(commands.at(-1)?.geometry?.kind, "polyline");
    assert.ok((commands.at(-1)?.geometry?.points.length ?? 0) >= 2);

    buttonByLabel("Edit").click();
    // With camera center (40, 50) on a 100x100 canvas, world (10, 10) sits at view (20, 10).
    pointer("pointerdown", 20, 10, 0);
    pointer("pointermove", 24, 15, 0);
    pointer("pointerup", 24, 15, 0);
    assert.equal(commands.at(-1)?.command, "editGeometry");
    assert.equal(commands.at(-1)?.itemId, "poly");
    assert.equal(commands.at(-1)?.tool, "vertexEdit");
    assert.deepEqual(commands.at(-1)?.geometry?.points[0], { x: 14, y: 15 });
  } finally {
    cleanup();
  }
});
