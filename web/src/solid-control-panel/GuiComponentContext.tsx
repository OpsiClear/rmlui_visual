import { type Accessor, createContext, type JSX } from "solid-js";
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
