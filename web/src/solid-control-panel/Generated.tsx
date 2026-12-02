/**
 * Generated GUI Container - Root component for server-driven GUI.
 *
 * This component serves as the main entry point for rendering GUI components
 * that are defined on the Python backend. It provides:
 *
 * 1. Context for nested components (GuiComponentContext)
 * 2. Fine-grained reactivity using containerVersion pattern
 * 3. Dynamic component resolution based on message type
 *
 * ## Migration Status
 *
 * This file currently reads:
 * 1. server-owned GUI structure/value state through `useControlPanelServerState()`
 * 2. client-owned left-panel UI state through `useControlPanelClientState()`
 *
 * @see ../apps/core/controlPanel.ts for the app state definition
 * @see ../apps/hooks/ for state access hooks
 */

import { useViewerMessageSenderMutable } from "../context/ViewerContext.tsx";
import { GuiComponentContext } from "./GuiComponentContext.tsx";
import { getComponent, getFolderComponent } from "./ComponentRegistry.ts";
import { Dynamic } from "solid-js/web";
import {
  createEffect,
  createMemo,
  For,
  onCleanup,
  Show,
  useContext,
} from "solid-js";
import {
  useControlPanelClientActions,
  useControlPanelClientState,
  useControlPanelServerActions,
  useControlPanelServerState,
} from "../apps/hooks/index.ts";
import { makeThrottledMessageSender } from "../websocketThrottle.ts";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";

/** Root of generated inputs. */
export default function GeneratedGuiContainer(props: {
  containerUuid: string;
  orientation?: "vertical" | "horizontal";
  activityBar?: {
    isPanelVisible: () => boolean;
    setPanelVisible: (visible: boolean) => void;
  };
  controlSize?: string;
  controlVariant?:
    | "filled"
    | "outline"
    | "light"
    | "white"
    | "default"
    | "subtle"
    | "gradient";
  controlColor?: string;
}) {
  const senderMutable = useViewerMessageSenderMutable();

  // Get existing context to merge with (preserves insideToolbarPanel, etc.)
  const parentContext = useContext(GuiComponentContext);

  const throttledMessageSender = makeThrottledMessageSender(senderMutable, 50);
  const messageSender = throttledMessageSender.send;
  onCleanup(throttledMessageSender.cancel);

  const clientState = useControlPanelClientState();
  const clientActions = useControlPanelClientActions();
  const serverActions = useControlPanelServerActions();

  const leftPanelActiveContainerUuid = () =>
    clientState()?.leftPanelActiveContainerUuid ?? null;
  const leftPanelAutoHide = () => clientState()?.leftPanelAutoHide ?? false;
  const leftPanelVisible = () =>
    props.activityBar?.isPanelVisible() ?? clientState()?.leftPanelVisible ??
      true;

  function setValue(uuid: string, value: unknown) {
    serverActions.updateGuiProps(uuid, { value: value });
    messageSender({
      type: "GuiUpdateMessage",
      uuid: uuid,
      updates: { value: value },
    });
  }

  return (
    <GuiComponentContext.Provider
      value={{
        // Merge with parent context (preserves insideToolbarPanel, insideDropdownMenu, etc.)
        ...parentContext,
        folderDepth: 0,
        GuiContainer: GuiContainer,
        messageSender: messageSender,
        setValue: setValue,
        // Pass accessors (getter functions) to maintain SolidJS reactivity
        leftPanelActiveContainerUuid: leftPanelActiveContainerUuid,
        setLeftPanelActiveContainerUuid:
          clientActions.setLeftPanelActiveContainerUuid,
        leftPanelAutoHide: leftPanelAutoHide,
        setLeftPanelAutoHide: clientActions.setLeftPanelAutoHide,
        leftPanelVisible: leftPanelVisible,
        setLeftPanelVisible: (visible) => {
          if (props.activityBar) props.activityBar.setPanelVisible(visible);
          else clientActions.setLeftPanelVisible(visible);
        },
        get orientation() {
          return props.orientation ?? parentContext?.orientation;
        },
        controlSize: props.controlSize ?? parentContext?.controlSize,
        controlVariant: props.controlVariant ?? parentContext?.controlVariant,
        controlColor: props.controlColor ?? parentContext?.controlColor,
      }}
    >
      <GuiContainer
        containerUuid={props.containerUuid}
        orientation={props.orientation}
      />
    </GuiComponentContext.Provider>
  );
}

/**
 * Container for GUI components.
 *
 * Uses the containerVersion pattern for fine-grained reactivity:
 * - Only re-renders when THIS container's structure changes
 * - Value changes in components don't trigger container re-render
 */
function GuiContainer(props: {
  containerUuid: string;
  orientation?: "vertical" | "horizontal";
}) {
  const guiContext = useContext(GuiComponentContext);

  const state = useControlPanelServerState();
  const serverActions = useControlPanelServerActions();

  // Ensure that the container exists in state before we select from it.
  // Dynamic containers like modals and context menus may not exist until a
  // server message references them.
  createEffect(() => {
    serverActions.ensureGuiContainer(props.containerUuid);
  });

  /**
   * Get the list of GUI UUIDs in this container.
   *
   * We access containerVersion for fine-grained reactivity - only re-evaluate
   * when THIS container changes, not when any container changes.
   */
  const guiIdArray = createMemo(() => {
    const controlPanelState = state();
    if (!controlPanelState) return [];
    // Read containerVersion to create dependency on this specific container
    // deno-lint-ignore no-unused-vars
    const _version = controlPanelState.containerVersion[props.containerUuid] ??
      0;
    const idSet =
      controlPanelState.guiUuidSetFromContainerUuid[props.containerUuid];
    return idSet ? Object.keys(idSet) : [];
  });

  const guiUuidOrderPairArray = createMemo(() => {
    const controlPanelState = state();
    if (!controlPanelState) return [];
    const pairs = guiIdArray().map((uuid) => ({
      uuid: uuid,
      order: controlPanelState.guiOrderFromUuid[uuid],
    }));
    return pairs.sort((a, b) => a.order - b.order);
  });

  // Don't add padding-top when inside a dropdown menu or inside a folder
  const isInsideDropdown = guiContext?.insideDropdownMenu === true;
  const isInsideFolder = (guiContext?.folderDepth ?? 0) > 0;

  return (
    <div
      style={{
        "padding-top": (props.containerUuid === "activity_bar" ||
            props.orientation === "horizontal" || isInsideDropdown ||
            isInsideFolder)
          ? "0"
          : "var(--viser-component-guiContainer-paddingTop)",
        ...(props.orientation === "horizontal"
          ? {
            display: "flex",
            "flex-direction": "row",
            "align-items": "center",
            gap: props.containerUuid === "activity_bar"
              ? "0"
              : "var(--viser-spacing-xs)",
            height: "100%",
          }
          : {}),
      }}
    >
      <For each={guiUuidOrderPairArray()}>
        {(pair, index) => (
          <GeneratedInput
            guiUuid={pair.uuid}
            nextGuiUuid={guiUuidOrderPairArray()[index() + 1]?.uuid ?? null}
          />
        )}
      </For>
    </div>
  );
}

/**
 * A single generated GUI element.
 *
 * All components use uuid-based pattern - they receive uuid and access store directly.
 * This enables SolidJS fine-grained reactivity.
 */
function GeneratedInput(props: {
  guiUuid: string;
  nextGuiUuid: string | null;
}) {
  const state = useControlPanelServerState();

  // Get component type reactively
  const componentType = createMemo(() => {
    return state()?.guiConfigFromUuid[props.guiUuid]?.type;
  });

  // Build tooltip: always includes #id for tracking.
  // Format: "hint  #id" or "label  #id" or "TypeName  #id"
  const tooltipText = createMemo(() => {
    const config = state()?.guiConfigFromUuid[props.guiUuid];
    if (!config?.props) return undefined;
    const p = config.props as {
      hint?: string | null;
      label?: string;
    };
    // Empty string hint = explicitly disabled
    if (p.hint === "") return undefined;
    const id = props.guiUuid;
    // Use hint, then label, then type name — always append #id
    if (p.hint) return `${p.hint}  #${id}`;
    if (p.label) return `${p.label}  #${id}`;
    const typeName = (config.type ?? "")
      .replace(/^Gui/, "")
      .replace(/Message$/, "");
    return typeName ? `${typeName}  #${id}` : `#${id}`;
  });

  const hoverDisabled = createMemo(() => {
    return state()?.chrome?.showHoverInfo === false;
  });

  return (
    <Show when={componentType()}>
      {(type) => {
        const t = type();

        // FolderComponent needs nextGuiUuid for spacing logic
        if (t === "GuiFolderMessage") {
          const FolderComponent = getFolderComponent();
          return (
            <HoverTooltip text={tooltipText()} disabled={hoverDisabled()}>
              <FolderComponent
                uuid={props.guiUuid}
                nextGuiUuid={props.nextGuiUuid}
              />
            </HoverTooltip>
          );
        }

        // All other components use uuid-based pattern
        const Component = getComponent(t);
        if (!Component) {
          console.error("Unregistered component type:", t);
          return null;
        }
        return (
          <HoverTooltip text={tooltipText()} disabled={hoverDisabled()}>
            <Dynamic component={Component} uuid={props.guiUuid} />
          </HoverTooltip>
        );
      }}
    </Show>
  );
}
