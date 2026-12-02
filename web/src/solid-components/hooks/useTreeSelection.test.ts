import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { createRoot, createSignal } from "solid-js";

import { useTreeSelection } from "./useTreeSelection.ts";

Deno.test("useTreeSelection blocks updates after disabled becomes true", () => {
  createRoot((dispose: () => void) => {
    const [value, setValue] = createSignal<string | string[] | null>(null);
    const [disabled, setDisabled] = createSignal(false);

    const selection = useTreeSelection<string>({
      value,
      onChange: (nextValue) => setValue(() => nextValue),
      selectable: true,
      disabled,
    });

    selection.handleSelect("alpha");
    assertEquals(value(), "alpha");

    setDisabled(true);
    selection.handleSelect("beta");
    assertEquals(value(), "alpha");

    dispose();
  });
});

Deno.test("useTreeSelection switches between single and multi select modes reactively", () => {
  createRoot((dispose: () => void) => {
    const [value, setValue] = createSignal<string | string[] | null>(null);
    const [multiSelect, setMultiSelect] = createSignal(false);

    const selection = useTreeSelection<string>({
      value,
      onChange: (nextValue) => setValue(() => nextValue),
      selectable: true,
      multiSelect,
    });

    selection.handleSelect("alpha");
    assertEquals(value(), "alpha");

    setMultiSelect(true);
    selection.handleSelect("beta");
    assertEquals(value(), ["alpha", "beta"]);

    selection.handleSelect("alpha");
    assertEquals(value(), ["beta"]);

    setMultiSelect(false);
    selection.handleSelect("beta");
    assertEquals(value(), null);

    dispose();
  });
});
