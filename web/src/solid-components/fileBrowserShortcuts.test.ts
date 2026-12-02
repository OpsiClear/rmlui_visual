import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { handleFileBrowserShortcutKeyDown } from "./fileBrowserShortcuts.ts";

function createHarness() {
  let renameCount = 0;
  let deleteCount = 0;
  let preventDefaultCount = 0;

  return {
    deleteCount: () => deleteCount,
    event: (key: string) => ({
      key,
      preventDefault: () => {
        preventDefaultCount += 1;
      },
    }),
    onDelete: () => {
      deleteCount += 1;
    },
    onRename: () => {
      renameCount += 1;
    },
    preventDefaultCount: () => preventDefaultCount,
    renameCount: () => renameCount,
  };
}

Deno.test("handleFileBrowserShortcutKeyDown renames a single selected item on F2", () => {
  const harness = createHarness();

  const handled = handleFileBrowserShortcutKeyDown({
    event: harness.event("F2"),
    isDisabled: false,
    isEditable: true,
    onDelete: harness.onDelete,
    onRename: harness.onRename,
    selectedCount: 1,
  });

  assertEquals(handled, true);
  assertEquals(harness.renameCount(), 1);
  assertEquals(harness.deleteCount(), 0);
  assertEquals(harness.preventDefaultCount(), 1);
});

Deno.test("handleFileBrowserShortcutKeyDown deletes selected items on Delete", () => {
  const harness = createHarness();

  const handled = handleFileBrowserShortcutKeyDown({
    event: harness.event("Delete"),
    isDisabled: false,
    isEditable: true,
    onDelete: harness.onDelete,
    onRename: harness.onRename,
    selectedCount: 2,
  });

  assertEquals(handled, true);
  assertEquals(harness.renameCount(), 0);
  assertEquals(harness.deleteCount(), 1);
  assertEquals(harness.preventDefaultCount(), 1);
});

Deno.test("handleFileBrowserShortcutKeyDown ignores shortcuts when hidden state is non-interactive", () => {
  const harness = createHarness();

  const handled = handleFileBrowserShortcutKeyDown({
    event: harness.event("F2"),
    isDisabled: true,
    isEditable: true,
    onDelete: harness.onDelete,
    onRename: harness.onRename,
    selectedCount: 1,
  });

  assertEquals(handled, false);
  assertEquals(harness.renameCount(), 0);
  assertEquals(harness.deleteCount(), 0);
  assertEquals(harness.preventDefaultCount(), 0);
});
