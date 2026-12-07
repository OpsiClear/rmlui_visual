/**
 * Color.tsx - GUI system wrappers for color input.
 *
 * These components integrate ColorSwatch with the viser GUI system.
 * They read from app state via hooks and use hooks to update values.
 *
 * For standalone color picker usage (outside GUI system), use ColorSwatch directly.
 */
import {
  Component,
  createEffect,
  createMemo,
  createSignal,
  Show,
} from "solid-js";
import { ViserInputComponent } from "./common.tsx";
import { GuiRgbaMessage, GuiRgbMessage } from "../WebsocketMessages.ts";
import { ColorSwatch } from "./ColorSwatch.tsx";
import {
  hexToRgb,
  parseToRgba,
  rgbaToHex,
  type RgbaTuple,
  rgbToHex,
  type RgbTuple,
} from "./colorUtils.ts";
import { inputBase, interactiveBase } from "./ComponentStyles.css.ts";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "./HoverTooltip.tsx";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { getSyncedHexValue } from "./colorHexSync.ts";
import { deriveColorHexAria } from "./ariaAttributes.ts";

// ============================================================================
// Shared eye dropper button
// ============================================================================

interface EyeDropperButtonProps {
  disabled: boolean;
  onColorPicked: (rgb: RgbTuple) => void;
}

function EyeDropperButton(props: EyeDropperButtonProps) {
  const hasEyeDropper = createMemo(() =>
    typeof window !== "undefined" && "EyeDropper" in window
  );

  const openEyeDropper = async () => {
    if (!hasEyeDropper() || typeof EyeDropper === "undefined") return;
    try {
      const eyeDropper = new EyeDropper();
      const result = await eyeDropper.open();
      const hex = result.sRGBHex;
      const rgb = hexToRgb(hex);
      if (rgb) {
        props.onColorPicked(rgb);
      }
    } catch {
      // User cancelled or error
    }
  };

  return (
    <Show when={hasEyeDropper()}>
      <HoverTooltip text="Pick color from screen" popup>
        <button
          type="button"
          onClick={openEyeDropper}
          disabled={props.disabled}
          class={interactiveBase}
          style={{
            width: "var(--viser-component-input-height)",
            height: "var(--viser-component-input-height)",
            "flex-shrink": 0,
            display: "flex",
            "align-items": "center",
            "justify-content": "center",
            border: "1px solid var(--vscode-input-border)",
            "border-radius": "var(--viser-radius-sm)",
            "background-color": "var(--vscode-input-background)",
            color: "var(--vscode-foreground)",
            cursor: props.disabled ? "not-allowed" : "pointer",
            padding: 0,
            opacity: props.disabled ? "var(--viser-opacity-disabled)" : 1,
            transition: "background-color var(--viser-motion-fast) ease",
          }}
        >
          <LucideIcon name="pipette" size={14} stroke-width={2} />
        </button>
      </HoverTooltip>
    </Show>
  );
}

// ============================================================================
// RGB Component
// ============================================================================

export const RgbComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, disabled, hint, label, controlLayout } =
    useGuiConfig<GuiRgbMessage>(props.uuid);
  const { setValue } = useGuiActions();

  const value = () => (config()?.value ?? [0, 0, 0]) as RgbTuple;

  // Local hex for the text input
  const [localHex, setLocalHex] = createSignal(rgbToHex(value()));
  const [isHexFocused, setIsHexFocused] = createSignal(false);

  // Sync local hex when prop value changes
  createEffect(() => {
    const propHex = rgbToHex(value());
    const nextHex = getSyncedHexValue({
      isFocused: isHexFocused(),
      localHex: localHex(),
      propHex,
    });
    if (nextHex !== localHex()) {
      setLocalHex(nextHex);
    }
  });

  const handleChange = (newValue: RgbTuple) => {
    setValue(props.uuid, newValue);
    setLocalHex(rgbToHex(newValue));
  };

  const handleHexInput = (hex: string) => {
    setLocalHex(hex);
    const parsed = hexToRgb(hex);
    if (parsed) {
      setValue(props.uuid, parsed);
    }
  };

  const handleHexBlur = () => {
    const parsed = hexToRgb(localHex());
    if (parsed) {
      setLocalHex(rgbToHex(parsed));
    } else {
      setLocalHex(rgbToHex(value()));
    }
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
            display: "flex",
            "align-items": "center",
            gap: "var(--viser-spacing-sm)",
            width: "100%",
          }}
        >
          {/* Color swatch with popover picker */}
          <div
            style={{
              width: "var(--viser-component-input-height)",
              "flex-shrink": 0,
            }}
          >
            <ColorSwatch
              value={value()}
              onChange={handleChange}
              disabled={disabled()}
              triggerStyle={{
                width: "var(--viser-component-input-height)",
                "border-radius": "var(--viser-radius-sm)",
              }}
            />
          </div>

          {/* Hex text input */}
          <input
            type="text"
            class={inputBase}
            id={props.uuid}
            disabled={disabled()}
            aria-label={deriveColorHexAria({
              label: label(),
              disabled: disabled(),
              format: "rgb",
            }).ariaLabel}
            aria-disabled={deriveColorHexAria({
              label: label(),
              disabled: disabled(),
              format: "rgb",
            }).ariaDisabled}
            value={localHex()}
            onInput={(e) => handleHexInput(e.currentTarget.value)}
            onFocus={() => setIsHexFocused(true)}
            onBlur={() => {
              setIsHexFocused(false);
              handleHexBlur();
            }}
            onKeyDown={(e) => e.key === "Enter" && handleHexBlur()}
            style={{
              "flex-grow": 1,
              "min-width": 0,
              height: "var(--viser-component-input-height)",
              padding: "var(--viser-component-input-padding)",
              border: "1px solid var(--vscode-input-border)",
              "border-radius": "var(--viser-radius-sm)",
              "font-size": "var(--viser-component-input-fontSize)",
              "font-family": "var(--viser-typography-fontFamily-mono)",
              "background-color": "var(--vscode-input-background)",
              color: "var(--vscode-input-foreground)",
              "box-sizing": "border-box",
              "text-align": "center",
              "text-transform": "uppercase",
            }}
          />

          {/* Eye dropper button */}
          <EyeDropperButton
            disabled={disabled()}
            onColorPicked={handleChange}
          />
        </div>
      </ViserInputComponent>
    </Show>
  );
};

// ============================================================================
// RGBA Component
// ============================================================================

export const RgbaComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, disabled, hint, label, controlLayout } =
    useGuiConfig<GuiRgbaMessage>(props.uuid);
  const { setValue } = useGuiActions();

  const value = () => (config()?.value ?? [0, 0, 0, 255]) as RgbaTuple;

  // Local hex for the text input (includes alpha)
  const [localHex, setLocalHex] = createSignal(rgbaToHex(value()));
  const [isHexFocused, setIsHexFocused] = createSignal(false);

  // Sync local hex when prop value changes
  createEffect(() => {
    const propHex = rgbaToHex(value());
    const nextHex = getSyncedHexValue({
      isFocused: isHexFocused(),
      localHex: localHex(),
      propHex,
    });
    if (nextHex !== localHex()) {
      setLocalHex(nextHex);
    }
  });

  const handleChange = (newValue: RgbaTuple) => {
    setValue(props.uuid, newValue);
    setLocalHex(rgbaToHex(newValue));
  };

  const handleHexInput = (hex: string) => {
    setLocalHex(hex);
    const parsed = parseToRgba(hex);
    if (parsed) {
      setValue(props.uuid, parsed);
    }
  };

  const handleHexBlur = () => {
    const parsed = parseToRgba(localHex());
    if (parsed) {
      setLocalHex(rgbaToHex(parsed));
    } else {
      setLocalHex(rgbaToHex(value()));
    }
  };

  const handleEyeDropperPick = (rgb: RgbTuple) => {
    // Keep existing alpha when using eye dropper
    const currentAlpha = value()[3];
    handleChange([...rgb, currentAlpha]);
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
            display: "flex",
            "align-items": "center",
            gap: "var(--viser-spacing-sm)",
            width: "100%",
          }}
        >
          {/* Color swatch with popover picker (RGBA mode) */}
          <div
            style={{
              width: "var(--viser-component-input-height)",
              "flex-shrink": 0,
            }}
          >
            <ColorSwatch
              format="rgba"
              value={value()}
              onChange={handleChange}
              disabled={disabled()}
              triggerStyle={{
                width: "var(--viser-component-input-height)",
                "border-radius": "var(--viser-radius-sm)",
              }}
            />
          </div>

          {/* Hex text input (with alpha) */}
          <input
            type="text"
            class={inputBase}
            id={props.uuid}
            disabled={disabled()}
            aria-label={deriveColorHexAria({
              label: label(),
              disabled: disabled(),
              format: "rgba",
            }).ariaLabel}
            aria-disabled={deriveColorHexAria({
              label: label(),
              disabled: disabled(),
              format: "rgba",
            }).ariaDisabled}
            value={localHex()}
            onInput={(e) => handleHexInput(e.currentTarget.value)}
            onFocus={() => setIsHexFocused(true)}
            onBlur={() => {
              setIsHexFocused(false);
              handleHexBlur();
            }}
            onKeyDown={(e) => e.key === "Enter" && handleHexBlur()}
            style={{
              "flex-grow": 1,
              "min-width": 0,
              height: "var(--viser-component-input-height)",
              padding: "var(--viser-component-input-padding)",
              border: "1px solid var(--vscode-input-border)",
              "border-radius": "var(--viser-radius-sm)",
              "font-size": "var(--viser-component-input-fontSize)",
              "font-family": "var(--viser-typography-fontFamily-mono)",
              "background-color": "var(--vscode-input-background)",
              color: "var(--vscode-input-foreground)",
              "box-sizing": "border-box",
              "text-align": "center",
              "text-transform": "uppercase",
            }}
          />

          {/* Eye dropper button */}
          <EyeDropperButton
            disabled={disabled()}
            onColorPicked={handleEyeDropperPick}
          />
        </div>
      </ViserInputComponent>
    </Show>
  );
};
