/**
 * Toolbar Store - Manages configurable toolbar buttons in the sidebar panel header.
 *
 * This store allows dynamic registration of toolbar buttons that appear in the
 * SidebarPanel.Handle row alongside ConnectionStatus, ShareButton, etc.
 *
 * ## Usage
 *
 * ```tsx
 * import { createToolbarStore, ToolbarButton } from "../stores/toolbarStore.ts";
 *
 * // In your component:
 * const toolbarStore = useToolbarStore();
 *
 * // Register a button
 * onMount(() => {
 *   const unregister = toolbarStore.actions.register({
 *     id: "my-custom-button",
 *     icon: <MyIcon />,
 *     tooltip: "My Custom Action",
 *     onClick: () => console.log("clicked!"),
 *     priority: 50, // Lower = earlier in row (default: 100)
 *     visible: () => true, // Optional visibility function
 *   });
 *
 *   onCleanup(unregister);
 * });
 * ```
 */

import { createStore, produce } from "solid-js/store";
import { JSX } from "solid-js";

/**
 * Configuration for a toolbar button.
 */
export interface ToolbarButtonConfig {
  /** Unique identifier for the button */
  id: string;
  /** Icon element to display (JSX), HTML string, or null for no icon */
  icon: JSX.Element | string | null;
  iconName?: string;
  /** Tooltip text shown on hover */
  tooltip: string;
  /** Click handler */
  onClick: (event: MouseEvent) => void;
  /**
   * Priority for ordering buttons (lower = earlier in row).
   * Built-in buttons use:
   * - ConnectionStatus: 0
   * - ShareButton: 10
   * - Custom buttons: 50-90 (recommended)
   * - Settings toggle: 100
   * @default 100
   */
  priority?: number;
  /**
   * Function to determine if button should be visible.
   * Called reactively - can use signals.
   * @default () => true
   */
  visible?: () => boolean;
  /**
   * Function to determine if button should be disabled.
   * @default () => false
   */
  disabled?: () => boolean;
  /**
   * Function to determine if button is active/toggled.
   * @default () => false
   */
  active?: () => boolean;
  /**
   * Optional custom styles for the button container.
   */
  style?: JSX.CSSProperties;
  /**
   * Optional panel content to display when button is clicked.
   * When provided, clicking the button opens a sub-panel with this content
   * and a back button to return to the main view.
   */
  panelContent?: () => JSX.Element;
  /**
   * Title to display in the panel header when panelContent is shown.
   * If not provided, uses the tooltip as the title.
   */
  panelTitle?: string;
  /**
   * Optional UUID of a container to render as panel content.
   * When set, the panel will render a GeneratedGuiContainer for this UUID.
   * This is used for toolbar panels created from Python via add_toolbar_panel().
   */
  linkedContainerUuid?: string;
}

export interface ToolbarState {
  /** Registered toolbar buttons, keyed by id */
  buttons: { [id: string]: ToolbarButtonConfig };
  /** Active state for toggle buttons, keyed by id */
  buttonActiveStates: { [id: string]: boolean };
  /** Dynamic button properties (visible, disabled, hint) from server updates */
  buttonProps: {
    [id: string]: { visible?: boolean; disabled?: boolean; hint?: string };
  };
  /** Version counter to force reactive updates when buttons change */
  buttonsVersion: number;
  /** Currently active panel id (null = main view) */
  activePanelId: string | null;
}

export interface ToolbarActions {
  /**
   * Register a new toolbar button.
   * @param config Button configuration
   * @returns Unregister function to remove the button
   */
  register: (config: ToolbarButtonConfig) => () => void;
  /**
   * Unregister a toolbar button by id.
   * @param id Button id to remove
   */
  unregister: (id: string) => void;
  /**
   * Get all registered buttons sorted by priority.
   */
  getSortedButtons: () => ToolbarButtonConfig[];
  /**
   * Set the active state for a toggle button.
   * @param id Button id
   * @param active Whether the button is active
   */
  setButtonActive: (id: string, active: boolean) => void;
  /**
   * Get the active state for a toggle button.
   * @param id Button id
   * @returns Whether the button is active
   */
  getButtonActive: (id: string) => boolean;
  /**
   * Open a panel by button id.
   * @param id Button id whose panel to open
   */
  openPanel: (id: string) => void;
  /**
   * Close the current panel and return to main view.
   */
  closePanel: () => void;
  /**
   * Get the currently active panel config, or null if on main view.
   */
  getActivePanel: () => ToolbarButtonConfig | null;
  /**
   * Update dynamic button properties (visible, disabled, hint) from server.
   * @param id Button id
   * @param props Properties to update
   */
  updateButtonProps: (
    id: string,
    props: { visible?: boolean; disabled?: boolean; hint?: string },
  ) => void;
  /**
   * Get dynamic button properties.
   * @param id Button id
   * @returns Button properties or undefined
   */
  getButtonProps: (
    id: string,
  ) => { visible?: boolean; disabled?: boolean; hint?: string } | undefined;
}

export interface ToolbarStore {
  state: ToolbarState;
  actions: ToolbarActions;
}

/**
 * Create a toolbar store instance.
 */
export function createToolbarStore(): ToolbarStore {
  const [state, setState] = createStore<ToolbarState>({
    buttons: {},
    buttonActiveStates: {},
    buttonProps: {},
    buttonsVersion: 0,
    activePanelId: null,
  });

  const actions: ToolbarActions = {
    register(config: ToolbarButtonConfig) {
      const buttonWithDefaults: ToolbarButtonConfig = {
        priority: 100,
        visible: () => true,
        disabled: () => false,
        active: () => false,
        ...config,
      };
      setState(
        produce((s) => {
          s.buttons[config.id] = buttonWithDefaults;
          s.buttonsVersion++;
        }),
      );

      // Return unregister function
      return () => actions.unregister(config.id);
    },

    unregister(id: string) {
      setState(
        produce((s) => {
          delete s.buttons[id];
          delete s.buttonActiveStates[id];
          s.buttonsVersion++;
        }),
      );
    },

    getSortedButtons() {
      // Access buttonsVersion to establish SolidJS reactivity on button changes
      // deno-lint-ignore no-unused-vars
      const _version = state.buttonsVersion;
      return Object.values(state.buttons).sort(
        (a, b) => (a.priority ?? 100) - (b.priority ?? 100),
      );
    },

    setButtonActive(id: string, active: boolean) {
      setState(
        produce((s) => {
          s.buttonActiveStates[id] = active;
        }),
      );
    },

    getButtonActive(id: string) {
      return state.buttonActiveStates[id] ?? false;
    },

    openPanel(id: string) {
      setState(
        produce((s) => {
          s.activePanelId = id;
        }),
      );
    },

    closePanel() {
      setState(
        produce((s) => {
          s.activePanelId = null;
        }),
      );
    },

    getActivePanel() {
      if (state.activePanelId === null) return null;
      return state.buttons[state.activePanelId] ?? null;
    },

    updateButtonProps(
      id: string,
      props: { visible?: boolean; disabled?: boolean; hint?: string },
    ) {
      setState(
        produce((s) => {
          if (!s.buttonProps[id]) {
            s.buttonProps[id] = {};
          }
          if (props.visible !== undefined) {
            s.buttonProps[id].visible = props.visible;
          }
          if (props.disabled !== undefined) {
            s.buttonProps[id].disabled = props.disabled;
          }
          if (props.hint !== undefined) {
            s.buttonProps[id].hint = props.hint;
          }
        }),
      );
    },

    getButtonProps(id: string) {
      return state.buttonProps[id];
    },
  };

  return { state, actions };
}

// Default export for convenience
export default createToolbarStore;
