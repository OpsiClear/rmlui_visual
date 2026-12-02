/**
 * Hook for managing tree selection state.
 * Supports single-select and multi-select modes.
 */
import { Accessor, createSignal } from "solid-js";

type MaybeAccessor<T> = T | Accessor<T>;

export interface UseTreeSelectionOptions<T = string> {
  /** Initial selected values */
  defaultValue?: T | T[] | null;
  /** Controlled selected value(s) */
  value?: Accessor<T | T[] | null>;
  /** Callback when selection changes */
  onChange?: (value: T | T[] | null) => void;
  /** Enable multi-select mode */
  multiSelect?: MaybeAccessor<boolean>;
  /** Whether selection is enabled */
  selectable?: MaybeAccessor<boolean>;
  /** Whether tree is disabled */
  disabled?: MaybeAccessor<boolean>;
}

export interface TreeSelectionResult<T = string> {
  /** Current selected values as array */
  selectedValues: Accessor<T[]>;
  /** Check if a specific value is selected */
  isSelected: (value: T) => boolean;
  /** Handle selection of a value (toggle or set based on mode) */
  handleSelect: (value: T) => void;
  /** Clear all selections */
  clearSelection: () => void;
  /** Select specific values (replaces current selection) */
  setSelection: (values: T[]) => void;
}

/**
 * Normalize value to array for consistent handling.
 */
function normalizeToArray<T>(value: T | T[] | null | undefined): T[] {
  if (value === null || value === undefined) return [];
  if (Array.isArray(value)) return value;
  return [value];
}

function resolveBooleanOption(
  value: MaybeAccessor<boolean> | undefined,
  fallback: boolean,
): boolean {
  if (value === undefined) return fallback;
  return typeof value === "function" ? value() : value;
}

/**
 * Hook for managing tree selection state.
 *
 * Single-select mode:
 *   const { isSelected, handleSelect } = useTreeSelection({ multiSelect: false });
 *
 * Multi-select mode:
 *   const { isSelected, handleSelect } = useTreeSelection({ multiSelect: true });
 *
 * Controlled mode:
 *   const [value, setValue] = createSignal<string | null>(null);
 *   const { isSelected, handleSelect } = useTreeSelection({
 *     value: () => value(),
 *     onChange: setValue
 *   });
 */
export function useTreeSelection<T = string>(
  options: UseTreeSelectionOptions<T> = {},
): TreeSelectionResult<T> {
  // Internal state for uncontrolled mode
  const [internalValue, setInternalValue] = createSignal<T | T[] | null>(
    options.defaultValue ?? null,
  );

  // Use controlled or uncontrolled state
  const isControlled = options.value !== undefined;

  const rawValue = (): T | T[] | null => {
    return isControlled ? options.value!() : internalValue();
  };

  const selectedValues: Accessor<T[]> = () => {
    return normalizeToArray(rawValue());
  };

  const updateValue = (newValue: T | T[] | null) => {
    if (isControlled) {
      options.onChange?.(newValue);
    } else {
      setInternalValue(() => newValue);
    }
  };

  const isSelected = (value: T): boolean => {
    return selectedValues().includes(value);
  };

  const isMultiSelect = (): boolean => {
    return resolveBooleanOption(options.multiSelect, false);
  };

  const isSelectable = (): boolean => {
    return resolveBooleanOption(options.selectable, false);
  };

  const isDisabled = (): boolean => {
    return resolveBooleanOption(options.disabled, false);
  };

  const handleSelect = (value: T): void => {
    // Check if selection is allowed
    if (!isSelectable() || isDisabled()) return;

    if (isMultiSelect()) {
      // Multi-select: toggle in/out of array
      const current = selectedValues();
      if (current.includes(value)) {
        updateValue(current.filter((v) => v !== value));
      } else {
        updateValue([...current, value]);
      }
    } else {
      // Single-select: toggle or replace
      const current = selectedValues();
      if (current.includes(value)) {
        updateValue(null);
      } else {
        updateValue(value);
      }
    }
  };

  const clearSelection = (): void => {
    updateValue(isMultiSelect() ? [] : null);
  };

  const setSelection = (values: T[]): void => {
    if (isMultiSelect()) {
      updateValue(values);
    } else {
      updateValue(values.length > 0 ? values[0] : null);
    }
  };

  return {
    selectedValues,
    isSelected,
    handleSelect,
    clearSelection,
    setSelection,
  };
}
