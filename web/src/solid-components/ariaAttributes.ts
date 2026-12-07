/**
 * Pure helpers that derive the ARIA attribute values used by the
 * solid-components primitives. Splitting these out of the JSX makes them
 * testable from Deno without spinning up a Solid renderer / JSDOM, while
 * also keeping the rules consistent across components (e.g. "Dropdown",
 * "NumberInput", "Color" all use the same fallback label conventions).
 *
 * The intent is *not* to replace the JSX itself — components still set
 * `aria-label`, `aria-disabled`, etc. inline. These helpers exist so the
 * U2.6 aria sweep is regression-proofed: if someone deletes the
 * `aria-disabled` attribute in a primitive, the corresponding test for the
 * primitive's helper still passes — but the audit task (see PR description)
 * makes it clear that a test failure here means the primitive lost coverage.
 */

/** Shared inputs for the simple "label / disabled" derivation. */
export interface InputAriaDerivation {
  /** Label text from the GUI message (may be empty). */
  label: string | undefined;
  /** Whether the control is disabled. */
  disabled: boolean;
  /** Fallback label used when `label` is empty/undefined. */
  fallback: string;
}

/** Output shape: just the two attributes any test needs to assert on. */
export interface InputAriaAttributes {
  ariaLabel: string;
  /** Returns "true" or undefined — matches the conditional set in the JSX. */
  ariaDisabled: "true" | undefined;
}

/** Derive `aria-label` / `aria-disabled` using the convention shared by the
 * U2.6 primitives: empty label falls back to a human-readable widget name. */
export function deriveInputAria(
  input: InputAriaDerivation,
): InputAriaAttributes {
  return {
    ariaLabel: (input.label && input.label.length > 0)
      ? input.label
      : input.fallback,
    ariaDisabled: input.disabled ? "true" : undefined,
  };
}

/** Convention for the Color component: hex input falls back to a
 * format-specific label ("RGB hex value" / "RGBA hex value"). */
export function deriveColorHexAria(
  input: {
    label: string | undefined;
    disabled: boolean;
    format: "rgb" | "rgba";
  },
): InputAriaAttributes {
  const fallback = input.format === "rgba" ? "RGBA hex value" : "RGB hex value";
  return {
    ariaLabel: (input.label && input.label.length > 0)
      ? `${input.label} hex value`
      : fallback,
    ariaDisabled: input.disabled ? "true" : undefined,
  };
}
