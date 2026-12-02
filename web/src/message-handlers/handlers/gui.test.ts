import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { Message } from "../../WebsocketMessages.ts";
import { createToolbarStore } from "../../stores/toolbarStore.ts";
import type { MessageHandlerContext } from "../types.ts";
import { guiHandler } from "./gui.ts";

interface TestCalls {
  added: Message[];
  editorOpened: unknown[];
  ensured: string[];
  logContent: Record<string, string[]>;
  updates: Array<{ uuid: string; updates: Record<string, unknown> }>;
  sent: Message[];
}

function createContext() {
  const toolbarStore = createToolbarStore();
  const calls: TestCalls = {
    added: [],
    editorOpened: [],
    ensured: [],
    logContent: {},
    updates: [],
    sent: [],
  };

  const context = {
    viewer: {
      mutable: {
        transport: {
          sendMessage: (message: Message) => calls.sent.push(message),
        },
      },
      toolbarStore,
      editorStore: {
        actions: {
          openEditor: (params: unknown) => {
            calls.editorOpened.push(params);
          },
        },
      },
      appRegistry: {
        getApp: () => undefined,
      },
      setLogContentFromUuid: (
        updater:
          | Record<string, string[]>
          | ((prev: Record<string, string[]>) => Record<string, string[]>),
      ) => {
        calls.logContent = typeof updater === "function"
          ? updater(calls.logContent)
          : updater;
      },
    },
    sendMessage: (message: Message) => calls.sent.push(message),
    controlPanelActions: {
      addGui: (config: Message) => {
        calls.added.push(config);
      },
      ensureGuiContainer: (containerUuid: string) => {
        calls.ensured.push(containerUuid);
      },
      updateGuiProps: (uuid: string, updates: Record<string, unknown>) => {
        calls.updates.push({ uuid, updates });
      },
    },
    toolbarActions: toolbarStore.actions,
  } as unknown as MessageHandlerContext;

  return { calls, context, toolbarStore };
}

Deno.test("guiHandler routes non-toolbar updates through control-panel actions", () => {
  const { calls, context } = createContext();

  guiHandler.handle({
    type: "GuiUpdateMessage",
    uuid: "widget-1",
    updates: { value: 42 },
  } as unknown as Message, context);

  assertEquals(calls.updates, [{
    uuid: "widget-1",
    updates: { value: 42 },
  }]);
});

Deno.test(
  "guiHandler ensures toolbar-linked panel containers in control-panel state",
  () => {
    const { calls, context, toolbarStore } = createContext();

    guiHandler.handle({
      type: "GuiToolbarButtonMessage",
      uuid: "toolbar-panel",
      value: true,
      props: {
        label: "Panel",
        linked_container_uuid: "panel-uuid",
      },
    } as unknown as Message, context);

    assertEquals(calls.ensured, ["panel-uuid"]);
    assertEquals(toolbarStore.state.buttonActiveStates["toolbar-panel"], true);
    assertEquals(Boolean(toolbarStore.state.buttons["toolbar-panel"]), true);

    toolbarStore.state.buttons["toolbar-panel"].onClick({} as MouseEvent);

    assertEquals(toolbarStore.state.buttonActiveStates["toolbar-panel"], false);
    assertEquals(calls.sent, [{
      type: "GuiUpdateMessage",
      uuid: "toolbar-panel",
      updates: { value: false },
    }]);
  },
);

Deno.test("guiHandler delegates file-editor and log traffic to bounded owner", () => {
  const { calls, context } = createContext();

  guiHandler.handle({
    type: "FileEditorOpenMessage",
    uuid: "editor-1",
    file_path: "demo.py",
    content: "print('viser')",
    language: "python",
    readonly: true,
  } as unknown as Message, context);

  guiHandler.handle({
    type: "GuiLogUpdateMessage",
    uuid: "log-1",
    content: "line 1\nline 2",
  } as unknown as Message, context);

  assertEquals(calls.logContent, { "log-1": ["line 1", "line 2"] });

  guiHandler.handle({
    type: "GuiLogClearMessage",
    uuid: "log-1",
  } as unknown as Message, context);

  assertEquals(calls.editorOpened, [{
    componentUuid: "editor-1",
    filePath: "demo.py",
    content: "print('viser')",
    language: "python",
    readonly: true,
  }]);
  assertEquals(calls.logContent, {});
});
