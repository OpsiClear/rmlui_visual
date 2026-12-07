import { createMemo, For, Show } from "solid-js";
import { Portal } from "solid-js/web";

import {
  useViewer,
  useViewerSceneGraphMutable,
  useViewerViewportMutable,
} from "../context/ViewerContext.tsx";
import GeneratedGuiContainer from "../solid-control-panel/Generated.tsx";
import { useFrame } from "../three/useFrame.ts";
import { projectGui3DOverlayToCanvas } from "./gui3dOverlay.ts";

interface SceneGuiContainersProps {
  mount: HTMLElement | undefined;
}

export default function SceneGuiContainers(props: SceneGuiContainersProps) {
  const viewer = useViewer();

  const sceneGuiNodes = createMemo(() =>
    Object.keys(viewer.sceneTreeStore.domainState).filter((name) => {
      const message = viewer.sceneTreeStore.domainState[name]?.message;
      return message?.type === "Gui3DMessage";
    })
  );

  return (
    <Show when={props.mount}>
      {(mount) => (
        <Portal mount={mount()}>
          <div
            style={{
              position: "absolute",
              inset: "0",
              "z-index": "15",
              "pointer-events": "none",
              overflow: "hidden",
            }}
          >
            <For each={sceneGuiNodes()}>
              {(name) => <SceneGuiContainerOverlay name={name} />}
            </For>
          </div>
        </Portal>
      )}
    </Show>
  );
}

function SceneGuiContainerOverlay(props: { name: string }) {
  const viewer = useViewer();
  const sceneGraph = useViewerSceneGraphMutable();
  const viewport = useViewerViewportMutable();
  let elementRef: HTMLDivElement | undefined;

  const containerUuid = createMemo(() => {
    const message = viewer.sceneTreeStore.domainState[props.name]?.message;
    if (message?.type !== "Gui3DMessage") {
      return null;
    }
    return message.props.container_uuid;
  });

  const hide = () => {
    if (!elementRef) return;
    elementRef.style.display = "none";
  };

  useFrame(() => {
    const element = elementRef;
    if (!element) return;

    const domainNode = viewer.sceneTreeStore.domainState[props.name];
    const projectionNode = viewer.sceneTreeStore.projectionState[props.name];
    const object = sceneGraph.nodeRefFromName[props.name];
    const camera = viewport.camera;
    const canvas = viewport.canvas;

    if (
      !domainNode ||
      !projectionNode ||
      domainNode.message.type !== "Gui3DMessage" ||
      !object ||
      !camera ||
      !canvas
    ) {
      hide();
      return;
    }

    if (projectionNode.effectiveVisibility === false) {
      hide();
      return;
    }

    const projection = projectGui3DOverlayToCanvas({
      camera,
      object,
      canvasWidth: canvas.clientWidth,
      canvasHeight: canvas.clientHeight,
    });

    if (projection === null) {
      hide();
      return;
    }

    element.style.display = "";
    element.style.transform =
      `translate(${projection.x}px, ${projection.y}px) translate(-50%, -50%)`;
  }, -900);

  return (
    <Show when={containerUuid()}>
      {(uuid) => (
        <div
          ref={elementRef}
          data-scene-gui-container={props.name}
          style={{
            position: "absolute",
            top: "0",
            left: "0",
            "pointer-events": "auto",
            "will-change": "transform",
            display: "none",
            "min-width": "max-content",
          }}
        >
          <GeneratedGuiContainer containerUuid={uuid()} />
        </div>
      )}
    </Show>
  );
}
