import { DropdownMenu } from "@kobalte/core/dropdown-menu";
import { createSignal } from "solid-js";
import { render } from "solid-js/web";
import { NotificationContainer } from "../src/app/chrome/NotificationContainer.tsx";
import { CollectionView } from "../src/modules/scene/CollectionView.tsx";
import { ViewerProvider, useWorkbenchStore } from "../src/session/ViewerContext.tsx";
import {
  type NotificationContextValue,
  NotificationProvider,
  useNotifications,
} from "../src/session/stores/NotificationProvider.tsx";
import { ThemeProvider, useTheme } from "../src/theme/ThemeProvider.tsx";
import type { ThemeContextValue } from "../src/theme/types.ts";
import { VSCODE_BUILTIN_THEMES } from "../src/theme/generated/vscodeBuiltinThemes.generated.ts";
import { WorkbenchSettings } from "../src/workbench/WorkbenchSettings.tsx";
import { WorkbenchEditorArea } from "../src/workbench/components/WorkbenchEditorArea.tsx";
import { loadTextEngine } from "../src/workbench/typography/engine.ts";
import { useWorkbenchAppearance } from "../src/workbench/workbenchAppearance.ts";
import { settings, type WorkbenchPreferences } from "../src/workbench/workbenchPreferences.ts";
import type { WorkbenchStore } from "../src/workbench/workbenchStore.ts";
import { key, painted, reducedMotion, viewport } from "./workbenchBrowser.ts";

function element(selector: string) {
  const node = document.querySelector<HTMLElement>(selector);
  if (!node || !node.getBoundingClientRect().height) {
    throw new Error(`Web appearance: missing visible ${selector}`);
  }
  return node;
}

function near(label: string, actual: number, expected: number, tolerance = 0.05) {
  if (!(Math.abs(actual - expected) <= tolerance)) {
    throw new Error(`Web ${label}: expected ${expected} ±${tolerance}, got ${actual}`);
  }
}

function still(selector: string) {
  const node = element(selector);
  if (node.getAnimations({ subtree: true }).length || getComputedStyle(node).animationName !== "none") {
    throw new Error(`Web A05: ${selector} is still moving`);
  }
}

const glyphRun = "IIIIIIIIII";
const insetRun = "Image width 132 µm";

async function checkInsetText(prefs: WorkbenchPreferences) {
  const engine = await loadTextEngine();
  const original = [innerWidth, innerHeight, devicePixelRatio] as const;
  const field = element(".workbench-inspector .workbench-property-input");
  const choice = element(".workbench-inspector .workbench-property-select");
  const hint = element(".workbench-inspector-caption");
  const tokens = getComputedStyle(document.documentElement);
  const metric = (name: string) => Number.parseFloat(tokens.getPropertyValue(name));
  try {
    // Measure the painted advance as well as the editing font. CSS alone
    // cannot tell whether the rasterizer dropped a pixel at an integral em.
    for (const [zoom, text, dpr, bodyPx, hintPx] of [
      [1, 1, 1, 13, 11],
      [1.5, 1, 1, 19, 17],
      [1, 1.3, 1, 17, 14],
      [1, 1, 1.5, 19, 17],
      [1.5, 1.1, 1.5, 31, 28],
      [0.9, 0.9, 1.5, 15, 13],
    ] as const) {
      prefs.set("zoom", zoom);
      prefs.set("textSize", text);
      if (dpr !== devicePixelRatio) await viewport(original[0], original[1], dpr);
      await document.defaultView!.workbenchTextReady!();
      const label = `inset ${zoom}× zoom, ${text}× text, ${dpr}× display`;
      for (const node of [field, choice, hint]) {
        const style = getComputedStyle(node);
        const title = `${label} ${node.className}`;
        const caption = node === hint;
        const px = caption ? hintPx : bodyPx;
        const ink = caption ? getComputedStyle(node, "::before") : style;
        near(`${title} advance`, Number.parseFloat(ink.backgroundSize) * dpr,
          engine.measure(insetRun, { px, weight: 400, spacing: 0 }));
        if (caption) {
          near(`${title} line`, Number.parseFloat(style.lineHeight), metric("--line-badge"));
        } else {
          near(`${title} editing font`, Number.parseFloat(style.fontSize), metric("--font-body"));
          near(`${title} height`, node.getBoundingClientRect().height, metric("--size-input"));
        }
      }
    }
  } finally {
    prefs.reset("zoom");
    prefs.reset("textSize");
    if (devicePixelRatio !== original[2]) await viewport(...original);
  }
}

async function checkChromeAdvances(prefs: WorkbenchPreferences, theme: ThemeContextValue) {
  if (!navigator.platform.startsWith("Win") ||
    !matchMedia("screen and (max-resolution: 2dppx) and (forced-colors: none) and (not (prefers-contrast: more))").matches ||
    !CSS.supports("font-variation-settings", '"GRID" round(nearest, calc(1em / 1px), 1)')) return;

  const range = document.createRange();
  const command = ".workbench-command-center-label";
  const tab = '.workbench-editor-tab-label[aria-selected="true"] .workbench-icon-label';
  function measure(selector: string, expected?: number) {
    const node = element(selector);
    const size = Number.parseFloat(getComputedStyle(node).fontSize);
    range.selectNodeContents(node);
    // Plex I advances 400/1000 em. Only retained text rounds each glyph before summing.
    near(`${document.documentElement.dataset.vscodeThemeKind} ${selector} at ${size}px`,
      range.getBoundingClientRect().width, expected ?? 4 * size, 0.15);
  }

  measure(tab); // High contrast keeps the unmodified face.
  measure(command);
  for (const palette of [VSCODE_BUILTIN_THEMES.dark2026, VSCODE_BUILTIN_THEMES.light2026]) {
    theme.loadVSCodeTheme(JSON.stringify(palette));
    await document.fonts.ready;
    measure(".workbench-sidebar-title", 40);
    const style = getComputedStyle(element(command));
    near("command center body size", parseFloat(style.fontSize), parseFloat(style.getPropertyValue("--font-body")));
    measure(command, 50);
    measure(tab, 50);
    measure(".workbench-menubar-trigger");
    prefs.set("zoom", 1.5);
    measure(".workbench-sidebar-title", 60); // 16px retained caption
    measure(command, 80);
    measure(tab, 80); // 19px retained body
    prefs.set("zoom", 0.9);
    measure(command, 50 * 11.7 / 12);
    measure(tab, 50 * 11.7 / 12); // 11.7px uses the 12px advances without changing the em.
    prefs.reset("zoom");
  }
  theme.clearVSCodeTheme();
}

function checkHostAppearance(
  prefs: WorkbenchPreferences,
  theme: ThemeContextValue,
  switchHost: (scope: string) => void,
  baseFont: number,
) {
  const hosts = [
    {
      scope: "appearance-contract/review",
      user: { zoom: 1.2, textSize: 1.1, density: "default", reducedMotion: false, signals: true },
      workspace: { zoom: 0.8, textSize: 0.9, density: "compact", reducedMotion: true, signals: false },
      theme: VSCODE_BUILTIN_THEMES.light2026,
    },
    {
      scope: "appearance-contract/analysis",
      user: { zoom: 0.9, textSize: 1.2, density: "compact", reducedMotion: true, signals: false },
      workspace: { zoom: 1.3, textSize: 1.1, density: "default", reducedMotion: false, signals: true },
      theme: VSCODE_BUILTIN_THEMES.dark2026,
    },
  ] as const;
  type Host = typeof hosts[number];
  const keys = ["zoom", "textSize", "density", "reducedMotion", "signals"] as const;
  const row = element(".workbench-list-row");
  const editor = element(".workbench-editor-area");
  const color = document.createElement("span").style;
  function check(host: Host, stage: "fresh" | "user" | "workspace") {
    const label = `${host.scope} ${stage}`;
    const user = stage === "fresh" ? undefined : host.user;
    const workspace = stage === "workspace" ? host.workspace : undefined;
    const effective = workspace ?? user;
    for (const key of keys) {
      if (prefs.scoped("user")[key] !== user?.[key] ||
        prefs.scoped("workspace")[key] !== workspace?.[key] ||
        (effective && prefs.values()[key] !== effective[key])) {
        throw new Error(`Web ${label}: incorrect ${key} scope or effective value`);
      }
    }
    near(`${label} font`, Number.parseFloat(getComputedStyle(row).fontSize),
      effective ? baseFont * effective.zoom * effective.textSize : baseFont);
    if (effective && document.documentElement.hasAttribute("data-workbench-reduced-motion") !== effective.reducedMotion) {
      throw new Error(`Web ${label}: wrong motion preference applied`);
    }
    const expected = user ? host.theme : VSCODE_BUILTIN_THEMES.highContrastDark;
    color.backgroundColor = expected.colors["editor.background"];
    if (theme.appearanceStatus().source !== (user ? "user-preference" : "server-default") ||
      getComputedStyle(editor).backgroundColor !== color.backgroundColor) {
      throw new Error(`Web ${label}: expected ${expected.label} editor background`);
    }
  }
  // The browser gate runs from a file URL in its own temporary Chromium profile.
  // Keep the switch synchronous and remove only storage created by this case.
  const existingKeys = new Set(Object.keys(localStorage));
  try {
    for (const host of hosts) {
      switchHost(host.scope);
      check(host, "fresh");
      theme.loadVSCodeTheme(JSON.stringify(host.theme));
      for (const key of keys) prefs.set(key, host.user[key], "user");
      check(host, "user");
      for (const key of keys) prefs.set(key, host.workspace[key], "workspace");
      check(host, "workspace");
    }
    for (const host of hosts) {
      switchHost(host.scope);
      check(host, "workspace");
      for (const key of keys) prefs.reset(key, "workspace");
      check(host, "user");
    }
  } finally {
    for (const key of Object.keys(localStorage)) {
      if (!existingKeys.has(key)) localStorage.removeItem(key);
    }
  }
}

export async function check_appearance() {
  const [completed, setCompleted] = createSignal(1);
  const [menu, setMenu] = createSignal(false);
  const [scope, setScope] = createSignal<string>();
  let store!: WorkbenchStore;
  let theme!: ThemeContextValue;
  let notices!: NotificationContextValue;
  function Surface() {
    store = useWorkbenchStore();
    theme = useTheme();
    notices = useNotifications();
    useWorkbenchAppearance(store);
    store.openEditorTab({ id: "data", title: glyphRun, kind: "collection", icon: "search" });
    store.setViewport2d({
      map: {
        viewId: "map", revision: 1, activeTool: "select", layers: [], vectors: [],
        unitName: "px", unitsPerWorld: 1,
        camera: { centerX: 0, centerY: 0, planeZ: 0, planeT: 0, zoom: 2.5, rotationDeg: 0 },
      },
    });
    return (
      <>
        <WorkbenchEditorArea
          store={store}
          viewport={null}
          renderTab={() => (
            <>
              <div class="app-workspace-area--inset-sidebars">
                <div class="workbench-inspector">
                  <input class="workbench-property-input" aria-label="Name" value={insetRun} />
                  <div class="workbench-inspector-choice">
                    <select class="workbench-property-select" aria-label="Measurement">
                      <option>{insetRun}</option>
                    </select>
                  </div>
                  <div class="workbench-inspector-caption">{insetRun}</div>
                </div>
              </div>
              <CollectionView collection={{
                id: "data", label: "Data", state: "Ready",
                rows: [{
                  id: "one", title: "$(search) Objects", depth: 0,
                  progress: { completed: completed(), total: 4 },
                }],
              }} />
              <DropdownMenu open={menu()} onOpenChange={setMenu}>
                <DropdownMenu.Trigger class="rvis-button-base">Options</DropdownMenu.Trigger>
                <DropdownMenu.Portal>
                  <DropdownMenu.Content class="vscode-menu-content">
                    <DropdownMenu.Item class="vscode-menu-item">Show data</DropdownMenu.Item>
                  </DropdownMenu.Content>
                </DropdownMenu.Portal>
              </DropdownMenu>
              <div class="workbench-sidebar-title" role="heading" aria-level={2}>{glyphRun}</div>
              <div class="workbench-titlebar workbench-titlebar--menu-controls">
                <div class="workbench-menubar">
                  <div class="workbench-menubar-entry">
                    <button type="button" class="workbench-menubar-trigger">{glyphRun}</button>
                  </div>
                </div>
                <button type="button" class="workbench-command-center">
                  <span class="workbench-command-center-label">{glyphRun}</span>
                </button>
              </div>
            </>
          )}
        />
        <NotificationContainer />
        <WorkbenchSettings store={store} />
      </>
    );
  }
  const dispose = render(() => (
    <ThemeProvider
      initialVSCodeTheme={JSON.stringify(VSCODE_BUILTIN_THEMES.highContrastDark)}
      appearanceStorageScope={scope()}
      persistAppearance={!!scope()}
    >
      <ViewerProvider messageSource="standalone">
        <NotificationProvider><Surface /></NotificationProvider>
      </ViewerProvider>
    </ThemeProvider>
  ), document.getElementById("root")!);
  try {
    await reducedMotion(false);
    await document.fonts.ready;
    const prefs = store.preferences;
    await checkChromeAdvances(prefs, theme);
    await checkInsetText(prefs);
    const row = element(".workbench-list-row");
    const tab = element('.workbench-editor-tab:has(> [role="tab"][aria-selected="true"])');
    const control = element(".rvis-button-base");
    const fontSize = () => Number.parseFloat(getComputedStyle(row).fontSize);
    const body = fontSize();
    const samples = [row, tab, control].map((node) => ({ node, height: node.offsetHeight }));
    prefs.set("density", "compact");
    const target = Number.parseFloat(getComputedStyle(row).getPropertyValue("--size-pointer-target"));
    for (const { node, height } of samples) {
      if (node.offsetHeight >= height) throw new Error(`Web A01: ${node.className} not compact`);
      if (node.offsetHeight < target) throw new Error(`Web A01: ${node.className} below pointer target`);
    }
    near("A01 density must not reduce text", fontSize(), body);
    prefs.set("density", "default");
    for (const { node, height } of samples) {
      near(`A01 restore ${node.className}`, node.offsetHeight, height);
    }

    row.focus();
    for (const [shortcut, scale] of [
      ["=", 1.1], ["-", 1], ["-", 0.9], ["0", 1],
    ] as const) {
      await key(shortcut, { ctrl: true });
      near(`A02 Ctrl+${shortcut} text`, fontSize(), body * scale);
      for (const { node, height } of samples) {
        near(`A02 Ctrl+${shortcut} ${node.className}`, node.offsetHeight, height * scale, 0.51);
      }
      near(`A02 Ctrl+${shortcut} camera`, store.viewport2d().map.camera.zoom, 2.5);
    }

    prefs.set("density", "compact");
    const icon = element(".workbench-collection-title .workbench-icon");
    for (const zoom of [0.8, 1.5, 1.75, 2]) {
      prefs.set("zoom", zoom);
      for (const { value: text } of settings.textSize.choices) {
        prefs.set("textSize", text);
        const label = `A03 at ${zoom}× zoom, ${text}× text`;
        near(label, fontSize(), body * text * zoom);
        const r = row.getBoundingClientRect();
        const i = icon.getBoundingClientRect();
        near(`${label} icon center`, i.y + i.height / 2, r.y + r.height / 2, 0.6);
        if (i.height > r.height || Number.parseFloat(getComputedStyle(row).lineHeight) < fontSize()) {
          throw new Error(`Web ${label}: icon or line does not fit`);
        }
        for (const node of [row, control, element('[role="tab"][aria-selected="true"]')]) {
          if (node.scrollHeight > node.clientHeight + 1 || node.scrollWidth > node.clientWidth + 1) {
            throw new Error(`Web ${label}: ${node.className} clipped`);
          }
        }
      }
    }

    const notice = {
      id: "data", title: "Import", message: "Objects", color: "blue", loading: true,
      withCloseButton: true, autoClose: false,
    } as const;
    notices.show(notice);
    const spinner = ".workbench-toast [role=progressbar]";
    for (const system of [true, false]) {
      prefs.set("reducedMotion", false);
      if (!system) await reducedMotion(false);
      if (!element(spinner).getAnimations().length) throw new Error("Web A05: motion did not resume");
      if (system) await reducedMotion(true);
      else prefs.set("reducedMotion", true);
      setMenu(true);
      await painted();
      still(".vscode-menu-content");
      still(".workbench-toast");
      still(".workbench-collection-progress");
      const loading = element(spinner);
      const feedback = (loading.textContent ?? "") + getComputedStyle(loading, "::before").content;
      if (!feedback.includes("Loading")) throw new Error("Web A05: missing static loading feedback");
      setMenu(false);
      await painted();

      store.invokeAction("local.notifications.show");
      await painted();
      still(".rvis-dialog-overlay");
      still(".rvis-dialog-content");
      const dialog = element(".rvis-dialog-content").getBoundingClientRect();
      near("A02 dialog center", dialog.x + dialog.width / 2, globalThis.innerWidth / 2, 1);
      if (system) {
        await key("-", { ctrl: true });
        await painted();
        const smaller = element(".rvis-dialog-content").getBoundingClientRect();
        near("A02 resized dialog center", smaller.x + smaller.width / 2, globalThis.innerWidth / 2, 1);
        near("A02 dialog zoom", Number.parseFloat(getComputedStyle(element(".rvis-dialog-title")).fontSize),
          body * 1.3 * 1.75);
        await key("=", { ctrl: true });
        await key("Escape");
        await painted();
      }
    }
    setCompleted(3);
    const bar = element(".workbench-collection-progress");
    const fill = element(".workbench-collection-progress > span");
    near("A05 progress update", fill.offsetWidth / bar.offsetWidth, 0.75, 0.005);
    notices.update({ ...notice, title: "Complete", loading: false });
    if (element(".workbench-toast-title").textContent !== "Complete" || document.querySelector(spinner)) {
      throw new Error("Web A05: notification did not leave its loading state");
    }
    await key("Escape");
    await painted();
    checkHostAppearance(prefs, theme, setScope, body);
  } finally {
    dispose();
    await reducedMotion(undefined);
  }
}
