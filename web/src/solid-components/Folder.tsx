import {
  Component,
  createEffect,
  createMemo,
  createSignal,
  on,
  Show,
  untrack,
  useContext,
} from "solid-js";
import { GuiFolderMessage } from "../WebsocketMessages.ts";
import { GuiComponentContext } from "../solid-control-panel/GuiComponentContext.tsx";
import { usePreferencesStore } from "../context/ViewerContext.tsx";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import { useGuiConfig } from "./hooks/index.ts";
import { useControlPanelState } from "../apps/hooks/index.ts";

const FolderComponent: Component<{ uuid: string; nextGuiUuid: string | null }> =
  (props) => {
    const preferences = usePreferencesStore();

    // Use hooks for config access
    const { config, visible, label } = useGuiConfig<GuiFolderMessage>(
      props.uuid,
    );
    const controlPanelState = useControlPanelState();

    // Initialize opened state: check preferences first, then fall back to config default
    // Note: preferences stores "collapsed" (true = closed), we need "opened" (true = open)
    const [opened, setOpened] = createSignal(
      untrack(() => {
        const savedCollapsed = preferences.actions.isFolderCollapsed(
          props.uuid,
        );
        // If we have a saved preference, use it (inverted)
        if (preferences.state.folderCollapsed[props.uuid] !== undefined) {
          return !savedCollapsed;
        }
        // Otherwise use the default from config
        return config()?.props?.expand_by_default ?? false;
      }),
    );

    // Persist opened state changes to preferences
    createEffect(on(opened, (isOpen) => {
      preferences.actions.setFolderCollapsed(props.uuid, !isOpen);
    }, { defer: true }));

    const [isHovered, setIsHovered] = createSignal(false);

    const guiContext = useContext(GuiComponentContext)!;

    // Get the count of items in this folder's container.
    // We use Object.keys() directly on the store proxy to establish proper
    // fine-grained reactivity tracking. Returning the proxy object from a memo
    // doesn't trigger updates when keys change (same reference).
    const itemCount = createMemo(() => {
      const state = controlPanelState();
      if (!state) return 0;
      const idSet = state.guiUuidSetFromContainerUuid[props.uuid];
      return idSet ? Object.keys(idSet).length : 0;
    });

    const isEmpty = () => itemCount() === 0;

    const nextGuiType = createMemo(() => {
      if (props.nextGuiUuid == null) return null;
      const state = controlPanelState();
      if (!state) return null;
      return state.guiConfigFromUuid[props.nextGuiUuid]?.type;
    });

    const toggle = () => {
      if (!isEmpty()) setOpened(!opened());
    };

    // Ref and height signal for animated collapsible
    let contentRef: HTMLDivElement | undefined;
    const [contentHeight, setContentHeight] = createSignal<string>(
      untrack(() => (opened() && !isEmpty()) ? "auto" : "0px"),
    );

    // Observe content size changes with ResizeObserver for smooth transitions
    createEffect(() => {
      const isOpen = opened() && !isEmpty();
      if (isOpen && contentRef) {
        // Measure the scroll height and set it explicitly for the transition
        const height = contentRef.scrollHeight;
        setContentHeight(`${height}px`);
        // After transition completes, switch to auto so content can resize dynamically
        const timer = setTimeout(() => setContentHeight("auto"), 150);
        // Cleanup in case effect re-runs before timeout
        return () => clearTimeout(timer);
      } else {
        // When closing: if currently "auto", snap to explicit height first so the transition works
        if (contentHeight() === "auto" && contentRef) {
          const height = contentRef.scrollHeight;
          setContentHeight(`${height}px`);
          // Force reflow then set to 0
          // eslint-disable-next-line @typescript-eslint/no-unused-expressions
          contentRef.offsetHeight;
        }
        setContentHeight("0px");
      }
    });

    return (
      <Show when={visible()}>
        <div
          style={{
            margin: "var(--viser-spacing-xs)",
            "margin-top": "var(--viser-spacing-sm)",
            "margin-bottom": nextGuiType() === "GuiFolderMessage"
              ? "var(--viser-spacing-sm)"
              : "var(--viser-spacing-xs)",
            "border-radius": "var(--viser-radius-sm)",
            border: "1px solid var(--vscode-panel-border)",
            "background-color": "var(--vscode-sideBar-background)",
            overflow: "hidden",
          }}
        >
          {/* Header */}
          <button
            type="button"
            onClick={toggle}
            onMouseEnter={() => setIsHovered(true)}
            onMouseLeave={() => setIsHovered(false)}
            onKeyDown={(e) =>
              (e.key === "Enter" || e.key === " ") &&
              (e.preventDefault(), toggle())}
            aria-expanded={opened()}
            aria-disabled={isEmpty()}
            aria-controls={`viser-folder-content-${props.uuid}`}
            aria-label={label() || "Folder"}
            style={{
              width: "100%",
              display: "flex",
              "align-items": "center",
              gap: "var(--viser-spacing-xs)",
              padding: "var(--viser-spacing-xs) var(--viser-spacing-sm)",
              border: "none",
              "background-color": isHovered() && !isEmpty()
                ? "var(--vscode-list-hoverBackground)"
                : "transparent",
              color: "var(--vscode-foreground)",
              cursor: isEmpty() ? "default" : "pointer",
              "font-size": "var(--viser-typography-fontSize-sm)",
              "font-weight": "500",
              "text-align": "left",
              "user-select": "none",
              transition: "background-color var(--viser-motion-fast) ease",
            }}
          >
            {/* Chevron */}
            <span
              style={{
                "flex-shrink": 0,
                transform: opened() ? "rotate(90deg)" : "rotate(0deg)",
                transition: "transform var(--viser-motion-fast) ease",
                opacity: isEmpty()
                  ? "var(--viser-opacity-muted)"
                  : "var(--viser-opacity-subtle)",
                display: "inline-flex",
              }}
            >
              <LucideIcon
                name="chevron-right"
                size={14}
                stroke-width={2.5}
              />
            </span>

            {/* Label */}
            <span
              style={{
                flex: 1,
                overflow: "hidden",
                "text-overflow": "ellipsis",
                "white-space": "nowrap",
              }}
            >
              {label()}
            </span>
          </button>

          {/* Content */}
          <div
            ref={contentRef}
            id={`viser-folder-content-${props.uuid}`}
            role="region"
            aria-label={label() || "Folder content"}
            style={{
              overflow: "hidden",
              height: contentHeight(),
              transition: "height 0.15s ease-out",
            }}
          >
            <div
              style={{
                "padding": "0 var(--viser-spacing-sm) var(--viser-spacing-xs)",
              }}
            >
              <GuiComponentContext.Provider
                value={{
                  ...guiContext,
                  folderDepth: guiContext.folderDepth + 1,
                }}
              >
                <guiContext.GuiContainer containerUuid={props.uuid} />
              </GuiComponentContext.Provider>
            </div>
          </div>
        </div>
      </Show>
    );
  };

export default FolderComponent;
