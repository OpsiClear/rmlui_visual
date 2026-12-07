/**
 * SceneTabBar - VSCode-style tabs for switching scenes.
 * Only renders when 2+ scenes exist. X button hides the tab.
 */

import { type Component, For, Show } from "solid-js";
import { useViewer } from "../context/ViewerContext.tsx";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";

export const SceneTabBar: Component = () => {
  const sm = useViewer().sceneManager;

  const visibleScenes = () => {
    const hidden = sm.hiddenIds();
    return sm.scenes().filter((s) => !hidden.has(s.id));
  };

  return (
    <Show when={sm.scenes().length > 1}>
      <div
        style={{
          display: "flex",
          "align-items": "stretch",
          "min-height": "30px",
          "background-color":
            "var(--vscode-editorGroupHeader-tabsBackground, var(--vscode-editor-background))",
          "border-bottom":
            "1px solid var(--vscode-editorGroupHeader-tabsBorder, var(--vscode-editorWidget-border))",
          "overflow-x": "auto",
          "flex-shrink": "0",
        }}
      >
        <For each={visibleScenes()}>
          {(scene) => {
            const active = () => sm.activeSceneId() === scene.id;
            return (
              <div
                style={{
                  display: "flex",
                  "align-items": "center",
                  gap: "6px",
                  padding: "0 12px",
                  "font-size": "12px",
                  cursor: "pointer",
                  "white-space": "nowrap",
                  "user-select": "none",
                  "background-color": active()
                    ? "var(--vscode-tab-activeBackground, var(--vscode-editor-background))"
                    : "var(--vscode-tab-inactiveBackground, var(--vscode-editorWidget-background))",
                  color: active()
                    ? "var(--vscode-tab-activeForeground, var(--vscode-editor-foreground))"
                    : "var(--vscode-tab-inactiveForeground, var(--vscode-descriptionForeground))",
                  "border-bottom": active()
                    ? "1px solid var(--vscode-tab-activeBorderTop, var(--vscode-focusBorder))"
                    : "1px solid transparent",
                }}
                onClick={() => sm.setActiveSceneId(scene.id)}
              >
                <span>{scene.label}</span>
                <Show when={visibleScenes().length > 1}>
                  <HoverTooltip text="Hide tab" popup>
                    <span
                      style={{
                        display: "flex",
                        "align-items": "center",
                        width: "16px",
                        height: "16px",
                        "border-radius": "3px",
                        opacity: "0.5",
                        cursor: "pointer",
                      }}
                      onClick={(e) => {
                        e.stopPropagation();
                        sm.toggleVisibility(scene.id);
                      }}
                    >
                      <LucideIcon name="x" size={12} />
                    </span>
                  </HoverTooltip>
                </Show>
              </div>
            );
          }}
        </For>
      </div>
    </Show>
  );
};
