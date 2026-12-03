import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { makeThrottledMessageSender } from "./websocketThrottle.ts";
import type { Message } from "../WebsocketMessages.ts";

function createHarness() {
  const sent: Message[] = [];
  const timeouts = new Map<number, () => void>();
  const clearedTimeouts: number[] = [];
  let nextTimeoutId = 1;

  return {
    clearedTimeouts,
    transport: {
      sendMessage: (message: Message) => {
        sent.push(message);
      },
    },
    runTimeout(timeoutId: number) {
      timeouts.get(timeoutId)?.();
      timeouts.delete(timeoutId);
    },
    sent,
    timeoutApi: {
      clearTimeout(timeoutId: number) {
        clearedTimeouts.push(timeoutId);
        timeouts.delete(timeoutId);
      },
      setTimeout(callback: () => void) {
        const timeoutId = nextTimeoutId++;
        timeouts.set(timeoutId, callback);
        return timeoutId;
      },
    },
  };
}

Deno.test("makeThrottledMessageSender coalesces messages during the throttle window", () => {
  const harness = createHarness();
  const sender = makeThrottledMessageSender(
    harness.transport,
    50,
    harness.timeoutApi,
  );
  const firstMessage = { type: "GuiUpdateMessage" } as Message;
  const secondMessage = { type: "GuiUpdateMessage" } as Message;

  sender.send(firstMessage);
  sender.send(secondMessage);

  assertEquals(harness.sent, [firstMessage]);

  harness.runTimeout(1);

  assertEquals(harness.sent, [firstMessage, secondMessage]);
});

Deno.test("makeThrottledMessageSender cancel clears pending resends", () => {
  const harness = createHarness();
  const sender = makeThrottledMessageSender(
    harness.transport,
    50,
    harness.timeoutApi,
  );
  const firstMessage = { type: "GuiUpdateMessage" } as Message;
  const secondMessage = { type: "GuiUpdateMessage" } as Message;

  sender.send(firstMessage);
  sender.send(secondMessage);
  sender.cancel();

  assertEquals(harness.clearedTimeouts, [1]);

  harness.runTimeout(1);

  assertEquals(harness.sent, [firstMessage]);
});

Deno.test("makeThrottledMessageSender reads the current transport sender", () => {
  const harness = createHarness();
  const resent: Message[] = [];
  const sender = makeThrottledMessageSender(
    harness.transport,
    50,
    harness.timeoutApi,
  );
  const firstMessage = { type: "GuiUpdateMessage" } as Message;
  const secondMessage = { type: "GuiUpdateMessage" } as Message;

  sender.send(firstMessage);
  harness.transport.sendMessage = (message: Message) => {
    resent.push(message);
  };
  sender.send(secondMessage);

  assertEquals(harness.sent, [firstMessage]);

  harness.runTimeout(1);

  assertEquals(resent, [secondMessage]);
});
