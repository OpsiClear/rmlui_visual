import { strict as assert } from "node:assert";
import { type Window as TestWindow } from "npm:happy-dom@20.8.9";
import { createSignal } from "solid-js";
import { type DialogResponse, type DialogState, type JobCommand } from "../types.ts";
import { ContextMenu } from "./ContextMenu.tsx";
import { DialogModal } from "./DialogModal.tsx";
import { JobsView } from "./JobsView.tsx";
import { IconLabel } from "../../icons/WorkbenchIcon.tsx";
import { mount } from "./workbenchViewsHarness.tsx";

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

Deno.test("JobsView cannot turn an in-flight Cancel activation into Dismiss", () => {
  const [jobs, setJobs] = createSignal({
    viewId: "tasks",
    revision: 1,
    entries: [{
      id: "build",
      label: "Build",
      phase: "Running",
      error: "",
      fraction: 0.4,
      running: true,
      finished: false,
      cancelled: false,
      cancellable: true,
    }],
  });
  const events: JobCommand[] = [];
  const { host, cleanup } = mount(() => (
    <JobsView snapshot={jobs()} sendJobCommand={(event) => events.push(event)} />
  ));
  try {
    const cancel = host.querySelector("button")!;
    cancel.focus();
    setJobs({ ...jobs(), revision: 2, entries: [{ ...jobs().entries[0], fraction: 0.9 }] });
    assert.equal(document.activeElement, cancel);
    setJobs({
      ...jobs(),
      revision: 3,
      entries: [{ ...jobs().entries[0], running: false, finished: true, fraction: 1 }],
    });
    const dismiss = host.querySelector("button")!;
    assert.equal(host.querySelector(".wb-job-heading .workbench-icon")?.getAttribute("title"), "Completed");
    assert.notEqual(document.activeElement, dismiss);
    cancel.click();
    assert.equal(events.length, 0);
    dismiss.click();
    assert.deepEqual(events, [{ viewId: "tasks", jobId: "build", command: "dismiss" }]);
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
    assert.ok(modal.querySelector("form.wb-dialog-form"));
    assert.ok(modal.textContent?.includes("Enter a name"));
    const input = modal.querySelector("input")!;
    assert.equal(input.value, "Before");
    input.value = "After";
    input.dispatchEvent(
      new KeyboardEvent("keydown", { key: "Enter", bubbles: true }),
    );
    assert.equal(events.length, 0);
    connected = true;
    assert.equal(document.activeElement, input);
    input.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    assert.equal(events.length, 0, "an immediate failure cannot turn field Enter into a retry");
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
    modal.querySelector<HTMLButtonElement>(".rvis-dialog-close-button")!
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

Deno.test("DialogModal unlocks only the current attempt and requires an explicit retry", async () => {
  const initial: DialogState = {
    id: "rename", kind: "prompt", open: true, revision: 2, title: "Rename", message: "Name",
    promptValue: "Initial", placeholder: "", defaultPath: "", filters: "", fileMode: "openFile",
    actions: [{ id: "apply", label: "Apply", primary: true, destructive: false }],
  };
  const [dialog, setDialog] = createSignal(initial);
  const events: DialogResponse[] = [];
  const timers: Array<() => void> = [];
  const schedule = globalThis.setTimeout;
  const originalNow = Object.getOwnPropertyDescriptor(performance, "now");
  let now = 0;
  const { cleanup } = mount(() => (
    <DialogModal dialog={dialog()} respondDialog={(response) => {
      events.push(response);
      if (events.length === 1) document.querySelector<HTMLFormElement>(".wb-dialog-form")!
        .dispatchEvent(new Event("submit", { bubbles: true, cancelable: true }));
      return true;
    }} />
  ));
  try {
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
    Object.defineProperty(performance, "now", { configurable: true, value: () => now });
    globalThis.setTimeout = ((...args: Parameters<typeof setTimeout>) => {
      if (args[1] === 5000 && typeof args[0] === "function") {
        timers.push(args[0] as () => void);
        return 0;
      }
      return schedule(...args);
    }) as typeof setTimeout;
    const key = (key: string, repeat = false) => document.activeElement!.dispatchEvent(
      new KeyboardEvent("keydown", { key, repeat, bubbles: true, cancelable: true }),
    );
    const backdrop = (button = 0) => document.querySelector(".rvis-dialog-overlay")!.dispatchEvent(
      new PointerEvent("pointerdown", { button, bubbles: true, cancelable: true }),
    );
    const input = document.querySelector<HTMLInputElement>(".wb-dialog-input")!;
    const apply = document.querySelector<HTMLButtonElement>(".wb-view-primary")!;
    input.value = "Edited";
    key("Enter");
    setDialog({ ...initial, promptValue: "Republished" });
    setDialog({ ...initial, revision: 1, open: false });
    key("Escape");
    backdrop();
    assert.equal(events.length, 1);
    assert.ok(apply.disabled && input.disabled);
    now = 5000;
    timers[0]();
    assert.ok(!apply.disabled && !input.disabled);
    assert.equal(document.activeElement, input);
    assert.equal(input.value, "Edited");
    assert.match(document.querySelector('[role="alert"]')!.textContent!, /Try again/);
    key("Enter");
    key("Escape", true);
    backdrop(1);
    apply.focus();
    key(" ", true);
    assert.equal(events.length, 1);
    key(" ");
    apply.click();
    assert.deepEqual(events.map((event) => event.inputText), ["Edited", "Edited"]);
    assert.equal(document.querySelector(".wb-dialog-error"), null);
    setDialog({ ...initial, open: false });
    await Promise.resolve();
    setDialog(initial);
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
    const current = document.querySelector<HTMLButtonElement>(".wb-view-primary")!;
    current.click();
    now = 10000;
    timers[1]();
    assert.ok(current.disabled, "a queued timeout cannot unlock a reopened revision");
    timers[2]();
    backdrop();
    assert.equal(events.length, 4);
    assert.equal(events[3].cancelled, true);
    now = 15000;
    key("Escape");
    assert.equal(events.length, 5);
    assert.equal(events[4].cancelled, true);
    timers[3]();
    assert.ok(current.disabled, "a delayed timer cannot unlock the cancellation retry");
  } finally {
    globalThis.setTimeout = schedule;
    if (originalNow) Object.defineProperty(performance, "now", originalNow);
    else Reflect.deleteProperty(performance, "now");
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("IconLabel keeps its elements while the item is replaced and the text stays, so a click survives", () => {
  const [item, setItem] = createSignal({ title: "$(play_arrow) Run", enabled: true });
  const view = mount(() => <IconLabel text={item().title} />);
  const parts = () => [...view.host.querySelectorAll(".workbench-icon-label > *")];
  const pressed = parts();
  assert.equal(pressed.length, 2);
  setItem({ title: "$(play_arrow) Run", enabled: false });
  assert.deepEqual(parts().map((part, index) => part === pressed[index]), [true, true]);
  setItem({ title: "$(play_arrow) Stop", enabled: false });
  assert.match(view.host.textContent ?? "", /Stop/);
  view.cleanup();
});

Deno.test("ContextMenu keyboard navigation skips disabled items and activates the focused item", async () => {
  const invoked: string[] = [];
  const { cleanup } = mount(() => <ContextMenu x={0} y={0}
    items={[{ id: "first", label: "First", toolbar: { role: "command" }, checked: true },
      { id: "disabled", label: "Disabled", enabled: false },
      { id: "last", label: "Last" }]}
    close={() => {}} invokeAction={(id) => invoked.push(id)} />);
  try {
    await Promise.resolve();
    const items = document.querySelectorAll('[role="menuitem"]');
    assert.equal(items[0].hasAttribute("aria-checked"), false);
    assert.equal(items[0].querySelector(".workbench-menu-check"), null);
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
