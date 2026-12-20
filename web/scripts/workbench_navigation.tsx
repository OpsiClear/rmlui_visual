import { render } from "solid-js/web";
import fixture from "../../tests/parity/workbench_navigation.json" with { type: "json" };
import { WorkbenchIcon } from "../src/icons/WorkbenchIcon.tsx";
import { ThemeProvider } from "../src/theme/ThemeProvider.tsx";
import {
  WorkbenchActivityBar,
  WorkbenchEditorArea,
  WorkbenchQuickPick,
} from "../src/workbench/components/index.ts";
import AppShell from "../src/workbench/layout/AppShell.tsx";
import type { DialogState } from "../src/workbench/types.ts";
import { DialogModal } from "../src/workbench/views/DialogModal.tsx";
import { createWorkbenchStore } from "../src/workbench/workbenchStore.ts";
import { click, key, mouse, painted, viewport } from "./workbenchBrowser.ts";

function expect(step: string, expected: unknown, actual: unknown) {
  const want = JSON.stringify(expected);
  const got = JSON.stringify(actual);
  if (want !== got) {
    throw new Error(`browser navigation ${step}: expected ${want}, actual ${got}`);
  }
}

function press(chord: string) {
  const parts = chord.split("+");
  return key(parts.pop()!, {
    alt: parts.includes("Alt"),
    shift: parts.includes("Shift"),
  });
}

function focusLabel() {
  const el = document.activeElement;
  if (!el || el === document.body) return "<no focus>";
  return el.getAttribute("aria-label") ?? el.textContent?.trim();
}

function visible(selector: string, scope: ParentNode = document) {
  const el = scope.querySelector<HTMLElement>(selector);
  if (!el?.checkVisibility({ visibilityProperty: true, opacityProperty: true })) {
    throw new Error(
      `browser navigation: expected visible ${selector}, actual ${el ? "hidden" : "missing"}`,
    );
  }
  return el;
}

function pickerFocus(step: string, selection: string | null) {
  const input = visible('[role="combobox"]');
  expect(`C03 picker ${step} focus`, fixture.picker.placeholder, focusLabel());
  expect(`C03 picker ${step} input`, true, document.activeElement === input);
  const id = input.getAttribute("aria-activedescendant");
  if (selection === null) {
    expect(`C03 picker ${step} no active descendant`, false, !!id);
    expect(`C03 picker ${step} no selection`, null, document.querySelector('[role="option"][aria-selected="true"]'));
    return;
  }
  const row = id && document.getElementById(id);
  expect(
    `C03 picker ${step} selection`,
    selection,
    row && row.checkVisibility() && row.getAttribute("aria-selected") === "true" &&
      row.textContent?.trim(),
  );
}

function tab(id: string) {
  return visible(`[data-tab-id="${CSS.escape(id)}"] [role="tab"]`);
}

function inspect(
  step: string,
  active: string,
  groups = [fixture.tabs],
  selected = [active],
  pinned: string[] = [],
) {
  const selection: string[] = [];
  const bodies: string[] = [];
  const pins: string[] = [];
  const focused = document.activeElement;
  let right = 0;
  let current: Element | undefined;
  const order = [...document.querySelectorAll(".workbench-editor-group")].map(
    (group) => [...group.querySelectorAll('[role="tab"]')].map((control) => {
      const pin = control.closest(".workbench-editor-tab.pinned");
      const title = (pin ? visible(".workbench-icon-label", control) : control).textContent!.trim();
      if (pin) pins.push(title);
      const box = control.getBoundingClientRect();
      expect(
        `${step} visible left-to-right tab ${title}`,
        true,
        control.checkVisibility() && box.width > 0 && box.left >= right - 1,
      );
      right = box.right;
      if (control.getAttribute("aria-selected") === "true") {
        selection.push(title);
        const input = visible(`.workbench-editor-body [data-editor-id="${CSS.escape(title)}"] input`, group);
        bodies.push((input as HTMLInputElement).value);
        if (group.classList.contains("active")) current = control;
      }
      return title;
    }),
  );
  expect(`${step} groups`, groups, order);
  expect(`${step} selected`, selected, selection);
  expect(`${step} visible editors`, selected, bodies);
  expect(`${step} pinned tabs`, pinned, pins);
  expect(`${step} active`, active, (current?.querySelector(".workbench-icon-label") ?? current)?.textContent?.trim());
  expect(`${step} focus`, active, focusLabel());
  expect(`${step} active tab owns keyboard`, true, current === focused);
}

async function drag(step: typeof fixture.drags[number]) {
  const what = `C09 drag ${step.tab} ${step.cue} ${step.escape ? "Escape" : "drop"}`;
  const spec = fixture.cues[step.cue as keyof typeof fixture.cues];
  const from = tab(step.tab).getBoundingClientRect();
  const over = tab(step.over);
  const target = step.cue === "before" || step.cue === "after" ? over.closest(".workbench-editor-tab")!
    : visible(".workbench-editor-body", over.closest(".workbench-editor-group")!);
  const to = target.getBoundingClientRect();
  const startX = from.left + from.width / 2;
  const startY = from.top + from.height / 2;
  const x = to.left + to.width * spec.x;
  const y = to.top + to.height * spec.y;
  await mouse(startX, startY, "mouseMoved");
  await mouse(startX, startY, "mousePressed");
  await mouse(x, y, "mouseMoved");
  const selector = ".workbench-editor-drop-target";
  const marker = visible(selector);
  expect(`${what} target`, step.cue, marker.dataset.drop);
  const cue = marker.getBoundingClientRect();
  expect(`${what} target covers drop row`, true, cue.width > 0 && cue.top <= y && cue.bottom >= y);
  for (const edge of ["left", "right", "top", "bottom"] as const) {
    const expected = edge === "left" || edge === "right"
      ? to.left + to.width * spec[edge]
      : to.top + to.height * spec[edge];
    if (Math.abs(expected - cue[edge]) > fixture.cueTolerancePx) {
      expect(`${what} target ${edge} px`, expected, cue[edge]);
    }
  }
  if (step.escape) {
    await key("Escape");
    expect(`${what} target before release`, false, !!document.querySelector(selector)?.checkVisibility());
    inspect(`${what} before release`, step.active, step.groups, step.selected);
  }
  await mouse(x, y, "mouseReleased");
  expect(`${what} target after release`, false, !!document.querySelector(selector)?.checkVisibility());
  inspect(what, step.active, step.groups, step.selected);
}

export async function check_navigation() {
  await viewport(fixture.width, fixture.height);
  const store = createWorkbenchStore();
  store.configureLayout([{ id: "explorer", title: "Explorer", defaultArea: "PrimarySideBar" }]);
  store.setAreaCollapsed("PrimarySideBar", true);
  store.setPrimaryViewportEnabled(false);
  for (const id of fixture.tabs) store.openEditorTab({ id, title: id, kind: "custom" });
  const accepted: string[] = [];
  let dismissals = 0;
  const cancelled: (boolean | undefined)[] = [];
  const { picker, modal } = fixture;
  const dialog: DialogState = {
    id: "rename", title: "Rename", kind: "prompt", revision: 1, open: false,
    message: "", promptValue: "", placeholder: "", filters: "", defaultPath: "",
    fileMode: "openFile", actions: [],
  };
  store.setDialog(dialog);
  const dispose = render(() => (
    <ThemeProvider persistAppearance={false}>
      <AppShell
        leftPanelWidth="0px"
        rightPanelWidth="0px"
        activityBarPosition="Side"
        activityBar={<WorkbenchActivityBar store={store} />}
        toolbarPanel={
          <>
            <button
              type="button"
              class="workbench-icon-button"
              aria-label="More Actions"
              onClick={() => store.showQuickPick({
                placeholder: picker.placeholder,
                presentation: "Search",
                empty: "No results",
                items: picker.items,
                onAccept: (id) => accepted.push(id),
                onDismiss: () => dismissals++,
              })}
            >
              <WorkbenchIcon name="more_horiz" />
            </button>
            <button
              type="button"
              class="wb-view-action"
              onClick={() => store.setDialog({ ...dialog, open: true })}
            >Rename</button>
          </>
        }
        canvas={
          <WorkbenchEditorArea
            store={store}
            viewport={null}
            renderTab={(tab) => <input aria-label="Name" value={tab.title} />}
          />
        }
      />
      <WorkbenchQuickPick store={store} />
      <DialogModal
        dialog={store.dialog()!}
        respondDialog={(answer) => {
          cancelled.push(answer.cancelled);
          store.setDialog(dialog);
          return true;
        }}
      />
    </ThemeProvider>
  ), document.getElementById("root")!);
  try {
    await document.fonts.ready;
    for (const step of fixture.regions) {
      await press(step.key);
      expect(`C03 ${step.key} focus`, step.focus, focusLabel());
    }
    const invoker = document.activeElement;
    const openPicker = async () => {
      await key("Enter");
      pickerFocus("initial", picker.initial);
      expect("C03 picker empty query", "", (document.activeElement as HTMLInputElement).value);
    };
    const restored = () => {
      expect("C03 picker closed", false, !!document.querySelector('[role="combobox"]'));
      expect("C03 picker return", picker.restore, focusLabel());
      expect("C03 picker restored invoker", true, document.activeElement === invoker);
    };
    await openPicker();
    const disabled = visible('[role="option"][aria-disabled="true"]');
    expect("C03 picker disabled row", picker.disabled.title, disabled.textContent?.trim());
    const box = disabled.getBoundingClientRect();
    await click(box.left + box.width / 2, box.top + box.height / 2);
    pickerFocus("disabled click", picker.initial);
    expect("C03 picker disabled click no action", [], accepted);
    for (const ch of picker.disabled.query) await key(ch);
    pickerFocus("disabled filter", null);
    expect("C03 picker query", picker.disabled.query, (document.activeElement as HTMLInputElement).value);
    const matches = [...document.querySelectorAll('[role="option"]')].map((row) => row.textContent?.trim());
    expect("C03 picker only disabled match", [picker.disabled.title], matches);
    visible('[role="option"][aria-disabled="true"][aria-selected="false"]');
    await key("ArrowDown");
    pickerFocus("disabled ArrowDown", null);
    await key("Enter");
    pickerFocus("disabled Enter", null);
    expect("C03 picker disabled Enter no action", [], accepted);
    expect("C03 picker disabled no dismissal", 0, dismissals);
    for (const step of picker.beforeEscape) {
      await press(step.key);
      pickerFocus(step.key, step.selection);
    }
    await key("Escape");
    expect("C03 picker Escape without action", [], accepted);
    expect("C03 picker Escape dismissal", 1, dismissals);
    restored();
    await openPicker();
    await key("ArrowDown");
    pickerFocus("down", picker.down);
    await key("Enter");
    expect("C03 picker Enter", [picker.accept], accepted);
    expect("C03 picker Enter no dismissal", 1, dismissals);
    restored();

    const rename = visible(".app-toolbar-panel-area .wb-view-action");
    await key("Tab");
    expect("C03 Tab to Rename", modal.restore, focusLabel());
    await key("Enter");
    expect("C03 modal initial focus", modal.initial, focusLabel());
    const prompt = document.activeElement?.closest('[role="dialog"]');
    const overlay = prompt?.closest(".rvis-dialog-overlay");
    if (!prompt || !overlay) {
      throw new Error("browser navigation C03: expected focused modal within overlay, actual missing");
    }
    for (const step of modal.steps) {
      await press(step.key);
      expect(`C03 modal ${step.key} focus`, step.focus, focusLabel());
    }
    await key("Escape");
    // Kobalte unmounts the portal and restores focus in separate lifecycle steps.
    const deadline = performance.now() + 2000;
    while (
      (prompt.isConnected || overlay.isConnected || document.activeElement !== rename) &&
      performance.now() < deadline
    ) await painted();
    expect("C03 modal Escape", [modal.cancelled], cancelled);
    expect("C03 modal closed", false, prompt.isConnected);
    expect("C03 modal overlay removed", false, overlay.isConnected);
    expect("C03 modal return", modal.restore, focusLabel());
    expect("C03 modal restored invoker", true, document.activeElement === rename);

    await key("F6");
    inspect("C03 F6 to tab strip", fixture.initial);
    for (const step of fixture.navigation) {
      await press(step.key);
      inspect(`C03 ${step.key}`, step.active);
    }
    for (const step of fixture.drags) {
      await drag(step);
      if ("cycleFocus" in step && step.cycleFocus) {
        await press("Shift+F6");
        expect("C03 Shift+F6 after split", modal.restore, focusLabel());
        await key("F6");
        inspect("C03 F6 after split", step.active, step.groups, step.selected);
      }
    }
    for (const step of fixture.moves) {
      await press(step.key);
      inspect(`C09 ${step.key}`, step.active, step.groups, step.selected);
    }
    const selectItem = async (firstKey: string, title: string) => {
      await press(firstKey);
      const menu = visible(".wb-context-menu");
      const count = menu.querySelectorAll('[role^="menuitem"]:not(:disabled)').length;
      for (let i = 1; i < count && focusLabel() !== title; ++i) await key("ArrowDown");
      visible('[role="menuitem"]:focus', menu);
      expect(`C03 tab menu ${title}`, title, focusLabel());
    };
    const selectPin = async () => {
      for (const step of fixture.tabMenu) {
        await press(step.key);
        visible('.wb-context-menu [role="menuitem"]:focus');
        expect(`C03 tab menu ${step.key}`, step.focus, focusLabel());
      }
      await selectItem("ArrowDown", fixture.pinned.action);
    };
    await selectPin();
    await key("Escape");
    expect("C03 tab menu Escape", false, !!document.querySelector(".wb-context-menu"));
    const last = fixture.moves.at(-1)!;
    inspect("C03 tab menu Escape", last.active, last.groups, last.selected);
    await selectPin();
    for (const step of fixture.pinned.steps) {
      const what = `C09 pinned ${step.key}`;
      await press(step.key);
      expect(`${what} menu closed`, false, !!document.querySelector(".wb-context-menu"));
      inspect(what, step.active, fixture.pinned.groups, step.selected, [fixture.pinned.tab]);
    }

    const { groupClose: close, pinned } = fixture;
    const { reopen } = close;
    const retained = visible(`[data-editor-id="${CSS.escape(pinned.tab)}"] input`);
    for (const action of close.actions) {
      const what = `C09 ${action}`;
      await selectItem("Shift+F10", action);
      await key("Enter");
      expect(`${what} menu closed`, false, !!document.querySelector(".wb-context-menu"));
      expect(`${what} pinned pane retained`, true, retained.checkVisibility());
      const closed = document.querySelector(`[data-editor-id="${CSS.escape(reopen.active)}"] input`);
      expect(`${what} closed pane hidden`, false, !!closed?.checkVisibility());
      inspect(what, close.active, close.groups, close.selected, [pinned.tab]);

      const recovery = `${what} / ${reopen.action}`;
      expect(recovery, true, store.invokeAction("local.editor.reopenClosed"));
      await painted();
      inspect(recovery, reopen.active, pinned.groups, reopen.selected, [pinned.tab]);
      expect(`${recovery} history consumed`, false, store.describeAction("local.editor.reopenClosed")?.status.enabled);
    }
  } finally {
    dispose();
  }
}
