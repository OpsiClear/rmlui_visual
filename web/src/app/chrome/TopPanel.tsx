import { useViewer } from "../../session/ViewerContext.tsx";
import HoverTooltip from "../../workbench/ui/HoverTooltip.tsx";
import { useUiDebugLabel } from "../../session/uiDebugLabel.ts";
import {
  createEffect,
  createSignal,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { WorkbenchTitleBar } from "../../workbench/components/index.ts";
import WorkbenchDialog from "../../workbench/ui/WorkbenchDialog.tsx";
import { DevSettingsPanel } from "./DevSettingsPanel.tsx";
import ThemeBrowserDialog from "./ThemeBrowserDialog.tsx";
import HelpDialog, {
  shouldOpenHelpDialog,
} from "../../workbench/ui/HelpDialog.tsx";
import { isEditableKeyboardContext } from "../../utils/keyboardEventUtils.ts";

type TopPanelModalId = "settings" | "theme" | "help";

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

function SettingsButton(props: { onToggle: (id: TopPanelModalId) => void }) {
  return (
    <ToolbarIconButton
      icon="settings"
      title="Settings"
      onClick={() => props.onToggle("settings")}
    />
  );
}

function ThemeButton(props: { onToggle: (id: TopPanelModalId) => void }) {
  return (
    <ToolbarIconButton
      icon="palette"
      title="Theme"
      onClick={() => props.onToggle("theme")}
    />
  );
}

function HelpButton(props: { onToggle: (id: TopPanelModalId) => void }) {
  return (
    <ToolbarIconButton
      icon="info"
      title="Help (Shift + /)"
      onClick={() => props.onToggle("help")}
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

function MobileSettingsButton(props: { onToggle: (id: TopPanelModalId) => void }) {
  return (
    <MobileToolbarButton
      icon="settings"
      text="Settings"
      onClick={() => props.onToggle("settings")}
    />
  );
}

function MobileThemeButton(props: { onToggle: (id: TopPanelModalId) => void }) {
  return (
    <MobileToolbarButton
      icon="palette"
      text="Theme"
      onClick={() => props.onToggle("theme")}
    />
  );
}

function MobileHelpButton(props: { onToggle: (id: TopPanelModalId) => void }) {
  return (
    <MobileToolbarButton
      icon="info"
      text="Help"
      onClick={() => props.onToggle("help")}
    />
  );
}

export function TopPanel() {
  const viewer = useViewer();
  const [activeModal, setActiveModal] = createSignal<TopPanelModalId | null>(
    null,
  );
  const toggleModal = (id: TopPanelModalId) => {
    setActiveModal((current) => (current === id ? null : id));
  };
  const closeModal = () => setActiveModal(null);

  const hasWorkbenchTitleBar = () => {
    const tb = viewer.workbenchStore.titleBar();
    return tb.visible &&
      (tb.commandCenter || tb.layoutControls || tb.menus.length > 0 ||
        tb.appIcon.length > 0 || tb.title.length > 0);
  };

  onMount(() => {
    const handleKeyDown = (event: KeyboardEvent) => {
      const inEditableTarget = isEditableKeyboardContext({
        activeElement: document.activeElement as HTMLElement | null,
        target: event.target as HTMLElement | null,
      });
      if (shouldOpenHelpDialog({ key: event.key, inEditableTarget })) {
        event.preventDefault();
        toggleModal("help");
      }
    };
    globalThis.addEventListener("keydown", handleKeyDown);

    onCleanup(() => {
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
    <>
      <Show when={showControls() || hasWorkbenchTitleBar()}>
        <WorkbenchTitleBar
          store={viewer.workbenchStore}
          rightSlot={
            <Show when={showControls()}>
              <div class="workbench-titlebar-slot hidden-mobile">
                <HelpButton onToggle={toggleModal} />
                <SettingsButton onToggle={toggleModal} />
                <ThemeButton onToggle={toggleModal} />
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
                  <MobileHelpButton onToggle={toggleModal} />
                  <MobileSettingsButton onToggle={toggleModal} />
                  <MobileThemeButton onToggle={toggleModal} />
                </div>
              </Show>
            </Show>
          }
        />
      </Show>

      <Show when={activeModal() === "settings"}>
        <WorkbenchDialog
          open
          onOpenChange={(open) => {
            if (!open) closeModal();
          }}
          size="sm"
        >
          <WorkbenchDialog.Header>
            <WorkbenchDialog.Title>Settings</WorkbenchDialog.Title>
            <WorkbenchDialog.CloseButton />
          </WorkbenchDialog.Header>
          <WorkbenchDialog.Body>
            <DevSettingsPanel
              devSettingsStore={viewer.devSettingsStore}
              serverUrl={viewer.serverUrl}
              setServerUrl={viewer.setServerUrl}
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
        <HelpDialog close={closeModal} />
      </Show>
    </>
  );
}
