import type { ControlPanelServerState } from "../apps/core/controlPanel.ts";
import { isComposedAppInstance } from "../apps/types.ts";
import type {
  FileEditorOpenMessage,
  GuiLogClearMessage,
  GuiLogUpdateMessage,
  GuiRemoveToolbarButtonMessage,
  GuiToolbarButtonMessage,
  GuiUpdateMessage,
} from "../WebsocketMessages.ts";
import { iconNameToSvg } from "../utils/iconResolver.ts";
import type { MessageHandlerContext } from "./types.ts";

type LegacyGuiAuxRuntimeOwnerContext = Pick<
  MessageHandlerContext,
  "controlPanelActions" | "sendMessage" | "toolbarActions" | "viewer"
>;

function getLogMaxLines(
  context: LegacyGuiAuxRuntimeOwnerContext,
  uuid: string,
): number {
  const controlPanelApp = context.viewer.appRegistry.getApp(
    "core.control-panel",
  );
  if (
    !controlPanelApp ||
    !isComposedAppInstance(controlPanelApp) ||
    !controlPanelApp.serverState
  ) {
    return 100;
  }

  const logConfig =
    (controlPanelApp.serverState.state as ControlPanelServerState)
      .guiConfigFromUuid[uuid];
  return (logConfig?.props as { max_lines?: number })?.max_lines ?? 100;
}

/**
 * Explicit owner for runtime-routed GUI auxiliary runtime mutations.
 *
 * General GUI structure is owned by ControlPanelApp. These auxiliary messages
 * remain viewer-level runtime infrastructure because toolbar buttons, the file
 * editor dialog, and log buffers are not regular GUI component tree state.
 */
export function createLegacyGuiAuxRuntimeOwner(
  context: LegacyGuiAuxRuntimeOwnerContext,
) {
  const { controlPanelActions, sendMessage, toolbarActions, viewer } = context;

  return {
    registerToolbarButton(message: GuiToolbarButtonMessage): void {
      toolbarActions.setButtonActive(message.uuid, message.value);

      const iconName = message.props._icon_name ?? null;
      const iconHtml = iconName ? iconNameToSvg(iconName) : null;
      const linkedContainerUuid = message.props.linked_container_uuid ??
        undefined;
      const panelTitle = message.props.panel_title ?? undefined;

      if (linkedContainerUuid) {
        controlPanelActions.ensureGuiContainer(linkedContainerUuid);
      }

      toolbarActions.updateButtonProps(message.uuid, {
        visible: message.props.visible ?? true,
        disabled: message.props.disabled ?? false,
        hint: message.props.hint ?? message.props.label ?? "",
      });

      toolbarActions.register({
        id: message.uuid,
        icon: iconHtml,
        tooltip: message.props.hint ?? message.props.label ?? "",
        onClick: () => {
          const newValue = !toolbarActions.getButtonActive(message.uuid);
          toolbarActions.setButtonActive(message.uuid, newValue);
          sendMessage({
            type: "GuiUpdateMessage",
            uuid: message.uuid,
            updates: { value: newValue },
          });
        },
        priority: message.props.priority,
        visible: () =>
          toolbarActions.getButtonProps(message.uuid)?.visible ?? true,
        disabled: () =>
          toolbarActions.getButtonProps(message.uuid)?.disabled ?? false,
        active: () => toolbarActions.getButtonActive(message.uuid),
        linkedContainerUuid,
        panelTitle,
      });
    },

    removeToolbarButton(message: GuiRemoveToolbarButtonMessage): void {
      toolbarActions.unregister(message.uuid);
    },

    updateToolbarButton(message: GuiUpdateMessage): boolean {
      if (!(message.uuid in viewer.toolbarStore.state.buttons)) {
        return false;
      }

      if ("value" in message.updates) {
        toolbarActions.setButtonActive(
          message.uuid,
          message.updates.value as boolean,
        );
      }

      const propsUpdate: {
        visible?: boolean;
        disabled?: boolean;
        hint?: string;
      } = {};
      if ("visible" in message.updates) {
        propsUpdate.visible = message.updates.visible as boolean;
      }
      if ("disabled" in message.updates) {
        propsUpdate.disabled = message.updates.disabled as boolean;
      }
      if ("hint" in message.updates) {
        propsUpdate.hint = message.updates.hint as string;
      }
      if (Object.keys(propsUpdate).length > 0) {
        toolbarActions.updateButtonProps(message.uuid, propsUpdate);
      }
      return true;
    },

    openFileEditor(message: FileEditorOpenMessage): void {
      viewer.editorStore.actions.openEditor({
        componentUuid: message.uuid,
        filePath: message.file_path,
        content: message.content,
        language: message.language,
        readonly: message.readonly,
      });
    },

    appendLog(message: GuiLogUpdateMessage): void {
      const maxLines = getLogMaxLines(context, message.uuid);
      viewer.setLogContentFromUuid((prev) => {
        const existing = prev[message.uuid] ?? [];
        const newLines = message.content.split("\n");
        const combined = [...existing, ...newLines];
        return {
          ...prev,
          [message.uuid]: combined.length > maxLines
            ? combined.slice(combined.length - maxLines)
            : combined,
        };
      });
    },

    clearLog(message: GuiLogClearMessage): void {
      viewer.setLogContentFromUuid((prev) => {
        const next = { ...prev };
        delete next[message.uuid];
        return next;
      });
    },
  };
}
