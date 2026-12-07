import { Component, createSignal, For, Show } from "solid-js";
import { GuiTabGroupMessage } from "../WebsocketMessages.ts";
import { htmlIconWrapper, tabTrigger } from "./ComponentStyles.css.ts";
import { useGuiConfig } from "./hooks/index.ts";
import { useGuiContainer } from "./hooks/index.ts";
import { iconNameToSvg } from "../utils/iconResolver.ts";

const TabGroupComponent: Component<{ uuid: string }> = (props) => {
  const GuiContainer = useGuiContainer();
  const { config, visible } = useGuiConfig<GuiTabGroupMessage>(props.uuid);

  const [activeTab, setActiveTab] = createSignal("0");

  return (
    <Show when={visible()}>
      <div
        style={{
          padding: "var(--viser-spacing-xs) var(--viser-spacing-sm)",
        }}
      >
        <div>
          <div
            role="tablist"
            aria-label="Tabs"
            style={{
              display: "flex",
              "border-bottom": "1px solid var(--vscode-panel-border)",
            }}
          >
            <For each={config()?.props?._tab_labels ?? []}>
              {(label, index) => (
                <button
                  type="button"
                  role="tab"
                  class={tabTrigger}
                  aria-selected={activeTab() === index().toString()}
                  aria-label={label}
                  aria-controls={`viser-tabpanel-${props.uuid}-${index()}`}
                  data-selected={activeTab() === index().toString()
                    ? ""
                    : undefined}
                  onClick={() => setActiveTab(index().toString())}
                >
                  <Show
                    when={config()?.props?._tab_icon_names?.[index()] != null}
                  >
                    <div
                      class={htmlIconWrapper}
                      innerHTML={iconNameToSvg(
                        config()?.props?._tab_icon_names?.[index()] ?? "",
                      ) ?? ""}
                    />
                  </Show>
                  {label}
                </button>
              )}
            </For>
          </div>

          <For each={config()?.props?._tab_container_ids ?? []}>
            {(containerUuid, index) => (
              <div
                role="tabpanel"
                id={`viser-tabpanel-${props.uuid}-${index()}`}
                aria-label={config()?.props?._tab_labels?.[index()] ??
                  `Tab ${index() + 1}`}
                style={{
                  display: activeTab() === index().toString()
                    ? undefined
                    : "none",
                }}
              >
                <GuiContainer containerUuid={containerUuid} />
              </div>
            )}
          </For>
        </div>
      </div>
    </Show>
  );
};

export default TabGroupComponent;
