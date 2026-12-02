/**
 * SolidJS-compatible WebSocket utilities
 *
 * Framework-agnostic utilities extracted from WebsocketUtils.ts
 * for use with the SolidJS client.
 */

import { onCleanup } from "solid-js";
import * as THREE from "three";
import { useViewerMessageSenderMutable } from "./context/ViewerContext.tsx";
import { makeThrottledMessageSender } from "./websocketThrottle.ts";

/** SolidJS hook version of makeThrottledMessageSender. */
export function useThrottledMessageSender(throttleMilliseconds: number) {
  const senderMutable = useViewerMessageSenderMutable();
  const sender = makeThrottledMessageSender(
    senderMutable,
    throttleMilliseconds,
  );
  onCleanup(sender.cancel);
  return sender;
}

/** Type guard for threejs textures. Meant to be used with `scene.background`. */
export function isTexture(
  background:
    | THREE.Color
    | THREE.Texture
    | THREE.CubeTexture
    | null
    | undefined,
): background is THREE.Texture {
  return (
    background !== null &&
    background !== undefined &&
    (background as THREE.Texture).isTexture !== undefined
  );
}
