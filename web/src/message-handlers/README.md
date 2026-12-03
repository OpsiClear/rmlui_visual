# Message Handlers

This module provides a pluggable message handling architecture for the viser client,
following the **Strategy pattern** for extensible message processing.

## Architecture

```
message-handlers/
  index.ts          # Main exports and registerAllHandlers()
  dispatch.ts       # Route app-owned vs runtime-owned inbound messages
  routing-table.ts  # Explicit message ownership table during migration
  guiBatching.ts    # Frame-safe GUI batching helpers
  sceneBatching.ts  # Frame-synchronized scene delta batching
  types.ts          # TypeScript interfaces
  registry.ts       # Handler registry implementation
  handlers/
    animation.ts    # Animation registry/document messages
    index.ts        # Handler exports
    camera.ts       # Camera control messages
    file-transfer.ts # File upload/download factory handler
    gui.ts          # GUI component messages
    scene.ts        # Scene node messages
    module.ts       # Module system messages
    app.ts          # App system messages
    shared-state.ts # Shared state snapshots and proposals
    system.ts       # System messages (notifications, etc.)
    timeline.ts     # Timeline snapshots and playback state
```

## Key Concepts

### MessageHandler Interface

Each handler implements the `MessageHandler` interface:

```typescript
interface MessageHandler<T extends Message = Message> {
  // Message types this handler processes
  readonly handles: readonly string[];

  // Process a message, optionally returning scene updates for batching
  handle(message: T, context: MessageHandlerContext): SceneTreeUpdate | void;
}
```

### MessageHandlerContext

Handlers receive a context with explicit runtime slices plus a narrowed
viewer/store subset:

```typescript
interface MessageHandlerContext {
  viewer: MessageHandlerViewer;
  runtime: MessageHandlerRuntime;
  sendMessage: (message: Message) => void;
  sceneTreeActions: SceneTreeActions;
  controlPanelActions: ControlPanelMessageActions;
  toolbarActions: ToolbarActions;
  addSceneNodeMakeParents: (message: Message) => void;
}
```

`MessageHandlerViewer` is intentionally not the full `ViewerContextValue`.
Legacy handlers get only the stores and infrastructure setters they still use,
while runtime-mutating paths go through `runtime` and `sendMessage`.

### SceneTreeUpdate (for batching)

Some handlers return updates for batched processing:

```typescript
interface SceneTreeUpdate {
  targetNode: string;
  sceneId?: string;
  domain?: SceneNodeDomainStatePatch;
  projection?: SceneNodeProjectionStatePatch;
  runtime?: SceneNodeRuntimeStatePatch;
}
```

Handlers should return only the scene layer fields that changed. The
frame-synchronized batcher keeps updates scene-scoped, merges per-node deltas,
and forwards them to
`sceneTreeStore.actions.applyNodePatchesBulk()` once per frame.

### Immediate GUI Handling

Before scene messages are deferred behind the frame-synchronized scene batcher,
the client separates immediate GUI and UI-control traffic. The current flow is:

1. Check the routing table for app-owned messages first.
2. Route app-owned messages only to the explicit app owner named in that table.
3. Dispatch explicit runtime-owned routes to the handler registry even
   while the app stack is active.
4. Use the legacy fallback path when app state is
   intentionally disabled.
5. Process immediate GUI/system messages without waiting on scene readiness.
6. Batch GUI component creation and `GuiUpdateMessage` props into the composed
   control-panel server state.
7. Defer scene deltas into `SceneTreeUpdate` batches.

## Usage

### Basic Usage

```typescript
import {
  createHandlerContext,
  createMessageHandlerRegistry,
  registerAllHandlers,
} from "./message-handlers";

// Create registry
const registry = createMessageHandlerRegistry();

// Register all built-in handlers
registerAllHandlers(registry);

// Initialize with context (after viewer is available)
const context = createHandlerContext(viewer, addSceneNodeMakeParents);
registry.initialize(context);

// Process messages
const handler = registry.getHandler(message.type);
if (handler) {
  handler.handle(message, context);
}
```

### Adding a Custom Handler

```typescript
import { createHandler, type MessageHandler } from "./message-handlers";

// Define your handler
const myCustomHandler: MessageHandler = {
  handles: ["MyCustomMessage", "AnotherCustomMessage"],

  handle(message, context) {
    switch (message.type) {
      case "MyCustomMessage":
        // Handle the message
        console.log("Received custom message:", message);
        break;
    }
  },
};

// Register it
registry.register(myCustomHandler);
```

### Factory Handlers (for stateful handlers)

Some handlers need internal state (like file transfer tracking):

```typescript
import type { MessageHandlerFactory } from "./message-handlers";

const createMyStatefulHandler: MessageHandlerFactory = (context) => {
  // Internal state
  const state: Record<string, unknown> = {};

  return {
    handles: ["MyStatefulMessage"],

    handle(message) {
      // Use and update internal state
      state[message.id] = message.data;
    },
  };
};

// Register factory (will be initialized when registry.initialize() is called)
registry.registerFactory(createMyStatefulHandler);
```

## Handler Categories

| Handler               | Messages                                                                                                               | Purpose                                                |
| --------------------- | ---------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------ |
| `cameraHandler`       | SetCameraLookAt, SetCameraPosition, etc.                                                                               | Bridge into bounded camera viewport runtime owner      |
| `guiHandler`          | GuiToolbarButtonMessage, GuiRemoveToolbarButtonMessage, FileEditorOpenMessage, GuiLogUpdateMessage, GuiLogClearMessage | Bridge into bounded GUI auxiliary runtime owner        |
| `sceneHandler`        | SetPosition, SetOrientation, RemoveSceneNode, etc.                                                                     | 3D scene                                               |
| `moduleHandler`       | ModuleStateUpdate, ModuleRegister, ModuleEnable                                                                        | Module system                                          |
| `appHandler`          | AppRegister, AppEnable, AppConfig                                                                                      | App system                                             |
| `animationHandler`    | AnimationRegistryMessage, AnimationSequenceLibraryMessage, AnimationDocumentMessage                                    | Animation snapshots                                    |
| `fileTransferHandler` | FileTransferStart, FileTransferPart, etc.                                                                              | File transfer                                          |
| `sharedStateHandler`  | SharedStateUpdateMessage (`state: null` removes state)                                                                 | Transport bridge into `ViewerContext.sharedStateStore` |
| `systemHandler`       | ShareUrlUpdated, Notification, ScenePointerEnable, etc.                                                                | System                                                 |
| `timelineHandler`     | TimelineConfigMessage, TimelinePlaybackStateMessage, TimelineRemoveMessage                                             | Timeline snapshots                                     |

## Special Handling

Immediate GUI traffic is still separated from scene traffic in
[`SolidMessageHandler.tsx`](../transport/SolidMessageHandler.tsx) so GUI updates are not delayed behind scene batches.
That split is only about scheduling and batching:

- The routing table is the ownership source of truth for app-routed messages
- `GuiUpdateMessage`, `GuiRemoveMessage`, `GuiModalMessage`, `GuiCloseModalMessage`, `ThemeConfigurationMessage`, `SetGuiPanelLabelMessage`, and `ResetGuiMessage` are app-routed to `ControlPanelApp`, not the legacy `guiHandler`
- The routing table now explicitly labels the current inbound runtime surface
  for app-owned, runtime-owned, and unknown legacy-fallback messages
- The app registry no longer fan-outs a routed message to every app that
  happens to declare the same handler type
- App-routed messages now stop at their explicit routed owner; the handler
  registry handles explicit runtime routes unless dispatch is
  intentionally run with app state disabled
- Viewer3D-owned environment messages stay on the app-routed path rather than a legacy environment store/handler
- GUI component creation and `GuiUpdateMessage` props are grouped in `guiBatching.ts`
- App-owned camera sync routes through `Viewer3DApp`; runtime viewport
  writes are centralized in `createLegacyCameraRuntimeOwner`
- Remaining immediate UI/system runtime infrastructure stays on the explicit
  runtime registry path, with runtime writes centralized in
  `createLegacyGuiAuxRuntimeOwner` and `createLegacySystemRuntimeOwner`
- Scene runtime and creation messages stay on the explicit runtime `sceneHandler`
  path, with scene-manager, scene-tree, and skinned-mesh runtime writes
  centralized in `createLegacySceneRuntimeOwner`
- Shared-state messages stay on an explicit runtime route while the bounded
  owner is `ViewerContext.sharedStateStore`; `transport.sharedStates` is only a
  compatibility alias

## Benefits

1. **Single Responsibility**: Each handler focuses on one message category
2. **Open/Closed**: Add new handlers without modifying existing code
3. **Testability**: Handlers can be unit tested in isolation
4. **Extensibility**: Custom handlers can be registered for new message types
5. **Maintainability**: runtime ownership is split across focused handlers,
   routing helpers, and explicit batching seams instead of one monolithic flow
