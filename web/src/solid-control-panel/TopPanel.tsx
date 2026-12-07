import { useViewer } from "../context/ViewerContext.tsx";
import { useControlPanelServerState } from "../apps/hooks/index.ts";
import type { ControlPanelChromeConfig } from "../apps/core/controlPanelModel.ts";
import { useTheme } from "../theme/ThemeProvider.tsx";
import GeneratedGuiContainer from "./Generated.tsx";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { LABEL_FONT_STYLE } from "../solid-components/StyleConstants.ts";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";
import {
  type Component,
  createEffect,
  createSignal,
  For,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { WorkbenchTitleBar } from "../workbench/components/index.ts";
import ShareModal from "../solid-components/ShareModal.tsx";
import ViserDialog from "../solid-components/ViserDialog.tsx";
import { DevSettingsPanel } from "./DevSettingsPanel.tsx";
import ThemeBrowserDialog from "../solid-components/ThemeBrowserDialog.tsx";
import HelpDialog, { shouldOpenHelpDialog } from "../mini-apps/HelpDialog.tsx";
import { isEditableKeyboardContext } from "../utils/keyboardEventUtils.ts";

type ArrayElement<ArrayType extends readonly unknown[]> = ArrayType extends
  readonly (infer ElementType)[] ? ElementType : never;
type TitlebarContent = NonNullable<
  ControlPanelChromeConfig["titlebarContent"]
>;

function assertUnreachable(x: never): never {
  throw new Error("Didn't expect to get here", x);
}

function getIconName(
  icon: ArrayElement<NonNullable<TitlebarContent["buttons"]>>["icon"],
): string | null {
  switch (icon) {
    case null:
      return null;
    case "GitHub":
      return "open_in_new";
    case "Description":
      return "description";
    case "Keyboard":
      return "keyboard";
    default:
      assertUnreachable(icon);
  }
}

type TitlebarButtonProps = ArrayElement<
  NonNullable<TitlebarContent["buttons"]>
>;

export const TitlebarButton: Component<TitlebarButtonProps> = (props) => {
  const iconName = () => getIconName(props.icon);
  return (
    <a
      href={props.href || undefined}
      target="_blank"
      style={{
        display: "inline-flex",
        "align-items": "center",
        gap: "var(--viser-spacing-sm)",
        padding: "var(--viser-component-titlebarButton-padding)",
        "background-color": "var(--vscode-button-secondaryBackground)",
        border: "1px solid var(--vscode-editorWidget-border)",
        "border-radius": "var(--viser-radius-sm)",
        "text-decoration": "none",
        color: "var(--vscode-foreground)",
        cursor: "pointer",
        ...LABEL_FONT_STYLE,
      }}
    >
      <Show when={iconName()}>
        {(name) => <WorkbenchIcon name={name()} />}
      </Show>
      {props.text}
    </a>
  );
};

export const MobileTitlebarButton: Component<
  TitlebarButtonProps & { onClickClose?: () => void }
> = (props) => {
  const iconName = () => getIconName(props.icon);
  return (
    <a
      href={props.href || undefined}
      target="_blank"
      onClick={() => props.onClickClose?.()}
      role="menuitem"
      class="workbench-menu-item"
      style={{
        "text-decoration": "none",
      }}
    >
      <Show when={iconName()}>
        {(name) => (
          <span class="workbench-menu-check">
            <WorkbenchIcon name={name()} />
          </span>
        )}
      </Show>
      <span class="vscode-menu-item-label">{props.text}</span>
    </a>
  );
};

type TitlebarImageProps = NonNullable<TitlebarContent["image"]> & {
  colorScheme: string;
};

export const TitlebarImage: Component<TitlebarImageProps> = (props) => {
  const imageSource = () =>
    props.image_url_dark == null || props.colorScheme === "light"
      ? props.image_url_light
      : props.image_url_dark;

  const image = (
    <img
      src={imageSource()}
      alt={props.image_alt}
      style={{
        height: "var(--viser-component-topPanel-imageHeight)",
        margin: "var(--viser-component-topPanel-imageMargin)",
      }}
    />
  );

  return (
    <Show when={props.href != null} fallback={image}>
      <a
        style={{
          display: "block",
          height: "var(--viser-component-topPanel-imageHeight)",
        }}
        href={props.href!}
      >
        {image}
      </a>
    </Show>
  );
};

// =============================================================================
// Toolbar Icon Button
// =============================================================================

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

// =============================================================================
// Settings Button
// =============================================================================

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

// =============================================================================
// Theme Button
// =============================================================================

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

// =============================================================================
// Help Button
// =============================================================================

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

// =============================================================================
// Mobile Toolbar Button
// =============================================================================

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

// =============================================================================
// Top Panel
// =============================================================================

export function TopPanel() {
  const viewer = useViewer();
  const themeProvider = useTheme();
  const controlPanelState = useControlPanelServerState();
  const chrome = () => controlPanelState()?.chrome;
  const content = () => chrome()?.titlebarContent;
  const topPanelVisible = () => chrome()?.topPanelVisible ?? false;
  const showViserChrome = () => viewer.messageSource === "websocket";
  const showShareButton = () =>
    showViserChrome() && chrome()?.showShareButton !== false;
  const hasWorkbenchTitleBar = () => {
    const tb = viewer.workbenchStore.titleBar();
    return tb.visible &&
      (tb.commandCenter || tb.layoutControls || tb.menus.length > 0 ||
        tb.appIcon.length > 0 || tb.title.length > 0);
  };
  const colorScheme = () => themeProvider.resolvedMode();

  // Register modal mini-apps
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

    const unregShare = viewer.miniAppRegistry.register({
      id: "core.share",
      displayName: "Share",
      icon: null,
      renderTarget: "modal",
      modalSize: "sm",
      content: (props) => (
        <ShareModal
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

    // Global "?" shortcut (Shift+/) opens the Help dialog. We dispatch via
    // the mini-app registry's `toggle()` so pressing "?" while the dialog
    // is already open also closes it. We use the strict editable predicate
    // (not `shouldIgnoreKeyboardTargets`) so the hotkey still fires when
    // focus is on a button/slider/link — only suppress it while the user
    // is actively typing into a text input or contenteditable.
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
      unregShare();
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
      // Don't close if clicking on the burger button (toggle handles it)
      if (burgerButtonRef?.contains(target)) return;
      // Close if clicking outside the menu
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

  // Helper to close menu after action (for mobile UX)
  const closeMobileMenu = () => setBurgerOpen(false);

  const buttons = () => content()?.buttons;
  const imageData = () => content()?.image;

  return (
    <Show
      when={(showViserChrome() &&
        (content() != null || topPanelVisible() || showShareButton())) ||
        hasWorkbenchTitleBar()}
    >
      <WorkbenchTitleBar
        store={viewer.workbenchStore}
        leftSlot={
          <div class="workbench-titlebar-slot">
            <Show when={imageData()} keyed>
              {(image) => (
                <TitlebarImage {...image} colorScheme={colorScheme()} />
              )}
            </Show>
            <Show when={topPanelVisible()}>
              <GeneratedGuiContainer
                containerUuid="top_panel_left"
                orientation="horizontal"
              />
            </Show>
          </div>
        }
        rightSlot={
          <Show when={showViserChrome()}>
            <div class="workbench-titlebar-slot hidden-mobile">
              <Show when={topPanelVisible()}>
                <GeneratedGuiContainer
                  containerUuid="top_panel_right"
                  orientation="horizontal"
                />
              </Show>
              <For each={buttons() ?? []}>
                {(button) => <TitlebarButton {...button} />}
              </For>
              <HelpButton />
              <SettingsButton />
              <ThemeButton />
              <ShareButton />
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
                <For each={buttons() ?? []}>
                  {(button) => <MobileTitlebarButton {...button} />}
                </For>
                <MobileHelpButton />
                <MobileSettingsButton />
                <MobileThemeButton />
                <MobileShareButton />
              </div>
            </Show>
          </Show>
        }
      />
    </Show>
  );
}

// Share button component for the header
function ShareButton() {
  const viewer = useViewer();
  const controlPanelState = useControlPanelServerState();
  const connected = () => viewer.websocketConnected();
  const chrome = () => controlPanelState()?.chrome;

  return (
    <Show when={chrome()?.showShareButton !== false}>
      <ToolbarIconButton
        icon="open_in_new"
        title="Share"
        onClick={() => viewer.miniAppRegistry.toggle("core.share")}
        disabled={!connected()}
      />
    </Show>
  );
}

// Mobile share button for burger menu
function MobileShareButton() {
  const viewer = useViewer();
  const controlPanelState = useControlPanelServerState();
  const connected = () => viewer.websocketConnected();
  const chrome = () => controlPanelState()?.chrome;

  return (
    <Show when={chrome()?.showShareButton !== false}>
      <MobileToolbarButton
        icon="open_in_new"
        text="Share"
        onClick={() => viewer.miniAppRegistry.toggle("core.share")}
        disabled={!connected()}
      />
    </Show>
  );
}
