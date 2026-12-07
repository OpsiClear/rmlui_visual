import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  syncSingleInputValue,
  syncTextInputElements,
} from "./uncontrolledInputSync.ts";

Deno.test("syncTextInputElements updates the mounted single-line input when visible", () => {
  const input = { value: "" };

  syncTextInputElements({
    inputElement: input,
    isFocused: false,
    isMultiline: false,
    value: "hello",
    visible: true,
  });

  assertEquals(input.value, "hello");
});

Deno.test("syncTextInputElements updates the mounted textarea when multiline", () => {
  const textarea = { value: "" };

  syncTextInputElements({
    isFocused: false,
    isMultiline: true,
    textareaElement: textarea,
    value: "multiline",
    visible: true,
  });

  assertEquals(textarea.value, "multiline");
});

Deno.test("syncTextInputElements skips hidden or focused fields", () => {
  const input = { value: "kept" };

  syncTextInputElements({
    inputElement: input,
    isFocused: false,
    isMultiline: false,
    value: "hidden",
    visible: false,
  });
  syncTextInputElements({
    inputElement: input,
    isFocused: true,
    isMultiline: false,
    value: "focused",
    visible: true,
  });

  assertEquals(input.value, "kept");
});

Deno.test("syncSingleInputValue updates visible unfocused inputs", () => {
  const input = { value: "" };

  syncSingleInputValue({
    inputElement: input,
    isFocused: false,
    value: "42",
    visible: true,
  });

  assertEquals(input.value, "42");
});
