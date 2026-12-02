/**
 * ColorSwatch - PUBLIC standalone color picker component.
 *
 * A context-free color picker with simple value/onChange interface.
 * Supports both RGB and RGBA color formats.
 *
 * Features:
 * - HSV color picker with saturation/brightness gradient
 * - Hue slider bar
 * - Alpha slider bar (when format="rgba")
 * - RGB/RGBA numeric inputs
 * - Hex input
 * - Eye dropper tool (when browser supports it)
 *
 * @example
 * ```tsx
 * // RGB mode (default)
 * const [color, setColor] = createSignal<RgbTuple>([255, 0, 0]);
 * <ColorSwatch value={color()} onChange={setColor} />
 *
 * // RGBA mode
 * const [colorA, setColorA] = createSignal<RgbaTuple>([255, 0, 0, 128]);
 * <ColorSwatch value={colorA()} onChange={setColorA} format="rgba" />
 * ```
 */
import {
  batch,
  Component,
  createEffect,
  createMemo,
  createSignal,
  JSX,
  onCleanup,
  Show,
} from "solid-js";
import { Popover } from "@kobalte/core/popover";
import {
  clampRgb,
  hexToRgb,
  hsvToRgb,
  parseToRgba,
  rgbaToHex,
  type RgbaTuple,
  rgbToHex,
  rgbToHsv,
  type RgbTuple,
} from "./colorUtils.ts";
import { interactiveBase } from "./ComponentStyles.css.ts";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "./HoverTooltip.tsx";
import { COLOR_PICKER, SHADOWS } from "./StyleConstants.ts";
import { getSyncedHexValue } from "./colorHexSync.ts";

// ============================================================================
// Props interfaces
// ============================================================================

interface ColorSwatchBaseProps {
  /** Whether the swatch is disabled */
  disabled?: boolean;
  /** Custom trigger style overrides */
  triggerStyle?: JSX.CSSProperties;
}

export interface ColorSwatchRgbProps extends ColorSwatchBaseProps {
  /** RGB format (default) */
  format?: "rgb";
  /** Current RGB value [r, g, b] where each is 0-255 */
  value: RgbTuple;
  /** Called when color changes */
  onChange: (value: RgbTuple) => void;
}

export interface ColorSwatchRgbaProps extends ColorSwatchBaseProps {
  /** RGBA format */
  format: "rgba";
  /** Current RGBA value [r, g, b, a] where each is 0-255 */
  value: RgbaTuple;
  /** Called when color changes */
  onChange: (value: RgbaTuple) => void;
}

export type ColorSwatchProps = ColorSwatchRgbProps | ColorSwatchRgbaProps;

// ============================================================================
// Main component
// ============================================================================

/**
 * Standalone color swatch with HSV picker popover.
 * Does not depend on GuiComponentContext - just takes value and onChange.
 */
export const ColorSwatch: Component<ColorSwatchProps> = (props) => {
  const isRgba = () => props.format === "rgba";
  const [isOpen, setIsOpen] = createSignal(false);

  // HSV state
  const [hue, setHue] = createSignal(0);
  const [saturation, setSaturation] = createSignal(100);
  const [brightness, setBrightness] = createSignal(100);

  // RGB input values (as strings for editing)
  const [rInput, setRInput] = createSignal("255");
  const [gInput, setGInput] = createSignal("0");
  const [bInput, setBInput] = createSignal("0");
  const [aInput, setAInput] = createSignal("255");

  // Local hex for display
  const getHex = () =>
    isRgba()
      ? rgbaToHex(props.value as RgbaTuple)
      : rgbToHex(props.value as RgbTuple);
  const [localHex, setLocalHex] = createSignal(getHex());
  const [isHexFocused, setIsHexFocused] = createSignal(false);

  // Refs and drag state
  let gradientRef: HTMLDivElement | undefined;
  let hueRef: HTMLDivElement | undefined;
  let alphaRef: HTMLDivElement | undefined;
  const [dragging, setDragging] = createSignal<
    "gradient" | "hue" | "alpha" | null
  >(null);

  // Check if EyeDropper API is available
  const hasEyeDropper = createMemo(() =>
    typeof window !== "undefined" && "EyeDropper" in window
  );

  // Computed color values
  const previewRgb = createMemo(() =>
    hsvToRgb(hue(), saturation(), brightness())
  );
  const previewHex = createMemo(() => rgbToHex(previewRgb()));
  const pureHue = createMemo(() => rgbToHex(hsvToRgb(hue(), 100, 100)));
  const currentAlpha = createMemo(() =>
    isRgba() ? (props.value as RgbaTuple)[3] : 255
  );

  // Sync HSV and RGB inputs when popover opens
  createEffect(() => {
    if (isOpen()) {
      const [r, g, b] = props.value;
      const [h, s, v] = rgbToHsv(r, g, b);
      batch(() => {
        setHue(h);
        setSaturation(s);
        setBrightness(v);
        setRInput(String(r));
        setGInput(String(g));
        setBInput(String(b));
        if (isRgba()) {
          setAInput(String((props.value as RgbaTuple)[3]));
        }
        setLocalHex(getHex());
      });
    }
  });

  // Sync local hex when prop value changes
  createEffect(() => {
    const propHex = getHex();
    const nextHex = getSyncedHexValue({
      isFocused: isHexFocused(),
      localHex: localHex(),
      propHex,
    });
    if (nextHex !== localHex()) {
      setLocalHex(nextHex);
    }
  });

  const commitColor = (rgb?: RgbTuple, alpha?: number) => {
    const finalRgb = rgb || hsvToRgb(hue(), saturation(), brightness());
    if (isRgba()) {
      const finalAlpha = alpha ?? clampRgb(aInput());
      const rgba: RgbaTuple = [...finalRgb, finalAlpha];
      batch(() => {
        (props as ColorSwatchRgbaProps).onChange(rgba);
        setLocalHex(rgbaToHex(rgba));
        setRInput(String(finalRgb[0]));
        setGInput(String(finalRgb[1]));
        setBInput(String(finalRgb[2]));
        setAInput(String(finalAlpha));
      });
    } else {
      batch(() => {
        (props as ColorSwatchRgbProps).onChange(finalRgb);
        setLocalHex(rgbToHex(finalRgb));
        setRInput(String(finalRgb[0]));
        setGInput(String(finalRgb[1]));
        setBInput(String(finalRgb[2]));
      });
    }
  };

  const handleHexChange = (v: string) => {
    setLocalHex(v);
    if (isRgba()) {
      const parsed = parseToRgba(v);
      if (parsed) {
        const [h, s, br] = rgbToHsv(parsed[0], parsed[1], parsed[2]);
        batch(() => {
          setHue(h);
          setSaturation(s);
          setBrightness(br);
          setRInput(String(parsed[0]));
          setGInput(String(parsed[1]));
          setBInput(String(parsed[2]));
          setAInput(String(parsed[3]));
          (props as ColorSwatchRgbaProps).onChange(parsed);
        });
      }
    } else {
      const parsed = hexToRgb(v);
      if (parsed) {
        const [h, s, br] = rgbToHsv(parsed[0], parsed[1], parsed[2]);
        batch(() => {
          setHue(h);
          setSaturation(s);
          setBrightness(br);
          setRInput(String(parsed[0]));
          setGInput(String(parsed[1]));
          setBInput(String(parsed[2]));
          (props as ColorSwatchRgbProps).onChange(parsed);
        });
      }
    }
  };

  const handleHexBlur = () => {
    if (isRgba()) {
      const parsed = parseToRgba(localHex());
      if (parsed) {
        setLocalHex(rgbaToHex(parsed));
      } else {
        setLocalHex(rgbaToHex(props.value as RgbaTuple));
      }
    } else {
      const parsed = hexToRgb(localHex());
      if (parsed) {
        setLocalHex(rgbToHex(parsed));
      } else {
        setLocalHex(rgbToHex(props.value as RgbTuple));
      }
    }
  };

  const handleRgbInputChange = (channel: "r" | "g" | "b", value: string) => {
    if (channel === "r") setRInput(value);
    else if (channel === "g") setGInput(value);
    else setBInput(value);

    const r = clampRgb(channel === "r" ? value : rInput());
    const g = clampRgb(channel === "g" ? value : gInput());
    const b = clampRgb(channel === "b" ? value : bInput());

    const [h, s, v] = rgbToHsv(r, g, b);
    batch(() => {
      setHue(h);
      setSaturation(s);
      setBrightness(v);
    });
    commitColor([r, g, b]);
  };

  const handleRgbInputBlur = (channel: "r" | "g" | "b") => {
    const val = channel === "r"
      ? rInput()
      : channel === "g"
      ? gInput()
      : bInput();
    const num = clampRgb(val);
    if (channel === "r") setRInput(String(num));
    else if (channel === "g") setGInput(String(num));
    else setBInput(String(num));
  };

  const handleAlphaInputChange = (value: string) => {
    setAInput(value);
    const alpha = clampRgb(value);
    const r = clampRgb(rInput());
    const g = clampRgb(gInput());
    const b = clampRgb(bInput());
    commitColor([r, g, b], alpha);
  };

  const handleAlphaInputBlur = () => {
    const num = clampRgb(aInput());
    setAInput(String(num));
  };

  // Eye dropper
  const openEyeDropper = async () => {
    if (!hasEyeDropper() || typeof EyeDropper === "undefined") return;
    try {
      const eyeDropper = new EyeDropper();
      const result = await eyeDropper.open();
      const hex = result.sRGBHex;
      const rgb = hexToRgb(hex);
      if (rgb) {
        const [h, s, v] = rgbToHsv(rgb[0], rgb[1], rgb[2]);
        batch(() => {
          setHue(h);
          setSaturation(s);
          setBrightness(v);
        });
        commitColor(rgb);
      }
    } catch {
      // User cancelled or error
    }
  };

  // Gradient interaction
  const handleGradientMove = (clientX: number, clientY: number) => {
    if (!gradientRef) return;
    const rect = gradientRef.getBoundingClientRect();
    const x = Math.max(0, Math.min(1, (clientX - rect.left) / rect.width));
    const y = Math.max(0, Math.min(1, (clientY - rect.top) / rect.height));
    batch(() => {
      setSaturation(Math.round(x * 100));
      setBrightness(Math.round((1 - y) * 100));
    });
    commitColor();
  };

  // Hue interaction
  const handleHueMove = (clientY: number) => {
    if (!hueRef) return;
    const rect = hueRef.getBoundingClientRect();
    const y = Math.max(0, Math.min(1, (clientY - rect.top) / rect.height));
    setHue(Math.min(359, Math.round(y * 360)));
    commitColor();
  };

  // Alpha interaction
  const handleAlphaMove = (clientY: number) => {
    if (!alphaRef) return;
    const rect = alphaRef.getBoundingClientRect();
    const y = Math.max(0, Math.min(1, (clientY - rect.top) / rect.height));
    const alpha = Math.round((1 - y) * 255);
    setAInput(String(alpha));
    const r = clampRgb(rInput());
    const g = clampRgb(gInput());
    const b = clampRgb(bInput());
    commitColor([r, g, b], alpha);
  };

  const handleMouseMove = (e: MouseEvent) => {
    if (dragging() === "gradient") handleGradientMove(e.clientX, e.clientY);
    else if (dragging() === "hue") handleHueMove(e.clientY);
    else if (dragging() === "alpha") handleAlphaMove(e.clientY);
  };

  const handleMouseUp = () => setDragging(null);

  // Event listener management
  createEffect(() => {
    if (dragging()) {
      globalThis.addEventListener("mousemove", handleMouseMove);
      globalThis.addEventListener("mouseup", handleMouseUp);
    }
    onCleanup(() => {
      globalThis.removeEventListener("mousemove", handleMouseMove);
      globalThis.removeEventListener("mouseup", handleMouseUp);
    });
  });

  // Display color for trigger
  const displayColor = () =>
    isRgba()
      ? `rgba(${(props.value as RgbaTuple).slice(0, 3).join(",")},${
        (props.value as RgbaTuple)[3] / 255
      })`
      : rgbToHex(props.value as RgbTuple);

  // Compact input style - uses shared input tokens for consistency
  const rgbInputStyle = {
    width: "100%",
    height: "var(--viser-component-input-height)",
    padding: "0 var(--viser-spacing-sm)",
    border: "1px solid var(--vscode-input-border)",
    "border-radius": "var(--viser-radius-sm)",
    "font-size": "var(--viser-component-input-fontSize)",
    "font-family": "var(--viser-typography-fontFamily-mono)",
    "background-color": "var(--vscode-input-background)",
    color: "var(--vscode-input-foreground)",
    "text-align": "center" as const,
    transition: "border-color var(--viser-motion-fast) ease",
  };

  return (
    <Popover open={isOpen()} onOpenChange={setIsOpen}>
      <Popover.Trigger
        class={interactiveBase}
        disabled={props.disabled}
        style={{
          width: "100%",
          height: "var(--viser-component-input-height)",
          "flex-shrink": 0,
          "border-radius": "var(--viser-radius-sm)",
          border: "1px solid var(--vscode-input-border)",
          "background-color": displayColor(),
          "box-shadow": "var(--viser-shadow-colorSwatch)",
          cursor: props.disabled ? "not-allowed" : "pointer",
          padding: 0,
          transition:
            "box-shadow var(--viser-motion-fast) ease, border-color var(--viser-motion-fast) ease",
          ...props.triggerStyle,
        }}
        aria-label="Pick color"
      />

      <Popover.Portal>
        <Popover.Content
          style={{
            "background-color": "var(--vscode-editorWidget-background)",
            border: "1px solid var(--vscode-editorWidget-border)",
            "border-radius": "var(--viser-radius-md)",
            padding: "var(--viser-spacing-md)",
            "box-shadow": "var(--viser-shadow-dropdown)",
            "z-index": "var(--viser-zIndex-popover)",
            width: isRgba() ? COLOR_PICKER.widthRgba : COLOR_PICKER.width,
          }}
        >
          {/* Picker area: SV gradient + Hue bar + Alpha bar (if RGBA) */}
          <div
            style={{
              display: "flex",
              gap: "var(--viser-spacing-md)",
              "margin-bottom": "var(--viser-spacing-md)",
            }}
          >
            {/* SV gradient */}
            <div
              ref={gradientRef}
              onMouseDown={(e) => {
                e.preventDefault();
                setDragging("gradient");
                handleGradientMove(e.clientX, e.clientY);
              }}
              style={{
                flex: "1",
                height: COLOR_PICKER.saturationHeight,
                position: "relative",
                "border-radius": "var(--viser-radius-sm)",
                cursor: "crosshair",
                background:
                  `linear-gradient(to top, #000, transparent), linear-gradient(to right, #fff, ${pureHue()})`,
                border: "1px solid var(--vscode-editorWidget-border)",
              }}
            >
              {/* Picker crosshair */}
              <div
                style={{
                  position: "absolute",
                  left: `${saturation()}%`,
                  top: `${100 - brightness()}%`,
                  width: COLOR_PICKER.thumbSize,
                  height: COLOR_PICKER.thumbSize,
                  "border-radius": "50%",
                  border: `${COLOR_PICKER.thumbBorder} solid #fff`,
                  "box-shadow":
                    "0 0 0 1px rgba(0,0,0,0.3), inset 0 0 0 1px rgba(0,0,0,0.2)",
                  transform: "translate(-50%, -50%)",
                  "pointer-events": "none",
                  "background-color": previewHex(),
                }}
              />
            </div>

            {/* Hue bar */}
            <div
              ref={hueRef}
              onMouseDown={(e) => {
                e.preventDefault();
                setDragging("hue");
                handleHueMove(e.clientY);
              }}
              style={{
                width: COLOR_PICKER.barWidth,
                height: COLOR_PICKER.saturationHeight,
                position: "relative",
                "border-radius": "var(--viser-radius-sm)",
                cursor: "ns-resize",
                background:
                  "linear-gradient(to bottom, #f00, #ff0, #0f0, #0ff, #00f, #f0f, #f00)",
                border: "1px solid var(--vscode-editorWidget-border)",
              }}
            >
              {/* Hue slider */}
              <div
                style={{
                  position: "absolute",
                  left: "-2px",
                  right: "-2px",
                  top: `${(hue() / 360) * 100}%`,
                  height: "var(--viser-component-slider-trackHeight)",
                  "border-radius": "var(--viser-radius-xs)",
                  background: "#fff",
                  border: "1px solid rgba(0,0,0,0.3)",
                  "box-shadow": SHADOWS.sm,
                  transform: "translateY(-50%)",
                  "pointer-events": "none",
                }}
              />
            </div>

            {/* Alpha bar (only for RGBA) */}
            <Show when={isRgba()}>
              <div
                ref={alphaRef}
                onMouseDown={(e) => {
                  e.preventDefault();
                  setDragging("alpha");
                  handleAlphaMove(e.clientY);
                }}
                style={{
                  width: COLOR_PICKER.barWidth,
                  height: COLOR_PICKER.saturationHeight,
                  position: "relative",
                  "border-radius": "var(--viser-radius-sm)",
                  cursor: "ns-resize",
                  background:
                    `linear-gradient(to bottom, ${previewHex()}, var(--vscode-editorWidget-background))`,
                  border: "1px solid var(--vscode-editorWidget-border)",
                }}
              >
                {/* Alpha slider */}
                <div
                  style={{
                    position: "absolute",
                    left: "-2px",
                    right: "-2px",
                    top: `${((255 - currentAlpha()) / 255) * 100}%`,
                    height: "var(--viser-component-slider-trackHeight)",
                    "border-radius": "var(--viser-radius-xs)",
                    background: "#fff",
                    border: "1px solid rgba(0,0,0,0.3)",
                    "box-shadow": SHADOWS.sm,
                    transform: "translateY(-50%)",
                    "pointer-events": "none",
                  }}
                />
              </div>
            </Show>
          </div>

          {/* RGB(A) inputs row */}
          <div
            style={{
              display: "flex",
              gap: "var(--viser-spacing-sm)",
              "margin-bottom": "var(--viser-spacing-md)",
            }}
          >
            {/* R input */}
            <div
              style={{
                flex: 1,
                display: "flex",
                "flex-direction": "column",
                gap: "var(--viser-spacing-xs)",
              }}
            >
              <span
                style={{
                  "font-size": "var(--viser-typography-fontSize-sm)",
                  color: "var(--vscode-descriptionForeground)",
                  "text-align": "center",
                  "text-transform": "lowercase",
                }}
              >
                r
              </span>
              <input
                type="text"
                value={rInput()}
                onInput={(e) =>
                  handleRgbInputChange("r", e.currentTarget.value)}
                onBlur={() => handleRgbInputBlur("r")}
                onKeyDown={(e) => e.key === "Enter" && handleRgbInputBlur("r")}
                style={rgbInputStyle}
              />
            </div>
            {/* G input */}
            <div
              style={{
                flex: 1,
                display: "flex",
                "flex-direction": "column",
                gap: "var(--viser-spacing-xs)",
              }}
            >
              <span
                style={{
                  "font-size": "var(--viser-typography-fontSize-sm)",
                  color: "var(--vscode-descriptionForeground)",
                  "text-align": "center",
                  "text-transform": "lowercase",
                }}
              >
                g
              </span>
              <input
                type="text"
                value={gInput()}
                onInput={(e) =>
                  handleRgbInputChange("g", e.currentTarget.value)}
                onBlur={() => handleRgbInputBlur("g")}
                onKeyDown={(e) => e.key === "Enter" && handleRgbInputBlur("g")}
                style={rgbInputStyle}
              />
            </div>
            {/* B input */}
            <div
              style={{
                flex: 1,
                display: "flex",
                "flex-direction": "column",
                gap: "var(--viser-spacing-xs)",
              }}
            >
              <span
                style={{
                  "font-size": "var(--viser-typography-fontSize-sm)",
                  color: "var(--vscode-descriptionForeground)",
                  "text-align": "center",
                  "text-transform": "lowercase",
                }}
              >
                b
              </span>
              <input
                type="text"
                value={bInput()}
                onInput={(e) =>
                  handleRgbInputChange("b", e.currentTarget.value)}
                onBlur={() => handleRgbInputBlur("b")}
                onKeyDown={(e) => e.key === "Enter" && handleRgbInputBlur("b")}
                style={rgbInputStyle}
              />
            </div>
            {/* A input (only for RGBA) */}
            <Show when={isRgba()}>
              <div
                style={{
                  flex: 1,
                  display: "flex",
                  "flex-direction": "column",
                  gap: "var(--viser-spacing-xs)",
                }}
              >
                <span
                  style={{
                    "font-size": "var(--viser-typography-fontSize-sm)",
                    color: "var(--vscode-descriptionForeground)",
                    "text-align": "center",
                    "text-transform": "lowercase",
                  }}
                >
                  a
                </span>
                <input
                  type="text"
                  value={aInput()}
                  onInput={(e) => handleAlphaInputChange(e.currentTarget.value)}
                  onBlur={handleAlphaInputBlur}
                  onKeyDown={(e) => e.key === "Enter" && handleAlphaInputBlur()}
                  style={rgbInputStyle}
                />
              </div>
            </Show>
          </div>

          {/* Hex input + Eyedropper row */}
          <div
            style={{
              display: "flex",
              gap: "var(--viser-spacing-sm)",
              "align-items": "stretch",
            }}
          >
            {/* Hex input */}
            <div
              style={{
                flex: 1,
                display: "flex",
                "flex-direction": "column",
                gap: "var(--viser-spacing-xs)",
              }}
            >
              <span
                style={{
                  "font-size": "var(--viser-typography-fontSize-sm)",
                  color: "var(--vscode-descriptionForeground)",
                  "text-transform": "lowercase",
                }}
              >
                hex
              </span>
              <input
                type="text"
                value={localHex()}
                onInput={(e) => handleHexChange(e.currentTarget.value)}
                onFocus={() => setIsHexFocused(true)}
                onBlur={() => {
                  setIsHexFocused(false);
                  handleHexBlur();
                }}
                onKeyDown={(e) => e.key === "Enter" && handleHexBlur()}
                style={{
                  ...rgbInputStyle,
                  "text-transform": "uppercase",
                  "letter-spacing": "0.5px",
                }}
              />
            </div>

            {/* Eyedropper button */}
            <Show when={hasEyeDropper()}>
              <div
                style={{
                  display: "flex",
                  "flex-direction": "column",
                  gap: "var(--viser-spacing-xs)",
                }}
              >
                <span
                  style={{
                    "font-size": "var(--viser-typography-fontSize-sm)",
                    color: "transparent",
                  }}
                >
                  -
                </span>
                <HoverTooltip text="Pick color from screen" popup>
                  <button
                    type="button"
                    onClick={openEyeDropper}
                    class={interactiveBase}
                    style={{
                      width: "var(--viser-component-input-height)",
                      height: "var(--viser-component-input-height)",
                      display: "flex",
                      "align-items": "center",
                      "justify-content": "center",
                      border: "1px solid var(--vscode-input-border)",
                      "border-radius": "var(--viser-radius-sm)",
                      "background-color": "var(--vscode-input-background)",
                      color: "var(--vscode-foreground)",
                      cursor: "pointer",
                      padding: 0,
                      transition:
                        "background-color var(--viser-motion-fast) ease",
                    }}
                  >
                    <LucideIcon name="pipette" size={12} stroke-width={2} />
                  </button>
                </HoverTooltip>
              </div>
            </Show>
          </div>
        </Popover.Content>
      </Popover.Portal>
    </Popover>
  );
};
