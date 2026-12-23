import { createSignal, Show } from "solid-js";
import { render } from "solid-js/web";
import fixture from "../../tests/parity/workbench_chrome.json" with { type: "json" };
import LeftPanel from "../src/app/chrome/LeftPanel.tsx";
import { StatusPanel } from "../src/app/chrome/StatusPanel.tsx";
import { TopPanel } from "../src/app/chrome/TopPanel.tsx";
import { useViewer, ViewerProvider } from "../src/session/ViewerContext.tsx";
import { NotificationProvider } from "../src/session/stores/NotificationProvider.tsx";
import { ThemeProvider } from "../src/theme/ThemeProvider.tsx";
import { EditorToolbar } from "../src/workbench/components/EditorToolbar.tsx";
import { WorkbenchActivityBar } from "../src/workbench/components/WorkbenchActivityBar.tsx";
import { WorkbenchEditorArea } from "../src/workbench/components/WorkbenchEditorArea.tsx";
import { WorkbenchQuickPick } from "../src/workbench/components/WorkbenchQuickPick.tsx";
import AppShell from "../src/workbench/layout/AppShell.tsx";
import { useShellLayoutState } from "../src/workbench/layout/useShellLayoutState.ts";
import { DialogModal } from "../src/workbench/views/DialogModal.tsx";
import { useWorkbenchAppearance } from "../src/workbench/workbenchAppearance.ts";
import type { WorkbenchStore } from "../src/workbench/workbenchStore.ts";
import { click, key, mouse, painted, screenshot, viewport } from "./workbenchBrowser.ts";

const { height, widths, splitWidth, menu, tabs, navigation, dialog } = fixture;

async function exercise(width: number, scale: number, metrics: typeof fixture.standard) {
  await viewport(width, height, scale);
  const invocations: string[] = [];
  const [confirm, setConfirm] = createSignal<"save" | "discard">();
  const [modified, setModified] = createSignal(false);
  const split = width >= splitWidth;
  const checkPairs = split && metrics === fixture.standard;
  let store!: WorkbenchStore;
  function Surface() {
    const viewer = useViewer();
    store = viewer.workbenchStore;
    store.preferences.set("zoom", metrics.zoom);
    store.preferences.set("textSize", metrics.textSize);
    store.preferences.set("reducedMotion", true);
    useWorkbenchAppearance(store);
    store.configureLayout(
      [
        { id: "files", title: "Files", defaultArea: "PrimarySideBar", openByDefault: true },
        { id: "tags", title: "Tags", defaultArea: "PrimarySideBar", openByDefault: true },
        { id: "findFiles", title: "Search", defaultArea: "PrimarySideBar", openByDefault: true },
      ],
      [
        { id: "explorer", title: navigation, defaultArea: "PrimarySideBar", views: ["files", "tags"] },
        { id: "lookup", title: "Search", defaultArea: "PrimarySideBar", views: ["findFiles"] },
      ],
    );
    store.addAction({ id: "findFiles", title: "Search", shortcut: "Ctrl+2", placements: [] }, () => invocations.push("search"));
    store.revealContainer("PrimarySideBar", "explorer");
    store.setAreaCollapsed("PrimarySideBar", true);
    store.setTitleBar({
      ...store.titleBar(),
      menus: [{ id: "file", title: menu.title, surface: "menubar.file" }],
    });
    for (const [id, title, surface] of [
      ["edit.undo", "Undo", "toolbar"], [menu.action, menu.label, "menubar.file"], ["ready", "Ready", ""],
    ]) {
      store.addAction({ id, title, placements: surface ? [{ surface, group: 0, order: 0 }] : [] }, () => {
        invocations.push(id);
      });
    }
    store.setStatusBarItems([
      { id: "ready", text: "Ready", alignment: "left", priority: 2, command: "ready" },
      ...["Source image", "Measurements", "Annotations", "Objects", "2 selected"].map((text, index) => ({
        id: `summary.${index}`, text, alignment: "right" as const, priority: 1, command: "ready",
      })),
    ]);
    store.setPrimaryViewportEnabled(false);
    for (const id of tabs) store.openEditorTab({ id, title: id, kind: "custom" });
    const group = store.activeEditorGroupId();
    if (split) store.splitEditorGroup("horizontal", group, tabs.at(-1));
    store.activateEditorTab(group, tabs[0]);
    const shell = useShellLayoutState({
      store, messageSource: viewer.messageSource, hasSideRail: () => true,
      primaryAvailable: () => true, secondaryAvailable: () => false,
      hasFallbackControls: () => false, showPanel: () => false,
    });
    return (
      <>
        <AppShell
          zoom={store.preferences.values().zoom}
          zenMode={store.zenMode()}
          leftPanelWidth={shell.leftPanelWidth()}
          rightPanelWidth={shell.rightPanelWidth()}
          drawer={shell.drawer()}
          onCloseDrawer={shell.closeDrawer}
          toolbarPanelHeight="0px"
          statusBarHeight="var(--size-divided-row)"
          topBar={<TopPanel compact={shell.state().presentation.viewportMode === "mobile"} />}
          activityBarPosition={store.activityBarPosition()}
          activityBar={<WorkbenchActivityBar store={store} toolHelp={{
            explorer: "Browse files, folders and tags across all projects in the current workspace.",
          }} />}
          leftPanel={
            <Show when={shell.primaryVisible()}>
              <LeftPanel
                expanded
                title={navigation}
                onToggle={() => store.toggleArea("PrimarySideBar")}
                renderView={() => (
                  <input
                    type="search"
                    aria-label="Filter files"
                    placeholder="Filter files"
                    style={{ "margin-top": "var(--size-view-header)", "max-width": "100%", height: "var(--size-input)" }}
                  />
                )}
              />
            </Show>
          }
          canvas={
            <WorkbenchEditorArea
              store={store}
              viewport={null}
              renderTab={(tab) => tab.id === tabs[1]
                ? <EditorToolbar label="Document" caption={tab.title} modified={modified()} tools={[]} />
                : undefined}
            />
          }
          statusBar={<StatusPanel />}
        />
        <WorkbenchQuickPick store={store} />
        <Show when={confirm()}>
          <DialogModal
            dialog={{
              ...dialog, open: true, id: "save", revision: 1, kind: "confirm", promptValue: "",
              actions: confirm() === "save" ? dialog.actions : dialog.actions.filter((action) => !action.primary)
                .map((action) => ({ ...action, primary: action.destructive })),
              placeholder: "", filters: "", fileMode: "openFile", defaultPath: "",
            }}
            respondDialog={(response) => {
              invocations.push(response.actionId ?? "dismiss");
              setConfirm(undefined);
              return true;
            }}
          />
        </Show>
      </>
    );
  }

  function fail(surface: string, expected: unknown, actual: unknown): never {
    throw new Error(`web chrome ${width}px @${scale}x zoom ${metrics.zoom} ${surface}: ` +
      `expected ${JSON.stringify(expected)}, actual ${JSON.stringify(actual)}`);
  }
  function expect(surface: string, expected: unknown, actual: unknown) {
    if (expected !== actual) fail(surface, expected, actual);
  }
  function measure(surface: string, expected: number, actual: number, tolerance = fixture.roundingPx) {
    if (!(Math.abs(expected - actual) <= tolerance)) {
      fail(surface, `${expected} +/- ${tolerance} logical px`, actual);
    }
  }
  function element(selector: string) {
    return document.querySelector<HTMLElement>(selector) ?? fail(selector, "mounted", null);
  }
  function describe(node: Element | null) {
    return node && `${node.tagName}.${node.className} ${node.getAttribute("aria-label") ?? ""}`;
  }
  function box(node: HTMLElement, interactive = true) {
    const rect = node.getBoundingClientRect();
    const { left, top, right, bottom } = rect;
    const x = (left + right) / 2, y = (top + bottom) / 2;
    const slack = fixture.roundingPx;
    const label = describe(node)!;
    if (!node.checkVisibility({ visibilityProperty: true, opacityProperty: true }) ||
      rect.width <= 0 || rect.height <= 0 || left < -slack || top < -slack ||
      right > width + slack || bottom > height + slack) {
      fail(label, `visible bounds in ${width}x${height}`, rect);
    }
    if (interactive) {
      if (rect.width < fixture.pointerTarget || rect.height < fixture.pointerTarget) {
        fail(label, `minimum target ${fixture.pointerTarget}`, rect);
      }
      for (const [px, py] of [[x, y], [left + 2, y], [right - 2, y], [x, top + 2], [x, bottom - 2]]) {
        const hit = document.elementFromPoint(px, py);
        if (!node.contains(hit)) fail(`${label} hit at ${px},${py}`, label, describe(hit));
      }
    }
    return rect;
  }
  function separate(surface: string, a: DOMRect, b: DOMRect) {
    if (a.right > b.left && b.right > a.left && a.bottom > b.top && b.bottom > a.top) {
      fail(surface, "disjoint controls", [a, b]);
    }
  }
  function focused(node: HTMLElement) {
    if (node !== document.activeElement) fail("keyboard focus", describe(node), describe(document.activeElement));
    return box(node);
  }
  function press(rect: DOMRect) {
    return click(rect.x + .8 * rect.width, rect.y + rect.height / 2);
  }

  const transparent = "rgba(0, 0, 0, 0)";
  const tokens = getComputedStyle(document.documentElement);
  const color = document.createElement("span").style;
  function theme(role: string) {
    color.color = tokens.getPropertyValue(`--vscode-${role}`);
    return color.color;
  }
  function shortcutBounds(selector: string, singleLine = true) {
    const row = element(selector);
    const hint = element(`${selector} kbd`);
    const label = element(`${selector} :is(.workbench-icon-label, .workbench-quick-pick-label)`);
    const bounds = box(hint, false);
    const caption = box(label, false);
    const target = box(row);
    const rowStyle = getComputedStyle(row);
    const style = getComputedStyle(hint);
    const name = `${hint.textContent} shortcut`;
    separate(`${name} and label`, caption, bounds);
    measure(`${name} center`, caption.top + caption.height / 2, bounds.top + bounds.height / 2);
    measure(`${name} right edge`, target.right - parseFloat(rowStyle.paddingRight) -
      parseFloat(rowStyle.borderRightWidth), bounds.right);
    expect(`${name} background`, transparent, style.backgroundColor);
    expect(`${name} frame`, "none", style.borderImageSource);
    expect(`${name} foreground`, row.matches(':focus, :disabled, .selected, [aria-disabled="true"]')
      ? rowStyle.color : theme("descriptionForeground"), style.color);
    if (singleLine) {
      measure(`${name} has only one text line`, parseFloat(style.lineHeight), bounds.height);
      measure(`${name} does not enlarge the row`, parseFloat(rowStyle.minHeight), target.height);
    }
    return bounds;
  }
  function tabPaint(node: HTMLElement, title: string, selected: boolean, hovered = false) {
    const rect = box(node);
    const style = getComputedStyle(node);
    const surface = getComputedStyle(node.closest(".workbench-editor-tab") ?? node);
    const line = getComputedStyle(node, "::after");
    expect(`${title} selection`, String(selected), node.ariaSelected);
    expect(`${title} tab stop`, selected ? 0 : -1, node.tabIndex);
    const list = node.closest('[role="tablist"]')!;
    expect(`${title} single selection`, 1, list.querySelectorAll('[aria-selected="true"]').length);
    expect(`${title} casing`, title, node.innerText);
    measure(`${title} height`, metrics.tabHeight, rect.height);
    measure(`${title} text`, metrics.tabFont, parseFloat(style.fontSize));
    expect(`${title} text color`, theme(selected || hovered ? "foreground" : "descriptionForeground"), style.color);
    expect(`${title} surface`, hovered && !selected ? theme("toolbar-hoverBackground") : transparent,
      style.backgroundColor === transparent ? surface.backgroundColor : style.backgroundColor);
    if (parseFloat(surface.borderTopWidth)) expect(`${title} top edge`, transparent, surface.borderTopColor);
    const underlined = selected && list.querySelectorAll('[role="tab"]').length > 1;
    expect(`${title} underline`, underlined, line.content !== "none" && line.display !== "none" &&
      line.visibility === "visible" && line.opacity !== "0" && line.backgroundColor !== transparent);
    if (underlined) {
      const inset = parseFloat(tokens.getPropertyValue("--space-tab-inset"));
      const thickness = parseFloat(tokens.getPropertyValue("--border-indicator"));
      expect(`${title} underline accent`, theme("panelTitle-activeBorder"), line.backgroundColor);
      measure(`${title} underline thickness`, thickness, parseFloat(line.height));
      measure(`${title} underline bottom`, 0, parseFloat(line.bottom));
      measure(`${title} underline inset`, inset, parseFloat(line.left));
      measure(`${title} underline span`, node.clientWidth - 2 * inset, parseFloat(line.width));
    }
    return rect;
  }
  async function switchTabs(list: string, first: string, second: string) {
    const tab = (name: string) => element(`${list} [role=tab][aria-label="${name}"]`);
    const currentBox = tabPaint(tab(first), first, true);
    const target = tabPaint(tab(second), second, false);
    await mouse(currentBox.x + currentBox.width / 2, currentBox.y + currentBox.height / 2);
    tabPaint(tab(first), first, true, true);
    await mouse(target.x + target.width / 2, target.y + target.height / 2);
    tabPaint(tab(second), second, false, true);
    await press(target);
    await mouse(0, 0);
    tabPaint(tab(first), first, false);
    tabPaint(tab(second), second, true);
    await key("ArrowLeft");
    const current = tab(first);
    focused(current);
    tabPaint(current, first, true);
    const ring = getComputedStyle(current);
    expect(`${first} focus ring`, "solid", ring.outlineStyle);
    expect(`${first} focus color`, theme("focusBorder"), ring.outlineColor);
    measure(`${first} focus thickness`, metrics.focusRing, parseFloat(ring.outlineWidth));
  }
  const activeEditorTab = ".workbench-editor-group.active .workbench-editor-tab:has(> [role=tab][aria-selected=true])";
  function closeAction(title: string, dirty: boolean, hovered = false) {
    const label = element(`${activeEditorTab} [role=tab]`);
    const close = element(`${activeEditorTab} .workbench-editor-tab-close`);
    const glyph = element(`${activeEditorTab} .workbench-editor-tab-close .workbench-icon`);
    const rect = box(close);
    box(glyph, false);
    expect("document title", title, label.title);
    expect("tab name", title, label.ariaLabel);
    expect("close name", `Close ${title}`, close.ariaLabel);
    if (hovered) {
      const hint = element('.workbench-hover-popup [role="tooltip"]');
      expect("close tooltip", `Close ${title}`, hint.textContent);
      expect("close help association", hint.id, close.getAttribute("aria-describedby"));
      box(hint, false);
    }
    const symbol = element(`${activeEditorTab} .workbench-editor-tab-close .workbench-symbol`);
    expect("close glyph", "close", symbol.dataset.symbol);
    box(symbol, false);
    if (!hovered) expect("flat close surface", transparent, getComputedStyle(close).backgroundColor);
    expect("close ink", theme(hovered ? "foreground" : "descriptionForeground"), getComputedStyle(glyph).color);
    expect("modified description", dirty ? "Modified" : null, label.getAttribute("aria-description"));
    const cue = label.querySelector<HTMLElement>(".workbench-editor-modified");
    expect("modified marker", dirty ? "*" : undefined, cue?.innerText);
    if (cue) {
      const caption = element(`${activeEditorTab} .workbench-editor-caption`);
      expect("modified caption", title, caption.innerText);
      const marker = box(cue, false);
      separate("caption and marker", box(caption, false), marker);
      separate("marker and close", marker, rect);
      expect("decorative marker", "true", cue.ariaHidden);
      expect("marker outside tab order", -1, cue.tabIndex);
      expect("marker stays in label", true, label.contains(document.elementFromPoint(
        marker.x + marker.width / 2, marker.y + marker.height / 2,
      )));
    }
    return rect;
  }

  const dispose = render(() => (
    <ThemeProvider persistAppearance={false}>
      <ViewerProvider><NotificationProvider><Surface /></NotificationProvider></ViewerProvider>
    </ThemeProvider>
  ), element("#root"));
  try {
    await document.fonts.ready;
    await painted();
    await mouse(0, 0);
    expect("viewport", width, innerWidth);
    expect("device scale", scale, devicePixelRatio);
    const activity = element(`.workbench-activity-item[aria-label="${navigation}"]`);
    const compact = !!document.querySelector(".workbench-titlebar--compact");
    const toolSelector = `.workbench-icon-button[aria-label="${compact ? "Open navigation menu" : "Undo"}"]`;
    if (metrics === fixture.standard && width === splitWidth) {
      store.preferences.set("density", "compact");
      await painted();
      box(element(".workbench-quick-open"));
      box(element(".workbench-command-palette"));
      box(element(".workbench-menubar-trigger"));
      box(element("button.workbench-status-item"));
      box(element(toolSelector));
      store.preferences.set("density", "default");
      await painted();
    }
    separate("command center actions", box(element(".workbench-quick-open")), box(element(".workbench-command-palette")));
    const tool = element(toolSelector);
    const toolbar = box(tool);
    const buttonSize = compact ? metrics.compactMenuButton : metrics.toolbarButton;
    measure("toolbar button width", buttonSize, toolbar.width);
    measure("toolbar button height", buttonSize, toolbar.height);
    const status = box(element(".workbench-status-bar"), false);
    measure("status width", width, status.width);
    measure("status height", metrics.statusHeight, status.height);
    measure("status bottom", height, status.bottom);
    if (split) {
      const sash = element(".workbench-editor-split > .workbench-sash");
      const line = box(sash, false);
      measure("sash width", metrics.sashWidth, line.width);
      const x = line.x + line.width / 2, y = line.y + line.height / 2;
      const radius = fixture.sashHitWidth * metrics.zoom / 2;
      for (const side of [-1, 1]) {
        for (const delta of [1, -1]) {
          const hit = document.elementFromPoint(x + side * (radius + delta), y);
          expect(`sash hit ${side * (radius + delta)}px from center`, delta < 0, hit === sash);
        }
      }
      await mouse(x, y);
      expect("hovered sash painted", true, getComputedStyle(sash).backgroundColor !== "rgba(0, 0, 0, 0)");
    }
    await key("F6");
    const rail = focused(activity);
    const lookup = element('.workbench-activity-item[data-container-id="lookup"]');
    await key("ArrowDown");
    focused(lookup);
    const help = element('.workbench-hover-popup [role="tooltip"]');
    expect("keyboard destination hint", "Search (Ctrl+2)", help.innerText);
    expect("destination hint association", help.id, lookup.getAttribute("aria-describedby"));
    const hint = box(help, false);
    if (hint.bottom > rail.top + metrics.tabHeight + fixture.roundingPx) {
      fail("destination hint covers content", "within the heading row", hint);
    }
    await key("Escape");
    focused(lookup);
    expect("Escape dismisses keyboard help", false, help.isConnected);
    await key("ArrowUp");
    focused(activity);
    await key("Enter");
    expect("navigation Enter", "true", activity.ariaExpanded);
    expect("navigation current", "true", activity.ariaCurrent);
    const panel = element(".app-left-panel-area aside");
    box(panel, false);
    expect("rail destinations not repeated as sidebar tabs", 0, panel.querySelectorAll(
      `[role="tab"][aria-label="${navigation}"], [role="tab"][aria-label="Search"]`,
    ).length);
    if (!panel.contains(document.activeElement)) {
      fail("opened view focus", "inside the sidebar", describe(document.activeElement));
    }
    if (panel.closest(".app-side-drawer")) {
      await key("Escape");
    } else {
      await key("F6", { shift: true });
      focused(activity);
      await key("ArrowDown");
      focused(lookup);
      expect("roving focus preserves current sidebar", "true", activity.ariaCurrent);
      separate("destination help and editable filter", box(element('.workbench-hover-popup [role="tooltip"]'), false),
        box(element('.app-left-panel-area [aria-label="Filter files"]')));
      await key("ArrowUp");
      const description = element('.workbench-hover-popup [role="tooltip"]');
      expect("full destination description", true, description.innerText.includes("current workspace."));
      separate("destination description and editor", box(description, false), box(element(".app-canvas-area"), false));
      await key("Escape");
      if (checkPairs) {
        focused(activity);
        await switchTabs(".workbench-sidebar-tabs", "Files", "Tags");
        activity.focus();
      }
      await key("Enter");
    }
    focused(activity);
    expect("navigation closed", "false", activity.ariaExpanded);
    expect("navigation hidden selection", null, activity.ariaCurrent);
    await key("F6");
    if (!compact) {
      focused(tool);
      await key("F6");
    }
    const active = ".workbench-editor-group.active";
    const tab = element(activeEditorTab);
    const selectedTab = `${active} [role=tab][aria-selected=true]`;
    const label = element(selectedTab);
    expect("active tab", tabs[0], label.getAttribute("aria-label"));
    const selected = focused(label);
    const close = closeAction(tabs[0], false);
    const cross = element(`${activeEditorTab} .workbench-editor-tab-close .workbench-symbol`);
    expect("painted close ink", theme("descriptionForeground"), getComputedStyle(cross).backgroundColor);
    const pixels = await screenshot(box(cross, false));
    // An X has two arms above and below one continuous crossing, at any zoom.
    let profile = "";
    for (let y = 0; y < pixels.height; ++y) {
      const row = y * pixels.width * 4;
      let ink = false, strokes = 0;
      for (let x = 1; x < pixels.width; ++x) {
        const pos = row + x * 4;
        const { data } = pixels;
        const painted = data[pos] !== data[row] || data[pos + 1] !== data[row + 1] || data[pos + 2] !== data[row + 2];
        if (painted && !ink) ++strokes;
        ink = painted;
      }
      profile += strokes;
    }
    expect("close silhouette", true, /21+2/.test(profile));
    tabPaint(label, tabs[0], true);
    separate("navigation and tab", rail, selected);
    separate("tab and close", selected, close);
    const strip = `${active} .workbench-editor-actions`;
    const splitAction = box(element(`${strip} button:enabled[aria-label="Split Editor Right"]`));
    measure("editor action width", metrics.toolbarButton, splitAction.width);
    measure("editor action height", metrics.toolbarButton, splitAction.height);
    const rect = box(tab, false);
    separate("tab and strip actions", rect, box(element(strip), false));
    measure("tab width", metrics.tabWidth, rect.width);
    measure("tab height", metrics.tabHeight, rect.height);
    measure("tab close width", metrics.tabClose, close.width);
    const style = getComputedStyle(label);
    measure("tab text", metrics.tabFont, Number.parseFloat(style.fontSize));
    const range = document.createRange();
    range.selectNodeContents(label);
    const ink = range.getBoundingClientRect();
    if (ink.width <= 0 || ink.left < selected.left || ink.right > selected.right) {
      fail("tab text fit", selected, ink);
    }
    expect("focused tab", true, label.matches(":focus-visible"));
    expect("tab ring style", "solid", style.outlineStyle);
    expect("tab ring visible", true, style.outlineColor !== "rgba(0, 0, 0, 0)");
    measure("focus ring thickness", metrics.focusRing, Number.parseFloat(style.outlineWidth));
    if (width === widths.at(-1) || width === widths[0]) {
      // The middle tab offers both move commands, even when it isn't selected.
      await key("ArrowRight", { ctrl: true });
      if (!split) {
        store.preferences.set("zoom", fixture.enlarged.zoom);
        store.preferences.set("textSize", fixture.enlarged.textSize);
        store.preferences.setShortcut("local.editor.moveLeft", "Ctrl+Meta+Alt+Shift+ArrowUp");
      }
      await key("F10", { shift: true });
      await document.defaultView!.workbenchTextReady!();
      const menu = element(".wb-context-menu");
      box(menu, false);
      expect("tab menu fits", true, menu.scrollWidth <= menu.clientWidth);
      let edge: number | undefined;
      for (const direction of ["Left", "Right"]) {
        const row = `.wb-context-menu [data-menu-id="local.editor.move${direction}"]`;
        const hint = element(`${row} kbd`);
        const remapped = !split && direction === "Left";
        expect("move hint", remapped ? "Ctrl+Meta+Alt+Shift+Up" : `Alt+Shift+${direction}`, hint.textContent);
        expect("move binding", remapped ? "Control+Meta+Alt+Shift+ArrowUp" : `Alt+Shift+Arrow${direction}`,
          element(row).getAttribute("aria-keyshortcuts"));
        const bounds = shortcutBounds(row, split);
        if (edge !== undefined) measure("shortcut alignment", edge, bounds.right);
        edge = bounds.right;
        expect("move hint fits", true, hint.scrollWidth <= hint.clientWidth && hint.scrollHeight <= hint.clientHeight);
        const line = parseFloat(getComputedStyle(hint).lineHeight);
        if (split) {
          range.selectNodeContents(hint);
          expect("single-line move hint", true, range.getBoundingClientRect().height < 1.5 * line);
        } else if (remapped) {
          expect("the remapped shortcut wraps on a narrow menu", true, bounds.height >= 1.5 * line);
        }
      }
      await key("Escape");
      if (!split) {
        store.preferences.resetShortcut("local.editor.moveLeft");
        store.preferences.set("zoom", metrics.zoom);
        store.preferences.set("textSize", metrics.textSize);
      }
      await key("ArrowLeft", { ctrl: true });
      focused(label);
    }
    if (metrics === fixture.standard) {
      const actions = document.querySelectorAll<HTMLElement>(`${strip} button:enabled`);
      let previous = close;
      for (const action of actions) {
        await key("Tab");
        const current = focused(action);
        separate("adjacent tab actions", previous, current);
        previous = current;
      }
      for (let i = 0; i < actions.length; ++i) await key("Tab", { shift: true });
      focused(label);
      await key("Delete");
    } else {
      const other = element(".workbench-editor-group:not(.active) [role=tab][aria-selected=true]");
      await press(box(other, false));
      expect("tab click in second group", tabs.at(-1), element(selectedTab).getAttribute("aria-label"));
      await press(selected);
      expect("tab click in first group", tabs[0], element(selectedTab).getAttribute("aria-label"));
      focused(element(selectedTab));
      await press(close);
    }
    expect("closed tab", false, !!document.querySelector(`[data-tab-id="${tabs[0]}"]`));
    const next = element(selectedTab);
    expect("selection after close", tabs[1], next.getAttribute("aria-label"));
    focused(next);
    await mouse(0, 0);
    tabPaint(next, tabs[1], true);
    if (checkPairs) await switchTabs(active, tabs[1], tabs[2]);
    const clean = closeAction(tabs[1], false);
    setModified(true);
    const dirty = closeAction(tabs[1], true);
    measure("modified close position", clean.x, dirty.x);
    measure("modified close width", clean.width, dirty.width);
    await mouse(dirty.x + dirty.width / 2, dirty.y + dirty.height / 2);
    closeAction(tabs[1], true, true);
    setModified(false);
    closeAction(tabs[1], false, true);
    await mouse(0, 0);
    const group = store.activeEditorGroup();
    store.updateEditorTab(group.id, { ...group.tabs[0], dirty: true });
    await press(closeAction(tabs[1], true));
    const discardMenu = () => element('.workbench-quick-pick-results[role="menu"]');
    expect("safe dirty close default", "Cancel", discardMenu().querySelector(".selected")?.textContent?.trim());
    await key("Escape");
    expect("cancel keeps modified tab", tabs[1], element(selectedTab).ariaLabel);
    focused(element(selectedTab));
    await key("Delete");
    await key("Enter");
    expect("default action keeps modified tab", tabs[1], element(selectedTab).ariaLabel);
    await key("Delete");
    await key("ArrowDown");
    expect("discard names document", true, discardMenu().querySelector(".selected")?.textContent?.includes(tabs[1]));
    await key("Enter");
    expect("closed modified tab", null, document.querySelector(`[data-tab-id="${tabs[1]}"]`));
    const remaining = element(selectedTab);
    expect("selection after modified close", tabs[2], remaining.ariaLabel);
    focused(remaining);
    expect("remaining editor tabs", split ? 1 : 2, document.querySelectorAll(`${active} [role=tab]`).length);
    tabPaint(remaining, tabs[2], true);
    const ready = element('.workbench-status-item[aria-label="Ready"]');
    await press(box(ready));
    expect("status click", "ready", invocations.shift());
    await key("End");
    focused(element('[aria-label="Customize Status Bar"].workbench-status-item'));
    await key("ArrowLeft");
    focused(element('[aria-label="Notification Center"].workbench-status-item'));
    await key("ArrowLeft");
    const summary = element('.workbench-status-item[aria-label="2 selected"]');
    const summaryBox = focused(summary);
    separate("status action and reading", box(ready), summaryBox);
    expect("status reading fits", true, summary.scrollWidth <= summary.clientWidth);
    if (width === widths[0]) {
      expect("compact status overflow", true, !!document.querySelector(".workbench-status-slot[inert] button"));
    }
    await key("Home");
    focused(ready);
    const anchor = box(element(".workbench-menubar-trigger"));
    await press(anchor);
    const popup = box(element(".workbench-menubar-dropdown"), false);
    measure("menu left", anchor.left, popup.left, fixture.anchorTolerancePx);
    measure("menu top", anchor.bottom, popup.top, fixture.anchorTolerancePx);
    await press(box(element(".workbench-menubar-dropdown .workbench-menu-item")));
    expect("menu click", menu.action, invocations.shift());
    if (width === splitWidth && metrics === fixture.standard) {
      const trigger = element(".workbench-menubar-trigger");
      trigger.scrollIntoView();
      expect("revealing a title control keeps the header fixed", anchor.top, box(trigger).top);
      store.addAction({
        id: "open-view", title: "Open View...", shortcut: "Ctrl+P",
        placements: [{ surface: "menubar.file", group: 0, order: -1 }],
      });
      trigger.click();
      const target = element(`[data-menu-id="${menu.action}"]`);
      const top = target.offsetTop;
      for (let frame = 0; frame < 3; frame++) {
        const { promise, resolve } = Promise.withResolvers<number>();
        requestAnimationFrame(resolve);
        await promise;
        expect("fitting the preceding label and shortcut keeps the next command in place", top, target.offsetTop);
      }
      shortcutBounds('[data-menu-id="open-view"]');
      measure("same row height with and without a shortcut", box(target).height,
        box(element('[data-menu-id="open-view"]')).height);
      store.addAction({
        id: "save-all", title: "Save a copy of the project and all its annotations in a new workspace folder",
        placements: [{ surface: "menubar.file", group: 0, order: 1 }],
      });
      await painted();
      const wrapped = element('[data-menu-id="save-all"]');
      expect("a command wider than the popup wraps", true, wrapped.offsetHeight > target.offsetHeight);
      await key("Escape");
    }
    if (metrics === fixture.standard) {
      setConfirm("save");
      await painted();
      box(element('[role="dialog"]'), false);
      const buttons = document.querySelectorAll<HTMLElement>(".wb-dialog-form .wb-view-action");
      expect("dialog action count", dialog.actions.length, buttons.length);
      const bounds: DOMRect[] = [];
      for (let i = buttons.length - 1; i >= 0; --i) {
        if (bounds.length) await key("Tab", { shift: true });
        expect("dialog action", true, buttons[i].textContent?.includes(dialog.actions[i].label));
        const rect = focused(buttons[i]);
        if (dialog.actions[i].destructive) {
          expect("warning description", "Destructive action", buttons[i].getAttribute("aria-description"));
          const warning = box(element('.wb-view-destructive [data-symbol="warning"]'), false);
          separate("warning and label", warning, box(element(".wb-view-destructive > span:last-child"), false));
        }
        for (const other of bounds) separate("dialog actions", rect, other);
        bounds.push(rect);
      }
      await key("Enter");
      expect("dialog Enter", "cancel", invocations.shift());
      setConfirm("discard");
      await painted();
      focused(element(".wb-dialog-form .wb-view-action:not(.wb-view-destructive)"));
      await key("Enter");
      expect("destructive primary is never implicit", "cancel", invocations.shift());
    }
    const gap = parseFloat(tokens.getPropertyValue("--space-icon"));
    const picker = () => box(element(".workbench-quick-pick"), false);
    store.openQuickAccess(">");
    await painted();
    const top = gap + (compact ? 0 : box(element(".workbench-titlebar"), false).bottom);
    measure("palette title clearance", top, picker().top);
    {
      const field = element(".workbench-quick-pick-input") as HTMLInputElement;
      const help = element(".workbench-quick-pick-help");
      separate("input and provider help", focused(field), box(help));
      expect("editable command prefix", ">", field.value);
      await key("Tab");
      focused(help);
      await key("Enter");
      measure("provider help title clearance", top, picker().top);
      focused(field);
      expect("help prefix", "?", field.value);
      await key("Backspace");
      measure("Quick Open title clearance", top, picker().top);
      expect("Quick Open prefix", "", field.value);
    }
    store.switchQuickPick(">");
    if (!compact) {
      store.setTitleBarHeightDp(28);
      measure("custom palette title clearance", gap + box(element(".workbench-titlebar"), false).bottom, picker().top);
      store.preferences.set("quickInput", "center");
      measure("centered palette", height / 2, picker().top + picker().height / 2);
      store.preferences.set("quickInput", "top");
      store.setZenMode(true);
      measure("zen palette top", gap, picker().top);
    }
    store.dismissQuickPick();
    if (width === splitWidth && metrics === fixture.standard) {
      store.showQuickPick({
        presentation: "Menu", placeholder: "File", empty: "No actions",
        items: [
          { id: "open", title: "Open", shortcut: "Ctrl+O", enabled: true },
          { id: "save", title: "Save", shortcut: "Ctrl+S", enabled: false },
          { id: "close", title: "Close", shortcut: "Ctrl+W", enabled: true },
        ],
        onAccept: (id) => invocations.push(id),
      });
      await document.defaultView!.workbenchTextReady!();
      for (const index of [0, 1, 2]) {
        shortcutBounds(`.workbench-menu [data-option-index="${index}"]`);
      }
      await key("Escape");
    }
    store.showQuickPick({
      presentation: "Search", placeholder: "Choose a record", empty: "No records",
      items: Array.from({ length: 49 }, (_, i) => ({
        id: String(i), title: `Record ${i}`, enabled: i % 24 === 0,
        checked: i === 0, shortcut: i === 0 ? "Ctrl+Shift+9" : undefined,
        disabledReason: i % 24 === 0 ? undefined : "Read only",
      })),
      onAccept: (id) => invocations.push(id),
    });
    await document.defaultView!.workbenchTextReady!();
    const checked = '.workbench-quick-pick-row[aria-checked="true"]';
    const mark = box(element(`${checked} .workbench-menu-check`), false);
    const caption = box(element(`${checked} .workbench-quick-pick-label`), false);
    const binding = shortcutBounds(checked);
    expect("check precedes label and shortcut", true, mark.right <= caption.left && caption.right <= binding.left);
    for (const [code, record] of [["PageDown", "24"], ["PageDown", "48"], ["PageUp", "24"]]) {
      await key(code);
      const row = element('.workbench-quick-pick-row[aria-selected="true"]');
      expect(`${code} skips disabled records`, `Record ${record}`, row.textContent);
      const bounds = box(row, false);
      const list = box(element(".workbench-quick-pick-results"), false);
      if (bounds.top < list.top - fixture.roundingPx || bounds.bottom > list.bottom + fixture.roundingPx) {
        fail(`${code} reveals the selected record`, list, bounds);
      }
    }
    await key("Escape");
    expect("unexpected invocations", 0, invocations.length);
  } finally {
    dispose();
  }
}

export async function check_chrome() {
  const original = [innerWidth, innerHeight, devicePixelRatio] as const;
  try {
    for (const width of widths) await exercise(width, 1, fixture.standard);
    for (const scale of fixture.scales) await exercise(splitWidth, scale, fixture.enlarged);
  } finally {
    await viewport(...original);
  }
}
