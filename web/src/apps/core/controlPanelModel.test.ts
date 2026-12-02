import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  addGuiComponent,
  batchAddGuiComponents,
  controlPanelAppearanceDefaultsFromThemeConfiguration,
  controlPanelChromeConfigFromThemeConfiguration,
  type ControlPanelServerState,
  createDefaultControlPanelAppearanceDefaults,
  createDefaultControlPanelChromeConfig,
  createDefaultThemeConfiguration,
  createInitialControlPanelClientState,
  createInitialControlPanelServerState,
  type GuiComponentMessage,
  removeGuiComponent,
  resetControlPanelState,
  updateGuiComponentProps,
} from "./controlPanelModel.ts";

function makeComponent(overrides: {
  uuid?: string;
  containerUuid?: string;
  order?: number;
  value?: unknown;
  visible?: boolean;
} = {}): GuiComponentMessage {
  const {
    uuid = "component-1",
    containerUuid = "root",
    order = 1,
    value = "before",
    visible = true,
  } = overrides;

  return {
    type: "GuiTextMessage",
    uuid,
    container_uuid: containerUuid,
    value,
    props: {
      order,
      visible,
    },
  } as unknown as GuiComponentMessage;
}

Deno.test("addGuiComponent creates dynamic containers and increments only affected versions", () => {
  const state = createInitialControlPanelServerState();

  addGuiComponent(state, makeComponent({ uuid: "root-1" }));
  assertEquals(state.guiConfigFromUuid["root-1"]?.uuid, "root-1");
  assertEquals(state.containerVersion.root, 1);
  assertEquals(state.containerVersion.left_panel, 0);

  addGuiComponent(
    state,
    makeComponent({ uuid: "dynamic-1", containerUuid: "toolbar_panel" }),
  );
  assertEquals(state.guiUuidSetFromContainerUuid.toolbar_panel, {
    "dynamic-1": true,
  });
  assertEquals(state.containerVersion.toolbar_panel, 1);
  assertEquals(state.containerVersion.root, 1);
});

Deno.test("batchAddGuiComponents increments once per container and updates do not bump structure versions", () => {
  const state = createInitialControlPanelServerState();

  batchAddGuiComponents(state, [
    makeComponent({ uuid: "root-1", containerUuid: "root", order: 1 }),
    makeComponent({ uuid: "root-2", containerUuid: "root", order: 2 }),
    makeComponent({ uuid: "left-1", containerUuid: "left_panel", order: 1 }),
  ]);

  assertEquals(state.containerVersion.root, 1);
  assertEquals(state.containerVersion.left_panel, 1);

  const unknownProperties: string[] = [];
  const rootVersionBeforeUpdate = state.containerVersion.root;
  const updated = updateGuiComponentProps(
    state,
    "root-1",
    {
      value: "after",
      visible: false,
      unknown_prop: 123,
    },
    {
      unknownProperty: (uuid, key) => {
        unknownProperties.push(`${uuid}:${key}`);
      },
    },
  );

  assertEquals(updated, true);
  assertEquals(
    (state.guiConfigFromUuid["root-1"] as { value?: unknown }).value,
    "after",
  );
  assertEquals(
    (
      state.guiConfigFromUuid["root-1"] as {
        props: { visible?: boolean };
      }
    ).props.visible,
    false,
  );
  assertEquals(unknownProperties, ["root-1:unknown_prop"]);
  assertEquals(state.containerVersion.root, rootVersionBeforeUpdate);

  const missingComponents: string[] = [];
  const missing = updateGuiComponentProps(
    state,
    "missing",
    { value: "ignored" },
    {
      missingComponent: (uuid) => {
        missingComponents.push(uuid);
      },
    },
  );
  assertEquals(missing, false);
  assertEquals(missingComponents, ["missing"]);
});

Deno.test("removeGuiComponent and resetControlPanelState clear structure while preserving server-owned non-structural fields", () => {
  const state = createInitialControlPanelServerState();
  state.label = "Controls";
  state.chrome = controlPanelChromeConfigFromThemeConfiguration({
    type: "ThemeConfigurationMessage",
    titlebar_content: null,
    show_share_button: false,
    left_panel_visible: false,
    left_panel_width: "small",
    right_panel_visible: true,
    right_panel_layout: "fixed",
    right_panel_width: "large",
    top_panel_visible: true,
    vscode_theme: null,
    page_title: "Custom Viewer",
    show_hover_info: false,
  });
  state.appearanceDefaults = {
    vscodeThemeJson:
      '{"name":"Server Theme","type":"dark","colors":{"editor.background":"#111111"}}',
  };
  state.modals.push({ uuid: "modal-1" } as never);

  addGuiComponent(
    state,
    makeComponent({ uuid: "root-1", containerUuid: "root" }),
  );
  addGuiComponent(
    state,
    makeComponent({ uuid: "dynamic-1", containerUuid: "toolbar_panel" }),
  );

  const removed = removeGuiComponent(state, "root-1");
  assertEquals(removed, true);
  assertEquals(state.guiConfigFromUuid["root-1"], undefined);
  assertEquals(state.containerVersion.root, 2);

  resetControlPanelState(state);

  assertEquals(state.guiConfigFromUuid, {});
  assertEquals(state.guiOrderFromUuid, {});
  assertEquals(state.guiUuidSetFromContainerUuid.toolbar_panel, undefined);
  assertEquals(state.containerVersion.root, 3);
  assertEquals(state.modals, []);
  assertEquals(state.label, "Controls");
  assertEquals(state.chrome.pageTitle, "Custom Viewer");
  assertEquals(
    state.appearanceDefaults.vscodeThemeJson,
    '{"name":"Server Theme","type":"dark","colors":{"editor.background":"#111111"}}',
  );
});

Deno.test("createInitialControlPanelClientState initializes panel-local defaults", () => {
  const state = createInitialControlPanelClientState();

  assertEquals(state.leftPanelActiveContainerUuid, null);
  assertEquals(state.leftPanelAutoHide, false);
  assertEquals(state.leftPanelVisible, true);
});

Deno.test("createInitialControlPanelServerState provides default chrome config and server appearance defaults", () => {
  const state = createInitialControlPanelServerState();

  assertEquals(state.chrome, createDefaultControlPanelChromeConfig());
  assertEquals(
    state.appearanceDefaults,
    createDefaultControlPanelAppearanceDefaults(),
  );
});

Deno.test("theme configuration helpers split chrome config from appearance defaults", () => {
  const themeMessage = {
    type: "ThemeConfigurationMessage",
    titlebar_content: null,
    show_share_button: false,
    left_panel_visible: false,
    left_panel_width: "small",
    right_panel_visible: true,
    right_panel_layout: "fixed",
    right_panel_width: "large",
    top_panel_visible: true,
    vscode_theme:
      '{"name":"App Default","type":"light","colors":{"editor.background":"#ffffff"}}',
    page_title: "Custom Viewer",
    show_hover_info: true,
  } as const;

  assertEquals(controlPanelChromeConfigFromThemeConfiguration(themeMessage), {
    titlebarContent: null,
    showShareButton: false,
    leftPanelVisible: false,
    leftPanelWidth: "small",
    rightPanelVisible: true,
    rightPanelLayout: "fixed",
    rightPanelWidth: "large",
    topPanelVisible: true,
    pageTitle: "Custom Viewer",
    showHoverInfo: true,
  });
  assertEquals(
    controlPanelAppearanceDefaultsFromThemeConfiguration(themeMessage),
    {
      vscodeThemeJson:
        '{"name":"App Default","type":"light","colors":{"editor.background":"#ffffff"}}',
    },
  );
  assertEquals(
    createDefaultThemeConfiguration().type,
    "ThemeConfigurationMessage",
  );
});
