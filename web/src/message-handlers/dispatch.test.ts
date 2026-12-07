import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { Message } from "../WebsocketMessages.ts";
import { createMessageHandlerRegistry } from "./registry.ts";
import { dispatchViewerMessage } from "./dispatch.ts";
import type { MessageHandlerContext } from "./types.ts";

Deno.test("dispatchViewerMessage isolates failing handler-registry routes and continues with later messages", () => {
  const registry = createMessageHandlerRegistry();
  const handled: string[] = [];
  const errors: unknown[][] = [];
  const routedAppIds: (string | undefined)[] = [];

  const originalConsoleError = console.error;
  console.error = (...args: unknown[]) => {
    errors.push(args);
  };

  try {
    registry.register({
      handles: ["ExplodeMessage"],
      handle() {
        handled.push("explode");
        throw new Error("boom");
      },
    });
    registry.register({
      handles: ["SafeMessage"],
      handle(message) {
        const msg = message as Message & { label: string };
        handled.push(msg.label);
      },
    });

    const handlerContext = {} as MessageHandlerContext;
    const appRegistry = {
      routeMessage(_msg: Message, appId?: string) {
        routedAppIds.push(appId);
        return false;
      },
    };

    const exploded = dispatchViewerMessage({
      message: { type: "ExplodeMessage" } as unknown as Message,
      appRegistry,
      registry,
      handlerContext,
    });
    const safe = dispatchViewerMessage({
      message: { type: "SafeMessage", label: "safe" } as unknown as Message & {
        label: string;
      },
      appRegistry,
      registry,
      handlerContext,
    });

    assertEquals(exploded, undefined);
    assertEquals(safe, undefined);
    assertEquals(handled, ["explode", "safe"]);
    assertEquals(errors.length, 1);
    assertEquals(
      String(errors[0][1]),
      "Error in handler-registry route for ExplodeMessage:",
    );
    assertEquals(routedAppIds, []);
  } finally {
    console.error = originalConsoleError;
  }
});

Deno.test("dispatchViewerMessage skips handler-registry routes when app state handled the routed message", () => {
  const registry = createMessageHandlerRegistry();
  const handled: string[] = [];

  registry.register({
    handles: ["GuiFolderMessage"],
    handle() {
      handled.push("legacy");
    },
  });

  dispatchViewerMessage({
    message: { type: "GuiFolderMessage" } as unknown as Message,
    appRegistry: {
      routeMessage(_msg: Message, appId?: string) {
        handled.push("app");
        handled.push(appId ?? "missing");
        return true;
      },
    },
    registry,
    handlerContext: {} as MessageHandlerContext,
    useAppState: true,
  });

  assertEquals(handled, ["app", "core.control-panel"]);
});

Deno.test("dispatchViewerMessage targets the routed app owner", () => {
  const routedAppIds: (string | undefined)[] = [];

  dispatchViewerMessage({
    message: { type: "SetCameraPositionMessage" } as unknown as Message,
    appRegistry: {
      routeMessage(_msg: Message, appId?: string) {
        routedAppIds.push(appId);
        return false;
      },
    },
    registry: {
      getHandler() {
        return undefined;
      },
    },
    handlerContext: {} as MessageHandlerContext,
    useAppState: true,
  });

  assertEquals(routedAppIds, ["viewer3d"]);
});

Deno.test("dispatchViewerMessage skips legacy fallback for camera app routes", () => {
  const registry = createMessageHandlerRegistry();
  const handled: string[] = [];

  registry.register({
    handles: ["SetCameraPositionMessage"],
    handle() {
      handled.push("legacy");
    },
  });

  dispatchViewerMessage({
    message: { type: "SetCameraPositionMessage" } as unknown as Message,
    appRegistry: {
      routeMessage(_msg: Message, appId?: string) {
        handled.push("app");
        handled.push(appId ?? "missing");
        return false;
      },
    },
    registry,
    handlerContext: {} as MessageHandlerContext,
    useAppState: true,
  });

  assertEquals(handled, ["app", "viewer3d"]);
});

Deno.test("dispatchViewerMessage skips legacy fallback for terminal app-owned routes", () => {
  const registry = createMessageHandlerRegistry();
  const handled: string[] = [];

  registry.register({
    handles: ["ViewportPostFxMessage"],
    handle() {
      handled.push("legacy");
    },
  });

  dispatchViewerMessage({
    message: {
      type: "ViewportPostFxMessage",
      exposure: 1,
      bloom_intensity: 0,
    } as unknown as Message,
    appRegistry: {
      routeMessage(_msg: Message, appId?: string) {
        handled.push("app");
        handled.push(appId ?? "missing");
        return false;
      },
    },
    registry,
    handlerContext: {} as MessageHandlerContext,
    useAppState: true,
  });

  assertEquals(handled, ["app", "viewer3d"]);
});

Deno.test("dispatchViewerMessage can still opt back into legacy fallback when app state is disabled", () => {
  const registry = createMessageHandlerRegistry();
  const handled: string[] = [];

  registry.register({
    handles: ["SetCameraPositionMessage"],
    handle() {
      handled.push("legacy");
    },
  });

  dispatchViewerMessage({
    message: { type: "SetCameraPositionMessage" } as unknown as Message,
    appRegistry: {
      routeMessage(_msg: Message, appId?: string) {
        handled.push("app");
        handled.push(appId ?? "missing");
        return false;
      },
    },
    registry,
    handlerContext: {} as MessageHandlerContext,
    useAppState: false,
  });

  assertEquals(handled, ["app", "viewer3d", "legacy"]);
});

Deno.test("dispatchViewerMessage keeps SharedStateUpdateMessage on the explicit runtime path", () => {
  const registry = createMessageHandlerRegistry();
  const handled: string[] = [];
  const routedAppIds: (string | undefined)[] = [];

  registry.register({
    handles: ["SharedStateUpdateMessage"],
    handle() {
      handled.push("legacy");
    },
  });

  dispatchViewerMessage({
    message: {
      type: "SharedStateUpdateMessage",
      state_id: "selection",
      state: { active: true },
    } as unknown as Message,
    appRegistry: {
      routeMessage(_msg: Message, appId?: string) {
        routedAppIds.push(appId);
        return false;
      },
    },
    registry,
    handlerContext: {} as MessageHandlerContext,
    useAppState: true,
  });

  assertEquals(handled, ["legacy"]);
  assertEquals(routedAppIds, []);
});
