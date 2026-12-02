import { createSignal, Show, useContext } from "solid-js";
import { useFrame } from "../three/useFrame.ts";
import { HoverableContext } from "./SceneTree.tsx";
import { Outlines } from "./Outlines.tsx";
import * as THREE from "three";

/** Outlines object, which should be placed as a child of all meshes that might
 * be clickable. */
export function OutlinesIfHovered(
  props: {
    unmountOnHide?: boolean;
    enableCreaseAngle?: boolean;
  } = {
    unmountOnHide: false, // Useful when outlines are combined with <Instances />.
    enableCreaseAngle: false,
  },
) {
  const hoverContext = useContext(HoverableContext);
  if (hoverContext === null || !hoverContext.clickable) return null;
  return <_OutlinesIfHovered {...props} />;
}

function _OutlinesIfHovered(props: {
  unmountOnHide?: boolean;
  enableCreaseAngle?: boolean;
}) {
  let groupRef: THREE.Group | undefined;
  const hoverContext = useContext(HoverableContext);
  const [mounted, setMounted] = createSignal(true);

  const creaseAngle = props.enableCreaseAngle ? Math.PI : 0.0;

  useFrame(() => {
    if (hoverContext === null || !hoverContext.clickable) return;
    if (props.unmountOnHide) {
      if (mounted() !== hoverContext.state.current.isHovered) {
        setMounted(hoverContext.state.current.isHovered);
      }
      return;
    }
    if (groupRef !== undefined) {
      groupRef.visible = hoverContext.state.current.isHovered;
    }
  });

  return (
    <Show when={mounted()}>
      <Outlines
        ref={(el) => {
          groupRef = el;
        }}
        thickness={10}
        screenspace
        color={0xfbff00}
        opacity={0.8}
        transparent
        angle={creaseAngle}
      />
    </Show>
  );
}
