import { Component, createSignal, For, Show } from "solid-js";
import { GuiListMessage } from "../WebsocketMessages.ts";
import { ViserInputComponent } from "./common.tsx";
import { listButton } from "./ComponentStyles.css.ts";
import { LIST } from "./StyleConstants.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";

const ListComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, disabled, hint, label, controlLayout, value } =
    useGuiConfig<GuiListMessage>(props.uuid);
  const { setValue, sendMessage } = useGuiActions();

  // Use accessor functions for reactive values
  const options = () => config()?.props?.options ?? [];
  const multiSelect = () => config()?.props?.multi_select;
  const rowButtons = () =>
    Array.isArray(config()?.props?.row_buttons)
      ? config()?.props?.row_buttons ?? []
      : [];
  const orientation = () => config()?.props?.orientation;

  const [hoveredIndex, setHoveredIndex] = createSignal<number | null>(null);

  const handleButtonClick = (rowIndex: number, e: MouseEvent) => {
    e.stopPropagation();
    if (disabled()) return;
    sendMessage({
      type: "GuiUpdateMessage",
      uuid: props.uuid,
      updates: { _button_action: { type: "row", index: rowIndex } },
    });
  };

  const handleItemClick = (index: number) => {
    if (disabled()) return;

    if (multiSelect()) {
      // Multi-select logic
      const currentValue = Array.isArray(value())
        ? value()
        : value() === null
        ? []
        : [value()];
      const newValue = (currentValue as number[]).includes(index)
        ? (currentValue as number[]).filter((i) => i !== index)
        : [...(currentValue as number[]), index];
      setValue(props.uuid, newValue.length > 0 ? newValue : null);
    } else {
      // Single select logic
      setValue(props.uuid, value() === index ? null : index);
    }
  };

  const isSelected = (index: number): boolean => {
    if (value() === null) return false;
    if (multiSelect()) {
      return Array.isArray(value())
        ? (value() as number[]).includes(index)
        : false;
    }
    return value() === index;
  };

  const isHorizontal = () => orientation() === "horizontal";

  // Build CSS class string based on state - uses classes from component-styles.css
  // which properly cascade VS Code theme variables
  const getItemClasses = (selected: boolean, hovered: boolean) => {
    const classes = ["viser-list-item"];
    if (selected) {
      classes.push("viser-list-item-selected");
    } else if (hovered && !disabled()) {
      classes.push("viser-list-item-hover");
    }
    return classes.join(" ");
  };

  const getBorderBottom = (index: number) => {
    if (isHorizontal()) return undefined;
    if (index < options().length - 1) {
      return "1px solid var(--vscode-editorWidget-border)";
    }
    return undefined;
  };

  // Use getter function to maintain SolidJS reactivity - static JSX won't re-render
  const listContent = () => (
    <div
      class="viser-list-container"
      style={{
        "max-height": isHorizontal() ? undefined : LIST.maxHeight,
        border: "1px solid var(--vscode-contrastBorder)",
        "border-radius": "var(--viser-radius-sm)",
        padding: "var(--viser-spacing-xs)",
        overflow: "auto",
      }}
    >
      <div
        style={{
          display: isHorizontal() ? "flex" : "block",
          "flex-wrap": isHorizontal() ? "wrap" : undefined,
          gap: isHorizontal() ? "var(--viser-spacing-xs)" : undefined,
        }}
      >
        <Show
          when={options().length > 0}
          fallback={
            <div
              style={{
                padding: "var(--viser-spacing-lg)",
                "text-align": "center",
                color: "var(--vscode-descriptionForeground)",
                width: "100%",
              }}
            >
              No items
            </div>
          }
        >
          <For each={options()}>
            {(option, index) => {
              // Use getter functions to preserve SolidJS reactivity
              const selected = () => isSelected(index());
              const hovered = () => hoveredIndex() === index();
              const rowButtonLabel = () => rowButtons()[index()];

              return (
                <div
                  onClick={() => handleItemClick(index())}
                  onMouseEnter={() => !disabled() && setHoveredIndex(index())}
                  onMouseLeave={() => setHoveredIndex(null)}
                  class={getItemClasses(selected(), hovered())}
                  style={{
                    padding: "var(--viser-spacing-xs) var(--viser-spacing-sm)",
                    cursor: disabled() ? "not-allowed" : "pointer",
                    "pointer-events": disabled() ? "none" : "auto",
                    "border-radius": "var(--viser-radius-xs)",
                    "margin-bottom": isHorizontal() ? "0" : "1px",
                    "border-bottom": getBorderBottom(index()),
                    opacity: disabled() ? "var(--viser-opacity-dimmed)" : "1",
                    transition:
                      "background-color 150ms ease, border-color 150ms ease, color 150ms ease",
                    "font-size": "var(--viser-typography-fontSize-sm)",
                    display: "flex",
                    "align-items": "center",
                    "justify-content": "space-between",
                    "font-weight": "var(--viser-typography-fontWeight-normal)",
                    flex: isHorizontal() ? "0 0 auto" : undefined,
                  }}
                  role="option"
                  aria-selected={selected()}
                  aria-disabled={disabled()}
                >
                  <span style={{ flex: "1", color: "inherit" }}>{option}</span>
                  <Show when={rowButtonLabel()}>
                    <button
                      type="button"
                      class={listButton}
                      onClick={(e) => handleButtonClick(index(), e)}
                      disabled={disabled()}
                      style={{
                        "margin-left": "var(--viser-spacing-sm)",
                        height: LIST.buttonHeight,
                        padding: "0 var(--viser-spacing-sm)",
                        "font-size": "var(--viser-typography-fontSize-sm)",
                        "font-weight":
                          "var(--viser-typography-fontWeight-normal)",
                        color: "var(--vscode-button-secondaryForeground)",
                        border: "1px solid var(--vscode-contrastBorder)",
                        "border-radius": "var(--viser-radius-sm)",
                        cursor: disabled() ? "not-allowed" : "pointer",
                        "pointer-events": disabled() ? "none" : "auto",
                        opacity: disabled()
                          ? "var(--viser-opacity-dimmed)"
                          : "1",
                        display: "inline-flex",
                        "align-items": "center",
                        "justify-content": "center",
                      }}
                    >
                      {rowButtonLabel()}
                    </button>
                  </Show>
                </div>
              );
            }}
          </For>
        </Show>
      </div>
    </div>
  );

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        {listContent()}
      </ViserInputComponent>
    </Show>
  );
};

export default ListComponent;
