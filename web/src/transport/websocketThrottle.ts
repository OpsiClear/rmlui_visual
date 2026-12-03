import type { Message } from "../WebsocketMessages.ts";

export interface TimeoutApi {
  clearTimeout: (timeoutId: number) => void;
  setTimeout: (callback: () => void, delayMs: number) => number;
}

export interface MessageTransport {
  sendMessage: (message: Message) => void;
}

export function makeThrottledMessageSender(
  transport: MessageTransport,
  throttleMilliseconds: number,
  timeoutApi: TimeoutApi = globalThis,
) {
  let readyToSend = true;
  let stale = false;
  let latestMessage: Message | null = null;
  let timeoutId: number | undefined;

  function send(message: Message) {
    latestMessage = message;
    if (readyToSend) {
      transport.sendMessage(message);
      stale = false;
      readyToSend = false;

      timeoutId = timeoutApi.setTimeout(() => {
        timeoutId = undefined;
        readyToSend = true;
        if (!stale) return;
        latestMessage && send(latestMessage);
      }, throttleMilliseconds);
    } else {
      stale = true;
    }
  }

  function flush() {
    if (latestMessage !== null) {
      transport.sendMessage(latestMessage);
      latestMessage = null;
      stale = false;
    }
  }

  function cancel() {
    if (timeoutId !== undefined) {
      timeoutApi.clearTimeout(timeoutId);
      timeoutId = undefined;
    }
    readyToSend = true;
    stale = false;
    latestMessage = null;
  }

  return { cancel, flush, send };
}
