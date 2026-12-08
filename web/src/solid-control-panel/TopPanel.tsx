import { useViewer } from "../context/ViewerContext.tsx";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";
import {
  createEffect,
  createSignal,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { WorkbenchTitleBar } from "../workbench/components/index.ts";
import ViserDialog from "../solid-components/ViserDialog.tsx";
import { DevSettingsPanel } from "./DevSettingsPanel.tsx";
import ThemeBrowserDialog from "../solid-components/ThemeBrowserDialog.tsx";
import HelpDialog, { shouldOpenHelpDialog } from "../mini-apps/HelpDialog.tsx";
import { isEditableKeyboardContext } from "../utils/keyboardEventUtils.ts";

interface ToolbarIconButtonProps {
  icon: string;
  title: string;
  onClick: () => void;
  disabled?: boolean;
  active?: boolean;
}

function ToolbarIconButton(props: ToolbarIconButtonProps) {
  const debug = useUiDebugLabel();
  return (
    <HoverTooltip text={debug.appendClientSuffix(props.title)} popup>
      <button
        type="button"
        class="workbench-icon-button"
        classList={{ selected: props.active }}
        onClick={props.onClick}
        disabled={props.disabled}
        aria-label={props.title}
      >
        <WorkbenchIcon name={props.icon} />
      </button>
    </HoverTooltip>
  );
}

function SettingsButton() {
  const { miniAppRegistry } = useViewer();
  return (
    <ToolbarIconButton
      icon="settings"
      title="Settings"
      onClick={() => miniAppRegistry.toggle("core.devSettings")}
    />
  );
}

function ThemeButton() {
  const { miniAppRegistry } = useViewer();
  return (
    <ToolbarIconButton
      icon="palette"
      title="Theme"
      onClick={() => miniAppRegistry.toggle("core.theme")}
    />
  );
}

function HelpButton() {
  const { miniAppRegistry } = useViewer();
  return (
    <ToolbarIconButton
      icon="info"
      title="Help (Shift + /)"
      onClick={() => miniAppRegistry.toggle("core.help")}
    />
  );
}

interface MobileToolbarButtonProps {
  icon: string;
  text: string;
  onClick: () => void;
  onClose?: () => void;
  disabled?: boolean;
  active?: boolean;
}

function MobileToolbarButton(props: MobileToolbarButtonProps) {
  const handleClick = () => {
    props.onClick();
    props.onClose?.();
  };

  return (
    <button
      type="button"
      onClick={handleClick}
      disabled={props.disabled}
      role="menuitem"
      class="workbench-menu-item"
      style={{
        "background-color": props.active
          ? "var(--vscode-menu-selectionBackground)"
          : undefined,
      }}
    >
      <span class="workbench-menu-check">
        <WorkbenchIcon name={props.icon} />
      </span>
      <span class="vscode-menu-item-label">{props.text}</span>
    </button>
  );
}

function MobileSettingsButton() {
  const { miniAppRegistry } = useViewer();
  return (
    <MobileToolbarButton
      icon="settings"
      text="Settings"
      onClick={() => miniAppRegistry.toggle("core.devSettings")}
    />
  );
}

function MobileThemeButton() {
  const { miniAppRegistry } = useViewer();
  return (
    <MobileToolbarButton
      icon="palette"
      text="Theme"
      onClick={() => miniAppRegistry.toggle("core.theme")}
    />
  );
}

function MobileHelpButton() {
  const { miniAppRegistry } = useViewer();
  return (
    <MobileToolbarButton
      icon="info"
      text="Help"
      onClick={() => miniAppRegistry.toggle("core.help")}
    />
  );
}

export function TopPanel() {
  const viewer = useViewer();
  const hasWorkbenchTitleBar = () => {
    const tb = viewer.workbenchStore.titleBar();
    return tb.visible &&
      (tb.commandCenter || tb.layoutControls || tb.menus.length > 0 ||
        tb.appIcon.length > 0 || tb.title.length > 0);
  };

  onMount(() => {
    const unregDevSettings = viewer.miniAppRegistry.register({
      id: "core.devSettings",
      displayName: "Settings",
      icon: null,
      renderTarget: "modal",
      modalSize: "sm",
      content: (props) => (
        <ViserDialog
          open
          onOpenChange={(open) => {
            if (!open) props.close();
          }}
          size="sm"
        >
          <ViserDialog.Header>
            <ViserDialog.Title>Settings</ViserDialog.Title>
            <ViserDialog.CloseButton />
          </ViserDialog.Header>
          <ViserDialog.Body>
            <DevSettingsPanel
              devSettingsStore={viewer.devSettingsStore}
              serverUrl={viewer.serverUrl}
              setServerUrl={viewer.setServerUrl}
            />
          </ViserDialog.Body>
        </ViserDialog>
      ),
    });

    const unregTheme = viewer.miniAppRegistry.register({
      id: "core.theme",
      displayName: "Theme Browser",
      icon: null,
      renderTarget: "modal",
      modalSize: "lg",
      content: (props) => (
        <ThemeBrowserDialog
          open
          onOpenChange={(open) => {
            if (!open) props.close();
          }}
        />
      ),
    });

    const unregHelp = viewer.miniAppRegistry.register({
      id: "core.help",
      displayName: "Help",
      icon: null,
      renderTarget: "modal",
      modalSize: "md",
      content: (props) => <HelpDialog close={props.close} />,
    });

    const handleKeyDown = (event: KeyboardEvent) => {
      const inEditableTarget = isEditableKeyboardContext({
        activeElement: document.activeElement as HTMLElement | null,
        target: event.target as HTMLElement | null,
      });
      if (shouldOpenHelpDialog({ key: event.key, inEditableTarget })) {
        event.preventDefault();
        viewer.miniAppRegistry.toggle("core.help");
      }
    };
    globalThis.addEventListener("keydown", handleKeyDown);

    onCleanup(() => {
      unregDevSettings();
      unregTheme();
      unregHelp();
      globalThis.removeEventListener("keydown", handleKeyDown);
    });
  });

  const [burgerOpen, setBurgerOpen] = createSignal(false);
  let menuRef: HTMLDivElement | undefined;
  let burgerButtonRef: HTMLButtonElement | undefined;

  createEffect(() => {
    if (!burgerOpen()) return;

    const handleClickOutside = (event: MouseEvent) => {
      const target = event.target as Node;
      if (burgerButtonRef?.contains(target)) return;
      if (menuRef && !menuRef.contains(target)) {
        setBurgerOpen(false);
      }
    };

    const handleEscapeKey = (event: KeyboardEvent) => {
      if (event.key === "Escape") {
        setBurgerOpen(false);
        burgerButtonRef?.focus();
      }
    };

    document.addEventListener("mousedown", handleClickOutside);
    document.addEventListener("keydown", handleEscapeKey);

    onCleanup(() => {
      document.removeEventListener("mousedown", handleClickOutside);
      document.removeEventListener("keydown", handleEscapeKey);
    });
  });

  const closeMobileMenu = () => setBurgerOpen(false);
  const showControls = () => viewer.messageSource === "websocket";

  return (
    <Show when={showControls() || hasWorkbenchTitleBar()}>
      <WorkbenchTitleBar
        store={viewer.workbenchStore}
        rightSlot={
          <Show when={showControls()}>
            <div class="workbench-titlebar-slot hidden-mobile">
              <HelpButton />
              <SettingsButton />
              <ThemeButton />
            </div>
            <button
              ref={burgerButtonRef}
              type="button"
              class="workbench-icon-button show-mobile"
              aria-expanded={burgerOpen()}
              aria-controls="mobile-navigation-menu"
              aria-label={burgerOpen()
                ? "Close navigation menu"
                : "Open navigation menu"}
              onClick={() => setBurgerOpen(!burgerOpen())}
            >
              <WorkbenchIcon name={burgerOpen() ? "close" : "menu"} />
            </button>
            <Show when={burgerOpen()}>
              <div
                ref={menuRef}
                id="mobile-navigation-menu"
                role="menu"
                aria-label="Navigation menu"
                class="workbench-menu workbench-mobile-menu show-mobile"
                onClick={(event) => {
                  if (
                    (event.target as Element).closest(
                      '[role="menuitem"]:not(:disabled)',
                    )
                  ) closeMobileMenu();
                }}
              >
                <MobileHelpButton />
                <MobileSettingsButton />
                <MobileThemeButton />
              </div>
            </Show>
          </Show>
        }
      />
    </Show>
  );
}
