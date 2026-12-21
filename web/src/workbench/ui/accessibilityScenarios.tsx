import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { batch, createSignal, Show } from "solid-js";
import { render } from "solid-js/web";
import { WorkbenchActivityBar } from "../components/WorkbenchActivityBar.tsx";
import { WorkbenchQuickPick } from "../components/WorkbenchQuickPick.tsx";
import { bindWorkbenchShortcuts } from "../shortcutDispatcher.ts";
import type { DialogResponse, DialogState } from "../types.ts";
import { ContextMenu, type ContextMenuItem } from "../views/ContextMenu.tsx";
import { DialogModal } from "../views/DialogModal.tsx";
import { createWorkbenchStore } from "../workbenchStore.ts";
import type { AccessibleNotice } from "./accessibilitySignals.ts";
import HelpDialog from "./HelpDialog.tsx";
import HoverTooltip, { useHoverText } from "./HoverTooltip.tsx";
import { WorkbenchAccessibility } from "./WorkbenchAccessibility.tsx";

function settle() {
  return (window as unknown as TestWindow).happyDOM.waitUntilComplete();
}

async function press(key: string, modifiers: KeyboardEventInit = {}) {
  document.activeElement!.dispatchEvent(new KeyboardEvent("keydown", {
    key, bubbles: true, cancelable: true, ...modifiers,
  }));
  await settle();
}

function mount() {
  const host = document.createElement("div");
  document.body.append(host);
  const store = createWorkbenchStore();
  store.configureLayout([{ id: "files", defaultArea: "PrimarySideBar", title: "Files" }]);
  const [history, setHistory] = createSignal<AccessibleNotice[]>([]);
  const [hint, setHint] = createSignal("Preview the active selection");
  const dispose = render(() => (
    <>
      <HoverTooltip text={hint()} popup>
        <button type="button">Preview</button>
      </HoverTooltip>
      <WorkbenchActivityBar store={store} />
      <input aria-label="Search files" />
      <WorkbenchQuickPick store={store} />
      <WorkbenchAccessibility store={store} history={history()} notifications={history().slice(-1)} />
    </>
  ), host);
  const unbind = bindWorkbenchShortcuts(store, document, () => false);
  return {
    host, store, setHistory, setHint,
    preview: host.querySelector("button")!,
    cleanup: async () => {
      unbind();
      dispose();
      host.remove();
      await settle();
    },
  };
}

Deno.test("A pointer tooltip is hoverable and Escape dismisses it without changing the edit or its focus", async () => {
  const { preview, host, cleanup } = mount();
  try {
    const search = host.querySelector("input")!;
    search.value = "draft";
    search.focus();
    preview.setAttribute("aria-describedby", "existing-help");
    preview.dispatchEvent(new MouseEvent("mouseover", { bubbles: true }));
    const popup = document.querySelector('[role="tooltip"]')!;
    assert.equal(preview.getAttribute("aria-describedby"), `existing-help ${popup.id}`);
    preview.dispatchEvent(new MouseEvent("mouseout", { bubbles: true, relatedTarget: popup }));
    assert.ok(popup.isConnected);
    await press("Escape");
    assert.equal(document.querySelector('[role="tooltip"]'), null);
    assert.equal(preview.getAttribute("aria-describedby"), "existing-help");
    assert.equal(document.activeElement, search);
    assert.equal(search.value, "draft");
  } finally {
    await cleanup();
  }
});

Deno.test("Quick Input returning focus does not leave a tooltip intercepting the next editor action", async () => {
  const { preview, host, store, cleanup } = mount();
  const tooltip = () => document.querySelector('[role="tooltip"]');
  let opened: string | undefined;
  try {
    preview.addEventListener("click", () => store.showQuickPick({
      presentation: "Picker", placeholder: "Find a file", empty: "No files",
      items: [{ id: "report", title: "Report" }],
      onAccept: (id) => { opened = id; },
    }));
    preview.dispatchEvent(new MouseEvent("mouseover", { bubbles: true }));
    assert.ok(tooltip());
    preview.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true }));
    preview.focus();
    preview.click();
    await settle();
    assert.equal(document.activeElement?.getAttribute("role"), "combobox");
    await press("Enter", { ctrlKey: true });
    assert.equal(opened, "report");
    assert.equal(document.activeElement, preview);
    preview.dispatchEvent(new MouseEvent("mouseover", { bubbles: true }));
    preview.dispatchEvent(new MouseEvent("mousemove", { bubbles: true }));
    assert.equal(tooltip(), null);
    preview.dispatchEvent(new MouseEvent("mousemove", { bubbles: true, movementX: 1 }));
    assert.ok(tooltip());
    await press("Escape");
    assert.equal(tooltip(), null);
    host.querySelector("input")!.focus();
    preview.focus();
    assert.ok(tooltip());
  } finally {
    await cleanup();
  }
});

Deno.test("Context menu typeahead, pointer selection and a live reorder keep the same actionable focus", async () => {
  const { host, cleanup } = mount();
  const anchor = host.querySelector("input")!;
  anchor.focus();
  const [open, setOpen] = createSignal(true);
  const zoom = { id: "zoom", label: "Zoom" };
  const add = { id: "add", label: "$(add) Add folder", checked: false, keepOpen: true };
  const archive = { id: "archive", label: "Archive" };
  const [items, setItems] = createSignal<ContextMenuItem[]>([
    zoom, { id: "locked", label: "Abandon", enabled: false }, add, archive,
  ]);
  const actions: string[] = [];
  const slot = document.createElement("div");
  host.append(slot);
  const dispose = render(() => (
    <Show when={open()}>
      <ContextMenu anchor={anchor} items={items()} close={() => setOpen(false)}
        invokeAction={(id) => actions.push(id)} />
    </Show>
  ), slot);
  try {
    await settle();
    const focused = () => document.activeElement?.getAttribute("aria-label");
    const type = (key: string) =>
      document.activeElement!.dispatchEvent(new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true }));
    assert.equal(focused(), "Zoom");
    type("a");
    assert.equal(focused(), "Add folder");
    type("a");
    assert.equal(focused(), "Archive");
    type("d");
    assert.equal(focused(), "Add folder");
    await press("Enter", { repeat: true });
    await press("Enter", { isComposing: true });
    assert.deepEqual(actions, []);
    await press("Home");
    const toggle = document.querySelector<HTMLButtonElement>('[role="menuitemcheckbox"]')!;
    toggle.dispatchEvent(new MouseEvent("mousemove", { bubbles: true }));
    await press(" ");
    assert.deepEqual(actions, ["add"]);
    setItems([{ ...add, checked: true }, archive, zoom]);
    await settle();
    assert.equal(document.activeElement?.getAttribute("aria-checked"), "true");
    await press("F1", { altKey: true });
    const guide = document.querySelector("textarea")!.value;
    assert.match(guide, /Focus: Add folder/);
    assert.match(guide, /State: checked/);
    await press("Escape");
    assert.equal(focused(), "Add folder");
    setItems([{ ...add, enabled: false }, archive, zoom]);
    await settle();
    assert.equal(focused(), "Archive");
    setItems([{ ...archive, enabled: false }]);
    await settle();
    assert.equal(document.activeElement?.getAttribute("role"), "menu");
    await press("Enter");
    await press("Escape");
    assert.equal(document.activeElement, anchor);
    assert.deepEqual(actions, ["add"]);
  } finally {
    dispose();
    await cleanup();
  }
});

Deno.test("File dialogs associate the filter with the field and reject stale, composing and repeated submissions", async () => {
  const { host, cleanup } = mount();
  const [dialog, setDialog] = createSignal<DialogState>({
    id: "export", revision: 1, open: true, title: "Export", kind: "file", message: "Choose a path",
    promptValue: "", placeholder: "", defaultPath: "output.bin", filters: "Binary files (*.bin)", fileMode: "saveFile",
    actions: [{ id: "write", label: "Write", primary: true, destructive: true }],
  });
  const sent: DialogResponse[] = [];
  let connected = false;
  const slot = document.createElement("div");
  host.append(slot);
  const dispose = render(() => (
    <DialogModal dialog={dialog()} respondDialog={(response) => {
      sent.push(response);
      return connected;
    }} />
  ), slot);
  try {
    await settle();
    const stale = document.querySelector<HTMLButtonElement>(".wb-view-primary")!;
    const input = document.querySelector<HTMLInputElement>(".wb-dialog-input")!;
    assert.equal(document.activeElement, input);
    assert.equal(document.getElementById(input.getAttribute("aria-describedby")!)?.textContent, dialog().filters);
    await press("Enter", { isComposing: true });
    await press("Enter", { repeat: true });
    await press("Escape", { isComposing: true });
    await press("Escape", { repeat: true });
    assert.equal(sent.length, 0);
    setDialog({ ...dialog(), revision: 2, defaultPath: "updated.bin" });
    await settle();
    stale.click();
    assert.equal(sent.length, 0);
    const revised = document.querySelector<HTMLInputElement>(".wb-dialog-input")!;
    revised.value = "edited.bin";
    await press("Enter");
    assert.equal(sent.length, 0, "Enter in the path field cannot implicitly overwrite a file");
    assert.equal(document.activeElement, revised);
    const write = document.querySelector<HTMLButtonElement>(".wb-view-primary")!;
    write.focus();
    await press("Enter");
    assert.match(document.querySelector('[role="alert"]')!.textContent!, /Try again/);
    assert.equal(revised.value, "edited.bin");
    assert.equal(document.activeElement, write, "an immediate failure preserves explicit action focus");
    connected = true;
    await press("Enter");
    assert.deepEqual(sent.map((item) => [item.revision, item.selectedPath]), [[2, "edited.bin"], [2, "edited.bin"]]);
    assert.ok(document.activeElement?.closest('[role="dialog"]'));
    assert.ok(write.disabled);
  } finally {
    dispose();
    await cleanup();
  }
});

Deno.test("Accessible View reads the current hover and expired messages without moving the caret on updates", async () => {
  const { preview, setHistory, setHint, cleanup } = mount();
  try {
    const expired = { id: "1", color: "blue", loading: false, title: "Ready", message: "Loaded model" };
    const current = { id: "2", color: "red", loading: false, title: "Failed", message: "Lost connection" };
    setHistory([expired, current]);
    preview.focus();
    setHint("Preview the second selection");
    await press("F2", { altKey: true });
    const reader = document.querySelector("textarea")!;
    assert.equal(document.activeElement, reader);
    assert.ok(reader.readOnly);
    assert.match(reader.value, /Preview the second selection/);
    assert.match(reader.value, /Error: Failed\nLost connection/);
    assert.match(reader.value, /Ready\nLoaded model/);
    assert.equal(reader.value.indexOf("Lost connection"), reader.value.lastIndexOf("Lost connection"));
    reader.setSelectionRange(9, 12);
    setHistory([]);
    assert.match(reader.value, /Lost connection/);
    assert.equal(reader.selectionStart, 9);
    assert.equal(reader.selectionEnd, 12);
    await press("Escape");
    assert.equal(document.activeElement, preview);
    await press("F2", { altKey: true });
    assert.doesNotMatch(document.querySelector("textarea")!.value, /Lost connection/);
    await press("Escape");
  } finally {
    await cleanup();
  }
});

Deno.test("Locked hover keeps focus and the original content through pointer exit and keyboard reading", async () => {
  const { preview, setHint, cleanup } = mount();
  try {
    preview.focus();
    const tooltip = document.querySelector('[role="tooltip"]')!;
    assert.equal(preview.getAttribute("aria-describedby"), tooltip.id);
    await press("F1", { ctrlKey: true });
    const read = document.querySelector<HTMLButtonElement>(".workbench-locked-hover button")!;
    assert.equal(document.activeElement, read);
    preview.dispatchEvent(new MouseEvent("mouseout", { bubbles: true }));
    setHint("Different selection");
    assert.match(document.querySelector(".workbench-locked-hover")!.textContent!, /Preview the active selection/);
    read.click();
    await settle();
    const reader = document.querySelector("textarea")!;
    assert.equal(document.activeElement, reader);
    assert.match(reader.value, /Preview the active selection/);
    await press("Escape");
    assert.equal(document.activeElement, preview);
    await press("F1", { ctrlKey: true });
    assert.match(document.querySelector(".workbench-locked-hover")!.textContent!, /Different selection/);
    await press("Escape");
    assert.equal(document.activeElement, preview);
    assert.equal(document.querySelector(".workbench-locked-hover"), null);
    assert.equal(document.querySelector('[role="tooltip"]'), null);
  } finally {
    await cleanup();
  }
});

Deno.test("The shortcut reference is ready to scroll by keyboard and Escape restores its invoker", async () => {
  const { host, store, cleanup } = mount();
  store.setPrimaryViewportEnabled(false);
  const invoker = host.querySelector("input")!;
  invoker.focus();
  const [open, setOpen] = createSignal(true);
  const slot = document.createElement("div");
  host.append(slot);
  const dispose = render(() => (
    <Show when={open()}><HelpDialog close={() => setOpen(false)} store={store} live={false} /></Show>
  ), slot);
  try {
    await settle();
    const reference = document.activeElement!;
    assert.equal(reference.getAttribute("aria-label"), "Shortcut reference");
    assert.match(reference.textContent!, /Alt\+F1/);
    assert.doesNotMatch(reference.textContent!, /camera|timeline|gizmo/i);
    const binding = (title: string) => Array.from(reference.querySelectorAll("dd"))
      .find((element) => element.textContent === title)?.previousElementSibling?.textContent;
    assert.match(binding("Quick Open")!, /Ctrl\+P/);
    store.preferences.setShortcut("local.quickOpen", "Alt+O");
    assert.equal(binding("Quick Open"), "Alt+O");
    store.preferences.setShortcut("workbench.action.showCommands", null);
    assert.equal(binding("Command Palette"), "Unassigned");
    assert.equal(document.activeElement, reference);
    await press("Escape");
    assert.equal(document.activeElement, invoker);
  } finally {
    dispose();
    await cleanup();
  }
});

Deno.test("rail hints follow the active view binding without echoing it in the status bar", async () => {
  const { host, preview, store, cleanup } = mount();
  try {
    store.configureLayout([
      { id: "files", defaultArea: "PrimarySideBar", title: "Files" },
      { id: "details.image", defaultArea: "PrimarySideBar", title: "Image" },
    ], [{ id: "details", defaultArea: "PrimarySideBar", title: "Image", views: ["details.image"] }]);
    store.addAction({ id: "details.image", title: "Image", shortcut: "Ctrl+2", placements: [] },
      () => store.revealContainer("PrimarySideBar", "details"));
    const status = useHoverText("status");
    preview.focus();
    assert.equal(status(), "Preview the active selection");
    host.querySelector<HTMLButtonElement>('[aria-label="Files"]')!.focus();
    await press("ArrowDown");
    const image = host.querySelector<HTMLButtonElement>('[aria-label="Image"]')!;
    assert.equal(document.activeElement, image);
    const tooltip = document.getElementById(image.getAttribute("aria-describedby")!)!;
    assert.equal(tooltip.textContent, "Image (Ctrl+2)");
    assert.equal(status(), null);
    assert.equal(store.selectedContainer("PrimarySideBar"), "files");
    await press("2", { ctrlKey: true });
    assert.equal(store.selectedContainer("PrimarySideBar"), "details");
    store.preferences.setShortcut("details.image", "Alt+I");
    assert.equal(tooltip.textContent, "Image (Alt+I)");
    await press("F2", { altKey: true });
    assert.match(document.querySelector("textarea")!.value, /Image \(Alt\+I\)/);
    await press("Escape");
    store.preferences.setShortcut("details.image", null);
    await press("ArrowUp");
    await press("ArrowDown");
    assert.equal(document.querySelector('[role="tooltip"]')!.textContent, "Image");
  } finally {
    await cleanup();
  }
});

Deno.test("Accessibility Help follows keyboard focus, including in inputs and after remapping", async () => {
  const { host, store, cleanup } = mount();
  try {
    const destination = host.querySelector<HTMLButtonElement>(".workbench-activity-item")!;
    destination.focus();
    await press("F1", { altKey: true });
    const reader = document.querySelector("textarea")!;
    assert.equal(document.activeElement, reader);
    assert.match(reader.value, /Activity Bar/);
    assert.match(reader.value, /Files/);
    assert.match(reader.value, /Navigation:.*Up and Down/);
    assert.match(reader.value, /Actions:.*Enter or Space/);
    assert.match(reader.value, /Leave:.*Shift\+F6/);
    await press("Escape");
    assert.equal(document.activeElement, destination);
    store.preferences.setShortcut("local.accessibilityHelp", "Alt+F8");
    const search = host.querySelector("input")!;
    search.value = "draft";
    const hint = document.createElement("span");
    hint.id = "file-search-pattern";
    hint.textContent = "Patterns can include wildcards";
    host.append(hint);
    search.setAttribute("aria-describedby", hint.id);
    search.focus();
    await press("F1", { altKey: true });
    assert.equal(document.activeElement, search);
    await press("F8", { altKey: true });
    const next = document.querySelector("textarea")!.value;
    assert.match(next, /Search files/);
    assert.match(next, /Patterns can include wildcards/);
    assert.match(next, /Alt\+F8: Accessibility Help/);
    assert.doesNotMatch(next, /Activity Bar/);
    await press("Escape");
    assert.equal(document.activeElement, search);
    assert.equal(search.value, "draft");
  } finally {
    await cleanup();
  }
});

Deno.test("Closing contextual help leaves Quick Input open with its query and focus intact", async () => {
  const { preview, store, cleanup } = mount();
  try {
    preview.focus();
    store.invokeAction("workbench.action.showCommands");
    await settle();
    const input = document.querySelector<HTMLInputElement>(".workbench-quick-pick-input")!;
    input.value = ">accessible";
    input.dispatchEvent(new Event("input", { bubbles: true }));
    await press("F1", { altKey: true });
    const guide = document.querySelector("textarea")!.value;
    assert.match(guide, /Quick Input/);
    assert.match(guide, /Navigation:.*filter/);
    assert.match(guide, /Current item:.*Open Accessible View/);
    await press("Escape");
    assert.equal(document.activeElement, input);
    assert.equal(store.quickPick()?.query, ">accessible");
    await press("Escape");
    assert.equal(document.activeElement, preview);
    assert.equal(document.querySelector('[role="tooltip"]'), null);
  } finally {
    await cleanup();
  }
});

Deno.test("Muting an enabled workspace keeps progress and failures readable", async () => {
  const { host, store, preview, cleanup } = mount();
  try {
    store.preferences.set("signals", true, "workspace");
    store.invokeAction("local.accessibilitySignals");
    assert.equal(store.preferences.values().signals, false);
    const job = {
      id: "job", label: "Build", phase: "Indexing", error: "", fraction: 0.42,
      running: true, finished: false, cancelled: false, cancellable: true,
    };
    batch(() => {
      store.setJobs({ tasks: { viewId: "tasks", revision: 1, entries: [job] } });
      store.setCollections({ files: { id: "files", label: "Files", state: "Error", message: "Media offline", rows: [] } });
    });
    const status = host.querySelector('[role="status"]')!;
    assert.match(status.textContent!, /Build.*Indexing.*42%/);
    assert.match(status.textContent!, /Files.*Media offline/);
    store.setJobs({ tasks: { viewId: "tasks", revision: 2, entries: [
      { ...job, fraction: 0.47 },
      { ...job, id: "export", label: "Export", running: false, error: "Disk full" },
    ] } });
    assert.match(status.textContent!, /Export.*Disk full/);
    preview.focus();
    await press("F2", { altKey: true });
    const text = document.querySelector("textarea")!.value;
    assert.match(text, /Build.*47%/);
    assert.match(text, /Error: Export.*Disk full/);
    await press("Escape");
    store.invokeAction("local.accessibilitySignals");
    assert.equal(store.preferences.values().signals, true);
  } finally {
    await cleanup();
  }
});
