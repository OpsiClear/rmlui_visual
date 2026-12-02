import { Component, createEffect, createSignal, For, Show } from "solid-js";
import { GuiTableMessage } from "../WebsocketMessages.ts";
import { ViserInputComponent } from "./common.tsx";
import { tableActionButton } from "./ComponentStyles.css.ts";
import { TABLE } from "./StyleConstants.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";

const TableComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, disabled, hint, label, controlLayout, value } =
    useGuiConfig<GuiTableMessage>(props.uuid);
  const { setValue, sendMessage } = useGuiActions();

  const [editingCell, setEditingCell] = createSignal<[number, number] | null>(
    null,
  );
  const [editValue, setEditValue] = createSignal<string>("");

  // Local state for optimistic updates (rows only - selection uses store directly)
  const [localRows, setLocalRows] = createSignal<string[][]>(
    config()?.props?.rows ?? [],
  );

  // Selection value - single source of truth from store (no local state)
  const selectedValue = () => value() ?? null;

  // Sync localRows with props.rows when props change
  createEffect(() => {
    setLocalRows(config()?.props?.rows ?? []);
  });

  const handleRowButtonClick = (rowIndex: number, e: MouseEvent) => {
    e.stopPropagation();
    if (disabled()) return;
    sendMessage({
      type: "GuiUpdateMessage",
      uuid: props.uuid,
      updates: { _button_action: { type: "row", index: rowIndex } },
    });
  };

  const handleCellButtonClick = (
    rowIndex: number,
    cellIndex: number,
    e: MouseEvent,
  ) => {
    e.stopPropagation();
    if (disabled()) return;
    sendMessage({
      type: "GuiUpdateMessage",
      uuid: props.uuid,
      updates: {
        _button_action: { type: "cell", row: rowIndex, col: cellIndex },
      },
    });
  };

  const handleRowClick = (index: number) => {
    if (disabled()) return;
    if (config()?.props?.cell_selectable) {
      return;
    }
    // Radio behavior: if row_selection_radio is enabled, don't allow deselection
    // by clicking the same row (standard radio button behavior)
    const isRadioMode = config()?.props?.row_selection_radio;
    if (isRadioMode && selectedValue() === index) {
      return; // Already selected, do nothing (radio behavior)
    }
    // For non-radio mode, allow toggle (click same row to deselect)
    const newValue = isRadioMode
      ? index
      : (selectedValue() === index ? null : index);
    setValue(props.uuid, newValue);
  };

  const handleCellClick = (
    rowIndex: number,
    cellIndex: number,
    e: MouseEvent,
  ) => {
    const c = config();
    if (disabled()) return;

    if (c?.props?.cell_selectable) {
      e.stopPropagation();

      const cellKey: [number, number] = [rowIndex, cellIndex];
      const currentValue = selectedValue();
      const isCurrentlySelected = currentValue !== null &&
        Array.isArray(currentValue) &&
        currentValue.length === 2 &&
        currentValue[0] === rowIndex &&
        currentValue[1] === cellIndex;

      if (isCurrentlySelected && c.props.editable) {
        setEditingCell(cellKey);
        setEditValue(localRows()[rowIndex][cellIndex]);
      } else if (!isCurrentlySelected) {
        // Only update if selecting a different cell
        setValue(props.uuid, cellKey);
      }
      // If already selected and not editable, do nothing
    } else if (c?.props?.editable) {
      e.stopPropagation();
      setEditingCell([rowIndex, cellIndex]);
      setEditValue(localRows()[rowIndex][cellIndex]);
    }
  };

  const handleCellEdit = (
    rowIndex: number,
    cellIndex: number,
    newValue: string,
  ) => {
    if (!config()?.props?.editable) return;

    const newRows = localRows().map((row: string[], rIdx: number) =>
      rIdx === rowIndex
        ? row.map((cell: string, cIdx: number) =>
          cIdx === cellIndex ? newValue : cell
        )
        : [...row] // Clone row to create plain array
    );
    setLocalRows(newRows);

    // Clone to plain arrays for Worker postMessage (Proxy objects can't be cloned)
    const plainRows = newRows.map((row: string[]) => [...row]);
    sendMessage({
      type: "GuiUpdateMessage",
      uuid: props.uuid,
      updates: { rows: plainRows },
    });

    setEditingCell(null);
    setEditValue("");
  };

  const handleCellEditKeyDown = (
    e: KeyboardEvent,
    rowIndex: number,
    cellIndex: number,
  ) => {
    if (e.key === "Enter") {
      handleCellEdit(rowIndex, cellIndex, editValue());
    } else if (e.key === "Escape") {
      setEditingCell(null);
      setEditValue("");
    }
  };

  const handleBooleanToggle = (
    rowIndex: number,
    cellIndex: number,
    e: Event,
  ) => {
    e.stopPropagation();
    if (disabled() || !config()?.props?.editable) return;

    const currentValue = localRows()[rowIndex][cellIndex];
    const newValue = currentValue === "true" ? "false" : "true";

    const newRows = localRows().map((row: string[], rIdx: number) =>
      rIdx === rowIndex
        ? row.map((cell: string, cIdx: number) =>
          cIdx === cellIndex ? newValue : cell
        )
        : [...row] // Clone row to create plain array
    );
    setLocalRows(newRows);

    // Clone to plain arrays for Worker postMessage (Proxy objects can't be cloned)
    const plainRows = newRows.map((row: string[]) => [...row]);
    sendMessage({
      type: "GuiUpdateMessage",
      uuid: props.uuid,
      updates: { rows: plainRows },
    });
  };

  const handleDropdownChange = (
    rowIndex: number,
    cellIndex: number,
    newValue: string | null,
  ) => {
    if (disabled() || !config()?.props?.editable || newValue === null) return;

    const newRows = localRows().map((row: string[], rIdx: number) =>
      rIdx === rowIndex
        ? row.map((cell: string, cIdx: number) =>
          cIdx === cellIndex ? newValue : cell
        )
        : [...row] // Clone row to create plain array
    );
    setLocalRows(newRows);

    // Clone to plain arrays for Worker postMessage (Proxy objects can't be cloned)
    const plainRows = newRows.map((row: string[]) => [...row]);
    sendMessage({
      type: "GuiUpdateMessage",
      uuid: props.uuid,
      updates: { rows: plainRows },
    });
  };

  const handleToggleChange = (
    rowIndex: number,
    cellIndex: number,
    checked: boolean,
  ) => {
    if (disabled() || !config()?.props?.editable) return;

    const newValue = checked ? "true" : "false";

    const newRows = localRows().map((row: string[], rIdx: number) =>
      rIdx === rowIndex
        ? row.map((cell: string, cIdx: number) =>
          cIdx === cellIndex ? newValue : cell
        )
        : [...row] // Clone row to create plain array
    );
    setLocalRows(newRows);

    // Clone to plain arrays for Worker postMessage (Proxy objects can't be cloned)
    const plainRows = newRows.map((row: string[]) => [...row]);
    sendMessage({
      type: "GuiUpdateMessage",
      uuid: props.uuid,
      updates: { rows: plainRows },
    });
  };

  const isDropdownColumn = (cellIndex: number): boolean => {
    return config()?.props?.dropdown_columns
      ? Object.prototype.hasOwnProperty.call(
        config()?.props?.dropdown_columns,
        cellIndex,
      )
      : false;
  };

  const isToggleColumn = (cellIndex: number): boolean => {
    return config()?.props?.toggle_columns
      ? config()!.props.toggle_columns.includes(cellIndex)
      : false;
  };

  const isBooleanColumn = (cellIndex: number): boolean => {
    return config()?.props?.boolean_columns
      ? config()!.props.boolean_columns.includes(cellIndex)
      : false;
  };

  const isRowSelected = (index: number): boolean => {
    const val = selectedValue();
    if (val === null) return false;
    if (config()?.props?.cell_selectable) return false;
    return val === index;
  };

  const isCellSelected = (rowIndex: number, cellIndex: number): boolean => {
    if (!config()?.props?.cell_selectable) return false;
    const val = selectedValue();
    if (val === null) return false;
    if (!Array.isArray(val) || val.length !== 2) return false;
    return val[0] === rowIndex && val[1] === cellIndex;
  };

  const tableContent = () => (
    <div
      style={{
        "max-height": TABLE.maxHeight,
        overflow: "auto",
        border: "1px solid var(--vscode-panel-border)",
        "border-radius": "var(--viser-radius-sm)",
        background: "var(--vscode-input-background)",
        color: "var(--vscode-input-foreground)",
      }}
    >
      <Show
        when={(config()?.props?.rows?.length ?? 0) > 0}
        fallback={
          <div
            style={{
              padding: "var(--viser-spacing-lg)",
              "text-align": "center",
              color: "var(--vscode-foreground)",
            }}
          >
            No data
          </div>
        }
      >
        <table
          style={{
            width: "100%",
            "border-collapse": "collapse",
            "table-layout": "fixed",
          }}
        >
          <thead>
            <tr
              style={{
                background: "var(--vscode-editorWidget-background)",
                color: "var(--vscode-editorWidget-foreground)",
                "border-bottom": "1px solid var(--vscode-panel-border)",
              }}
            >
              <Show when={config()?.props?.row_selection_radio}>
                <th
                  style={{
                    width: "var(--viser-component-table-radioColumnWidth)",
                    padding: "var(--viser-component-table-cellPadding)",
                    color: "inherit",
                    "text-transform": "uppercase",
                    "letter-spacing": TABLE.letterSpacing,
                  }}
                />
              </Show>
              <For each={config()?.props?.columns ?? []}>
                {(col: string) => (
                  <th
                    style={{
                      "font-weight":
                        "var(--viser-typography-fontWeight-medium)",
                      "font-size": "var(--viser-typography-fontSize-sm)",
                      padding: "var(--viser-component-table-cellPadding)",
                      color: "inherit",
                      "text-align": "left",
                      "text-transform": "uppercase",
                      "letter-spacing": TABLE.letterSpacing,
                    }}
                  >
                    {col}
                  </th>
                )}
              </For>
              <Show when={config()?.props?.row_buttons}>
                <th
                  style={{
                    "font-weight": "var(--viser-typography-fontWeight-medium)",
                    "font-size": "var(--viser-typography-fontSize-sm)",
                    padding: "var(--viser-component-table-cellPadding)",
                    width: "auto",
                    color: "inherit",
                    "text-align": "left",
                    "text-transform": "uppercase",
                    "letter-spacing": TABLE.letterSpacing,
                  }}
                >
                  Actions
                </th>
              </Show>
            </tr>
          </thead>
          <tbody>
            <For each={localRows()}>
              {(row: string[], rowIndexAccessor) => {
                const rowIndex = rowIndexAccessor();
                return (
                  <tr
                    onClick={() => handleRowClick(rowIndex)}
                    aria-selected={isRowSelected(rowIndex)}
                    style={{
                      cursor: config()?.props?.disabled
                        ? "not-allowed"
                        : config()?.props?.cell_selectable
                        ? "default"
                        : "pointer",
                      background: isRowSelected(rowIndex)
                        ? undefined // Let CSS class handle selection color
                        : rowIndex % 2 === 1
                        ? "var(--vscode-keybindingTable-rowsBackground)"
                        : "transparent",
                      opacity: config()?.props?.disabled
                        ? "var(--viser-opacity-disabled)"
                        : 1,
                      transition: "background-color 0.1s ease",
                    }}
                  >
                    <Show when={config()?.props?.row_selection_radio}>
                      <td
                        style={{
                          padding: "var(--viser-component-table-cellPadding)",
                          "text-align": "center",
                        }}
                      >
                        <input
                          type="radio"
                          name={`table-radio-${props.uuid}`}
                          checked={isRowSelected(rowIndex)}
                          disabled={config()?.props?.disabled}
                          onChange={() => handleRowClick(rowIndex)}
                          onClick={(e) => e.stopPropagation()}
                          style={{
                            cursor: config()?.props?.disabled
                              ? "not-allowed"
                              : "pointer",
                            margin: 0,
                          }}
                        />
                      </td>
                    </Show>
                    <For each={row}>
                      {(cell: string, cellIndexAccessor) => {
                        const cellIndex = cellIndexAccessor();
                        const isSelected = () =>
                          isCellSelected(rowIndex, cellIndex);
                        const isEditing = () => {
                          const ec = editingCell();
                          return ec !== null && ec[0] === rowIndex &&
                            ec[1] === cellIndex;
                        };
                        const cellButtonLabel = () =>
                          config()?.props?.cell_buttons?.[rowIndex]
                            ?.[cellIndex];

                        return (
                          <td
                            onClick={(e) =>
                              handleCellClick(rowIndex, cellIndex, e)}
                            aria-selected={isSelected()}
                            style={{
                              "font-size":
                                "var(--viser-typography-fontSize-sm)",
                              padding:
                                "var(--viser-component-table-cellPadding)",
                              cursor: config()?.props?.disabled
                                ? "not-allowed"
                                : config()?.props?.editable ||
                                    config()?.props?.cell_selectable
                                ? "pointer"
                                : "default",
                              position: "relative",
                              "border-bottom":
                                "1px solid var(--vscode-editorWidget-border)",
                            }}
                          >
                            <div
                              style={{
                                display: "flex",
                                "align-items": "center",
                                gap: "var(--viser-spacing-sm)",
                              }}
                            >
                              <div style={{ flex: 1 }}>
                                <Show
                                  when={isDropdownColumn(cellIndex)}
                                  fallback={
                                    <Show
                                      when={isToggleColumn(cellIndex)}
                                      fallback={
                                        <Show
                                          when={isBooleanColumn(cellIndex)}
                                          fallback={
                                            <Show
                                              when={isEditing()}
                                              fallback={cell}
                                            >
                                              <input
                                                type="text"
                                                value={editValue()}
                                                onInput={(e) =>
                                                  setEditValue(
                                                    e.currentTarget.value,
                                                  )}
                                                onBlur={() =>
                                                  handleCellEdit(
                                                    rowIndex,
                                                    cellIndex,
                                                    editValue(),
                                                  )}
                                                onKeyDown={(e) =>
                                                  handleCellEditKeyDown(
                                                    e,
                                                    rowIndex,
                                                    cellIndex,
                                                  )}
                                                autofocus
                                                style={{
                                                  width: "100%",
                                                  "box-sizing": "border-box",
                                                  "font-size":
                                                    "var(--viser-typography-fontSize-sm)",
                                                  padding:
                                                    "var(--viser-spacing-xs) var(--viser-spacing-sm)",
                                                }}
                                                onClick={(e) =>
                                                  e.stopPropagation()}
                                              />
                                            </Show>
                                          }
                                        >
                                          <input
                                            type="checkbox"
                                            checked={cell === "true"}
                                            onChange={(e) =>
                                              handleBooleanToggle(
                                                rowIndex,
                                                cellIndex,
                                                e,
                                              )}
                                            disabled={config()?.props
                                              ?.disabled ||
                                              !config()?.props?.editable}
                                            onClick={(e) => e.stopPropagation()}
                                          />
                                        </Show>
                                      }
                                    >
                                      <input
                                        type="checkbox"
                                        checked={cell === "true"}
                                        onChange={(e) =>
                                          handleToggleChange(
                                            rowIndex,
                                            cellIndex,
                                            e.currentTarget.checked,
                                          )}
                                        disabled={config()?.props?.disabled ||
                                          !config()?.props?.editable}
                                        onClick={(e) => e.stopPropagation()}
                                      />
                                    </Show>
                                  }
                                >
                                  <select
                                    value={cell}
                                    onChange={(e) =>
                                      handleDropdownChange(
                                        rowIndex,
                                        cellIndex,
                                        e.currentTarget.value,
                                      )}
                                    disabled={config()?.props?.disabled ||
                                      !config()?.props?.editable}
                                    onClick={(e) => e.stopPropagation()}
                                  >
                                    <For
                                      each={config()?.props?.dropdown_columns
                                        ?.[cellIndex] ?? []}
                                    >
                                      {(option: string) => (
                                        <option value={option}>{option}</option>
                                      )}
                                    </For>
                                  </select>
                                </Show>
                              </div>
                              <Show when={cellButtonLabel()}>
                                <button
                                  type="button"
                                  class={tableActionButton}
                                  onClick={(e) =>
                                    handleCellButtonClick(
                                      rowIndex,
                                      cellIndex,
                                      e,
                                    )}
                                  disabled={config()?.props?.disabled}
                                >
                                  {cellButtonLabel()}
                                </button>
                              </Show>
                            </div>
                          </td>
                        );
                      }}
                    </For>
                    <Show when={config()?.props?.row_buttons?.[rowIndex]}>
                      <td
                        style={{
                          "font-size": "var(--viser-typography-fontSize-sm)",
                          padding: "var(--viser-component-table-cellPadding)",
                        }}
                      >
                        <button
                          type="button"
                          class={tableActionButton}
                          onClick={(e) => handleRowButtonClick(rowIndex, e)}
                          disabled={config()?.props?.disabled}
                        >
                          {config()!.props.row_buttons![rowIndex]}
                        </button>
                      </td>
                    </Show>
                  </tr>
                );
              }}
            </For>
          </tbody>
        </table>
      </Show>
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
        {tableContent()}
      </ViserInputComponent>
    </Show>
  );
};

export default TableComponent;
