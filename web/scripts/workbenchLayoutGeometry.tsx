import { Show } from "solid-js";
import { render } from "solid-js/web";
import { ThemeProvider, useTheme } from "../src/theme/ThemeProvider.tsx";
import "../src/visual/application.css";
import { mountCollection } from "../src/visual/collection.tsx";
import { EditorToolbar } from "../src/workbench/components/EditorToolbar.tsx";
import { WorkbenchActivityBar } from "../src/workbench/components/WorkbenchActivityBar.tsx";
import { WorkbenchEditorArea } from "../src/workbench/components/WorkbenchEditorArea.tsx";
import { WorkbenchPanelArea } from "../src/workbench/components/WorkbenchPanelArea.tsx";
import { WorkbenchQuickPick } from "../src/workbench/components/WorkbenchQuickPick.tsx";
import { WorkbenchViewContainer } from "../src/workbench/components/WorkbenchViewContainer.tsx";
import AppShell from "../src/workbench/layout/AppShell.tsx";
import { COMPACT_ACTIVITY_BAR_WIDTH_PX } from "../src/workbench/layout/responsiveLayout.ts";
import { useLayoutCommands } from "../src/workbench/layout/layoutCommands.ts";
import { useShellLayoutState } from "../src/workbench/layout/useShellLayoutState.ts";
import { ViewLayout } from "../src/workbench/viewLayout.ts";
import { JobsView } from "../src/workbench/views/JobsView.tsx";
import { useWorkbenchAppearance } from "../src/workbench/workbenchAppearance.ts";
import {
  createWorkbenchStore,
  WorkbenchStore,
} from "../src/workbench/workbenchStore.ts";
import { click, key, mouse, painted, viewport } from "./workbenchBrowser.ts";
import { contrastRatio } from "./workbench_states.tsx";
import reference from "../../tests/parity/workbench_states.json" with { type: "json" };
import { VSCODE_BUILTIN_THEMES } from "../src/theme/generated/vscodeBuiltinThemes.generated.ts";
import { ThemeContextValue } from "../src/theme/types.ts";

function near(label: string, actual: number, expected: number) {
  if (!(Math.abs(actual - expected) <= 1)) {
    throw new Error(`Web ${label}: expected ${expected}px ±1, got ${actual}px`);
  }
}

function bounds(selector: string) {
  const element = document.querySelector<HTMLElement>(selector);
  if (
    !element?.checkVisibility({
      visibilityProperty: true,
      opacityProperty: true,
    })
  ) {
    throw new Error(`Web layout: missing visible ${selector}`);
  }
  const rect = element.getBoundingClientRect();
  if (!(rect.height > 0 && rect.width > 0)) {
    throw new Error(`Web layout: empty ${selector}`);
  }
  return rect;
}

async function checkEditorTabEdges(store: WorkbenchStore) {
  const group = store.activeEditorGroupId();
  store.preferences.reset("zoom");
  store.setPrimaryViewportEnabled(false);
  store.closeEditorTab(group, "review", "unregister");
  const titles = ["Editors", "Design", "Interactions", "Type check"];
  for (const title of titles) {
    store.openEditorTab({ id: title, title, kind: "custom" });
  }
  await viewport(385, 640);

  const tab = (title: string) =>
    document.querySelector<HTMLElement>(`[data-tab-id="${title}"]`)!;
  const close = (item: HTMLElement) =>
    item.querySelector<HTMLElement>(".workbench-editor-tab-close")!;
  function exposed(item: HTMLElement) {
    const row = item.parentElement!.getBoundingClientRect();
    const rect = item.getBoundingClientRect();
    const button = close(item);
    const box = button.getBoundingClientRect();
    if (
      rect.left < row.left - 1 || rect.right > row.right + 1 ||
      !button.contains(
        document.elementFromPoint(
          box.left + box.width / 2,
          box.top + box.height / 2,
        ),
      )
    ) {
      throw new Error(
        `Web editor tabs: ${item.dataset.tabId} or its close is not fully available`,
      );
    }
  }
  function guarded(item: HTMLElement) {
    const row = item.parentElement!.getBoundingClientRect();
    const button = close(item);
    const box = button.getBoundingClientRect();
    const left = Math.max(row.left, box.left),
      right = Math.min(row.right, box.right);
    if (
      right <= left || button.checkVisibility({ visibilityProperty: true }) ||
      item.contains(
        document.elementFromPoint((left + right) / 2, box.top + box.height / 2),
      )
    ) {
      throw new Error(
        `Web editor tabs: exposed a clipped close for ${item.dataset.tabId}`,
      );
    }
  }
  const first = tab("Editors");
  exposed(tab("Type check"));
  guarded(first);
  const mixed = "Detailed interaction report";
  store.openEditorTab({ id: mixed, title: mixed, kind: "custom" });
  await painted();
  const row = first.parentElement!;
  for (
    const [item, side] of [[first, "left"], [tab(mixed), "right"]] as const
  ) {
    const box = close(item).getBoundingClientRect();
    row.scrollLeft += box.left + box.width / 2 -
      row.getBoundingClientRect()[side];
    await painted();
    guarded(item);
  }
  tab(mixed).querySelector<HTMLElement>('[role="tab"]')!.focus();
  await key("Home", { ctrl: true });
  await key("ArrowRight", { ctrl: true });
  if (
    document.activeElement?.ariaLabel !== "Design" ||
    store.activeEditorGroup().activeTabId !== mixed
  ) {
    throw new Error(
      "Web editor tabs: focus-only navigation changed the selection",
    );
  }
  await viewport(197, 640);
  exposed(tab("Design"));
  await key("End");
  await painted();
  exposed(tab(mixed));

  store.preferences.set("zoom", 1.3);
  store.preferences.set("pinnedRow", true);
  for (const title of titles) {
    store.updateEditorTab(group, {
      id: title,
      title,
      kind: "custom",
      pinned: true,
    });
  }
  store.activateEditorTab(group, "Type check");
  for (const sizing of ["normal", "shrink", "compact"] as const) {
    store.preferences.set("pinnedSizing", sizing);
    await painted();
    exposed(tab("Type check"));
    exposed(tab(mixed));
  }
  await viewport(72, 640);
  if (close(tab("Type check")).checkVisibility({ visibilityProperty: true })) {
    throw new Error("Web editor tabs: close crowded out a narrow pinned label");
  }
  bounds('[data-tab-id="Type check"] [role="tab"] .workbench-icon');
}

async function checkEditorDocks(store: WorkbenchStore) {
  store.setEditorToolbar(true);
  store.setActivityBarPosition("Hidden");
  store.setPanelPosition("Bottom");
  store.resizeSideBar("PrimarySideBar", 19, 100);
  store.resizeSideBar("SecondarySideBar", 22, 100);
  store.setAreaCollapsed("PrimarySideBar", false);
  store.setAreaCollapsed("SecondarySideBar", false);
  // The same saved fractions must leave both editor edges on physical pixels.
  for (
    const [width, dpr, zoom, left, right] of [
      [1264, 1, 1, 241, 985],
      [1280, 1, 1, 244, 998],
      [1600, 1.25, 1.3, 381, 1559],
    ]
  ) {
    store.preferences.set("zoom", zoom);
    await viewport(width, 832, dpr);
    const editor = bounds(".app-canvas-area");
    if (
      Math.abs(editor.left * dpr - left) > 0.05 ||
      Math.abs(editor.right * dpr - right) > 0.05
    ) {
      throw new Error(
        `Web editor edge mismatch at ${width}px, ${dpr}× DPR: ${editor.left}..${editor.right}`,
      );
    }
  }

  await mouse(0, 0);
  const header = document.querySelector<HTMLElement>(
    ".workbench-panel-header",
  )!;
  const menu = bounds(
    '.workbench-panel-header button[aria-label="View actions"]',
  );
  header.querySelector<HTMLButtonElement>('[role="tab"][aria-selected="true"]')!
    .focus();
  for (const label of ["Maximize Panel", "Close Panel"]) {
    await key("Tab");
    const selector = `.workbench-panel-header button[aria-label="${label}"]`;
    bounds(selector);
    if (!document.activeElement?.matches(selector)) {
      throw new Error(`Web keyboard could not reach ${label}`);
    }
  }
  if (
    bounds('.workbench-panel-header button[aria-label="View actions"]').left !==
      menu.left
  ) {
    throw new Error("Web panel menu moved when actions were revealed");
  }
  await key("Enter");
  if (!store.panelCollapsed()) {
    throw new Error("Web Close Panel did not close from the keyboard");
  }
}

async function checkTreeGeometry() {
  const host = document.getElementById("root")!;
  const tree = mountCollection(host, {
    autoTree: true,
    snapshot: {
      id: "files",
      label: "Files",
      state: "Ready",
      tree: true,
      rows: [
        { id: "folder", title: "Folder", depth: 0, color: "currentColor" },
        { id: "file", title: "File", depth: 1, parent: "folder" },
      ],
    },
  });
  try {
    const style = getComputedStyle(host);
    const target = parseFloat(style.getPropertyValue("--size-pointer-target"));
    const row = bounds('[role="treeitem"]');
    const disclosure = bounds(".workbench-collection-disclosure");
    const icon = bounds(".workbench-collection-icon");
    const label = bounds(".workbench-collection-label");
    const start = row.left +
      parseFloat(style.getPropertyValue("--border-width"));
    near("tree disclosure start", disclosure.left, start);
    if (!(disclosure.width >= target && disclosure.height >= target)) {
      throw new Error("Web tree: undersized disclosure");
    }
    near("tree icon start", icon.left, disclosure.right);
    near(
      "tree label start",
      label.left,
      icon.right + parseFloat(style.getPropertyValue("--space-icon")),
    );
    near(
      "nested tree indent",
      bounds('[aria-level="2"] .workbench-collection-disclosure').left - start,
      parseFloat(style.getPropertyValue("--space-indent")),
    );
    await click(start + 1, row.top + row.height / 2);
    if (
      !host.querySelector('[role="treeitem"][aria-expanded="false"]') ||
      host.querySelector('[aria-level="2"]')
    ) {
      throw new Error(
        "Web tree: clicking the leading edge did not collapse the folder",
      );
    }
  } finally {
    tree.dispose();
  }
}

async function checkCollectionLayouts() {
  const host = document.createElement("div");
  host.style.width = "224px";
  document.getElementById("root")!.append(host);
  const item = {
    id: "issue",
    title: "Issue",
    detail: "High confidence",
    depth: 0,
  };
  const snapshot = {
    id: "issues",
    label: "Issues",
    state: "Ready" as const,
    tree: true,
    rows: [item],
  };
  const tree = mountCollection(host, { snapshot });
  try {
    const row = host.querySelector<HTMLElement>('[role="treeitem"]')!;
    const title = row.querySelector<HTMLElement>(
      ".workbench-collection-title",
    )!;
    const detail = row.querySelector<HTMLElement>(
      ".workbench-collection-detail",
    )!;
    const style = getComputedStyle(host);
    const line = parseFloat(style.getPropertyValue("--line-body"));
    const inline = row.getBoundingClientRect();
    if (
      detail.getBoundingClientRect().left <= title.getBoundingClientRect().right
    ) {
      throw new Error("Web collection: default detail is not beside the title");
    }
    row.focus();
    const long = {
      ...item,
      title: "Missing source definition for this reference",
      detail: "SourceId".repeat(10),
    };
    tree.update({ ...snapshot, rows: [{ ...long, layout: "Stacked" }] });
    await painted();
    const top = title.getBoundingClientRect(),
      bottom = detail.getBoundingClientRect();
    near("stacked title line", top.height, line);
    near("stacked detail start", bottom.left, top.left);
    near("stacked detail line", bottom.top, top.bottom);
    near(
      "stacked row height",
      row.getBoundingClientRect().height,
      line * 2 +
        2 * parseFloat(style.getPropertyValue("--space-1")) +
        3 * parseFloat(style.getPropertyValue("--border-width")),
    );
    for (const field of [title, detail]) {
      if (
        field.scrollWidth <= field.clientWidth ||
        getComputedStyle(field).textOverflow !== "ellipsis"
      ) {
        throw new Error("Web collection: long stacked text did not truncate");
      }
    }
    tree.update({ ...snapshot, rows: [{ ...long, layout: "Wrapped" }] });
    await painted();
    for (const field of [title, detail]) {
      if (
        field.clientHeight < line * 2 ||
        field.scrollWidth > field.clientWidth ||
        field.getBoundingClientRect().bottom >
          row.getBoundingClientRect().bottom ||
        getComputedStyle(field).userSelect !== "text"
      ) {
        throw new Error(
          "Web collection: wrapped text is clipped or not selectable",
        );
      }
    }
    tree.update({ ...snapshot, rows: [{ ...item, layout: "Inline" }] });
    await painted();
    near(
      "restored inline row height",
      row.getBoundingClientRect().height,
      inline.height,
    );
    if (
      document.activeElement !== row ||
      detail.getBoundingClientRect().left <= title.getBoundingClientRect().right
    ) {
      throw new Error(
        "Web collection: changing layout lost focus or inline detail",
      );
    }
    host.style.width = "128px";
    for (const layout of ["Inline", "Stacked", "Wrapped"] as const) {
      tree.update({
        ...snapshot,
        rows: [{
          ...long,
          depth: 3,
          color: "currentColor",
          layout,
          badge: "1234567890".repeat(3),
        }],
      });
      await painted();
      const badge = row.querySelector<HTMLElement>(
        ".workbench-collection-badge",
      )!;
      const label = title.getBoundingClientRect(),
        pill = badge.getBoundingClientRect();
      if (
        label.width < line || label.right > pill.left ||
        pill.right > row.getBoundingClientRect().right ||
        badge.scrollWidth <= badge.clientWidth ||
        getComputedStyle(badge).textOverflow !== "ellipsis"
      ) {
        throw new Error(
          `Web collection: a nested ${layout} badge crowded out the title or escaped the row`,
        );
      }
    }
  } finally {
    tree.dispose();
    host.remove();
  }
}

async function checkStackGeometry() {
  const store = createWorkbenchStore();
  const views = ["upper", "folded", "lower"];
  const layout = new ViewLayout(
    views.map((id) => ({ id, defaultArea: "PrimarySideBar" as const })),
    [
      { id: "tools", defaultArea: "PrimarySideBar", views, stacked: true },
    ],
  );
  layout.setStackFractions({ upper: 0.1, folded: 0.5, lower: 0.4 });
  layout.setViewCollapsed("folded", true);
  store.replaceLayout(layout);
  let host!: HTMLDivElement;
  const dispose = render(() => (
    <div class="rvis-workbench-host" ref={host}>
      <WorkbenchViewContainer store={store} containerId="tools" />
    </div>
  ), document.getElementById("root")!);
  try {
    const header = (id: string) =>
      bounds(`.workbench-section-header[data-dock-view="${id}"]`);
    const first = header("upper");
    const row = Math.max(
      first.height,
      parseFloat(
        getComputedStyle(host).getPropertyValue("--size-pointer-target"),
      ),
    );
    const headers = views.length * first.height;
    const extra = host.getBoundingClientRect().height - headers - 2 * row;
    const split = header("folded").top;
    near("stack expanded weight share", split - first.bottom, row + extra / 5);
    const sash = bounds(".workbench-stack-sash");
    if (sash.top !== split) {
      throw new Error(
        "Web stack: the sash consumed space above the next header",
      );
    }
    const x = sash.left + sash.width / 2;
    await mouse(x, split, "mousePressed");
    await mouse(x, split + row);
    await mouse(x, split + row, "mouseReleased");
    near("stack drag across folded pane", header("folded").top, split + row);

    host.style.height = `${headers + row}px`;
    near("cramped upper body", header("folded").top - first.bottom, row / 2);
    near(
      "cramped lower body",
      host.getBoundingClientRect().bottom - header("lower").bottom,
      row / 2,
    );
  } finally {
    dispose();
  }
}

async function checkLabeledRail(store: WorkbenchStore) {
  const changes = '.workbench-activity-item[data-container-id="changes"]';
  const project = document.querySelector<HTMLButtonElement>(
    '.workbench-activity-item[data-container-id="project"]',
  )!;
  function checkGeometry() {
    const rail = bounds(".workbench-activity-bar");
    near("W09 labeled rail track", bounds(".app-activity-bar-area").width, rail.width);
    const item = bounds(changes);
    const icon = bounds(`${changes} .workbench-icon`);
    const label = bounds(`${changes} .workbench-activity-label`);
    const badge = bounds(`${changes} .workbench-activity-badge`);
    near("W09 centered icon", icon.left + icon.width / 2, item.left + item.width / 2);
    near("W09 centered label", label.left + label.width / 2, item.left + item.width / 2);
    if (label.top <= icon.bottom || label.bottom > item.bottom || badge.bottom >= label.top ||
      badge.left < icon.right || badge.right > item.right || badge.top < item.top) {
      throw new Error("Web W09: the labeled rail crowded its icon, badge or caption");
    }
    return rail;
  }
  const initial = store.snapshotLayoutState();
  try {
    near("W09 labeled rail width", checkGeometry().width, 80);
    const text = document.querySelector<HTMLElement>(`${changes} .workbench-activity-label`)!;
    if (text.scrollWidth > text.clientWidth || text.textContent !== "Changes") {
      throw new Error("Web W09: clipped a short destination name");
    }
    store.setSideBarPosition("Right");
    store.preferences.set("zoom", 1.5);
    await viewport(520, 176, 2);
    project.focus();
    await key("End");
    const list = bounds(".workbench-activity-views");
    const last = bounds(changes);
    if (!document.activeElement?.matches(changes) || last.top < list.top ||
      last.bottom > list.bottom + 1 || document.querySelector(".app-side-drawer")) {
      throw new Error("Web W09: End must expose the last label without opening a drawer");
    }
    await key("Enter");
    const rail = checkGeometry();
    near("W09 zoomed right rail", rail.width, 120);
    near("W09 right drawer", bounds(".app-side-drawer").right, rail.left);
    near("W09 right stripe", bounds(`${changes} .workbench-activity-indicator`).right, last.right);
    await key("Escape");
  } finally {
    store.restoreLayoutState(initial);
    store.preferences.reset("zoom");
    await viewport(1440, 820);
  }
}

async function checkShortDetails() {
  const initial = [innerWidth, innerHeight, devicePixelRatio] as const;
  const host = document.createElement("div");
  document.getElementById("root")!.append(host);
  const rows = [
    { id: "find", title: "Find in project", detail: "Ctrl+P", depth: 0 },
    { id: "role", title: "Role", detail: "Actor", depth: 0 },
    { id: "runs", title: "Recordings", detail: "12", depth: 0 },
    { id: "issues", title: "Open issues", detail: "1", depth: 0 },
  ];
  const snapshot = {
    id: "short",
    label: "Short",
    state: "Ready" as const,
    tree: true,
    rows,
    primaryId: "find",
  };
  const tree = mountCollection(host, { snapshot });
  const parts = (id: number) => {
    const row = host.querySelectorAll('[role="treeitem"]')[id];
    return {
      label: row.querySelector<HTMLElement>(".workbench-collection-label")!,
      title: row.querySelector<HTMLElement>(".workbench-collection-title")!,
      detail: row.querySelector<HTMLElement>(".workbench-collection-detail")!,
    };
  };
  const width = (element: HTMLElement) => element.getBoundingClientRect().width;
  // A complete text already has the width it takes when nothing constrains it.
  const complete = (element: HTMLElement) => {
    const actual = width(element);
    element.style.flexShrink = "0";
    element.style.maxWidth = "none";
    const natural = width(element);
    element.style.flexShrink = element.style.maxWidth = "";
    return actual > 0 && natural <= actual + 0.05;
  };
  // The fit runs in the frame after a resize or selection change.
  const resize = async (value: number) => {
    host.style.width = `${value}px`;
    await painted();
    await painted();
  };
  try {
    for (const scale of [1, 1.1, 1.25, 1.75]) {
      await viewport(initial[0], initial[1], scale);
      await resize(420);
      rows.forEach(({ detail }, i) => {
        if (!complete(parts(i).title) || !complete(parts(i).detail)) {
          throw new Error(`Web collection: cut "${detail}" at scale ${scale}`);
        }
      });
      const { label, title, detail } = parts(3);
      const gap = detail.getBoundingClientRect().left -
        title.getBoundingClientRect().right;
      const exact = 420 - width(label) + width(title) + gap + width(detail);
      await resize(Math.ceil(exact));
      if (!complete(title) || !complete(detail)) {
        throw new Error(
          `Web collection: hid a complete count at scale ${scale}`,
        );
      }
      // Too little to round away, but enough to replace the digit.
      await resize(exact - 0.4);
      if (!complete(title) || width(detail) > 0) {
        throw new Error(
          `Web collection: kept a count fragment or cut its title at scale ${scale}`,
        );
      }
    }
    await viewport(...initial);
    await resize(420);
    // Exactly enough for the regular title: selecting it makes it bold.
    const { label, title, detail } = parts(3);
    const regular = width(title);
    const gap = detail.getBoundingClientRect().left -
      title.getBoundingClientRect().right;
    await resize(
      Math.ceil(420 - width(label) + regular + gap + width(detail)),
    );
    tree.setSelection(["issues"], "issues");
    await painted();
    await painted();
    if (width(title) > regular + 1 && (!complete(title) || width(detail) > 0)) {
      throw new Error("Web collection: a bold title kept a count fragment");
    }
    tree.setSelection(["find"], "find");
    await painted();
    await painted();
    if (!complete(title) || !complete(detail)) {
      throw new Error("Web collection: deselecting did not restore the count");
    }
  } finally {
    tree.dispose();
    host.remove();
    await viewport(...initial);
  }
}

export async function checkLayoutGeometry() {
  await checkTreeGeometry();
  await checkCollectionLayouts();
  await checkShortDetails();
  await checkStackGeometry();
  const initial = [innerWidth, innerHeight, devicePixelRatio] as const;
  await viewport(1440, 820);
  const store = createWorkbenchStore({ activityBarLabels: true });
  store.replaceLayout(
    new ViewLayout([
      { id: "project", defaultArea: "PrimarySideBar" },
      { id: "changes", defaultArea: "PrimarySideBar" },
      { id: "info", defaultArea: "SecondarySideBar" },
      { id: "jobs", title: "Jobs", defaultArea: "Panel" },
    ]),
  );
  store.resizeSideBar("PrimarySideBar", 220, innerWidth);
  store.resizeSideBar("SecondarySideBar", 220, innerWidth);
  store.setActivityDestinations([
    {
      id: "project",
      title: "Project",
      area: "PrimarySideBar",
      activityGroup: "navigation",
    },
    {
      id: "changes",
      title: "Changes",
      badge: "24",
      area: "PrimarySideBar",
      activityGroup: "review",
    },
    { id: "info", title: "Info", area: "SecondarySideBar" },
    { id: "jobs", title: "Jobs", area: "Panel" },
  ]);
  const invoke = store.invokeAction;
  let theme!: ThemeContextValue;
  function Surface() {
    theme = useTheme();
    useWorkbenchAppearance(store);
    const layout = useLayoutCommands(store);
    const shell = useShellLayoutState({
      store,
      messageSource: "standalone",
      primaryAvailable: () => true,
      secondaryAvailable: () => true,
      hasFallbackControls: () => false,
      hasSideRail: () => store.activityBarPosition() === "Side",
      showPanel: () => !store.panelCollapsed(),
    });
    return (
      <>
        <AppShell
          class={store.editorToolbar()
            ? "app-shell--editor-toolbar"
            : undefined}
          zoom={store.preferences.values().zoom}
          topBarHeight="var(--workbench-titlebar-height, 0px)"
          statusBarHeight="var(--workbench-statusbar-height, 0px)"
          leftPanelWidth={shell.leftPanelWidth()}
          rightPanelWidth={shell.rightPanelWidth()}
          drawer={shell.drawer()}
          onCloseDrawer={shell.closeDrawer}
          leftPanel={
            <Show when={shell.primaryVisible()}>
              <aside tabIndex={-1}>
                <input aria-label="Explorer filter" />
              </aside>
            </Show>
          }
          rightPanel={
            <Show when={shell.secondaryVisible()}>
              <aside tabIndex={-1}>
                <button
                  type="button"
                  onClick={() => store.toggleArea("SecondarySideBar")}
                >
                  Close
                </button>
              </aside>
            </Show>
          }
          panelSize={store.panelCollapsed() ? "0px" : shell.panelSize()}
          panelPosition={store.panelPosition()}
          panelAlignment={store.panelAlignment()}
          panelMaximized={store.panelExtent().maximized}
          panel={
            <WorkbenchPanelArea
              store={store}
              workAreaWidth={shell.state().workAreaWidthPx}
              renderView={(viewId) => (
                <JobsView
                  snapshot={{ viewId, revision: 1, entries: [] }}
                  sendJobCommand={() => {
                    throw new Error("Unexpected job command");
                  }}
                />
              )}
            />
          }
          activityBarPosition={store.activityBarPosition()}
          sideBarPosition={store.sideBarPosition()}
          activityBar={<WorkbenchActivityBar store={store} />}
          canvas={
            <WorkbenchEditorArea
              store={store}
              viewport={null}
              renderTab={() => (
                <EditorToolbar label="Drawing tools" tools={[]} />
              )}
            />
          }
          centeredLayout={store.preferences.values().centeredLayout}
          zenMode={layout.zenMode()}
          onExitZen={layout.exitZen}
        />
        <WorkbenchQuickPick store={store} />
      </>
    );
  }
  const dispose = render(() => (
    <ThemeProvider persistAppearance={false}>
      <Surface />
    </ThemeProvider>
  ), document.getElementById("root")!);
  let centeredWidth: number | undefined;
  function centered(left: number, right: number) {
    const editor = bounds(".workbench-editor-area");
    if (centeredWidth === undefined) {
      if (editor.width >= right - left) {
        throw new Error("Web W12: no margin in a wide editor");
      }
      centeredWidth = editor.width;
    }
    near(
      "W12 centered width",
      editor.width,
      Math.min(centeredWidth, right - left),
    );
    near("W12 balanced margins", editor.left - left, right - editor.right);
  }
  const separator = ".workbench-activity-separator";
  function checkSeparator() {
    const first = bounds(
      '.workbench-activity-item[data-container-id="project"]',
    );
    const second = bounds(
      '.workbench-activity-item[data-container-id="changes"]',
    );
    const line = bounds(separator);
    near("W09 activity group gap", second.top - first.bottom, 8);
    near("W09 activity group line", line.top - first.bottom, 4);
    near("W09 activity group left inset", line.left - first.left, 8);
    near("W09 activity group right inset", first.right - line.right, 8);
    const hit = document.elementFromPoint(
      line.left + line.width / 2,
      line.top + line.height / 2,
    );
    if (line.height !== 1 || !hit?.matches(".workbench-activity-views")) {
      throw new Error(
        "Web W09: expected a non-interactive hairline between destinations",
      );
    }
  }
  try {
    checkSeparator();
    await checkLabeledRail(store);
    invoke("workbench.action.positionPanelTop");
    invoke("local.layout.align.Left");
    invoke("local.layout.activity.Bottom");
    const panel = bounds(".workbench-panel-area");
    near("W08 top Panel", panel.top, 0);
    near("W08 left alignment", panel.left, 0);
    near(
      "W08 secondary edge",
      panel.right,
      bounds(".app-right-panel-area").left,
    );
    near(
      "W08 lower sash",
      bounds(".workbench-panel-sash").bottom,
      panel.bottom,
    );
    near(
      "W09 bottom bar",
      bounds(".workbench-activity-bar").bottom,
      innerHeight,
    );
    near(
      "W09 bottom bar height",
      bounds(".workbench-activity-bar").height,
      COMPACT_ACTIVITY_BAR_WIDTH_PX,
    );
    if (document.querySelector(`${separator}, .workbench-activity-label`)) {
      throw new Error("Web W09: horizontal strip retained a side label or separator");
    }
    const project = document.querySelector<HTMLElement>(
      '.workbench-activity-item[aria-label="Project"]',
    )!;
    project.focus();
    await key("ArrowRight");
    await key("Enter");
    const selected =
      '.workbench-activity-item[aria-label="Changes"][aria-current="true"]';
    for (const compact of [false, true]) {
      if (compact) {
        invoke("local.layout.compactRail");
        near(
          "W09 compact rail width",
          bounds(".workbench-activity-bar").width,
          COMPACT_ACTIVITY_BAR_WIDTH_PX,
        );
        checkSeparator();
      }
      const item = bounds(selected);
      for (const child of ["badge", "indicator"]) {
        const rect = bounds(`${selected} .workbench-activity-${child}`);
        if (
          rect.left < item.left || rect.top < item.top ||
          rect.right > item.right || rect.bottom > item.bottom
        ) {
          throw new Error(
            `Web W09: ${child} overflows ${
              compact ? "compact" : "bottom"
            } Activity Bar`,
          );
        }
      }
    }
    await key("ArrowDown");
    if (
      !project.matches(":focus-visible") || project.tabIndex !== 0 ||
      project.ariaExpanded !== "false" ||
      project.ariaCurrent !== null ||
      document.querySelector<HTMLElement>(selected)?.tabIndex !== -1 ||
      document.querySelectorAll(".workbench-activity-views button").length !== 2
    ) {
      throw new Error(
        "Web W09: Down did not wrap focus to Project while keeping Changes selected",
      );
    }
    const indicators = () =>
      [...document.querySelectorAll(".workbench-activity-indicator")]
        .filter((node) =>
          node.checkVisibility({
            visibilityProperty: true,
            opacityProperty: true,
          })
        );
    const color = document.createElement("span").style;
    const ink = (role: string) => {
      color.color = theme.resolveThemeColor(role) ?? "";
      return color.color;
    };
    for (const preset of Object.values(VSCODE_BUILTIN_THEMES)) {
      theme.setServerDefaultVSCodeTheme(JSON.stringify(preset));
      // Keep the four reference expectations exact. Other palettes, notably
      // Light+, can put a dark activity bar under light-mode description ink.
      let role = "descriptionForeground";
      if (!Object.hasOwn(reference.themes, preset.builtin)) {
        const paper = ink("activityBar.background").match(/[\d.]+/g)!.map(Number);
        role = ["descriptionForeground", "activityBar.foreground"].find((candidate) => {
          const foreground = ink(candidate).match(/[\d.]+/g)!.map(Number);
          return contrastRatio(foreground, paper) >= reference.minimumContrast.boundary;
        }) ?? "foreground";
      }
      if (getComputedStyle(document.querySelector(separator)!).backgroundColor !== ink(role)) {
        throw new Error(
          `Web W09 ${preset.label}: activity separator does not follow the theme`,
        );
      }
      const stripes = indicators();
      if (
        stripes.length !== 1 || !stripes[0].closest(selected) ||
        getComputedStyle(stripes[0]).backgroundColor !==
          ink("activityBar.activeBorder")
      ) {
        throw new Error(
          `Web W09 ${preset.label}: expected only Changes to have a selection stripe`,
        );
      }
      const focus = getComputedStyle(project);
      const contrast = preset.type === "hc" || preset.type === "hcLight";
      const width = contrast ? 2 : 1;
      if (
        focus.outlineStyle !== "solid" || focus.outlineWidth !== `${width}px` ||
        focus.outlineOffset !== `-${3 + width}px` ||
        focus.color !== ink("activityBar.inactiveForeground") ||
        focus.outlineColor !==
          ink(contrast ? "contrastActiveBorder" : "focusBorder")
      ) {
        throw new Error(
          `Web W09 ${preset.label}: expected a distinct inset focus ring on Project`,
        );
      }
    }
    theme.setServerDefaultVSCodeTheme(JSON.stringify({
      type: "dark",
      colors: {
        "activityBar.background": "#2e3440",
        "activityBar.foreground": "#d8dee9",
        descriptionForeground: "#4c566a",
      },
    }));
    if (
      getComputedStyle(document.querySelector(separator)!).backgroundColor !==
        ink("activityBar.foreground")
    ) {
      throw new Error(
        "Web W09: low-contrast activity separator did not use the rail foreground",
      );
    }
    theme.setServerDefaultVSCodeTheme(null);
    invoke("local.layout.activity.Bottom");
    invoke("local.layout.centered");
    centered(220, innerWidth - 220);
    const filter = document.querySelector<HTMLInputElement>(
      '[aria-label="Explorer filter"]',
    )!;
    filter.focus();
    invoke("local.layout.zen");
    centered(0, innerWidth);
    near(
      "W11 editor height",
      bounds(".workbench-editor-area").height,
      innerHeight,
    );
    await key("Escape");
    if (document.activeElement !== filter) {
      throw new Error("Web W11: lost Explorer focus on exit");
    }
    centered(220, innerWidth - 220);
    store.setAreaCollapsed("PrimarySideBar", true);
    if (indicators().length) {
      throw new Error(
        "Web W09: hidden primary side bar retained a selection stripe",
      );
    }
    store.setAreaCollapsed("SecondarySideBar", true);
    invoke("local.layout.quickInput.center");
    invoke("workbench.action.showCommands");
    store.navigateQuickPick("last");
    for (const [width, height] of [[920, 640], [320, 280], [1365, 768]]) {
      await viewport(width, height);
      centered(0, width);
      const picker = bounds(".workbench-quick-pick");
      near("W10 horizontal center", picker.left + picker.width / 2, width / 2);
      near("W10 vertical center", picker.top + picker.height / 2, height / 2);
      const selected = bounds(
        '.workbench-quick-pick-row[aria-selected="true"]',
      );
      if (
        picker.left < 0 || picker.top < 0 || picker.right > width ||
        picker.bottom > height ||
        selected.top < picker.top || selected.bottom > picker.bottom
      ) {
        throw new Error(
          `Web W10: picker or keyboard selection clipped at ${width}×${height}`,
        );
      }
    }
    await key("Escape");
    invoke("local.layout.quickInput.top");
    invoke("workbench.action.showCommands");
    await painted();
    const backdrop = document.querySelector(".workbench-quick-pick-backdrop")!;
    near(
      "W10 reset to top",
      bounds(".workbench-quick-pick").top,
      Number.parseFloat(getComputedStyle(backdrop).paddingTop),
    );
    await key("Escape");
    invoke("local.layout.centered");
    near(
      "W12 full editor width after toggle",
      bounds(".workbench-editor-area").width,
      innerWidth,
    );

    await viewport(320, 640);
    store.openEditorTab({ id: "review", title: "Review", kind: "custom" });
    for (const area of ["PrimarySideBar", "SecondarySideBar"] as const) {
      store.activateEditorTab(store.activeEditorGroupId(), "viewer3d");
      store.toggleArea(area);
      const before = store.serializeLayout();
      const drawer = document.querySelector<HTMLElement>(
        ".app-side-drawer aside",
      );
      if (!drawer || document.activeElement !== drawer) {
        throw new Error(`Web Quick Open: expected focus in ${area} drawer`);
      }
      store.quickOpen();
      store.setQuickPickQuery("Review");
      await key("Escape");
      if (
        !drawer.isConnected || document.activeElement !== drawer ||
        store.activeEditorGroup().activeTabId !== "viewer3d"
      ) {
        throw new Error(
          `Web Quick Open: cancellation lost ${area} focus or changed editor`,
        );
      }
      store.quickOpen();
      store.setQuickPickQuery("Review");
      await key("Enter");
      if (
        document.querySelector(".app-side-drawer, .app-canvas-area[inert]") ||
        !document.activeElement?.closest('[data-tab-id="review"]') ||
        store.activeEditorGroup().activeTabId !== "review"
      ) {
        throw new Error(
          `Web Quick Open: ${area} blocked focus on the accepted editor`,
        );
      }
      if (store.serializeLayout() !== before) {
        throw new Error(
          `Web Quick Open: temporary dismissal changed the saved ${area} layout`,
        );
      }
    }

    store.setTitleBarHeightDp(28);
    store.setStatusBarHeightDp(28);
    store.setGroupBreadcrumbs(store.activeEditorGroupId(), [{
      id: "project",
      label: "Project",
    }]);
    store.setActivityBarPosition("Side");
    store.setPanelAlignment("FullWidth");
    store.setPanelPosition("Bottom");
    store.resizePanel(0.3);
    const checkPanel = (height: number) => {
      const panel = bounds(".workbench-panel-area");
      const editor = bounds(".workbench-editor-body");
      const jobs = bounds(".workbench-panel-content .workbench-view-empty");
      const top = store.panelPosition() === "Top";
      if (
        panel.height !== height || jobs.bottom > panel.bottom ||
        (top
          ? panel.bottom !== bounds(".workbench-editor-tabs").top
          : panel.top !== editor.bottom)
      ) {
        throw new Error(
          `Web W08: expected a ${height}px panel flush with the editor, got ${panel.height}px`,
        );
      }
      return editor.height;
    };
    const panelPreference = store.serializeLayout();
    await viewport(1920, 1120);
    for (const [zoom, height] of [[1.75, 460], [2, 454]] as const) {
      store.preferences.set("zoom", zoom);
      await painted();
      checkPanel(height);
    }
    const enlargedSash = document.querySelector<HTMLElement>(
      ".workbench-panel-sash",
    )!;
    enlargedSash.focus();
    await key("ArrowDown");
    if (
      enlargedSash.ariaValueNow !== "45" ||
      store.serializeLayout() !== panelPreference
    ) {
      throw new Error(
        "Web W08: shrinking at the zoom limit overwrote the saved panel size",
      );
    }
    await key("ArrowUp", { shift: true });
    checkPanel(464);
    if (!store.restoreLayout(panelPreference)) {
      throw new Error("Web W08: could not restore the panel preference");
    }
    store.preferences.reset("zoom");
    await viewport(1600, 900);
    checkPanel(267);
    await viewport(1600, 600);
    const fitted = bounds(".workbench-panel-area").height;
    store.preferences.set("zoom", 1.5);
    await viewport(1600, 900);
    checkPanel(Math.floor(fitted * 1.5));
    await viewport(900, 550);
    const laptopEditor = checkPanel(140);
    if (laptopEditor < 150) {
      throw new Error(
        `Web W08: zoomed panel crowded the editor at laptop height (${laptopEditor}px)`,
      );
    }
    await viewport(720, 480);
    if (checkPanel(126) < 110) {
      throw new Error(
        "Web W08: zoomed panel crowded the editor at phone height",
      );
    }

    store.resizePanel(0.57);
    const saved = store.serializeLayout();
    store.resizePanel(0);
    checkPanel(126);
    if (!store.restoreLayout(saved)) {
      throw new Error("Web W08: panel layout did not restore");
    }
    checkPanel(132);
    for (const command of ["Maximize Panel", "Restore Panel"]) {
      const button = bounds(
        `.workbench-panel-header [aria-label="${command}"]`,
      );
      await click(button.x + button.width / 2, button.y + button.height / 2);
      if (command === "Maximize Panel") {
        near("W08 editor strip", bounds(".app-canvas-area").height, 78);
      }
    }
    checkPanel(132);
    await viewport(1600, 900);
    checkPanel(465);
    if (store.serializeLayout() !== saved) {
      throw new Error("Web W08: fitting the panel mutated the saved size");
    }

    await viewport(720, 480);
    const sash = document.querySelector<HTMLElement>(".workbench-panel-sash")!;
    sash.focus();
    await key("ArrowUp");
    if (sash.ariaValueNow !== "33" || store.serializeLayout() !== saved) {
      throw new Error(
        "Web W08: sash at its limit lost the larger saved size or reported it as visible",
      );
    }
    await key("ArrowDown", { shift: true });
    checkPanel(128);
    const box = bounds(".workbench-panel-sash");
    const x = box.x + box.width / 2, y = box.y + box.height / 2;
    await mouse(x, y);
    await mouse(x, y, "mousePressed");
    await mouse(x, y + 9);
    await mouse(x, y + 9, "mouseReleased");
    checkPanel(126);

    store.setPanelPosition("Top");
    store.setActivityBarPosition("Bottom");
    store.resizePanel(0.3);
    await viewport(900, 550);
    checkPanel(126);
    sash.focus();
    await key("ArrowDown");
    checkPanel(142);
    await key("Home");
    checkPanel(126);
    await key("End");
    checkPanel(142);
    await checkEditorTabEdges(store);
    await checkEditorDocks(store);
  } finally {
    dispose();
    await viewport(...initial);
  }
}
