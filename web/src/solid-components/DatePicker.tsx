import { Component, createMemo, createSignal, For, Show } from "solid-js";
import { Popover } from "@kobalte/core/popover";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "./HoverTooltip.tsx";
import { ViserInputComponent } from "./common.tsx";
import { GuiDateMessage } from "../WebsocketMessages.ts";
import {
  buttonBase,
  calendarDay,
  inputBase,
  interactiveBase,
} from "./ComponentStyles.css.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { ariaDayLabel, DAY_NAMES_FULL, MONTH_NAMES } from "./datePickerAria.ts";

// Re-export for callers that prefer importing from the component module.
export { ariaDayLabel, DAY_NAMES_FULL, MONTH_NAMES };

const DAY_NAMES = ["Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"];

interface CalendarDay {
  date: number;
  month: number; // 0-11
  year: number;
  isCurrentMonth: boolean;
  isToday: boolean;
  isSelected: boolean;
  isDisabled: boolean;
  dateString: string; // YYYY-MM-DD format
}

function parseDate(dateString: string | null): Date | null {
  if (!dateString) return null;
  const [year, month, day] = dateString.split("-").map(Number);
  return new Date(year, month - 1, day);
}

function formatDate(date: Date): string {
  const year = date.getFullYear();
  const month = String(date.getMonth() + 1).padStart(2, "0");
  const day = String(date.getDate()).padStart(2, "0");
  return `${year}-${month}-${day}`;
}

function formatDisplayDate(dateString: string | null): string {
  if (!dateString) return "";
  const date = parseDate(dateString);
  if (!date) return "";
  return `${
    MONTH_NAMES[date.getMonth()].slice(0, 3)
  } ${date.getDate()}, ${date.getFullYear()}`;
}

const DatePickerComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, disabled, hint, label, controlLayout, value } =
    useGuiConfig<GuiDateMessage>(props.uuid);
  const { setValue } = useGuiActions();

  const [isOpen, setIsOpen] = createSignal(false);

  // Calendar navigation state
  const [viewYear, setViewYear] = createSignal(new Date().getFullYear());
  const [viewMonth, setViewMonth] = createSignal(new Date().getMonth());

  // Reset view to selected date when popover opens
  const handleOpenChange = (open: boolean) => {
    const val = value() as string | null;
    if (open && val) {
      const date = parseDate(val);
      if (date) {
        setViewYear(date.getFullYear());
        setViewMonth(date.getMonth());
      }
    } else if (open) {
      // Default to current month if no value
      const today = new Date();
      setViewYear(today.getFullYear());
      setViewMonth(today.getMonth());
    }
    setIsOpen(open);
  };

  const today = new Date();
  const todayString = formatDate(today);

  // Check if a date is disabled (must be defined before calendarDays memo)
  const isDateDisabled = (dateString: string): boolean => {
    const c = config();
    if (c?.props?.min_date && dateString < c.props.min_date) return true;
    if (c?.props?.max_date && dateString > c.props.max_date) return true;
    return false;
  };

  // Generate calendar days for current view
  const calendarDays = createMemo((): CalendarDay[] => {
    const year = viewYear();
    const month = viewMonth();
    const firstDay = new Date(year, month, 1);
    const lastDay = new Date(year, month + 1, 0);
    const startDayOfWeek = firstDay.getDay();
    const daysInMonth = lastDay.getDate();
    const currentValue = value() as string | null;

    const days: CalendarDay[] = [];

    // Previous month days
    const prevMonthLastDay = new Date(year, month, 0).getDate();
    for (let i = startDayOfWeek - 1; i >= 0; i--) {
      const date = prevMonthLastDay - i;
      const prevMonth = month === 0 ? 11 : month - 1;
      const prevYear = month === 0 ? year - 1 : year;
      const dateString = formatDate(new Date(prevYear, prevMonth, date));
      days.push({
        date,
        month: prevMonth,
        year: prevYear,
        isCurrentMonth: false,
        isToday: dateString === todayString,
        isSelected: dateString === currentValue,
        isDisabled: isDateDisabled(dateString),
        dateString,
      });
    }

    // Current month days
    for (let date = 1; date <= daysInMonth; date++) {
      const dateString = formatDate(new Date(year, month, date));
      days.push({
        date,
        month,
        year,
        isCurrentMonth: true,
        isToday: dateString === todayString,
        isSelected: dateString === currentValue,
        isDisabled: isDateDisabled(dateString),
        dateString,
      });
    }

    // Next month days to fill the grid (6 rows x 7 days = 42)
    const remainingDays = 42 - days.length;
    for (let date = 1; date <= remainingDays; date++) {
      const nextMonth = month === 11 ? 0 : month + 1;
      const nextYear = month === 11 ? year + 1 : year;
      const dateString = formatDate(new Date(nextYear, nextMonth, date));
      days.push({
        date,
        month: nextMonth,
        year: nextYear,
        isCurrentMonth: false,
        isToday: dateString === todayString,
        isSelected: dateString === currentValue,
        isDisabled: isDateDisabled(dateString),
        dateString,
      });
    }

    return days;
  });

  const handleDateSelect = (day: CalendarDay) => {
    if (day.isDisabled || disabled()) return;
    setValue(props.uuid, day.dateString);
    setIsOpen(false);
  };

  const goToPrevMonth = () => {
    if (viewMonth() === 0) {
      setViewMonth(11);
      setViewYear(viewYear() - 1);
    } else {
      setViewMonth(viewMonth() - 1);
    }
  };

  const goToNextMonth = () => {
    if (viewMonth() === 11) {
      setViewMonth(0);
      setViewYear(viewYear() + 1);
    } else {
      setViewMonth(viewMonth() + 1);
    }
  };

  const goToToday = () => {
    const today = new Date();
    setViewYear(today.getFullYear());
    setViewMonth(today.getMonth());
  };

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        <div
          style={{
            position: "relative",
            display: "flex",
            "align-items": "center",
            gap: "var(--viser-spacing-xs)",
          }}
        >
          <Popover open={isOpen()} onOpenChange={handleOpenChange}>
            <Popover.Trigger
              class={`${inputBase} ${interactiveBase}`}
              disabled={disabled()}
              style={{
                width: "100%",
                padding: "var(--viser-component-input-padding)",
                "padding-right":
                  "var(--viser-component-datePicker-inputPaddingRight)",
                "letter-spacing":
                  "var(--viser-component-typography-letterSpacingTight)",
                height: "var(--viser-component-input-height)",
                border: "1px solid var(--vscode-input-border)",
                "border-radius": "var(--viser-radius-sm)",
                "font-size": "var(--viser-component-input-fontSize)",
                "background-color": "var(--vscode-input-background)",
                color: value()
                  ? "var(--vscode-input-foreground)"
                  : "var(--vscode-input-placeholderForeground)",
                "box-sizing": "border-box",
                "text-align": "left",
                cursor: disabled() ? "not-allowed" : "pointer",
                display: "flex",
                "align-items": "center",
                "justify-content": "space-between",
              }}
            >
              <span>
                {value()
                  ? formatDisplayDate(value() as string | null)
                  : (config()?.props?.placeholder || "Select date")}
              </span>
              <span
                style={{
                  position: "absolute",
                  right: "var(--viser-component-datePicker-iconRight)",
                  color: "var(--vscode-descriptionForeground)",
                  display: "inline-flex",
                }}
              >
                <LucideIcon
                  name="calendar"
                  size={14}
                  stroke-width={2}
                />
              </span>
            </Popover.Trigger>

            <Popover.Portal>
              <Popover.Content
                role="dialog"
                aria-label="Date picker"
                aria-modal="false"
                style={{
                  "background-color": "var(--vscode-editorWidget-background)",
                  border: "1px solid var(--vscode-editorWidget-border)",
                  "border-radius": "var(--viser-radius-sm)",
                  padding: "var(--viser-component-datePicker-popoverPadding)",
                  "box-shadow":
                    "var(--viser-shadow-dropdown, 0 4px 12px rgba(0, 0, 0, 0.15))",
                  "z-index": "var(--viser-zIndex-popover)",
                  width: "var(--viser-component-datePicker-calendarWidth)",
                }}
              >
                {
                  /*
                   * Header with month/year navigation. `aria-live="polite"`
                   * announces month changes (e.g. via prev/next buttons) to
                   * screen readers without interrupting in-flight speech.
                   */
                }
                <div
                  aria-live="polite"
                  style={{
                    display: "flex",
                    "align-items": "center",
                    "justify-content": "space-between",
                    "margin-bottom": "var(--viser-spacing-md)",
                  }}
                >
                  <HoverTooltip text="Previous month" popup>
                    <button
                      type="button"
                      onClick={goToPrevMonth}
                      class={interactiveBase}
                      aria-label="Previous month"
                      style={{
                        background: "transparent",
                        border: "none",
                        cursor: "pointer",
                        padding: "var(--viser-spacing-xs)",
                        "border-radius": "var(--viser-radius-xs)",
                        display: "flex",
                        "align-items": "center",
                        "justify-content": "center",
                        color: "var(--vscode-foreground)",
                      }}
                    >
                      <LucideIcon
                        name="chevron-left"
                        size={16}
                        stroke-width={2}
                      />
                    </button>
                  </HoverTooltip>

                  <HoverTooltip text="Go to today" popup>
                    <button
                      type="button"
                      onClick={goToToday}
                      aria-label={`Go to today (showing ${
                        MONTH_NAMES[viewMonth()]
                      } ${viewYear()})`}
                      style={{
                        background: "transparent",
                        border: "none",
                        cursor: "pointer",
                        padding:
                          "var(--viser-spacing-xs) var(--viser-spacing-sm)",
                        "border-radius": "var(--viser-radius-xs)",
                        "font-size": "var(--viser-typography-fontSize-sm)",
                        "font-weight": "500",
                        color: "var(--vscode-foreground)",
                      }}
                    >
                      {MONTH_NAMES[viewMonth()]} {viewYear()}
                    </button>
                  </HoverTooltip>

                  <HoverTooltip text="Next month" popup>
                    <button
                      type="button"
                      onClick={goToNextMonth}
                      class={interactiveBase}
                      aria-label="Next month"
                      style={{
                        background: "transparent",
                        border: "none",
                        cursor: "pointer",
                        padding: "var(--viser-spacing-xs)",
                        "border-radius": "var(--viser-radius-xs)",
                        display: "flex",
                        "align-items": "center",
                        "justify-content": "center",
                        color: "var(--vscode-foreground)",
                      }}
                    >
                      <LucideIcon
                        name="chevron-right"
                        size={16}
                        stroke-width={2}
                      />
                    </button>
                  </HoverTooltip>
                </div>

                {
                  /*
                   * Calendar grid — APG Date Picker pattern. The wrapping
                   * `<div role="grid">` is followed by the day-name header
                   * (`role="row"` of `role="columnheader"` cells) and one
                   * `role="row"` per week containing 7 `role="gridcell"`
                   * day cells.
                   */
                }
                <div role="grid" aria-label="Calendar">
                  {/* Day names header (column headers). */}
                  <div
                    role="row"
                    style={{
                      display: "grid",
                      "grid-template-columns": "repeat(7, 1fr)",
                      gap: "var(--viser-component-datePicker-dayGridGap)",
                      "margin-bottom": "var(--viser-spacing-xs)",
                    }}
                  >
                    <For each={DAY_NAMES}>
                      {(day, dayIdx) => (
                        <div
                          role="columnheader"
                          aria-label={DAY_NAMES_FULL[dayIdx()]}
                          style={{
                            "text-align": "center",
                            "font-size": "var(--viser-typography-fontSize-sm)",
                            color: "var(--vscode-descriptionForeground)",
                            padding: "var(--viser-spacing-xs)",
                            "font-weight": "500",
                          }}
                        >
                          {day}
                        </div>
                      )}
                    </For>
                  </div>

                  {/* 6 rows × 7 days = 42 cells. Each row has role=row. */}
                  <For each={[0, 1, 2, 3, 4, 5]}>
                    {(rowIdx) => (
                      <div
                        role="row"
                        style={{
                          display: "grid",
                          "grid-template-columns": "repeat(7, 1fr)",
                          gap: "var(--viser-component-datePicker-dayGridGap)",
                        }}
                      >
                        <For
                          each={calendarDays().slice(
                            rowIdx * 7,
                            rowIdx * 7 + 7,
                          )}
                        >
                          {(day) => (
                            <div role="gridcell">
                              <button
                                class={calendarDay}
                                type="button"
                                data-selected={day.isSelected || undefined}
                                data-today={day.isToday || undefined}
                                aria-label={ariaDayLabel(
                                  day.year,
                                  day.month,
                                  day.date,
                                )}
                                aria-selected={day.isSelected}
                                aria-current={day.isToday ? "date" : undefined}
                                aria-disabled={day.isDisabled || undefined}
                                onClick={() => handleDateSelect(day)}
                                disabled={day.isDisabled}
                                style={{
                                  width: "100%",
                                  "aspect-ratio": "1",
                                  border: "none",
                                  "border-radius": "var(--viser-radius-xs)",
                                  cursor: day.isDisabled
                                    ? "not-allowed"
                                    : "pointer",
                                  "font-size":
                                    "var(--viser-typography-fontSize-sm)",
                                  padding: "0",
                                  display: "flex",
                                  "align-items": "center",
                                  "justify-content": "center",
                                  color: day.isSelected
                                    ? "var(--vscode-button-foreground)"
                                    : day.isDisabled
                                    ? "var(--vscode-disabledForeground)"
                                    : day.isCurrentMonth
                                    ? "var(--vscode-foreground)"
                                    : "var(--vscode-descriptionForeground)",
                                  opacity: day.isDisabled
                                    ? "var(--viser-opacity-disabled)"
                                    : 1,
                                }}
                              >
                                {day.date}
                              </button>
                            </div>
                          )}
                        </For>
                      </div>
                    )}
                  </For>
                </div>

                {/* Today button */}
                <div
                  style={{
                    "margin-top": "var(--viser-spacing-md)",
                    "border-top": "1px solid var(--vscode-editorWidget-border)",
                    "padding-top": "var(--viser-spacing-sm)",
                    display: "flex",
                    "justify-content": "center",
                  }}
                >
                  <button
                    type="button"
                    onClick={() => {
                      const todayStr = formatDate(new Date());
                      if (!isDateDisabled(todayStr)) {
                        setValue(props.uuid, todayStr);
                        setIsOpen(false);
                      }
                    }}
                    style={{
                      background: "transparent",
                      border:
                        "1px solid var(--vscode-button-border, var(--vscode-editorWidget-border))",
                      "border-radius": "var(--viser-radius-sm)",
                      cursor: "pointer",
                      padding:
                        "var(--viser-spacing-xs) var(--viser-spacing-md)",
                      "font-size": "var(--viser-typography-fontSize-sm)",
                      color: "var(--vscode-button-secondaryForeground)",
                    }}
                  >
                    Today
                  </button>
                </div>
              </Popover.Content>
            </Popover.Portal>
          </Popover>

          {/* Clear button */}
          <Show when={config()?.props?.clearable && value()}>
            <HoverTooltip text="Clear date" popup>
              <button
                type="button"
                onClick={() => setValue(props.uuid, null)}
                disabled={disabled()}
                class={buttonBase}
                style={{
                  position: "absolute",
                  right: "var(--viser-component-datePicker-clearButtonRight)",
                  top: "50%",
                  transform: "translateY(-50%)",
                  border: "none",
                  background: "transparent",
                  cursor: disabled() ? "not-allowed" : "pointer",
                  "pointer-events": disabled() ? "none" : "auto",
                  padding: "var(--viser-spacing-xs)",
                  display: "flex",
                  "align-items": "center",
                  "justify-content": "center",
                  color: "var(--vscode-descriptionForeground)",
                  "z-index": 1,
                }}
              >
                <LucideIcon name="x" size={14} stroke-width={2} />
              </button>
            </HoverTooltip>
          </Show>
        </div>
      </ViserInputComponent>
    </Show>
  );
};

export default DatePickerComponent;
