/**
 * PropertyInput - INTERNAL standard input widgets for property editors.
 *
 * These widgets are used by SceneTreeTable for editing scene node properties.
 * They are NOT exported from index.ts as they're specific to the property
 * editing use case.
 *
 * Each widget follows a consistent pattern:
 * - Input control on the left (text, color swatch, checkbox, etc.)
 * - Save button on the right (shows dirty state)
 * - Consistent styling and spacing
 *
 * Uses public components internally:
 * - ColorSwatch (public) for color picking
 * - INPUT_STYLES (shared) for consistent input appearance
 *
 * @internal
 */
import { Component, Show } from "solid-js";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "./HoverTooltip.tsx";
import { ColorSwatch } from "./ColorSwatch.tsx";
import type { RgbTuple } from "./colorUtils.ts";
import { SIZES } from "./StyleConstants.ts";
import { INPUT_STYLES } from "./common.tsx";
import { inputBase } from "./ComponentStyles.css.ts";

const iconSize = SIZES.iconSizeTiny;

// ============================================================================
// SaveButton - Reusable save button with dirty state
// ============================================================================

interface SaveButtonProps {
  isDirty: boolean;
  onSave: () => void;
}

const SaveButton: Component<SaveButtonProps> = (props) => {
  return (
    <HoverTooltip text={props.isDirty ? "Save changes" : "No changes"} popup>
      <button
        type="button"
        style={{
          width: iconSize,
          height: iconSize,
          padding: "0",
          border: "none",
          background: "none",
          cursor: props.isDirty ? "pointer" : "default",
          display: "flex",
          "align-items": "center",
          "justify-content": "center",
          "flex-shrink": "0",
          outline: "none",
        }}
        onClick={() =>
          props.isDirty && props.onSave()}
        aria-label={props.isDirty ? "Save changes" : "No changes"}
      >
        <span
          style={{
            width: iconSize,
            height: iconSize,
            opacity: props.isDirty ? "1" : "var(--viser-opacity-muted)",
            color: props.isDirty
              ? "var(--vscode-button-background)"
              : "var(--vscode-foreground)",
            display: "inline-flex",
          }}
        >
          <LucideIcon name="save" size={iconSize} stroke-width={2} />
        </span>
      </button>
    </HoverTooltip>
  );
};

// ============================================================================
// TextPropertyInput - Text input with save button
// ============================================================================

export interface TextPropertyInputProps {
  /** Current value */
  value: string;
  /** Initial/server value for dirty comparison */
  initialValue: string;
  /** Called when value changes (on input) */
  onChange: (value: string) => void;
  /** Called when save is triggered */
  onSave: () => void;
  /** Validation function - returns error message or null */
  validate?: (value: string) => string | null;
  /** Use monospace font */
  mono?: boolean;
  /** Placeholder text */
  placeholder?: string;
}

export const TextPropertyInput: Component<TextPropertyInputProps> = (props) => {
  const isDirty = () => props.value !== props.initialValue;
  const error = () => props.validate?.(props.value) ?? null;

  const handleKeyDown = (e: KeyboardEvent) => {
    if (e.key === "Enter") {
      e.preventDefault();
      if (isDirty() && !error()) {
        props.onSave();
      }
    }
  };

  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        gap: "var(--viser-spacing-xs)",
        width: "100%",
      }}
    >
      <input
        type="text"
        class={inputBase}
        style={{
          ...INPUT_STYLES.base,
          flex: "1",
          ...(props.mono ? INPUT_STYLES.mono : {}),
          ...(error() ? INPUT_STYLES.error : {}),
        }}
        value={props.value}
        placeholder={props.placeholder}
        onInput={(e) => props.onChange(e.currentTarget.value)}
        onKeyDown={handleKeyDown}
      />
      <SaveButton isDirty={isDirty() && !error()} onSave={props.onSave} />
    </div>
  );
};

// ============================================================================
// ColorPropertyInput - Color swatch + hex input with save button
// ============================================================================

export interface ColorPropertyInputProps {
  /** Current RGB value [r, g, b] */
  value: RgbTuple;
  /** Initial/server value for dirty comparison */
  initialValue: RgbTuple;
  /** Called when color changes */
  onChange: (value: RgbTuple) => void;
  /** Called when save is triggered */
  onSave: () => void;
  /** String representation for text input */
  valueString: string;
  /** Called when text input changes */
  onStringChange: (value: string) => void;
}

export const ColorPropertyInput: Component<ColorPropertyInputProps> = (
  props,
) => {
  const isDirty = () => {
    const [r1, g1, b1] = props.value;
    const [r2, g2, b2] = props.initialValue;
    return r1 !== r2 || g1 !== g2 || b1 !== b2;
  };

  const handleKeyDown = (e: KeyboardEvent) => {
    if (e.key === "Enter") {
      e.preventDefault();
      if (isDirty()) {
        props.onSave();
      }
    }
  };

  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        gap: "var(--viser-spacing-xs)",
        width: "100%",
      }}
    >
      {/* Color swatch */}
      <div
        style={{
          width: "var(--viser-component-input-height)",
          "flex-shrink": "0",
        }}
      >
        <ColorSwatch
          value={props.value}
          onChange={props.onChange}
        />
      </div>
      {/* Text input for JSON array */}
      <input
        type="text"
        class={inputBase}
        style={{
          ...INPUT_STYLES.base,
          ...INPUT_STYLES.mono,
          flex: "1",
        }}
        value={props.valueString}
        onInput={(e) => props.onStringChange(e.currentTarget.value)}
        onKeyDown={handleKeyDown}
      />
      <SaveButton isDirty={isDirty()} onSave={props.onSave} />
    </div>
  );
};

// ============================================================================
// BooleanPropertyInput - Checkbox/toggle with save button
// ============================================================================

export interface BooleanPropertyInputProps {
  /** Current value */
  value: boolean;
  /** Initial/server value for dirty comparison */
  initialValue: boolean;
  /** Called when value changes */
  onChange: (value: boolean) => void;
  /** Called when save is triggered */
  onSave: () => void;
}

export const BooleanPropertyInput: Component<BooleanPropertyInputProps> = (
  props,
) => {
  const isDirty = () => props.value !== props.initialValue;

  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        gap: "var(--viser-spacing-xs)",
        width: "100%",
      }}
    >
      {/* Checkbox styled as toggle */}
      <button
        type="button"
        role="switch"
        aria-checked={props.value}
        aria-label={props.value ? "Set to false" : "Set to true"}
        class={inputBase}
        style={{
          width: "var(--viser-component-input-height)",
          height: "var(--viser-component-input-height)",
          "flex-shrink": "0",
          display: "flex",
          "align-items": "center",
          "justify-content": "center",
          "border-radius": "var(--viser-radius-sm)",
          border: "1px solid var(--vscode-input-border)",
          "background-color": props.value
            ? "var(--vscode-button-background)"
            : "var(--vscode-input-background)",
          color: props.value
            ? "var(--vscode-button-foreground)"
            : "var(--vscode-input-foreground)",
          cursor: "pointer",
          padding: "0",
          transition: "background-color var(--viser-motion-fast) ease",
        }}
        onClick={() => props.onChange(!props.value)}
      >
        <Show when={props.value}>
          <LucideIcon name="check" size={12} stroke-width={3} />
        </Show>
      </button>
      {/* Value label */}
      <span
        style={{
          flex: "1",
          "font-size": "var(--viser-component-input-fontSize)",
          color: "var(--vscode-input-foreground)",
          "font-family": "var(--viser-typography-fontFamily-mono)",
        }}
      >
        {props.value ? "true" : "false"}
      </span>
      <SaveButton isDirty={isDirty()} onSave={props.onSave} />
    </div>
  );
};

// ============================================================================
// NumberPropertyInput - Number input with save button
// ============================================================================

export interface NumberPropertyInputProps {
  /** Current value as string (for editing) */
  value: string;
  /** Initial/server value for dirty comparison */
  initialValue: string;
  /** Called when value changes */
  onChange: (value: string) => void;
  /** Called when save is triggered */
  onSave: () => void;
  /** Min value */
  min?: number;
  /** Max value */
  max?: number;
  /** Step value */
  step?: number;
}

export const NumberPropertyInput: Component<NumberPropertyInputProps> = (
  props,
) => {
  const isDirty = () => props.value !== props.initialValue;

  const isValid = () => {
    const num = parseFloat(props.value);
    if (isNaN(num)) return false;
    if (props.min !== undefined && num < props.min) return false;
    if (props.max !== undefined && num > props.max) return false;
    return true;
  };

  const handleKeyDown = (e: KeyboardEvent) => {
    if (e.key === "Enter") {
      e.preventDefault();
      if (isDirty() && isValid()) {
        props.onSave();
      }
    }
  };

  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        gap: "var(--viser-spacing-xs)",
        width: "100%",
      }}
    >
      <input
        type="text"
        class={inputBase}
        style={{
          ...INPUT_STYLES.base,
          ...INPUT_STYLES.mono,
          flex: "1",
          ...(!isValid() ? INPUT_STYLES.error : {}),
        }}
        value={props.value}
        onInput={(e) => props.onChange(e.currentTarget.value)}
        onKeyDown={handleKeyDown}
      />
      <SaveButton isDirty={isDirty() && isValid()} onSave={props.onSave} />
    </div>
  );
};

// ============================================================================
// ArrayPropertyInput - Array input (for vectors, etc.) with save button
// ============================================================================

export interface ArrayPropertyInputProps {
  /** Current value as string (JSON array) */
  value: string;
  /** Initial/server value for dirty comparison */
  initialValue: string;
  /** Called when value changes */
  onChange: (value: string) => void;
  /** Called when save is triggered */
  onSave: () => void;
}

export const ArrayPropertyInput: Component<ArrayPropertyInputProps> = (
  props,
) => {
  const isDirty = () => props.value !== props.initialValue;

  const isValid = () => {
    try {
      const parsed = JSON.parse(props.value);
      return Array.isArray(parsed);
    } catch {
      return false;
    }
  };

  const handleKeyDown = (e: KeyboardEvent) => {
    if (e.key === "Enter") {
      e.preventDefault();
      if (isDirty() && isValid()) {
        props.onSave();
      }
    }
  };

  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        gap: "var(--viser-spacing-xs)",
        width: "100%",
      }}
    >
      <input
        type="text"
        class={inputBase}
        style={{
          ...INPUT_STYLES.base,
          ...INPUT_STYLES.mono,
          flex: "1",
          ...(!isValid() ? INPUT_STYLES.error : {}),
        }}
        value={props.value}
        onInput={(e) => props.onChange(e.currentTarget.value)}
        onKeyDown={handleKeyDown}
      />
      <SaveButton isDirty={isDirty() && isValid()} onSave={props.onSave} />
    </div>
  );
};
