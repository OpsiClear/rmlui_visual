import {
  attachToolHelp,
  createNodeGraphViewport,
  mountWorkbench,
  type GraphHit,
} from "../src/visual/visual.ts";
import { click, key, mouse, painted, viewport } from "./workbenchBrowser.ts";

function expect(label: string, want: unknown, actual: unknown) {
  if (JSON.stringify(actual) !== JSON.stringify(want)) {
    throw new Error(`node graph ${label}: expected ${JSON.stringify(want)}, actual ${JSON.stringify(actual)}`);
  }
}

function waitForHelp() {
  const { promise, resolve, reject } = Promise.withResolvers<HTMLElement>();
  const observer = new MutationObserver(() => {
    const card = document.querySelector<HTMLElement>('.rvis-node-help[role="tooltip"]');
    if (!card) return;
    observer.disconnect();
    clearTimeout(timeout);
    resolve(card);
  });
  const timeout = setTimeout(() => {
    observer.disconnect();
    reject(new Error("node graph: focus or hover did not expose the original label"));
  }, 2000);
  observer.observe(document.body, { childList: true, subtree: true });
  return promise;
}

export async function checkNodeGraph() {
  await viewport(1000, 640, 1.25);
  const root = document.getElementById("root")!;
  const main = document.createElement("canvas"), other = document.createElement("canvas");
  for (const canvas of [main, other]) {
    canvas.style.width = "100%";
    canvas.style.height = "100%";
  }
  main.setAttribute("aria-label", "Overview");
  const parked = document.createElement("div");
  parked.setAttribute("role", "dialog");
  parked.hidden = true;
  document.body.append(parked);
  const tool = document.createElement("button");
  tool.className = "workbench-icon-button";
  const help = attachToolHelp(tool, { label: "Frame", shortcut: "F", description: "Fit the whole diagram" });
  const app = mountWorkbench({
    ui: {
      schemaVersion: 1,
      workbench: { titleBar: { visible: false } },
      contributions: {
        views: [
          { id: "main", title: "Overview", defaultArea: "Editor", fixedContainer: true },
          { id: "other", title: "Comparison", defaultArea: "Editor", openByDefault: false },
        ],
      },
      views: { main: { kind: "custom" }, other: { kind: "custom" } },
    },
    layout: { hideSingleEditorTab: true },
  }, { root, views: { main, other }, toolbar: tool, textRendering: "browser" });
  const left = {
    id: "left", label: "A qualified name that cannot fit the compact card", compactTitle: "A",
    x: 70, y: 90, width: 180, height: 70, subtitle: "Original subtitle", compactSubtitle: "Short",
    tag: "Source", rows: ["Three samples"], details: ["Input"],
  };
  const right = { ...left, id: "right", label: "B", x: 690 };
  const scene = { width: 940, height: 250, nodes: [left, right], edges: [] };
  const overview = { x: 470, y: 125, zoom: 0.4 };
  const selections: (GraphHit | null)[] = [], actions: string[] = [], previews: string[] = [];
  let hostOwnsMenu = false;
  main.addEventListener("contextmenu", (event) => {
    if (hostOwnsMenu) event.preventDefault();
  });
  const graph = createNodeGraphViewport({
    canvas: main,
    onSelect: (hit) => selections.push(hit),
    nodeHelp(id) {
      previews.push(id);
      return ["Input", `Additional information for ${id}`];
    },
    nodeContextMenu: true,
    nodeContextAction: [
      { label: "Compare", enabled: (id) => id === left.id, run: (id) => actions.push(id) },
      { label: "Inspect", run: (id) => actions.push(`inspect ${id}`) },
    ],
  });
  const comparison = createNodeGraphViewport({ canvas: other, nodeContextMenu: true });
  function center(canvas: HTMLCanvasElement, graphView: typeof graph, id: string) {
    const rect = canvas.getBoundingClientRect();
    const node = graphView.snapshot()!.nodes.find((item) => item.id === id)!;
    return [rect.left + node.x + node.width / 2, rect.top + node.y + node.height / 2] as const;
  }
  function menuLabel() {
    return document.activeElement?.closest('[role="menuitem"]')?.getAttribute("aria-label");
  }
  try {
    graph.setScene(scene);
    graph.setPresentation({ selectedId: right.id });
    graph.restoreCamera(overview);
    await painted();
    const [x, y] = center(main, graph, left.id);
    await mouse(x, y);
    expect("hover is delayed and lazy", [], previews);
    const card = await waitForHelp();
    await painted();
    const bounds = card.getBoundingClientRect();
    expect("bounded, target uncovered", true,
      bounds.left >= 0 && bounds.right <= innerWidth && bounds.top >= 0 && bounds.bottom <= innerHeight &&
      bounds.width > 0 && bounds.height > 0 && document.elementFromPoint(x, y) === main);
    for (const text of [left.label, left.subtitle, "Three samples", "Input", "Additional information for left", "Shift+F10"]) {
      expect(`full ${text}`, true, card.textContent?.includes(text));
    }
    expect("details deduplicated", 1, card.textContent!.split("Input").length - 1);
    expect("accessible description", true, main.getAttribute("aria-describedby")?.includes(card.id));
    await mouse(bounds.left + bounds.width / 2, bounds.top + bounds.height / 2);
    expect("pointer may enter", true, card.isConnected);
    await key("Escape");
    expect("dismiss in place", false, card.isConnected);
    await painted();
    expect("dismiss over card ends deferred pointer hover", null, graph.snapshot()!.hoverId ?? null);
    expect("no click on preview", [], selections);
    expect("preview camera", overview, graph.snapshot()!.camera);
    await mouse(x, y);
    await mouse(x, y, "mousePressed");
    await mouse(x + 40, y + 15);
    const delayed = Promise.withResolvers<void>();
    setTimeout(delayed.resolve, 520);
    await delayed.promise;
    expect("drag suppresses pending help", [left.id], previews);
    await mouse(x + 40, y + 15, "mouseReleased");
    await painted();
    expect("drag not a selection", [], selections);
    expect("panned", true, Math.abs(overview.x - 100 - graph.snapshot()!.camera.x) < 1);
    await key("F10", { shift: true });
    expect("initial menu focus", "Zoom to Node", menuLabel());
    await key("ArrowDown");
    expect("disabled action skipped", "Inspect", menuLabel());
    await key("Escape");
    expect("focus restored", true, document.activeElement === main);
    await key("F10", { shift: true });
    await key("Enter");
    await painted();
    expect("keyboard uses selection after panning", { x: 780, y: 125, zoom: 1.35 }, graph.snapshot()!.camera);
    graph.restoreCamera(overview);
    await painted();
    await mouse(x, y);
    await mouse(x, y, "mousePressed", "right");
    await mouse(x, y, "mouseReleased", "right");
    expect("context focus", "Zoom to Node", menuLabel());
    await key("ArrowDown");
    await key("Enter");
    expect("right-click targets the unselected node", [left.id], actions);
    expect("right-click does not select", [], selections);
    await key("ArrowLeft");
    const focused = await waitForHelp();
    expect("keyboard exposes full title", true, focused.textContent?.includes(left.label));
    await key("F10", { shift: true });
    expect("menu replaces help", false, focused.isConnected);
    await key("Enter");
    await painted();
    const detail = { x: 160, y: 125, zoom: 1.35 };
    expect("focused target zoomed", detail, graph.snapshot()!.camera);
    expect("selection remains independent of focus", right.id, graph.snapshot()!.selectedId);
    expect("split editor accepted", true, app.openEditor("other", { beside: "main" }));
    comparison.setScene(scene);
    comparison.restoreCamera(overview);
    await painted();
    const [cx, cy] = center(other, comparison, right.id);
    await mouse(cx, cy);
    await mouse(cx, cy, "mousePressed", "right");
    await mouse(cx, cy, "mouseReleased", "right");
    await key("Enter");
    await painted();
    expect("secondary zoom", { x: 780, y: 125, zoom: 1.35 }, comparison.snapshot()!.camera);
    expect("primary camera independent", detail, graph.snapshot()!.camera);
    const [mx, my] = center(main, graph, left.id);
    await click(mx, my);
    expect("primary selection still works", [{ kind: "node", id: left.id }], selections);
    hostOwnsMenu = true;
    await mouse(mx, my, "mousePressed", "right");
    await mouse(mx, my, "mouseReleased", "right");
    expect("respects existing handler", null, document.querySelector('[role="menu"]'));
    hostOwnsMenu = false;
    await mouse(mx, my, "mousePressed", "right");
    await mouse(mx, my, "mouseReleased", "right");
    expect("menu reopened", "Zoom to Node", menuLabel());
    graph.setScene({
      ...scene,
      nodes: [{ ...right, details: Array.from({ length: 48 }, (_, index) => `Detail ${index + 1}`) }],
    });
    expect("stale menu invalidated", null, document.querySelector('[role="menu"]'));
    expect("stale ID not zoomable", false, graph.zoomToNode(left.id));
    graph.restoreCamera({ x: 780, y: 125, zoom: 1 });
    await painted();
    await key("End");
    const tall = await waitForHelp();
    await painted();
    const scroll = tall.closest(".workbench-hover-popup")!.querySelector<HTMLElement>(".workbench-tooltip")!;
    const box = scroll.getBoundingClientRect();
    expect("long content is bounded", true, box.top >= 0 && box.bottom <= innerHeight && box.left >= 0 && box.right <= innerWidth);
    expect("last detail available", true, scroll.textContent?.includes("Detail 48"));
    await key("PageDown");
    expect("keyboard reads overflow in place", true, scroll.scrollTop > 0 && document.activeElement === main);
    await key("Escape");
    expect("dismiss long content", false, tall.isConnected);
    await key("Tab", { shift: true });
    tool.focus();
    expect("focus explains icon", "Frame (F)\nFit the whole diagram", document.querySelector('[role="tooltip"]')?.textContent);
    await key("Escape");
    expect("focus remains on icon", true, document.activeElement === tool);
  } finally {
    comparison.dispose();
    graph.dispose();
    help();
    app.dispose();
    parked.remove();
  }
}
