import { type Accessor, type Component, createEffect, createMemo, createSignal, on, onCleanup, Show } from "solid-js";
import { useViewer } from "../../session/ViewerContext.tsx";
import { useQuickPickHost } from "./quickPickHost.ts";
import { WorkbenchTitleBar } from "../../workbench/components/WorkbenchTitleBar.tsx";
import type { ActionPresentation } from "../../workbench/types.ts";
import WorkbenchDialog from "../../workbench/ui/WorkbenchDialog.tsx";
import HelpDialog from "../../workbench/ui/HelpDialog.tsx";
import { message, t } from "../../workbench/locale.ts";
import { DevSettingsPanel } from "./DevSettingsPanel.tsx";
import ThemeBrowserDialog from "./ThemeBrowserDialog.tsx";
import { createToolbarMenu, TitleActions, TitleToolbar, type ToolbarMenu } from "./TitleToolbar.tsx";

const layoutTools = ["local.layout.customize"];
const tools = [...layoutTools, "local.chrome.help", "local.settings", "local.chrome.theme"];

export interface TitleChrome {
  toolbarMenu: ToolbarMenu;
  toolbar: Accessor<ActionPresentation[]>;
  controls: Accessor<ActionPresentation[]>;
  galleryAction: Accessor<ActionPresentation | undefined>;
  Toolbar: Component<{ compact?: boolean; editor?: boolean }>;
}

export function createTitleChrome(editorSlot = true): TitleChrome {
  const store = useViewer().workbenchStore;
  const toolbarMenu = createToolbarMenu();
  // A maximized panel leaves just an editor tab strip. Keep the actions reachable in the title bar.
  const inEditor = createMemo(() => editorSlot && store.editorToolbar() &&
    !(store.selectedContainer("Panel") && store.panelExtent().maximized)
  );
  const toolbar = createMemo(() => store.titleBar().visible || store.editorToolbar() ? store.actionsAt("toolbar") : []);
  const galleryAction = createMemo(() => {
    if (!store.quickOpenCollection()) return;
    const action = store.describeAction("local.gallery.open");
    if (action) action.definition.shortcut ??= store.describeAction("local.quickOpen")?.definition.shortcut;
    return action;
  });
  const controls = createMemo(() => (store.editorToolbar() ? layoutTools : tools).flatMap((id) => {
    const action = store.describeAction(id);
    return action?.status.visible ? [action] : [];
  }));
  const Toolbar: TitleChrome["Toolbar"] = (props) => (
    <Show when={!!props.editor === inEditor()}>
      <TitleToolbar
        menu={toolbarMenu} actions={toolbar()} controls={controls()} gallery={galleryAction()}
        compact={props.compact} editor={props.editor}
      />
    </Show>
  );
  return { toolbarMenu, toolbar, galleryAction, controls, Toolbar };
}

export function TopPanel(props: { compact?: boolean; chrome?: TitleChrome }) {
  const viewer = useViewer();
  const store = viewer.workbenchStore;
  const showControls = () => viewer.messageSource === "websocket";
  const menuControls = () => showControls() && store.menuControls();
  const { toolbarMenu, toolbar, galleryAction, controls, Toolbar } = props.chrome ?? createTitleChrome(false);
  const [activeModal, setActiveModal] = createSignal<"developer" | "theme" | "help" | null>(null);
  const closeModal = () => setActiveModal(null);

  onCleanup(store.registerLocalAction(
    { id: "local.chrome.help", title: message("Help"), shortcut: "Shift+/",
      placements: [{ surface: "menubar.help", group: 0, order: 0 }] },
    () => setActiveModal("help"),
  ));
  onCleanup(store.registerLocalAction(
    { id: "local.chrome.theme", title: message("Theme"), category: message("Preferences"),
      placements: [{ surface: "menubar.help", group: 1, order: 0 }] },
    () => setActiveModal("theme"),
  ));
  if (showControls()) {
    const hasAgent = createMemo(() => viewer.layer1State.agentSnapshot() !== null);
    createEffect(on(hasAgent, store.enableAgent));
    onCleanup(store.registerLocalAction(
      { id: "local.chrome.developer", title: message("Developer Settings"), category: message("Preferences"),
        placements: [{ surface: "menubar.help", group: 1, order: 1 }] },
      () => setActiveModal("developer"),
    ));
    useQuickPickHost(viewer);
  }
  onCleanup(store.registerLocalAction(
    { id: "local.toolbar.customize", title: message("Customize Toolbar"), category: message("View"),
      placements: [{ surface: "menubar.view", group: 4, order: 1 }] },
    () => {
      if (store.editorToolbar()) toolbarMenu.setPage("local.toolbar.customize");
      toolbarMenu.open();
    },
    () => ({ visible: showControls() || hasWorkbenchTitleBar() }),
  ));
  onCleanup(store.registerLocalAction(
    { id: "local.toolbar.reset", title: message("Reset Toolbar"), category: message("View"), placements: [] },
    () => store.preferences.setEffective("hiddenTools", []),
    () => ({ enabled: store.preferences.values().hiddenTools.length > 0 }),
  ));

  const hasWorkbenchTitleBar = () => {
    const tb = store.titleBar();
    return tb.visible &&
      (store.editorToolbar() || tb.commandCenter || tb.layoutControls || tb.menus.length > 0 ||
        tb.appIcon.length > 0 || tb.title.length > 0 || toolbar().length > 0);
  };

  return (
    <>
      <Show when={showControls() || hasWorkbenchTitleBar()}>
        <WorkbenchTitleBar
          store={store}
          compact={props.compact}
          menuControls={menuControls()}
          toolbarMenu={toolbarMenu}
          quickOpenAction={galleryAction()}
          leftSlot={
            <Show when={!props.compact}>
              <Toolbar />
            </Show>
          }
          rightSlot={
            <Show
              when={props.compact}
              fallback={
                <Show when={!menuControls() || store.editorToolbar()}>
                  <div class="workbench-titlebar-slot">
                    <TitleActions actions={controls()} />
                  </div>
                </Show>
              }
            >
              <Toolbar compact />
            </Show>
          }
        />
      </Show>

      <Show when={activeModal() === "developer"}>
        <WorkbenchDialog
          open
          onOpenChange={(open) => {
            if (!open) closeModal();
          }}
          size="sm"
        >
          <WorkbenchDialog.Header>
            <WorkbenchDialog.Title>{t("Developer Settings")}</WorkbenchDialog.Title>
            <WorkbenchDialog.CloseButton />
          </WorkbenchDialog.Header>
          <WorkbenchDialog.Body>
            <DevSettingsPanel
              devSettingsStore={viewer.devSettingsStore}
              serverUrl={viewer.serverUrl}
              setServerUrl={viewer.setServerUrl}
              show3DSettings={store.primaryViewportEnabled()}
            />
          </WorkbenchDialog.Body>
        </WorkbenchDialog>
      </Show>

      <Show when={activeModal() === "theme"}>
        <ThemeBrowserDialog
          open
          onOpenChange={(open) => {
            if (!open) closeModal();
          }}
        />
      </Show>

      <Show when={activeModal() === "help"}>
        <HelpDialog
          close={closeModal}
          store={store}
          live={viewer.websocketConnected() && viewer.layer1SessionActive()}
          timeline={viewer.timelineOverlayController() && (
              (store.hasView("timeline") && store.viewKinds().timeline === "custom") ||
              (store.primaryViewportEnabled() && viewer.timelinePanelOpen())
            )
            ? viewer.timelineOverlayController()?.deleteLaneSegment ? "segments" : "playback"
            : undefined}
        />
      </Show>
    </>
  );
}
