import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { Message } from "../WebsocketMessages.ts";
import { categorizeGuiMessages, isImmediateGuiMessage } from "./guiBatching.ts";

function asMessage<T extends object>(value: T): Message {
  return value as unknown as Message;
}

Deno.test("isImmediateGuiMessage recognizes GUI, notification, and image-viewer traffic", () => {
  assertStrictEquals(
    isImmediateGuiMessage(asMessage({ type: "NotificationMessage" })),
    true,
  );
  assertStrictEquals(
    isImmediateGuiMessage(asMessage({ type: "ImageViewerShowMessage" })),
    true,
  );
  assertStrictEquals(
    isImmediateGuiMessage(
      asMessage({
        type: "GuiTextMessage",
        uuid: "text-1",
        container_uuid: "root",
        props: { order: 0 },
      }),
    ),
    true,
  );
  assertStrictEquals(
    isImmediateGuiMessage(asMessage({ type: "SetPositionMessage" })),
    false,
  );
});

Deno.test("categorizeGuiMessages batches component creation and prop updates while leaving special-case messages alone", () => {
  const toolbarButton = asMessage({
    type: "GuiToolbarButtonMessage",
    uuid: "toolbar-1",
    container_uuid: "toolbar_panel",
    props: { order: 1 },
  });
  const modalMessage = asMessage({
    type: "GuiModalMessage",
    uuid: "modal-1",
    title: "Modal",
    content_uuid: "root",
    with_close_button: true,
  });

  const batched = categorizeGuiMessages([
    asMessage({
      type: "GuiTextMessage",
      uuid: "text-1",
      container_uuid: "root",
      value: "hello",
      props: { order: 0, visible: true },
    }),
    asMessage({
      type: "GuiUpdateMessage",
      uuid: "text-1",
      updates: { value: "world", visible: false },
    }),
    toolbarButton,
    modalMessage,
  ]);

  assertEquals(batched.addConfigs.length, 1);
  assertEquals(batched.addConfigs[0]?.uuid, "text-1");
  assertEquals(batched.updates, [
    { id: "text-1", updates: { value: "world", visible: false } },
  ]);
  assertStrictEquals(batched.otherMessages[0], toolbarButton);
  assertStrictEquals(batched.otherMessages[1], modalMessage);
});
