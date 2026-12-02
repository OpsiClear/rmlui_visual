import {
  assert,
  assertAlmostEquals,
  assertEquals,
  assertFalse,
  assertMatch,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
// @deno-types="npm:solid-js@^1.9.10"
import {
  createMemo,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import {
  lintDesignTokenSource,
  STRICT_WORKBENCH_SHEETS,
} from "../../scripts/checkDesignTokens.ts";
import { listEditorGroups, shouldShowEditorTabBar } from "./editorGroups.ts";
import type { ContainerContribution, ViewContribution } from "./types.ts";
import { ViewLayout } from "./viewLayout.ts";
import { createWorkbenchStore, type WorkbenchStore } from "./workbenchStore.ts";

const chromePath = "./workbenchChrome.css";
const contrastPath = "./workbenchContrast.css";

function read(path: string): string {
  return Deno.readTextFileSync(new URL(path, import.meta.url));
}

function rules(css: string) {
  return [
    ...css.replace(/\/\*[\s\S]*?\*\//g, "").matchAll(/([^{}]+)\{([^{}]+)\}/g),
  ]
    .map(([, selector, declarations]) => ({
      selector: selector.trim().replace(/\s+/g, " "),
      declarations,
    }));
}

function withWorkbench(test: (store: WorkbenchStore) => void) {
  createRoot((dispose) => {
    try {
      test(createWorkbenchStore({}, { createSignal }));
    } finally {
      dispose();
    }
  });
}

const views: ViewContribution[] = [
  { id: "files", defaultArea: "PrimarySideBar" },
  { id: "inspector", defaultArea: "SecondarySideBar", openByDefault: false },
  { id: "console", defaultArea: "Panel" },
  { id: "tasks", defaultArea: "Panel" },
];
const containers: ContainerContribution[] = [
  { id: "output", defaultArea: "Panel", views: ["console", "tasks"] },
];
const action = "workbench.action.";

Deno.test("the shell skips the workbench panel and its grid space when empty or collapsed", () => {
  const app = read("../SolidApp.tsx");
  assertMatch(
    app,
    /const showPanel = \(\) =>\s*workbench\.containersInArea\("Panel"\)\.length > 0 &&\s*!workbench\.panelCollapsed\(\)/,
  );
  assertMatch(app, /panel=\{\s*<Show when=\{showPanel\(\)\}>/);
  assertMatch(app, /panelSize=\{showPanel\(\)\s*\?[^:]+:\s*"0px"\}/);
});

Deno.test("playback starts without titlebar content and reserves the row for configured workbench chrome", () => {
  const context = read("../context/ViewerContext.tsx");
  assertMatch(
    context,
    /if \(props\.messageSource === "file_playback"\) \{\s*workbenchStore\.setTitleBar\(\{\s*visible: true,\s*appIcon: "",\s*title: "",\s*commandCenter: false,\s*layoutControls: false,\s*menus: \[\],/,
  );
  const topPanel = read("../solid-control-panel/TopPanel.tsx");
  assertMatch(
    topPanel,
    /return tb\.visible &&\s*\(tb\.commandCenter \|\| tb\.layoutControls \|\| tb\.menus\.length > 0 \|\|\s*tb\.appIcon\.length > 0 \|\| tb\.title\.length > 0\)/,
  );
  assertMatch(
    topPanel,
    /when=\{\(showViserChrome\(\) &&\s*\(content\(\) != null \|\| topPanelVisible\(\) \|\| showShareButton\(\)\)\) \|\|\s*hasWorkbenchTitleBar\(\)\}/,
  );
});

Deno.test("workbench chrome and high contrast sheets enforce strict design tokens", () => {
  for (const path of [chromePath, contrastPath]) {
    const filename = "src/workbench/" + path.slice(2);
    assert(STRICT_WORKBENCH_SHEETS.includes(filename));
    const css = read(path);
    assertEquals(
      lintDesignTokenSource(css, filename, { checkLengths: true }),
      [],
    );
    assertFalse(/\.light(?![\w-])/.test(css));
  }
  const contrast = read(contrastPath);
  assertMatch(
    contrast,
    /\.workbench-quick-pick-match\s*\{[^}]*text-decoration:\s*underline/,
  );
  assertMatch(contrast, /:root\.hc-light\b/);
  assertMatch(
    contrast,
    /\.workbench-quick-pick[^{}]*\{[^}]*box-shadow:\s*none;[^}]*filter:\s*none/,
  );
});

Deno.test("notification chrome uses Material Symbols and a uniform tokenized border", () => {
  const notifications = read("../solid-components/NotificationContainer.tsx");
  assertMatch(notifications, /class="workbench-toast-stack"/);
  assertMatch(notifications, /class="workbench-toast"/);
  assertMatch(notifications, /<WorkbenchIcon\b[^>]+size="toast"/);
  assertMatch(notifications, /<WorkbenchIcon name="close"/);
  assertFalse(/border-(?:left|inline-start)/.test(notifications));
  const toasts = rules(read(chromePath)).filter(({ selector }) =>
    selector.includes(".workbench-toast")
  );
  assertMatch(
    toasts.find(({ selector }) => selector === ".workbench-toast")!
      .declarations,
    /border:\s*var\(--border-width\) solid var\(--vscode-notificationToast-border\)/,
  );
  assert(
    toasts.every(({ declarations }) =>
      !/border-(?:left|inline-start)\s*:/.test(declarations)
    ),
  );
});

Deno.test("activity indicators stay in the chrome and hide only for unfocused HC Light selection", () => {
  const indicators = (path: string) =>
    rules(read(path)).filter(({ selector }) =>
      selector.includes(".workbench-activity-indicator")
    );
  const hidden = ({ declarations }: { declarations: string }) =>
    /display:\s*none\b/.test(declarations);
  const chrome = indicators(chromePath);
  assert(chrome.length > 0);
  assertFalse(chrome.some(hidden));
  assertMatch(
    chrome.find(({ selector }) => selector === ".workbench-activity-indicator")!
      .declarations,
    /opacity:\s*0/,
  );
  assert(
    chrome.some(({ selector, declarations }) =>
      selector.includes(".active") &&
      /opacity:\s*1/.test(declarations) &&
      declarations.includes("var(--vscode-activityBar-activeBorder)")
    ),
  );
  assertEquals(
    indicators(contrastPath).filter(hidden).map(({ selector }) => selector),
    [
      ":root.hc-light .workbench-activity-item.active:not(:focus-visible) .workbench-activity-indicator",
    ],
  );
});

Deno.test("workbench actions reactively toggle sidebar and panel visibility and update checked state", () => {
  withWorkbench((store) => {
    store.configureLayout(views, containers);
    assert(store.revealContainer("SecondarySideBar", "inspector"));
    assertFalse(store.revealContainer("Panel", "inspector"));
    const selections = createMemo(() => [
      store.selectedContainer("PrimarySideBar"),
      store.selectedContainer("SecondarySideBar"),
      store.selectedContainer("Panel"),
    ]);
    assertEquals(selections(), ["files", "inspector", "output"]);
    const viewMenu = createMemo(() => store.actionsAt("menubar.view"));
    for (
      const [index, suffix] of [
        "toggleSidebarVisibility",
        "toggleAuxiliaryBar",
        "togglePanel",
      ].entries()
    ) {
      const id = action + suffix;
      const checked = () =>
        viewMenu().find((item) => item.definition.id === id)?.status.checked;
      const previous = selections()[index];
      assertEquals(checked(), true);
      assert(store.invokeAction(id));
      assertEquals(selections()[index], "");
      assertEquals(checked(), false);
      assert(store.invokeAction(id));
      assertEquals(selections()[index], previous);
    }
  });
});

Deno.test("workbench layout tracks panel placement, sizing and activity bar positions", () => {
  withWorkbench((store) => {
    const panel = createMemo(() => store.panelPosition());
    const activity = createMemo(() => store.activityBarPosition());
    const extent = createMemo(() => store.panelExtent());
    for (const position of ["Left", "Right", "Bottom"] as const) {
      assert(store.invokeAction(action + "positionPanel" + position));
      assertEquals(panel(), position);
    }
    for (const position of ["Top", "Hidden", "Side"] as const) {
      store.setActivityBarPosition(position);
      assertEquals(activity(), position);
    }
    store.invokeAction(action + "toggleActivityBarVisibility");
    assertEquals(activity(), "Hidden");
    store.invokeAction(action + "toggleActivityBarVisibility");
    assertEquals(activity(), "Side");

    store.resizePanel(234, 600);
    store.setPanelMaximized(true);
    assertEquals(extent(), { fraction: 0.39, maximized: true });
    store.setPanelMaximized(false);
    assertEquals(extent(), { fraction: 0.39, maximized: false });
  });
});

Deno.test("command palette filters commands, skips disabled matches and executes the selected split", () => {
  withWorkbench((store) => {
    store.addAction({
      id: "test.split",
      title: "Split Editor Left",
      category: "View",
      placements: [],
      enablement: "maySplitLeft",
    }, () => {
      throw new Error("Disabled action ran");
    });
    const palette = createMemo(() => store.quickPick());
    assert(store.invokeAction(action + "showCommands"));
    store.setQuickPickQuery("Split Editor");
    const results = palette()!.results;
    assertEquals(results.map(({ item }) => item.id), [
      action + "splitEditorRight",
      action + "splitEditorDown",
      "test.split",
    ]);
    assertEquals(results[0].titleMatches, [{ start: 0, end: 5 }, {
      start: 6,
      end: 12,
    }]);
    assertFalse(store.acceptQuickPick(results[2].index));
    assertEquals(palette()!.selectedIndex, results[0].index);
    store.navigateQuickPick(-1);
    assertEquals(palette()!.selectedIndex, results[1].index);
    store.navigateQuickPick(1);
    assert(store.acceptQuickPick());
    assertEquals(palette(), null);
    const split = store.editorGroups();
    assert(split.kind === "split");
    assertEquals(split.orientation, "horizontal");
    assertEquals(store.activeEditorGroupId(), split.second.id);
  });
});

Deno.test("the editor keeps viewer3d through tab selection, splitting, breadcrumbs and closing", () => {
  withWorkbench((store) => {
    const groups = createMemo(() => listEditorGroups(store.editorGroups()));
    const original = groups()[0];
    assertFalse(shouldShowEditorTabBar(original));
    store.openEditorTab({ id: "console", title: "Console", kind: "log" });
    assert(shouldShowEditorTabBar(groups()[0]));
    assertEquals(groups()[0].activeTabId, "console");
    store.splitEditorGroup("vertical", original.id, "console");
    const destination = groups()[1].id;
    const crumbs = [{ id: "output", label: "Output" }, {
      id: "console",
      label: "Console",
    }];
    store.setGroupBreadcrumbs(destination, crumbs);
    assertEquals(groups()[1].breadcrumbs, crumbs);
    assertEquals(groups()[0].activeTabId, "viewer3d");
    const split = store.editorGroups();
    assert(split.kind === "split");
    store.resizeEditorSplit(split.id, 0.7);
    const resized = store.editorGroups();
    assert(resized.kind === "split");
    assertEquals(resized.ratio, 0.7);
    store.closeEditorTab(original.id, "viewer3d");
    assertEquals(groups()[0].tabs.map(({ id }) => id), ["viewer3d"]);
    store.closeEditorTab(destination, "console");
    assertEquals(groups().length, 1);
    assertEquals(groups()[0].activeTabId, "viewer3d");
    assertEquals(store.activeEditorGroupId(), original.id);
  });
});

Deno.test("ViewLayout v4 round-trips workbench presentation and view selection", () => {
  withWorkbench((store) => {
    store.configureLayout(views, containers);
    store.setActivityBarPosition("Top");
    store.setSideBarPosition("Right");
    store.setPanelPosition("Left");
    store.setPanelAlignment("EditorWidth");
    store.resizePanel(2, 5);
    store.setPanelMaximized(true);
    store.revealView("tasks");
    store.setViewCollapsed("console", true);
    store.setAreaCollapsed("PrimarySideBar", true);
    const serialized = store.serializeLayout();
    assertMatch(serialized, /^rmlui-visual-layout\/4\s/);
    const other = new ViewLayout(views, containers);
    assert(other.restore(serialized));
    assertEquals(other.serialize(), serialized);
    assertEquals(other.preferredView("output"), "tasks");
    assert(other.viewCollapsed("console"));
    const chrome = createMemo(
      () => [
        store.activityBarPosition(),
        store.panelPosition(),
        store.sideBarPosition(),
      ],
    );
    store.invokeAction(action + "resetLayout");
    assertEquals(chrome(), ["Side", "Bottom", "Left"]);
    assert(store.restoreLayout(serialized));
    assertEquals(chrome(), ["Top", "Left", "Right"]);
    assertEquals(store.panelAlignment(), "EditorWidth");
    assertAlmostEquals(store.panelExtent().fraction, 0.4, 1e-8);
    assert(store.panelExtent().maximized);
    assert(store.primarySideBarCollapsed());
    assertFalse(store.restoreLayout("rmlui-visual-layout/4 invalid"));
    assertEquals(store.serializeLayout(), serialized);
  });
});
