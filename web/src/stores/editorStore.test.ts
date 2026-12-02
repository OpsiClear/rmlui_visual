import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createEditorStore } from "./editorStore.ts";

Deno.test("createEditorStore opens and closes editor state", () => {
  const store = createEditorStore();

  assertEquals(store.state.isOpen, false);
  assertEquals(store.actions.isEditorOpen(), false);

  store.actions.openEditor({
    componentUuid: "component-1",
    filePath: "/tmp/file.py",
    content: "print('hi')",
    language: "python",
    readonly: true,
  });

  assertEquals(store.state.isOpen, true);
  assertEquals(store.actions.isEditorOpen(), true);
  assertEquals(store.state.componentUuid, "component-1");
  assertEquals(store.state.filePath, "/tmp/file.py");
  assertEquals(store.state.content, "print('hi')");
  assertEquals(store.state.language, "python");
  assertEquals(store.state.readonly, true);

  store.actions.closeEditor();

  assertEquals(store.state.isOpen, false);
  assertEquals(store.state.componentUuid, null);
  assertEquals(store.state.filePath, null);
  assertEquals(store.state.content, "");
  assertEquals(store.state.language, "plaintext");
  assertEquals(store.state.readonly, false);
});
