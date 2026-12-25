import { mountCollection, mountStatusBar, mountWorkbench } from "@rmlui/visual";
import manifest from "./manifest.json";

export function startWebStarter(root: HTMLElement) {
  const items = ["Sample A", "Sample B"];
  let selected = "item-1";
  let showSummary = true;

  const itemsEl = document.createElement("div");
  const inspectorEl = document.createElement("div");
  const editorEl = document.createElement("div");
  const statusEl = document.createElement("div");
  const summaryEl = document.createElement("p");
  editorEl.appendChild(summaryEl);

  const renderState = () => {
    const label = items[Number(selected.split("-")[1]) - 1] ?? "None";
    summaryEl.textContent = showSummary
      ? `${items.length} items registered. Selected: ${label}`
      : `Selected: ${label}`;
    inspectorEl.textContent = `Active ID: ${selected}`;
    collection.update({
      id: "starter.items",
      label: "Items",
      state: items.length ? "Ready" : "Empty",
      primaryId: selected,
      selectedIds: [selected],
      rows: items.map((title, index) => ({
        id: `item-${index + 1}`,
        title,
        detail: `Item ${index + 1}`,
        depth: 0,
      })),
    });
    status.update([
      { id: "count", text: `$(layers) ${items.length} items`, alignment: "left" },
      { id: "add", text: "$(add) Add Item", command: "starter.addItem", alignment: "right" },
    ]);
  };

  const collection = mountCollection(itemsEl, {
    onInteract(event) {
      if (event.action === "select" || event.action === "activate") {
        selected = event.row.id;
        renderState();
      }
    },
  });

  const status = mountStatusBar(statusEl, {
    onAction(item) {
      if (item.command) workbench.controller.dispatch(item.command, "click");
    },
  });

  const workbench = mountWorkbench(manifest, {
    root,
    status: statusEl,
    views: {
      "starter.items": itemsEl,
      "starter.inspector": inspectorEl,
      "starter.editor": editorEl,
    },
    commands: {
      "starter.addItem"() {
        const next = items.length + 1;
        items.push(`Sample ${next}`);
        selected = `item-${next}`;
        renderState();
      },
    },
    onSettingsChange(values) {
      if (typeof values["starter.showSummary"] === "boolean") {
        showSummary = values["starter.showSummary"];
        renderState();
      }
    },
  });

  renderState();
  return workbench;
}
