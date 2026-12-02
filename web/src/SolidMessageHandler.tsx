/**
 * Message handler for incoming WebSocket messages.
 *
 * This module uses a pluggable message handler architecture based on
 * the Strategy pattern. Message handlers are registered with a central
 * registry and dispatched based on message type.
 *
 * @see message-handlers/ for the handler implementations
 */

import * as THREE from "three";

import {
  useViewer,
  useViewerMessageSenderMutable,
  useViewerTransportRuntimeMutable,
  useViewerViewportMutable,
} from "./context/ViewerContext.tsx";
import { useControlPanelServerActions } from "./apps/hooks/index.ts";
import { LogCategory, logger } from "./utils/logger.ts";
import { Message, type SceneNodeMessage } from "./WebsocketMessages.ts";
import { useFrame } from "./three/useFrame.ts";
import { useThree } from "./three/useThree.ts";
import { computeT_threeworld_world } from "./SolidWorldTransformUtils.ts";
import { rootNodeMessageTemplate } from "./stores/sceneTreeStore.ts";
import {
  categorizeGuiMessages,
  isImmediateGuiMessage,
} from "./message-handlers/guiBatching.ts";
import { mergeSceneTreeUpdates } from "./message-handlers/sceneBatching.ts";

// Import message handler infrastructure
import {
  createHandlerContext,
  createMessageHandlerRegistry,
  dispatchViewerMessage,
  registerAllHandlers,
  type SceneTreeUpdate,
} from "./message-handlers/index.ts";

// =============================================================================
// Message Handler Hook
// =============================================================================

/**
 * Create message handler context and registry.
 * Returns a function that processes incoming messages.
 */
function useMessageHandler() {
  const viewer = useViewer();

  /**
   * Add a scene node, creating parent nodes if they don't exist.
   * Routes to the correct SceneTreeStore based on message.scene_id.
   */
  function addSceneNodeMakeParents(message: SceneNodeMessage) {
    // Resolve the correct scene store.
    const sceneId = message.scene_id;
    const sceneInfo = viewer.sceneManager.getScene(sceneId);
    const store = sceneInfo?.store ?? viewer.sceneTreeStore;
    const actions = store.actions;

    const currentNode = store.domainState[message.name];

    // Make sure parents exist
    const sceneState = store.domainState;
    const parentName = message.name.split("/").slice(0, -1).join("/");

    if (sceneState[parentName] === undefined) {
      addSceneNodeMakeParents({
        ...rootNodeMessageTemplate,
        name: parentName,
        scene_id: sceneId,
      });
      actions.updateNodeDomainState(parentName, {
        visibility: true,
      });
    }

    actions.addSceneNode(message);

    // Note: poseUpdateState is initialized to "waitForMakeObject" in
    // createSceneNodeLayers (sceneModel.ts). The makeObject() effect in
    // SceneTree.tsx transitions it to "needsUpdate" after the Three.js
    // object is created. We no longer set it here to avoid a race where
    // the post-addSceneNode assignment overwrites the "needsUpdate" state
    // that the reactive cascade already set.
  }

  // Create handler context
  const handlerContext = createHandlerContext(
    viewer,
    addSceneNodeMakeParents,
  );

  // Create and initialize registry
  const registry = createMessageHandlerRegistry();
  registerAllHandlers(registry);
  registry.initialize(handlerContext);

  // App-routed messages now use the composed store as the authoritative owner.
  const USE_APP_STATE = true;

  // Return the message handler function
  return (message: Message): SceneTreeUpdate | void => {
    return dispatchViewerMessage({
      message,
      appRegistry: viewer.appRegistry,
      registry,
      handlerContext,
      useAppState: USE_APP_STATE,
    });
  };
}

// =============================================================================
// Frame-Synchronized Message Handler Component
// =============================================================================

/**
 * Component that handles messages synchronously with the animation frame.
 * Processes queued messages and handles render requests.
 */
export function FrameSynchronizedMessageHandler() {
  const handleMessage = useMessageHandler();
  const viewer = useViewer();
  const controlPanelServerActions = useControlPanelServerActions();
  const sender = useViewerMessageSenderMutable();
  const transport = useViewerTransportRuntimeMutable();
  const viewport = useViewerViewportMutable();
  const messageQueue = transport.messageQueue;
  const threeState = useThree();

  useFrame(
    (_state) => {
      // Handle render requests
      if (transport.getRenderRequestState === "triggered") {
        transport.getRenderRequestState = "pause";
      } else if (transport.getRenderRequestState === "pause") {
        handleRenderRequest(viewer, sender, transport, viewport, threeState);
      }

      // Separate GUI messages from scene messages
      // GUI messages should always be processed immediately
      const guiMessages: Message[] = [];
      const sceneMessages: Message[] = [];

      // Categorize all messages in the queue
      const allMessages = messageQueue.splice(0, messageQueue.length);
      for (const msg of allMessages) {
        if (isImmediateGuiMessage(msg)) {
          guiMessages.push(msg);
        } else {
          sceneMessages.push(msg);
        }
      }

      // Process GUI messages with batching for better performance
      // Batch GUI component creations and prop updates to reduce store updates
      const batchedOps = categorizeGuiMessages(guiMessages);

      // Batch add GUI components in a single store update
      if (batchedOps.addConfigs.length > 0) {
        controlPanelServerActions.batchAddGui(batchedOps.addConfigs);
      }

      // Batch update GUI props in a single store update
      if (batchedOps.updates.length > 0) {
        controlPanelServerActions.batchUpdateGuiProps(batchedOps.updates);
      }

      // Process remaining messages individually (modals, toolbar, remove, etc.)
      for (const msg of batchedOps.otherMessages) {
        try {
          handleMessage(msg);
        } catch (e) {
          console.error(
            `[viser] Error handling GUI message ${msg.type}:`,
            e,
          );
        }
      }

      // Put scene messages back in queue if render is not ready
      if (transport.getRenderRequestState !== "ready") {
        messageQueue.unshift(...sceneMessages);
      } else {
        // Process scene messages only when render is ready
        try {
          processSceneMessages(
            sceneMessages,
            messageQueue,
            handleMessage,
            viewer,
          );
        } catch (e) {
          console.error("[viser] Error processing scene messages:", e);
        }
      }
    },
    // Priority: handle messages before other frame callbacks
    // Lower than scene node transform updates in SceneTree.tsx
    -100000,
  );

  return null;
}

/**
 * Process scene messages with batching for pose updates.
 */
function processSceneMessages(
  sceneMessages: Message[],
  messageQueue: Message[],
  handleMessage: (msg: Message) => SceneTreeUpdate | void,
  viewer: ReturnType<typeof useViewer>,
): void {
  // Find render request to stop processing there
  const requestRenderIndex = sceneMessages.findIndex(
    (message) => message.type === "GetRenderRequestMessage",
  );
  const numMessages = requestRenderIndex !== -1
    ? requestRenderIndex + 1
    : sceneMessages.length;
  const processBatch = sceneMessages.splice(0, numMessages);

  // Put remaining scene messages back in queue
  if (sceneMessages.length > 0) {
    messageQueue.unshift(...sceneMessages);
  }

  const mergedByScene = mergeSceneTreeUpdates(processBatch, handleMessage);

  // Apply updates per-scene in a single bulk operation each.
  // This is much more efficient than calling per-node domain/runtime updaters in a loop
  // because it reduces N setState calls to just 1.
  for (const [sceneId, mergedUpdates] of mergedByScene) {
    if (Object.keys(mergedUpdates).length === 0) continue;
    const sceneInfo = viewer.sceneManager.getScene(sceneId);
    if (sceneInfo) {
      sceneInfo.store.actions.applyNodePatchesBulk(mergedUpdates);
    } else {
      // Fallback to active scene store (default scene).
      viewer.sceneTreeStore.actions.applyNodePatchesBulk(mergedUpdates);
    }
  }
  // Note: visibility recomputation is handled inside applyNodePatchesBulk
}

/**
 * Handle render request - captures and sends back a rendered image.
 */
function handleRenderRequest(
  viewer: ReturnType<typeof useViewer>,
  sender: ReturnType<typeof useViewerMessageSenderMutable>,
  transport: ReturnType<typeof useViewerTransportRuntimeMutable>,
  viewport: ReturnType<typeof useViewerViewportMutable>,
  threeState: ReturnType<typeof useThree>,
): void {
  const request = transport.getRenderRequest!;
  const cameraPosition = request.position;
  const cameraWxyz = request.wxyz;
  const cameraFov = request.fov;
  const targetWidth = request.width;
  const targetHeight = request.height;

  // Render the scene using the virtual camera
  const T_threeworld_world = computeT_threeworld_world(viewer);

  // Create a new perspective camera
  const camera = new THREE.PerspectiveCamera(
    THREE.MathUtils.radToDeg(cameraFov),
    targetWidth / targetHeight,
    0.01,
    1000.0,
  );

  // Set camera pose
  camera.position.set(...cameraPosition).applyMatrix4(T_threeworld_world);
  camera.setRotationFromQuaternion(
    new THREE.Quaternion(
      cameraWxyz[1],
      cameraWxyz[2],
      cameraWxyz[3],
      cameraWxyz[0],
    )
      .premultiply(
        new THREE.Quaternion().setFromRotationMatrix(T_threeworld_world),
      )
      .multiply(
        // OpenCV => OpenGL coordinate system conversion
        new THREE.Quaternion().setFromAxisAngle(
          new THREE.Vector3(1, 0, 0),
          Math.PI,
        ),
      ),
  );

  // Save current renderer state
  const originalSize = threeState.gl.getSize(new THREE.Vector2());
  const originalClearColor = threeState.gl.getClearColor(new THREE.Color());
  const originalClearAlpha = threeState.gl.getClearAlpha();

  // Configure for capture
  threeState.gl.setSize(targetWidth, targetHeight);
  threeState.gl.setClearColor(0xffffff);
  threeState.gl.setClearAlpha(request.format === "image/png" ? 0.0 : 1.0);

  // Render the scene
  threeState.gl.render(viewport.scene!, camera);

  // Create temporary canvas for saving the rendered image
  const canvas = threeState.gl.domElement;
  const bufferCanvas = document.createElement("canvas");
  bufferCanvas.width = targetWidth;
  bufferCanvas.height = targetHeight;
  const ctx = bufferCanvas.getContext("2d")!;
  ctx.drawImage(canvas, 0, 0, targetWidth, targetHeight);

  // Restore the original renderer state
  threeState.gl.setSize(originalSize.x, originalSize.y);
  threeState.gl.setClearColor(originalClearColor);
  threeState.gl.setClearAlpha(originalClearAlpha);

  // Get the rendered image from temp canvas
  transport.getRenderRequestState = "in_progress";
  bufferCanvas.toBlob(async (blob) => {
    if (blob === null) {
      logger.error(LogCategory.HANDLER, "Failed to create blob from canvas");
      transport.getRenderRequestState = "ready";
      return;
    }
    sender.sendMessage({
      type: "GetRenderResponseMessage",
      payload: new Uint8Array(await blob.arrayBuffer()),
    });
    transport.getRenderRequestState = "ready";
  }, request.format);
}
