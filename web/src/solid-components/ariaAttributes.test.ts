import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import { deriveColorHexAria, deriveInputAria } from "./ariaAttributes.ts";

/**
 * U2.6 aria-sweep regression tests.
 *
 * Each of `Dropdown.tsx`, `NumberInput.tsx`, and `Color.tsx` now derives
 * its `aria-label` / `aria-disabled` attributes through `deriveInputAria`
 * (or the format-aware `deriveColorHexAria`). Testing the helper here lets
 * us assert "disabled propagates to aria-disabled", "label propagates to
 * aria-label", and "missing labels fall back to a widget name" — the three
 * properties the U2.6 audit calls out — without spinning up a Solid
 * renderer or JSDOM.
 *
 * If a primitive ever stops using the helper, the JSX still has the
 * attribute set inline, but this test file no longer protects against
 * regressions — call this out in code review.
 */

// =============================================================================
// deriveInputAria — used by Dropdown, NumberInput, and friends
// =============================================================================

Deno.test("Dropdown / NumberInput: aria-disabled is 'true' when disabled is true", () => {
  // U2.6: "Renders with disabled=true and asserts aria-disabled='true'".
  const dropdown = deriveInputAria({
    label: "Mode",
    disabled: true,
    fallback: "Dropdown",
  });
  assertStrictEquals(dropdown.ariaDisabled, "true");

  const numberInput = deriveInputAria({
    label: "Brightness",
    disabled: true,
    fallback: "Number",
  });
  assertStrictEquals(numberInput.ariaDisabled, "true");
});

Deno.test("Dropdown / NumberInput: aria-disabled is undefined when enabled (lets the browser default through)", () => {
  // Setting aria-disabled="false" is technically valid but confuses some
  // screen readers. We mirror the existing inline pattern: omit the
  // attribute entirely when the control is enabled.
  const result = deriveInputAria({
    label: "Mode",
    disabled: false,
    fallback: "Dropdown",
  });
  assertStrictEquals(result.ariaDisabled, undefined);
});

Deno.test("Dropdown / NumberInput: label prop propagates to aria-label verbatim", () => {
  const dropdown = deriveInputAria({
    label: "Render mode",
    disabled: false,
    fallback: "Dropdown",
  });
  assertEquals(dropdown.ariaLabel, "Render mode");

  const numberInput = deriveInputAria({
    label: "Exposure",
    disabled: false,
    fallback: "Number",
  });
  assertEquals(numberInput.ariaLabel, "Exposure");
});

Deno.test("Dropdown / NumberInput: missing label falls back to a per-widget name", () => {
  // Some GUI elements are created without a label (e.g. a slider in a
  // toolbar). The fallback keeps the widget announceable to AT.
  const dropdown = deriveInputAria({
    label: undefined,
    disabled: false,
    fallback: "Dropdown",
  });
  assertEquals(dropdown.ariaLabel, "Dropdown");

  const numberInput = deriveInputAria({
    label: "",
    disabled: false,
    fallback: "Number",
  });
  assertEquals(numberInput.ariaLabel, "Number");
});

// =============================================================================
// deriveColorHexAria — used by RgbComponent and RgbaComponent
// =============================================================================

Deno.test("Color (RGB) hex input: label propagates as '<label> hex value'", () => {
  const result = deriveColorHexAria({
    label: "Background",
    disabled: false,
    format: "rgb",
  });
  assertEquals(result.ariaLabel, "Background hex value");
});

Deno.test("Color (RGBA) hex input: label propagates as '<label> hex value'", () => {
  const result = deriveColorHexAria({
    label: "Tint",
    disabled: false,
    format: "rgba",
  });
  assertEquals(result.ariaLabel, "Tint hex value");
});

Deno.test("Color hex input: empty label falls back to format-specific name", () => {
  // RGB vs RGBA matters because the input width differs (RGBA has an
  // extra alpha pair), and screen-reader users need to know which they
  // are editing.
  assertEquals(
    deriveColorHexAria({
      label: undefined,
      disabled: false,
      format: "rgb",
    }).ariaLabel,
    "RGB hex value",
  );

  assertEquals(
    deriveColorHexAria({
      label: "",
      disabled: false,
      format: "rgba",
    }).ariaLabel,
    "RGBA hex value",
  );
});

Deno.test("Color hex input: aria-disabled propagates the disabled flag", () => {
  const disabled = deriveColorHexAria({
    label: "Background",
    disabled: true,
    format: "rgb",
  });
  assertStrictEquals(disabled.ariaDisabled, "true");

  const enabled = deriveColorHexAria({
    label: "Background",
    disabled: false,
    format: "rgb",
  });
  assertStrictEquals(enabled.ariaDisabled, undefined);
});

// ============================================================================
// R2-W3.5 coverage for the four primitives the re-audit found unlabelled.
// All four route through the shared `deriveInputAria` helper, so the
// per-widget coverage is the convention check: the fallback name is
// correct for the widget and matches what the JSX passes.
// ============================================================================

Deno.test(
  "ToolbarDropdown: falls back to 'Menu' when no hint is provided",
  () => {
    // The toolbar dropdown trigger has no visible label and a possibly-
    // empty `hint` field. The component now passes `hint || undefined`
    // through `deriveInputAria` with fallback="Menu" so AT users hear at
    // least the widget kind.
    assertEquals(
      deriveInputAria({
        label: undefined,
        disabled: false,
        fallback: "Menu",
      }).ariaLabel,
      "Menu",
    );
    // When `hint` IS set we surface it verbatim (the tooltip already
    // shows it visually, so the announcement matches).
    assertEquals(
      deriveInputAria({
        label: "Render mode",
        disabled: false,
        fallback: "Menu",
      }).ariaLabel,
      "Render mode",
    );
  },
);

Deno.test("ToolbarDropdown: disabled trigger propagates aria-disabled", () => {
  assertStrictEquals(
    deriveInputAria({
      label: "Render mode",
      disabled: true,
      fallback: "Menu",
    }).ariaDisabled,
    "true",
  );
});

Deno.test(
  "UploadButton: unlabelled upload falls back to 'Upload file'",
  () => {
    // R2-W3.5: `UploadButton.tsx` previously had no aria-label, so
    // unlabelled instances were announced only as "button" by screen
    // readers. The component now plumbs the GUI message's label (which
    // may be empty) through `deriveInputAria` with fallback="Upload
    // file".
    assertEquals(
      deriveInputAria({
        label: undefined,
        disabled: false,
        fallback: "Upload file",
      }).ariaLabel,
      "Upload file",
    );
    assertEquals(
      deriveInputAria({
        label: "",
        disabled: false,
        fallback: "Upload file",
      }).ariaLabel,
      "Upload file",
    );
    // Provided label wins over the fallback.
    assertEquals(
      deriveInputAria({
        label: "Upload mesh",
        disabled: false,
        fallback: "Upload file",
      }).ariaLabel,
      "Upload mesh",
    );
  },
);

Deno.test(
  "UploadButton: in-flight uploads still report aria-disabled (busy = locked out)",
  () => {
    // The component computes disabled as `disabled || isUploading`. Both
    // arms route through deriveInputAria — assert the disabled side
    // produces the expected aria-disabled.
    assertStrictEquals(
      deriveInputAria({
        label: "Upload mesh",
        disabled: true,
        fallback: "Upload file",
      }).ariaDisabled,
      "true",
    );
  },
);

Deno.test(
  "FileBrowser: tree fallback name is 'File browser' when no label is set",
  () => {
    // R2-W3.5: TreeBase now accepts an `ariaLabel` prop that the
    // FileBrowser populates with `label() || "File browser"`. Test the
    // fallback so we don't ship an unlabelled `<div role="tree">` again.
    const fallback = "File browser";
    assertEquals(
      deriveInputAria({
        label: undefined,
        disabled: false,
        fallback,
      }).ariaLabel,
      "File browser",
    );
    assertEquals(
      deriveInputAria({
        label: "Project files",
        disabled: false,
        fallback,
      }).ariaLabel,
      "Project files",
    );
  },
);
