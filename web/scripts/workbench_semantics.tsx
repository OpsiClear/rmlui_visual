import { createSignal, type JSX, Show } from "solid-js";
import { render } from "solid-js/web";
import fixture from "../../tests/parity/workbench_semantics.json" with { type: "json" };
import { ThemeProvider } from "../src/theme/ThemeProvider.tsx";
import { WorkbenchEditorArea } from "../src/workbench/components/WorkbenchEditorArea.tsx";
import type {
  DialogResponse,
  DialogState,
  JobCommand,
  JobsSnapshot,
  TableInteraction,
  TableSnapshot,
} from "../src/workbench/types.ts";
import { DialogModal } from "../src/workbench/views/DialogModal.tsx";
import { JobsView } from "../src/workbench/views/JobsView.tsx";
import { TableView } from "../src/workbench/views/TableView.tsx";
import { createWorkbenchStore } from "../src/workbench/workbenchStore.ts";
import { accessibilityNodes, type AXNode, key, viewport } from "./workbenchBrowser.ts";

function expect(label: string, expected: unknown, actual: unknown) {
  const want = JSON.stringify(expected);
  const got = JSON.stringify(actual);
  if (want !== got) throw new Error(`browser ${label}: expected ${want}, actual ${got}`);
}

async function mounted(component: () => JSX.Element, check: () => Promise<void> | void) {
  const dispose = render(() => (
    <ThemeProvider persistAppearance={false}>{component()}</ThemeProvider>
  ), document.getElementById("root")!);
  try {
    await check();
  } finally {
    dispose();
  }
}

function visible(selector: string, parent: ParentNode = document) {
  const element = parent.querySelector<HTMLElement>(selector);
  if (!element?.checkVisibility({ visibilityProperty: true }) ||
    !element.offsetWidth || !element.offsetHeight) {
    throw new Error(`browser ${selector}: expected visible, actual ${element ? "hidden" : "absent"}`);
  }
  return element;
}

function node(tree: AXNode[], role: string, name: string) {
  const candidates = tree.filter((item) => !item.ignored && item.role?.value === role);
  const result = candidates.find((item) => item.name?.value === name);
  if (!result) {
    const names = candidates.map((item) => item.name?.value);
    throw new Error(`browser accessible ${role}: expected ${name}, actual ${JSON.stringify(names)}`);
  }
  return result;
}

function property(control: AXNode, name: string) {
  return control.properties?.find((item) => item.name === name)?.value.value;
}

function actionable(control: AXNode) {
  const name = control.name?.value;
  expect(`${name} enabled`, false, property(control, "disabled") === true);
  expect(`${name} focusable`, true, property(control, "focusable"));
}

function tabs() {
  const spec = fixture.tabs;
  const store = createWorkbenchStore();
  store.setPrimaryViewportEnabled(false);
  for (const item of spec.items) store.openEditorTab({ ...item, kind: "custom" });
  store.activateEditorTab(store.activeEditorGroupId(), spec.items[0].id);
  return mounted(() => <WorkbenchEditorArea store={store} viewport={null} />, async () => {
    const inspect = async (selected: string) => {
      const tree = await accessibilityNodes();
      node(tree, "tablist", spec.label);
      for (const { title } of spec.items) {
        const tab = node(tree, "tab", title);
        actionable(tab);
        expect(`${title} selected`, title === selected, property(tab, "selected"));
        if (title === selected && selected === spec.selected) {
          expect("tab focus", true, property(tab, "focused"));
        }
      }
    };
    await inspect(spec.initial);
    const target = spec.items[spec.activate];
    visible(`[role="tab"][aria-label="${CSS.escape(target.title)}"]`).focus();
    await key("Enter");
    await inspect(spec.selected);
  });
}

function table() {
  const spec = fixture.table;
  const events: TableInteraction[] = [];
  const rows = (ids: string[], selected: string[]) => ids.map((id) => ({
    id, cells: [{ text: spec.rows.find((row) => row.id === id)!.text }],
    selected: selected.includes(id), badge: "",
  }));
  const [snapshot, setSnapshot] = createSignal<TableSnapshot>({
    viewId: spec.viewId, revision: 1, totalRows: spec.rows.length, totalUnfiltered: spec.rows.length,
    columns: [{ ...spec.column, sortable: true, numeric: false, widthDp: 120 }],
    rows: rows(spec.rows.map((row) => row.id), spec.initialSelection),
    selectedIds: spec.initialSelection, primaryId: spec.initialSelection[0], anchorId: spec.initialSelection[0],
    query: { offset: 0, limit: 100, ascending: true, sortColumn: "", filterText: "" },
  });
  return mounted(() => (
    <TableView snapshot={snapshot()} interactTable={(event) => events.push(event)} />
  ), () => {
    visible('[role="columnheader"] button').click();
    expect("table sort payload", [spec.sort], events);
    // The web view receives ordered pages from the host, not a client-side sort.
    setSnapshot({ ...snapshot(), revision: 2, query: spec.sort.query, rows: rows(spec.sortedPage, spec.initialSelection) });
    expect("table ascending indicator", "ascending", visible('[role="columnheader"]').ariaSort);
    const labels = (selection: boolean) => {
      const result = [];
      for (const row of document.querySelectorAll('[role="row"][aria-selected]')) {
        const selected = row.classList.contains("wb-table-selected");
        expect("table selection state", String(selected), row.ariaSelected);
        if (!selection || selected) result.push(visible('[role="gridcell"]', row).innerText);
      }
      return result;
    };
    expect("table sorted rows", spec.orderedLabels, labels(false));
    visible('[role="row"][aria-selected]').dispatchEvent(new MouseEvent("click", { bubbles: true, ctrlKey: true }));
    expect("table selection payload", [spec.sort, spec.select], events);
    setSnapshot({
      ...snapshot(), revision: 3, rows: rows(spec.sortedPage, spec.selectedIds),
      selectedIds: spec.selectedIds, primaryId: spec.select.rowId, anchorId: spec.select.rowId,
    });
    expect("table selected rows", spec.selectedLabels, labels(true));
  });
}

function jobs() {
  const spec = fixture.job;
  const events: JobCommand[] = [];
  const entry = {
    id: spec.id, label: spec.label, running: true, cancellable: true, cancelled: false,
    finished: false, error: "", fraction: spec.initial.fraction, phase: spec.initial.phase,
  };
  const [snapshot, setSnapshot] = createSignal<JobsSnapshot>({ viewId: spec.viewId, revision: 1, entries: [entry] });
  return mounted(() => (
    <JobsView snapshot={snapshot()} sendJobCommand={(event) => events.push(event)} />
  ), async () => {
    let progressId: string | undefined, liveId: string | undefined;
    const inspect = async (expected: typeof spec.cancelled, action: string) => {
      const tree = await accessibilityNodes();
      const progress = node(tree, "progressbar", spec.label);
      const status = node(tree, "status", expected.live);
      const button = node(tree, "button", action);
      actionable(button);
      expect("job live status", "polite", property(status, "live"));
      expect("job progress maximum", spec.maximum, property(progress, "valuemax"));
      expect("job progress value", expected.percent, progress.value?.value);
      if (progressId) {
        expect("job retained progress", progressId, progress.nodeId);
        expect("job retained live status", liveId, status.nodeId);
        if (snapshot().entries[0].running) expect("job command focus on progress", true, property(button, "focused"));
      }
      progressId = progress.nodeId;
      liveId = status.nodeId;
      expect("job visible action", action, `${visible(".wb-job-action").innerText} ${visible(".wb-job strong").innerText}`);
      expect("job phase", expected.phase, visible(".wb-job-detail span:first-child").innerText);
      expect("job percent", `${expected.percent}%`, visible(".wb-job-detail span:last-child").innerText);
      const bar = visible('[role="progressbar"]');
      const width = bar.getBoundingClientRect().width * snapshot().entries[0].fraction;
      const fill = visible("div", bar).getBoundingClientRect().width;
      if (Math.abs(width - fill) > 1) expect("job fill width (+/-1 px)", width, fill);
      return button.nodeId;
    };
    const cancelId = await inspect(spec.initial, spec.cancelLabel);
    const cancel = visible(".wb-job-action");
    cancel.focus();
    const running = { ...entry, phase: spec.running.phase, fraction: spec.running.fraction };
    setSnapshot({ ...snapshot(), revision: 2, entries: [running] });
    expect("job retained Cancel", cancelId, await inspect(spec.running, spec.cancelLabel));
    await key("Enter");
    expect("job cancellation payload", [spec.cancel], events);
    setSnapshot({ ...snapshot(), revision: 3, entries: [{ ...running, running: false, cancelled: true }] });
    await inspect(spec.cancelled, spec.dismissLabel);
    cancel.click();
    expect("job stale Cancel", [spec.cancel], events);
    visible(".wb-job-action").click();
    expect("job dismissal payload", [spec.cancel, spec.dismiss], events);
    setSnapshot({ ...snapshot(), revision: 4, entries: [] });
    expect("job empty result", spec.empty, visible(".workbench-view-empty").innerText);
    expect("dismissed progress removed", false, (await accessibilityNodes()).some((item) => item.nodeId === progressId));
  });
}

function dialog() {
  const spec = fixture.dialog;
  const responses: DialogResponse[] = [];
  const [state, setState] = createSignal<DialogState>();
  return mounted(() => (
    <Show when={state()}>
      {(dialog) => (
        <DialogModal dialog={dialog()} respondDialog={(answer) => {
          responses.push(answer);
          return true;
        }} />
      )}
    </Show>
  ), async () => {
    let liveId: string | undefined;
    for (const step of spec.steps) {
      setState({
        id: spec.id, title: spec.title, open: true, kind: "prompt", actions: spec.actions,
        revision: step.revision, message: step.message, promptValue: step.initial,
        placeholder: "", filters: "", defaultPath: "", fileMode: "openFile",
      });
      await Promise.resolve();
      const tree = await accessibilityNodes();
      const modal = node(tree, "dialog", spec.title);
      expect("dialog modal", true, property(modal, "modal"));
      expect("dialog description", step.message, modal.description?.value);
      expect("dialog title", spec.title, visible(".rvis-dialog-title").innerText);
      expect("dialog message", step.message, visible(".wb-dialog-message").innerText);
      const status = node(tree, "status", step.message);
      expect("dialog live message", "polite", property(status, "live"));
      if (liveId) expect("dialog retained message", liveId, status.nodeId);
      liveId = status.nodeId;
      const input = node(tree, "textbox", spec.input);
      actionable(input);
      expect("dialog input focus", true, property(input, "focused"));
      expect("dialog input editable", "plaintext", property(input, "editable"));
      expect("dialog initial value", step.initial, input.value?.value);
      for (const character of step.edit) await key(character);
      const changed = await accessibilityNodes();
      expect("dialog edited value", step.edit, node(changed, "textbox", spec.input).value?.value);
      actionable(node(changed, "button", step.button));
      const button = [...document.querySelectorAll<HTMLButtonElement>(".wb-view-action")].find((button) =>
        button.innerText === step.button
      );
      expect("dialog action visible", step.button, button?.innerText);
      button!.focus();
      expect("dialog action focus", true, property(node(await accessibilityNodes(), "button", step.button), "focused"));
      await key("Enter");
      expect(`dialog ${step.button} responses after Enter`, 1, responses.length);
      const { revision, ...response } = responses[0];
      expect("dialog revision", step.revision, revision);
      expect(`dialog ${step.button} Enter payload`, step.response, response);
      button!.click();
      expect(`dialog ${step.button} responses after repeated click`, 1, responses.length);
      responses.length = 0;
      const sent = await accessibilityNodes();
      for (const { label } of spec.actions) {
        expect(`dialog ${label} disabled after response`, true, property(node(sent, "button", label), "disabled"));
      }
    }
    setState(undefined);
    expect("dialog visible after close", false, !!document.querySelector('[role="dialog"]'));
    expect("dialog modal after close", false, (await accessibilityNodes()).some((item) => item.role?.value === "dialog"));
  });
}

export async function check_semantics() {
  await viewport(640, 480);
  await tabs();
  await table();
  await jobs();
  await dialog();
}
