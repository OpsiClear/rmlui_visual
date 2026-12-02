import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { shouldResetCodeEditorDraft } from "./codeEditorDialogState.ts";

Deno.test("shouldResetCodeEditorDraft initializes from the first open payload", () => {
  assertEquals(
    shouldResetCodeEditorDraft({
      isDirty: false,
      nextContent: "hello",
      nextFilePath: "/tmp/a.py",
      nextOpen: true,
    }),
    true,
  );
});

Deno.test("shouldResetCodeEditorDraft resets when opening a different file", () => {
  assertEquals(
    shouldResetCodeEditorDraft({
      isDirty: true,
      nextContent: "next",
      nextFilePath: "/tmp/b.py",
      nextOpen: true,
      previousContent: "old",
      previousFilePath: "/tmp/a.py",
      previousOpen: true,
    }),
    true,
  );
});

Deno.test("shouldResetCodeEditorDraft preserves dirty edits for the same open file", () => {
  assertEquals(
    shouldResetCodeEditorDraft({
      isDirty: true,
      nextContent: "server update",
      nextFilePath: "/tmp/a.py",
      nextOpen: true,
      previousContent: "old",
      previousFilePath: "/tmp/a.py",
      previousOpen: true,
    }),
    false,
  );
});

Deno.test("shouldResetCodeEditorDraft refreshes clean drafts when server content changes", () => {
  assertEquals(
    shouldResetCodeEditorDraft({
      isDirty: false,
      nextContent: "server update",
      nextFilePath: "/tmp/a.py",
      nextOpen: true,
      previousContent: "old",
      previousFilePath: "/tmp/a.py",
      previousOpen: true,
    }),
    true,
  );
});
