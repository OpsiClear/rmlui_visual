/**
 * ControlPanel App - GUI controls panel.
 *
 * Hybrid execution: server state owns GUI structure and values, while client
 * state owns local left-panel selection and visibility.
 *
 * ## State Architecture
 *
 * This app manages all GUI component state using SolidJS fine-grained reactivity.
 * The key pattern is `containerVersion` - a per-container version counter that
 * enables efficient re-renders:
 *
 * - containerVersion increments on ADD/REMOVE (structure changes)
 * - containerVersion does NOT increment on value/prop updates
 * - Components watch their specific config for value changes
 * - Containers watch containerVersion for list changes
 *
 * This enables O(1) updates for value changes while still supporting
 * efficient list re-renders when structure changes.
 *
 * @see ../index.ts for app system documentation
 */

import { defineApp } from "../types.ts";
import type {
  GuiCloseModalMessage,
  GuiModalMessage,
  GuiUpdateMessage,
  ResetGuiMessage,
  SetGuiPanelLabelMessage,
  ThemeConfigurationMessage,
} from "../../WebsocketMessages.ts";
import {
  addGuiComponent,
  controlPanelAppearanceDefaultsFromThemeConfiguration,
  controlPanelChromeConfigFromThemeConfiguration,
  type ControlPanelServerState,
  createInitialControlPanelClientState,
  createInitialControlPanelServerState,
  removeGuiComponent,
  resetControlPanelState,
  updateGuiComponentProps,
} from "./controlPanelModel.ts";

export type {
  ControlPanelClientState,
  ControlPanelServerState,
  GuiComponentMessage,
} from "./controlPanelModel.ts";

// =============================================================================
// Types
// =============================================================================

export interface ControlPanelConfig {
  visible?: boolean;
  position?: "left" | "right";
  width?: number;
}

const controlPanelComposition = {
  client: {
    initial: createInitialControlPanelClientState(),
  },
  server: {
    fallback: createInitialControlPanelServerState(),

    handlers: {
      // =====================================================================
      // Component Add Handlers (33 types, all use shared handler)
      // =====================================================================
      GuiFolderMessage: addGuiComponent,
      GuiMarkdownMessage: addGuiComponent,
      GuiHtmlMessage: addGuiComponent,
      GuiProgressBarMessage: addGuiComponent,
      GuiPlotlyMessage: addGuiComponent,
      GuiUplotMessage: addGuiComponent,
      GuiImageMessage: addGuiComponent,
      GuiTabGroupMessage: addGuiComponent,
      GuiButtonMessage: addGuiComponent,
      GuiUploadButtonMessage: addGuiComponent,
      GuiSliderMessage: addGuiComponent,
      GuiMultiSliderMessage: addGuiComponent,
      GuiNumberMessage: addGuiComponent,
      GuiRgbMessage: addGuiComponent,
      GuiRgbaMessage: addGuiComponent,
      GuiCheckboxMessage: addGuiComponent,
      GuiToggleButtonMessage: addGuiComponent,
      GuiListMessage: addGuiComponent,
      GuiTableMessage: addGuiComponent,
      GuiVector2Message: addGuiComponent,
      GuiVector3Message: addGuiComponent,
      GuiTextMessage: addGuiComponent,
      GuiDropdownMessage: addGuiComponent,
      GuiButtonGroupMessage: addGuiComponent,
      GuiMenuMessage: addGuiComponent,
      GuiActivityBarItemMessage: addGuiComponent,
      GuiRadioMessage: addGuiComponent,
      GuiDateMessage: addGuiComponent,
      GuiTreeMessage: addGuiComponent,
      GuiFileBrowserMessage: addGuiComponent,
      GuiLabelMessage: addGuiComponent,
      GuiLogMessage: addGuiComponent,
      GuiSeparatorMessage: addGuiComponent,
      GuiStatusMessage: addGuiComponent,

      // =====================================================================
      // Toolbar Component Handlers
      // =====================================================================
      GuiToolbarContainerMessage: addGuiComponent,
      GuiToolbarIconButtonMessage: addGuiComponent,
      GuiToolbarSeparatorMessage: addGuiComponent,
      GuiToolbarDropdownMessage: addGuiComponent,

      // =====================================================================
      // Update/Remove Handlers
      // =====================================================================
      GuiUpdateMessage: (
        state: ControlPanelServerState,
        msg: GuiUpdateMessage,
      ) => {
        updateGuiComponentProps(state, msg.uuid, msg.updates, {
          missingComponent: (uuid) => {
            console.warn(
              `[ControlPanelApp] GuiUpdateMessage: Component '${uuid}' not found`,
            );
          },
          unknownProperty: (uuid, key) => {
            console.warn(
              `[ControlPanelApp] GuiUpdateMessage: Unknown property '${key}' on component '${uuid}'`,
            );
          },
        });
      },
      GuiRemoveMessage: (
        state: ControlPanelServerState,
        msg: { uuid: string },
      ) => {
        removeGuiComponent(state, msg.uuid);
      },

      // =====================================================================
      // Modal Handlers
      // =====================================================================
      GuiModalMessage: (
        state: ControlPanelServerState,
        msg: GuiModalMessage,
      ) => {
        // Publish a fresh array so modal list consumers react to appended dialogs.
        state.modals = [...state.modals, msg];
      },

      GuiCloseModalMessage: (
        state: ControlPanelServerState,
        msg: GuiCloseModalMessage,
      ) => {
        state.modals = state.modals.filter((m) => m.uuid !== msg.uuid);
      },

      // =====================================================================
      // Theme and Label Handlers
      // =====================================================================
      ThemeConfigurationMessage: (
        state: ControlPanelServerState,
        msg: ThemeConfigurationMessage,
      ) => {
        state.chrome = controlPanelChromeConfigFromThemeConfiguration(msg);
        state.appearanceDefaults =
          controlPanelAppearanceDefaultsFromThemeConfiguration(msg);
        // Update page title
        if (msg.page_title) {
          document.title = msg.page_title;
        }
      },

      SetGuiPanelLabelMessage: (
        state: ControlPanelServerState,
        msg: SetGuiPanelLabelMessage,
      ) => {
        state.label = msg.label ?? "";
      },

      // =====================================================================
      // Reset Handler
      // =====================================================================
      ResetGuiMessage: (
        state: ControlPanelServerState,
        _msg: ResetGuiMessage,
      ) => {
        resetControlPanelState(state);
      },
    },
  },
};

// =============================================================================
// App Definition
// =============================================================================

export const ControlPanelApp = defineApp({
  id: "core.control-panel",
  displayName: "Control Panel",
  version: "1.0.0",
  composition: controlPanelComposition,
  dependencies: ["viewer3d"],
});

export type ControlPanelComposition = typeof controlPanelComposition;
