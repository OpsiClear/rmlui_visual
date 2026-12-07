import {
  assertEquals,
  assertExists,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  createViewerSceneRuntime,
} from "../context/viewerMutable.ts";
import { createModuleRegistry } from "../modules/registry.ts";
import { createSceneManager } from "../stores/sceneManagerStore.ts";
import { createAppRegistry } from "./registry.ts";
import { defineApp } from "./types.ts";

Deno.test("createAppRegistry registers composed apps, routes messages, and tracks load order", () => {
  const sent: unknown[] = [];
  const moduleRegistry = createModuleRegistry((message) => sent.push(message));
  const registry = createAppRegistry(
    (message) => sent.push(message),
    moduleRegistry,
  );

  const baseApp = defineApp({
    id: "base",
    displayName: "Base",
    version: "1.0.0",
    composition: {
      client: {
        initial: { visible: true },
      },
    },
  });

  const routedApp = defineApp({
    id: "routed",
    displayName: "Routed",
    version: "1.0.0",
    dependencies: ["base"],
    composition: {
      server: {
        fallback: { items: [] as string[] },
        handlers: {
          AddItemMessage: (state, msg: { item: string }) => {
            state.items.push(msg.item);
          },
        },
      },
    },
  });

  registry.register(baseApp);
  registry.register(routedApp);

  assertEquals(registry.loadOrder, ["base", "routed"]);
  assertEquals(registry.getHandlersForMessage("AddItemMessage"), ["routed"]);
  assertEquals(
    registry.routeMessage({ type: "AddItemMessage", item: "first" } as never),
    true,
  );

  const instance = registry.getApp("routed");
  assertExists(instance);
  if (!("serverState" in instance) || !instance.serverState) {
    throw new Error("Expected composed app instance with serverState");
  }
  assertEquals(
    (instance.serverState.state as { items: string[] }).items,
    ["first"],
  );
});

Deno.test("createAppRegistry can restrict routing to the explicit app owner", () => {
  const registry = createAppRegistry(
    () => {},
    createModuleRegistry(() => {}),
  );

  const leftApp = defineApp({
    id: "left",
    displayName: "Left",
    version: "1.0.0",
    composition: {
      server: {
        fallback: { items: [] as string[] },
        handlers: {
          AddItemMessage: (state, msg: { item: string }) => {
            state.items.push(`left:${msg.item}`);
          },
        },
      },
    },
  });

  const rightApp = defineApp({
    id: "right",
    displayName: "Right",
    version: "1.0.0",
    composition: {
      server: {
        fallback: { items: [] as string[] },
        handlers: {
          AddItemMessage: (state, msg: { item: string }) => {
            state.items.push(`right:${msg.item}`);
          },
        },
      },
    },
  });

  registry.register(leftApp);
  registry.register(rightApp);

  assertEquals(
    registry.routeMessage(
      { type: "AddItemMessage", item: "targeted" } as never,
      "right",
    ),
    true,
  );

  const leftInstance = registry.getApp("left");
  const rightInstance = registry.getApp("right");
  assertExists(leftInstance);
  assertExists(rightInstance);
  if (
    !("serverState" in leftInstance) || !leftInstance.serverState ||
    !("serverState" in rightInstance) || !rightInstance.serverState
  ) {
    throw new Error("Expected composed app instances with serverState");
  }

  assertEquals(
    (leftInstance.serverState.state as { items: string[] }).items,
    [],
  );
  assertEquals(
    (rightInstance.serverState.state as { items: string[] }).items,
    ["right:targeted"],
  );
});

Deno.test("createAppRegistry connection changes reset state and invoke lifecycle hooks", () => {
  const events: string[] = [];
  const registry = createAppRegistry(
    () => {},
    createModuleRegistry(() => {}),
  );

  const app = defineApp({
    id: "lifecycle",
    displayName: "Lifecycle",
    version: "1.0.0",
    composition: {
      server: {
        fallback: { value: "fallback", disconnected: false },
        handlers: {
          SetValueMessage: (state, msg: { value: string }) => {
            state.value = msg.value;
          },
        },
        onDisconnect: () => ({
          value: "cleared",
          disconnected: true,
        }),
      },
      sync: {
        initial: { count: 0 },
        toServer: (state) => ({
          type: "SyncCountMessage",
          count: state.count,
        }),
        handlers: {
          SetCountMessage: (state, msg: { count: number }) => {
            state.count = msg.count;
          },
        },
        throttleMs: 1000,
      },
    },
    onServerConnect: () => {
      events.push("connect");
    },
    onServerDisconnect: () => {
      events.push("disconnect");
    },
  });

  registry.register(app);
  const instance = registry.getApp("lifecycle");
  assertExists(instance);
  if (
    !("serverState" in instance) || !instance.serverState || !instance.syncState
  ) {
    throw new Error("Expected composed app instance with server/sync state");
  }

  instance.serverState.applyMessage({
    type: "SetValueMessage",
    value: "custom",
  } as never);
  (
    instance.syncState as unknown as {
      setFromClient: (updates: { count: number }) => void;
      state: { count: number };
    }
  ).setFromClient({ count: 2 });

  registry.handleConnectionChange(false);
  assertEquals(events, ["disconnect"]);
  assertEquals(instance.serverState.state, {
    value: "cleared",
    disconnected: true,
  });

  registry.handleConnectionChange(true, {
    replayBroadcast: true,
    broadcastGeneration: 1,
  });
  assertEquals(events, ["disconnect", "connect"]);
  assertEquals(instance.serverState.state, {
    value: "fallback",
    disconnected: false,
  });
  assertEquals(
    instance.syncState.state as unknown as { count: number },
    { count: 0 },
  );
});

Deno.test("createAppRegistry preserves server and sync state for replay-skip reconnects", () => {
  const events: string[] = [];
  const connections: unknown[] = [];
  const registry = createAppRegistry(
    () => {},
    createModuleRegistry(() => {}),
  );

  const app = defineApp({
    id: "resume",
    displayName: "Resume",
    version: "1.0.0",
    composition: {
      server: {
        fallback: { value: "fallback" },
        handlers: {
          SetValueMessage: (state, msg: { value: string }) => {
            state.value = msg.value;
          },
        },
      },
      sync: {
        initial: { count: 0 },
        toServer: (state) => ({
          type: "SyncCountMessage",
          count: state.count,
        }),
        handlers: {
          SetCountMessage: (state, msg: { count: number }) => {
            state.count = msg.count;
          },
        },
      },
    },
    onServerConnect: (context) => {
      events.push("connect");
      connections.push(context.connection);
    },
    onServerDisconnect: () => {
      events.push("disconnect");
    },
  });

  registry.register(app);
  const instance = registry.getApp("resume");
  assertExists(instance);
  if (
    !("serverState" in instance) || !instance.serverState || !instance.syncState
  ) {
    throw new Error("Expected composed app instance with server/sync state");
  }

  instance.serverState.applyMessage({
    type: "SetValueMessage",
    value: "custom",
  } as never);
  (
    instance.syncState as unknown as {
      setFromClient: (updates: { count: number }) => void;
    }
  ).setFromClient({ count: 7 });

  registry.handleConnectionChange(false, { preserveServerState: true });
  registry.handleConnectionChange(true, {
    replayBroadcast: false,
    broadcastGeneration: 5,
  });

  assertEquals(events, ["disconnect", "connect"]);
  assertEquals(connections, [{
    replayBroadcast: false,
    broadcastGeneration: 5,
  }]);
  assertEquals(instance.serverState.state, { value: "custom" });
  assertEquals(
    instance.syncState.state as unknown as { count: number },
    { count: 7 },
  );
});

Deno.test("createAppRegistry refuses to unregister apps with dependents", () => {
  const registry = createAppRegistry(
    () => {},
    createModuleRegistry(() => {}),
  );

  const baseApp = defineApp({
    id: "base",
    displayName: "Base",
    version: "1.0.0",
    composition: {
      client: {
        initial: { visible: true },
      },
    },
  });

  const dependentApp = defineApp({
    id: "dependent",
    displayName: "Dependent",
    version: "1.0.0",
    dependencies: ["base"],
    composition: {
      client: {
        initial: { visible: true },
      },
    },
  });

  registry.register(baseApp);
  registry.register(dependentApp);
  registry.unregister("base");

  assertEquals(registry.hasApp("base"), true);
  assertEquals(registry.hasApp("dependent"), true);
});

Deno.test("createAppRegistry passes scene runtime through lifecycle context", () => {
  const sceneRuntime = createViewerSceneRuntime(createSceneManager());
  let mountedSceneRuntime: typeof sceneRuntime | undefined;
  let connectedSceneRuntime: typeof sceneRuntime | undefined;

  const registry = createAppRegistry(
    () => {},
    createModuleRegistry(() => {}),
    {
      getSceneRuntime: () => sceneRuntime,
    },
  );

  const app = defineApp({
    id: "typed-context",
    displayName: "Typed Context",
    version: "1.0.0",
    composition: {
      server: {
        fallback: { ready: true },
        handlers: {},
      },
    },
    onMount: (context) => {
      mountedSceneRuntime = context.getSceneRuntime();
    },
    onServerConnect: (context) => {
      connectedSceneRuntime = context.getSceneRuntime();
    },
  });

  registry.register(app);
  registry.handleConnectionChange(true, {
    replayBroadcast: true,
    broadcastGeneration: 1,
  });

  assertEquals(mountedSceneRuntime, sceneRuntime);
  assertEquals(connectedSceneRuntime, sceneRuntime);
});
