/// <reference path="../src/vite-env.d.ts" />
import "../src/index.css";
import { render } from "solid-js/web";
import cases from "../../tests/parity/interaction_views.json" with { type: "json" };
import { GraphGeometry } from "../src/modules/node_graph/geometry.ts";
import {
  createNodeGraphViewport,
  type GraphRect,
  type NodeGraphScene,
} from "../src/modules/node_graph/index.ts";
import { mountCollection, type MountedCollection } from "../src/visual/collection.tsx";
import type { CollectionRow, CollectionSnapshot, DialogState } from "../src/workbench/types.ts";
import { DialogModal } from "../src/workbench/views/DialogModal.tsx";
import { painted } from "./workbenchBrowser.ts";

function key(value: string) {
  for (const type of ["keydown", "keyup"]) {
    document.activeElement!.dispatchEvent(new KeyboardEvent(type, {
      key: value,
      bubbles: true,
      cancelable: true,
    }));
  }
}

function boxes(items: (GraphRect & { id: string })[]) {
  return Object.fromEntries(items.map(({ id, x, y, width, height }) =>
    [id, [x, y, width, height]]
  ));
}

export async function graph() {
  const scene = cases.graph.scene as NodeGraphScene;
  const canvas = document.body.appendChild(document.createElement("canvas"));
  canvas.style.width = `${scene.width}px`;
  canvas.style.height = `${scene.height}px`;
  let pick: [string, number | undefined] | null = null;
  const viewport = createNodeGraphViewport({
    canvas,
    onSelect: (hit) => pick = hit ? [hit.id, hit.guideIndex] : null,
  });
  function mouse(type: string, [x, y]: number[]) {
    const rect = canvas.getBoundingClientRect();
    canvas.dispatchEvent(new MouseEvent(type, {
      bubbles: true,
      button: 0,
      buttons: type === "mouseup" ? 0 : 1,
      clientX: rect.left + x,
      clientY: rect.top + y,
    }));
  }
  // The public snapshot exposes painted routes, not their authored/automatic
  // distinction or guide endpoints. Capture those from the same geometry API
  // and require its projected routes to match the actual viewport every frame.
  async function frame(model: GraphGeometry) {
    await painted();
    const rendered = viewport.snapshot(true)!;
    const edges = Object.fromEntries(model.routes.map(({ edge, points }, i) => {
      const drawn = rendered.edges![i];
      const projected = points.map((p) => viewport.worldToScreen(p));
      if (edge.id !== drawn.id || JSON.stringify(projected) !== JSON.stringify(drawn.points)) {
        throw new Error(`Rendered ${edge.id} diverged from the drag geometry`);
      }
      return [edge.id, {
        visible: rendered.visibleEdgeIds.includes(edge.id),
        points: edge.points ? drawn.points.map(({ x, y }) => [x, y]) : [],
      }];
    }));
    return {
      nodes: boxes(rendered.nodes),
      groups: boxes(rendered.groups!),
      edges,
      guides: model.scene.guides!.map((g) => [g.x, g.y, g.x2, g.y2, g.width, g.height]),
    };
  }
  try {
    viewport.setScene(scene);
    viewport.restoreCamera({ x: scene.width / 2, y: scene.height / 2, zoom: 1 });
    await painted();
    let model = new GraphGeometry(scene);
    const trace: Record<string, unknown> = {};
    for (const gesture of cases.graph.gestures) {
      const { grab, moves, cancel, group, name } = gesture;
      const preview = model.groupDrag(group);
      const frames = [];
      mouse("mousedown", grab);
      let at = grab;
      for (const [dx, dy] of moves) {
        at = [grab[0] + dx, grab[1] + dy];
        mouse("mousemove", at);
        model = preview(dx, dy);
        frames.push(await frame(model));
      }
      if (cancel) {
        key("Escape");
        model = preview(0, 0);
      }
      mouse("mouseup", at);
      frames.push(await frame(model));
      if (gesture.pick) {
        mouse("mousedown", gesture.pick);
        mouse("mouseup", gesture.pick);
        trace[name] = { frames, pick };
      } else {
        trace[name] = { frames };
      }
    }
    return trace;
  } finally {
    viewport.dispose();
    canvas.remove();
  }
}

export function collection() {
  const host = document.body.appendChild(document.createElement("div"));
  let snapshot = cases.collection.snapshot as CollectionSnapshot;
  const events: string[] = [];
  const list: MountedCollection = mountCollection(host, {
    snapshot,
    rowAttributes: (row) => ({ dataset: { row: row.id } }),
    onInteract: ({ action, row }) => {
      events.push(`${action}:${row.id}`);
      list.setSelection([row.id], row.id);
    },
  });
  try {
    return cases.collection.steps.map((step) => {
      if (step.publish) {
        snapshot = {
          ...snapshot,
          primaryId: step.publish,
          selectedIds: [step.publish],
          rowActivation: step.rowActivation ?? snapshot.rowActivation,
        };
        list.update(snapshot);
      } else if (step.click) {
        const row = host.querySelector<HTMLElement>(`[data-row="${step.row}"]`)!;
        const options = { bubbles: true, cancelable: true, detail: step.click };
        for (const type of ["mousedown", "mouseup", "click"]) {
          row.dispatchEvent(new MouseEvent(type, options));
        }
        if (step.click === 2) row.dispatchEvent(new MouseEvent("dblclick", options));
      } else {
        key(step.key!);
      }
      const selected = host.querySelector<HTMLElement>('[aria-selected="true"]')!;
      return { events: events.splice(0), selected: selected.dataset.row };
    });
  } finally {
    list.dispose();
    host.remove();
  }
}

/**
 * What marks the start of each row, the words for it in the row's accessible name, and the space above the row that
 * does not react with it. The same for a tree.
 */
export function marks(tree: boolean) {
  const host = document.body.appendChild(document.createElement("div"));
  const rows = cases.marks.rows as CollectionRow[];
  const list = mountCollection(host, {
    snapshot: { id: "marks", label: "Marks", state: "Ready", tree, rows },
    rowAttributes: (row) => ({ dataset: { row: row.id } }),
  });
  const hex = (color: string) =>
    "#" + color.match(/\d+/g)!.slice(0, 3).map((channel) => Number(channel).toString(16).padStart(2, "0")).join("");
  try {
    return rows.map(({ id }) => {
      const element = host.querySelector<HTMLElement>(`[data-row="${id}"]`)!;
      const mark = element.querySelector<HTMLElement>(":scope > .workbench-collection-icon");
      const swatch = mark?.querySelector<HTMLElement>(".workbench-collection-swatch");
      const { left, top } = element.getBoundingClientRect();
      const gap = top - (element.previousElementSibling?.getBoundingClientRect().bottom ?? top);
      if (gap && document.elementFromPoint(left + 20, top - gap / 2)?.closest("[data-row]")) {
        throw new Error(`The space above ${id} belongs to a row`);
      }
      return {
        row: id,
        icon: mark?.querySelector<HTMLElement>("[data-symbol]")?.dataset.symbol,
        color: mark?.style.color ? hex(getComputedStyle(mark).color) : undefined,
        swatch: swatch ? hex(getComputedStyle(swatch).backgroundColor) : undefined,
        spoken: mark?.getAttribute("aria-label") ?? undefined,
        gap: gap || undefined,
      };
    });
  } finally {
    list.dispose();
    host.remove();
  }
}

export async function dialog() {
  const host = document.body.appendChild(document.createElement("div"));
  const responses: unknown[][] = [];
  const dispose = render(() => (
    <DialogModal
      dialog={cases.dialog.state as DialogState}
      respondDialog={(r) => {
        responses.push([r.dialogId, r.actionId, r.inputText, r.cancelled]);
        return true;
      }}
    />
  ), host);
  try {
    await Promise.resolve();
    const steps = [];
    for (const step of cases.dialog.steps) {
      const input = document.querySelector<HTMLInputElement>(".wb-dialog-input")!;
      const button = document.querySelector<HTMLButtonElement>(".wb-view-primary")!;
      if (step.edit !== undefined) {
        input.value = step.edit;
        input.dispatchEvent(new Event("input", { bubbles: true }));
      } else if (step.wait !== undefined) {
        const { promise, resolve } = Promise.withResolvers<void>();
        setTimeout(resolve, step.wait);
        await promise;
      } else if (step.input === "click") {
        button.click();
      } else {
        key(step.input!);
      }
      await Promise.resolve();
      steps.push({
        locked: button.disabled,
        readOnly: input.disabled || input.readOnly,
        alert: document.querySelector(".wb-dialog-error") !== null,
        focused: document.activeElement === input,
        text: input.value,
        responses: responses.length,
      });
    }
    return { steps, responses };
  } finally {
    dispose();
    host.remove();
  }
}
