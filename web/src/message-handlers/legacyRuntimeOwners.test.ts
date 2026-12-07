import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import type {
  GetRenderRequestMessage,
  SceneNodeMessage,
  SkinnedMeshMessage,
} from "../WebsocketMessages.ts";
import {
  createViewerMutable,
  type ViewerAnimationMutable,
} from "../context/viewerMutable.ts";
import type { ViewerContextValue } from "../context/ViewerContext.tsx";
import { createAnimationStore } from "../stores/animationStore.ts";
import { createSceneManager } from "../stores/sceneManagerStore.ts";
import type { MessageHandlerContext } from "./types.ts";
import {
  createLegacySceneRuntimeOwner,
  createLegacySystemRuntimeOwner,
} from "./legacyRuntimeOwners.ts";

function bytesFromFloat32(values: number[]): Uint8Array<ArrayBuffer> {
  return new Uint8Array(new Float32Array(values).buffer) as Uint8Array<
    ArrayBuffer
  >;
}

function bytesFromUint32(values: number[]): Uint8Array<ArrayBuffer> {
  return new Uint8Array(new Uint32Array(values).buffer) as Uint8Array<
    ArrayBuffer
  >;
}

function createFrameMessage(name: string): SceneNodeMessage {
  return {
    type: "FrameMessage",
    name,
    scene_id: "",
    props: {
      show_axes: false,
      axes_length: 0.5,
      axes_radius: 0.0125,
      origin_radius: 0.025,
      origin_color: [236, 236, 0],
    },
  };
}

function createSkinnedMeshMessage(name: string): SkinnedMeshMessage {
  return {
    type: "SkinnedMeshMessage",
    name,
    scene_id: "",
    props: {
      vertices: bytesFromFloat32([]),
      faces: bytesFromUint32([]),
      color: [255, 255, 255],
      wireframe: false,
      opacity: null,
      flat_shading: false,
      side: "front",
      material: "standard",
      cast_shadow: true,
      receive_shadow: true,
      bone_wxyzs: bytesFromFloat32([
        1,
        0,
        0,
        0,
        0,
        1,
        0,
        0,
      ]),
      bone_positions: bytesFromFloat32([0, 0, 0, 1, 2, 3]),
      skin_indices: bytesFromUint32([]),
      skin_weights: bytesFromFloat32([]),
    },
  };
}

function createContext() {
  const mutable = createViewerMutable();
  const sceneManager = createSceneManager();
  const animationStore = createAnimationStore();
  const defaultScene = sceneManager.getScene("");
  if (!defaultScene) {
    throw new Error("Expected default scene");
  }

  const addedSceneNodes: SceneNodeMessage[] = [];
  const cursorValues: string[] = [];
  const shareUrls: Array<string | null> = [];

  const viewer = {
    animationStore,
    sceneManager,
    sceneTreeStore: defaultScene.store,
    setCanvasCursor: (cursor: string) => {
      cursorValues.push(cursor);
    },
    setShareUrl: (shareUrl: string | null) => {
      shareUrls.push(shareUrl);
    },
  } as Pick<
    ViewerContextValue,
    | "animationStore"
    | "sceneManager"
    | "sceneTreeStore"
    | "setCanvasCursor"
    | "setShareUrl"
  >;

  const context = {
    viewer,
    runtime: {
      viewport: mutable.viewport,
      interaction: mutable.interaction,
      transport: mutable.transport,
      animation: mutable.animation,
    },
    addSceneNodeMakeParents: (message: SceneNodeMessage) => {
      addedSceneNodes.push(message);
      defaultScene.store.actions.addSceneNode(message);
    },
  } as unknown as MessageHandlerContext;

  return {
    addedSceneNodes,
    animation: mutable.animation,
    context,
    cursorValues,
    mutable,
    sceneTreeStore: defaultScene.store,
    shareUrls,
  };
}

Deno.test("legacy scene runtime owner preserves pose-update batching semantics", () => {
  const { context, sceneTreeStore } = createContext();
  const owner = createLegacySceneRuntimeOwner(context);

  sceneTreeStore.actions.addSceneNode(createFrameMessage("/target"));
  sceneTreeStore.actions.updateNodeRuntimeState("/target", {
    poseUpdateState: "waitForMakeObject",
  });

  assertEquals(
    owner.createPoseUpdate("", "/target", { position: [1, 2, 3] }),
    {
      targetNode: "/target",
      sceneId: "",
      domain: { position: [1, 2, 3] },
      runtime: { poseUpdateState: "waitForMakeObject" },
    },
  );

  sceneTreeStore.actions.updateNodeRuntimeState("/target", {
    poseUpdateState: "updated",
  });

  assertEquals(
    owner.createPoseUpdate("", "/target", { wxyz: [1, 0, 0, 0] }),
    {
      targetNode: "/target",
      sceneId: "",
      domain: { wxyz: [1, 0, 0, 0] },
      runtime: { poseUpdateState: "needsUpdate" },
    },
  );
});

Deno.test("legacy scene runtime owner owns skinned-mesh cache updates", () => {
  const { addedSceneNodes, animation, context } = createContext();
  const owner = createLegacySceneRuntimeOwner(context);

  owner.addSceneNode(createSkinnedMeshMessage("/skin"));

  assertEquals(addedSceneNodes.map((message) => message.name), ["/skin"]);
  assertEquals(animation.skinnedMeshState["/skin"], {
    initialized: false,
    dirty: false,
    poses: [
      { wxyz: [1, 0, 0, 0], position: [0, 0, 0] },
      { wxyz: [0, 1, 0, 0], position: [1, 2, 3] },
    ],
  });

  owner.setBoneOrientation({
    type: "SetBoneOrientationMessage",
    name: "/skin",
    bone_index: 1,
    wxyz: [0, 0, 1, 0],
    scene_id: "",
  });
  owner.setBonePosition({
    type: "SetBonePositionMessage",
    name: "/skin",
    bone_index: 0,
    position: [9, 8, 7],
    scene_id: "",
  });
  owner.setBonePoses({
    type: "SetBonePosesMessage",
    name: "/skin",
    bone_indices: bytesFromUint32([0, 1]),
    wxyzs: bytesFromFloat32([0, 0, 0, 1, 0, 1, 0, 0]),
    positions: bytesFromFloat32([3, 2, 1, 6, 5, 4]),
    scene_id: "",
  });

  assertEquals(animation.skinnedMeshState["/skin"], {
    initialized: false,
    dirty: true,
    poses: [
      { wxyz: [0, 0, 0, 1], position: [3, 2, 1] },
      { wxyz: [0, 1, 0, 0], position: [6, 5, 4] },
    ],
  });
});

Deno.test("legacy scene runtime owner removes nodes and matching skinned-mesh cache", () => {
  const { animation, context, sceneTreeStore } = createContext();
  const owner = createLegacySceneRuntimeOwner(context);

  sceneTreeStore.actions.addSceneNode(createFrameMessage("/target"));
  animation.skinnedMeshState["/target"] = {
    initialized: true,
    dirty: false,
    poses: [],
  } satisfies ViewerAnimationMutable["skinnedMeshState"][string];

  owner.removeSceneNode("", "/target");

  assertEquals(sceneTreeStore.domainState["/target"], undefined);
  assertEquals(animation.skinnedMeshState["/target"], undefined);
});

Deno.test("legacy system runtime owner centralizes render and interaction state", () => {
  const { context, cursorValues, mutable, shareUrls } = createContext();
  const owner = createLegacySystemRuntimeOwner(context);

  const renderRequest = {
    type: "GetRenderRequestMessage",
    format: "image/png",
    height: 200,
    width: 300,
    quality: 90,
    wxyz: [1, 0, 0, 0],
    position: [1, 2, 3],
    fov: 0.75,
  } satisfies GetRenderRequestMessage;

  owner.setShareUrl("https://share.example");
  owner.triggerRenderRequest(renderRequest);

  assertEquals(shareUrls, ["https://share.example"]);
  assertStrictEquals(mutable.transport.getRenderRequest, renderRequest);
  assertEquals(mutable.transport.getRenderRequestState, "triggered");

  mutable.viewport.cameraControl = { enabled: false };
  mutable.interaction.scenePointerInfo.enabled = "rect-select";
  mutable.interaction.scenePointerInfo.polygonVertices = [[1, 2]];
  mutable.interaction.scenePointerInfo.paintPath = [[3, 4]];

  owner.configureScenePointer({
    type: "ScenePointerEnableMessage",
    enable: true,
    event_type: "paint-select",
    polygon_mode: "continuous",
    brush_size: 12,
    brush_color: "#123456",
  });
  owner.configureKeyboard({
    type: "KeyboardEnableMessage",
    enable: true,
    key: "k",
  });

  assertEquals(mutable.interaction.scenePointerInfo.enabled, "paint-select");
  assertEquals(mutable.interaction.scenePointerInfo.polygonVertices, []);
  assertEquals(mutable.interaction.scenePointerInfo.paintPath, []);
  assertEquals(mutable.interaction.scenePointerInfo.polygonMode, "continuous");
  assertEquals(mutable.interaction.scenePointerInfo.paintBrushSize, 12);
  assertEquals(mutable.interaction.scenePointerInfo.paintBrushColor, "#123456");
  assertEquals(mutable.viewport.cameraControl.enabled, true);
  assertEquals(cursorValues, ["pointer"]);
  assertEquals(mutable.interaction.keyboardInfo, {
    enabled: true,
    keyFilter: "k",
  });
});
