/// <reference path="../src/vite-env.d.ts" />
import "../src/component-styles.css";
import { createSignal, Show } from "solid-js";
import { render } from "solid-js/web";
import fixture from "../../tests/parity/workbench_ui.json" with { type: "json" };
import { DESIGN_METRIC_TOKENS } from "../src/theme/generated/designTokens.generated.ts";
import {
  type BuiltinColorThemeData,
  VSCODE_BUILTIN_THEMES,
} from "../src/theme/generated/vscodeBuiltinThemes.generated.ts";
import { ThemeProvider } from "../src/theme/ThemeProvider.tsx";
import { mergeWithDefaults } from "../src/theme/VSCodeTheme.ts";
import { installWorkbenchText } from "../src/workbench/typography/dom.ts";
import { ContextMenu } from "../src/workbench/views/ContextMenu.tsx";
import { DialogModal } from "../src/workbench/views/DialogModal.tsx";
import { JobsView } from "../src/workbench/views/JobsView.tsx";
import { TableView } from "../src/workbench/views/TableView.tsx";
import "../src/App.css";
import "../src/index.css";
import { check_appearance } from "./workbenchAppearanceContract.tsx";
import { check_chrome } from "./workbench_chrome.tsx";
import { check_navigation } from "./workbench_navigation.tsx";
import { check_semantics } from "./workbench_semantics.tsx";
import { check_states } from "./workbench_states.tsx";
import { check_visual } from "./workbench_visual.tsx";
import { checkFormGeometry } from "./workbenchFormGeometry.tsx";
import { checkLayoutGeometry } from "./workbenchLayoutGeometry.tsx";
import { checkNodeGraph } from "./workbenchNodeGraph.ts";

const { menu } = fixture;
const metrics: Record<string, string> = fixture.metrics;
const backgrounds: Record<string, string> = fixture.backgrounds;

function expect(label: string, expected: unknown, actual: unknown) {
  const want = JSON.stringify(expected);
  const got = JSON.stringify(actual);
  if (want !== got) throw new Error(`${label}: expected ${want}, actual ${got}`);
}

function fields(label: string, object: object, ...keys: string[]) {
  expect(label, keys.sort(), Object.keys(object).sort());
}

function validateFixture() {
  fields("fixture", fixture, "themes", "metrics", "backgrounds", "menu");
  fields(
    "metrics",
    metrics,
    "tableRow",
    "tableFilter",
    "menuItem",
    "dialogInput",
    "jobProgress",
  );
  fields(
    "backgrounds",
    backgrounds,
    "tableFilter",
    "menu",
    "dialogInput",
    "jobFill",
  );
  fields("menu", menu, "items", "initialFocus", "steps", "accept");
  expect("menu has steps", true, menu.steps.length > 0);
  const ids = new Set(menu.items.map((item) => item.id));
  expect("unique menu item IDs", menu.items.length, ids.size);
  for (const item of menu.items) {
    fields(`menu item ${item.id}`, item, "id", "label", "enabled");
  }
  const keys = ["ArrowUp", "ArrowDown", "Home", "End"];
  for (const step of menu.steps) {
    fields(`menu step ${step.key}`, step, "key", "focus");
    if (!keys.includes(step.key)) {
      throw new Error(`menu key: expected one of ${keys}, actual ${step.key}`);
    }
  }
}

function unexpected(event: unknown): never {
  throw new Error(`view event: expected none, actual ${JSON.stringify(event)}`);
}

function press(key: string) {
  const event = new KeyboardEvent("keydown", {
    key,
    bubbles: true,
    cancelable: true,
  });
  document.activeElement!.dispatchEvent(event);
  expect(`menu ${key} handled`, true, event.defaultPrevented);
}

async function checkTheme(theme: BuiltinColorThemeData) {
  const colors = mergeWithDefaults(theme.colors, theme.type);
  // Use CSSOM to serialize the independently resolved RGBA just like Chromium.
  const color = document.createElement("span").style;
  const tokens = getComputedStyle(document.documentElement);
  function check<T extends HTMLElement = HTMLElement>(
    name: keyof typeof fixture.metrics | keyof typeof fixture.backgrounds,
    selector: string,
    count = 1,
  ) {
    const nodes = document.querySelectorAll<T>(selector);
    expect(`${name} count`, count, nodes.length);
    for (const [index, element] of nodes.entries()) {
      const label = name === "menuItem"
        ? `${name} ${menu.items[index].id}`
        : name;
      const rect = element.getBoundingClientRect();
      if (Object.hasOwn(metrics, name)) {
        const token = metrics[name];
        if (!Object.hasOwn(DESIGN_METRIC_TOKENS, token)) {
          throw new Error(`${label}: expected generated metric, actual ${token}`);
        }
        const expected = DESIGN_METRIC_TOKENS[token];
        const applied = tokens.getPropertyValue(token).trim();
        expect(`${label} ${token}`, expected, applied);
        expect(`${label} height (${token})`, expected, `${rect.height}px`);
      }
      if (rect.width <= 0 || rect.height <= 0) {
        throw new Error(
          `${label}: expected positive bounds, actual ${rect.width}×${rect.height}`,
        );
      }
      expect(
        `${label} visible`,
        true,
        element.checkVisibility({ visibilityProperty: true }),
      );
      if (Object.hasOwn(backgrounds, name)) {
        const role = backgrounds[name];
        const resolved = colors[role];
        if (!Object.hasOwn(colors, role) || !resolved) {
          throw new Error(`${label}: expected resolved color role, actual ${role}`);
        }
        color.backgroundColor = resolved;
        expect(
          `${label} background (${role})`,
          color.backgroundColor,
          getComputedStyle(element).backgroundColor,
        );
      }
    }
    return nodes;
  }

  const [layer, setLayer] = createSignal<"menu" | "dialog">();
  const actions: string[] = [];
  let closes = 0;
  const dispose = render(() => (
    <ThemeProvider
      initialVSCodeTheme={JSON.stringify(theme)}
      persistAppearance={false}
    >
      <section style={{ height: "50%" }}>
        <TableView
          snapshot={{
            viewId: "records",
            revision: 1,
            totalRows: 1,
            totalUnfiltered: 1,
            columns: [{
              id: "name",
              label: "Name",
              widthDp: 120,
              numeric: false,
              sortable: true,
            }],
            rows: [{
              id: "a",
              cells: [{ text: "Record" }],
              selected: false,
              badge: "",
            }],
            query: {
              offset: 0,
              limit: 1,
              ascending: true,
              sortColumn: "",
              filterText: "",
            },
            primaryId: "",
            anchorId: "",
            selectedIds: [],
          }}
          interactTable={unexpected}
        />
      </section>
      <JobsView
        snapshot={{
          viewId: "jobs",
          revision: 1,
          entries: [{
            id: "build",
            label: "Build",
            phase: "Running",
            fraction: 0.5,
            running: true,
            finished: false,
            cancelled: false,
            cancellable: true,
            error: "",
          }],
        }}
        sendJobCommand={unexpected}
      />
      <Show when={layer() === "menu"}>
        <ContextMenu
          x={0}
          y={0}
          items={menu.items}
          invokeAction={(id) => actions.push(id)}
          close={() => {
            closes++;
            setLayer(undefined);
          }}
        />
      </Show>
      <Show when={layer() === "dialog"}>
        <DialogModal
          dialog={{
            id: "name",
            revision: 1,
            open: true,
            kind: "prompt",
            title: "Rename",
            message: "Enter a name",
            promptValue: "Record",
            placeholder: "Name",
            filters: "",
            defaultPath: "",
            fileMode: "openFile",
            actions: [],
          }}
          respondDialog={unexpected}
        />
      </Show>
    </ThemeProvider>
  ), document.getElementById("root")!);
  try {
    check("tableRow", '[role="grid"] [role="row"][aria-selected]');
    check("tableFilter", "input.wb-table-filter");
    check("jobProgress", '[role="progressbar"]');
    check("jobFill", '[role="progressbar"] > div');

    // Both portals acquire focus in a microtask; never mount a modal over the menu.
    setLayer("menu");
    await Promise.resolve();
    const { painted, unsupported } = await textReady();
    if (!painted || unsupported) {
      throw new Error(`${theme.label}: ${painted} painted text runs, ${unsupported} unsupported`);
    }
    check("menu", '[role="menu"]');
    const buttons = check<HTMLButtonElement>(
      "menuItem",
      '[role="menu"] button[role="menuitem"]',
      menu.items.length,
    );
    for (const [i, item] of menu.items.entries()) {
      expect(`menu ${item.id} label`, item.label, buttons[i].textContent);
      expect(`menu ${item.id} enabled`, item.enabled, !buttons[i].disabled);
    }
    const focus = (key: string, expected: string) => {
      const active = document.activeElement;
      const i = menu.items.findIndex((_, index) => buttons[index] === active);
      expect(`menu ${key} focus`, expected, menu.items[i]?.id ?? active?.tagName);
    };
    focus("initial", menu.initialFocus);
    for (const step of menu.steps) {
      press(step.key);
      focus(step.key, step.focus);
    }
    expect("menu before Enter", [], actions);
    press("Enter");
    expect("menu Enter action", [menu.accept], actions);
    expect("menu Enter closes", 1, closes);
    const remaining = document.querySelectorAll('[role="menu"]');
    expect("menu after Enter", 0, remaining.length);

    setLayer("dialog");
    await Promise.resolve();
    check("dialogInput", '[role="dialog"] input');
  } finally {
    dispose();
  }
}

let scope = "workbench_ui.json";
async function run() {
  if (location.hash === "#node-graph") {
    scope = "web node graph";
    await checkNodeGraph();
    await textReady();
    return;
  }
  const themes = Object.values(VSCODE_BUILTIN_THEMES);
  expect("themes", fixture.themes, themes.map((theme) => theme.builtin));
  scope = fixture.themes.join(", ");
  validateFixture();
  for (const theme of themes) {
    scope = theme.builtin;
    await checkTheme(theme);
  }
  const failures: string[] = [];
  for (const [name, check] of Object.entries({
    appearance: check_appearance,
    chrome: check_chrome,
    navigation: check_navigation,
    semantics: check_semantics,
    states: check_states,
    screenshot: check_visual,
    layout: checkLayoutGeometry,
    forms: checkFormGeometry,
    graph: checkNodeGraph,
  })) {
    scope = `web ${name}`;
    try {
      await check();
    } catch (error) {
      failures.push(`${scope}: ${error}`);
    }
  }
  scope = "workbench";
  await textReady();
  if (failures.length) throw new Error(failures.join("\n"));
}

const result = document.documentElement.dataset;
function fail(error: unknown) {
  result.uiResult ??= encodeURIComponent(`${scope}: ${error instanceof Error ? error.stack ?? error : error}`);
}
globalThis.addEventListener("error", (event) => fail(event.error ?? event.message));
globalThis.addEventListener("unhandledrejection", (event) => fail(event.reason));
const detachText = installWorkbenchText(document);
const textReady = document.defaultView!.workbenchTextReady!;
run().then(() => {
  result.uiResult ??= "ok";
}, fail).finally(detachText);
