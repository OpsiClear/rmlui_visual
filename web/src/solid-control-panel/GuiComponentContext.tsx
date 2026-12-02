import { type Accessor, createContext, type JSX, useContext } from "solid-js";
import * as Messages from "../WebsocketMessages.ts";

// =============================================================================
// Interface Groups (for documentation and type clarity)
// =============================================================================

/**
 * Core value management - used by ALL GUI components.
 */
export interface GuiValueContextProps {
  folderDepth: number;
  setValue: (id: string, value: unknown) => void;
  messageSender: (message: Messages.Message) => void;
  GuiContainer: (props: { containerUuid: string }) => JSX.Element;
}

/**
 * Left panel state - used only by panel-related components (LeftPanel, ActivityBar).
 */
export interface LeftPanelContextProps {
  leftPanelActiveContainerUuid: Accessor<string | null>;
  setLeftPanelActiveContainerUuid: (uuid: string | null) => void;
  leftPanelAutoHide: Accessor<boolean>;
  setLeftPanelAutoHide: (value: boolean) => void;
  leftPanelVisible: Accessor<boolean>;
  setLeftPanelVisible: (value: boolean) => void;
}

/**
 * Styling props - used by components that render with custom styling.
 */
export interface GuiStylingContextProps {
  orientation?: "vertical" | "horizontal";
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
  /** When true, components should render as VS Code-style menu items */
  insideDropdownMenu?: boolean;
  /** When true, toolbar containers should render without background/border */
  insideToolbarPanel?: boolean;
}

// =============================================================================
// Combined Context (backward compatible)
// =============================================================================

/**
 * Full GUI component context combining all property groups.
 * Use focused hooks (useGuiValue, useLeftPanel, useGuiStyling) when possible.
 */
interface GuiComponentContextValue
  extends GuiValueContextProps, LeftPanelContextProps, GuiStylingContextProps {}

export const GuiComponentContext = createContext<GuiComponentContextValue>({
  // Core value props
  folderDepth: 0,
  setValue: () => undefined,
  messageSender: () => undefined,
  GuiContainer: () => {
    throw new Error("GuiComponentContext not initialized");
  },
  // Left panel props
  leftPanelActiveContainerUuid: () => null,
  setLeftPanelActiveContainerUuid: () => undefined,
  leftPanelAutoHide: () => false,
  setLeftPanelAutoHide: () => undefined,
  leftPanelVisible: () => true,
  setLeftPanelVisible: () => undefined,
  // Styling props (defaults)
  orientation: "vertical",
});

// =============================================================================
// Hooks
// =============================================================================

/**
 * Get the full context (backward compatible).
 */
export function useGuiComponentContext() {
  const ctx = useContext(GuiComponentContext);
  if (!ctx) {
    throw new Error(
      "useGuiComponentContext must be used within GuiComponentContext.Provider",
    );
  }
  return ctx;
}

/**
 * Get only core value management props.
 * Use this in components that only need setValue/messageSender.
 */
export function useGuiValue(): GuiValueContextProps {
  const ctx = useGuiComponentContext();
  return {
    folderDepth: ctx.folderDepth,
    setValue: ctx.setValue,
    messageSender: ctx.messageSender,
    GuiContainer: ctx.GuiContainer,
  };
}

/**
 * Get only left panel state props.
 * Use this in panel-related components (LeftPanel, ActivityBar, SidebarPanel).
 */
export function useLeftPanel(): LeftPanelContextProps {
  const ctx = useGuiComponentContext();
  return {
    leftPanelActiveContainerUuid: ctx.leftPanelActiveContainerUuid,
    setLeftPanelActiveContainerUuid: ctx.setLeftPanelActiveContainerUuid,
    leftPanelAutoHide: ctx.leftPanelAutoHide,
    setLeftPanelAutoHide: ctx.setLeftPanelAutoHide,
    leftPanelVisible: ctx.leftPanelVisible,
    setLeftPanelVisible: ctx.setLeftPanelVisible,
  };
}

/**
 * Get only styling props.
 * Use this in components that need orientation/variant/color settings.
 */
export function useGuiStyling(): GuiStylingContextProps {
  const ctx = useGuiComponentContext();
  return {
    orientation: ctx.orientation,
    controlSize: ctx.controlSize,
    controlVariant: ctx.controlVariant,
    controlColor: ctx.controlColor,
    insideDropdownMenu: ctx.insideDropdownMenu,
    insideToolbarPanel: ctx.insideToolbarPanel,
  };
}
