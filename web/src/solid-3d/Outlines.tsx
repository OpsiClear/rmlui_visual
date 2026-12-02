/** This is a modified version of drei's <Outlines /> component. The primary
 * change is to add support for ref forwarding. https://github.com/pmndrs/drei
 * Ported to SolidJS with imperative Three.js object creation.
 */

import * as THREE from "three";
import {
  createComponent,
  createEffect,
  createSignal,
  JSX,
  onCleanup,
  useContext,
} from "solid-js";
import { Object3DContext } from "../three/Object3DContext.tsx";
import { useThree } from "../three/useThree.ts";
import { useFrame } from "../three/useFrame.ts";
import { toCreasedNormals } from "three-stdlib";

const vertexShader = `#include <common>
   #include <morphtarget_pars_vertex>
   #include <skinning_pars_vertex>
   uniform float thickness;
   uniform float screenspace;
   uniform vec2 size;
   void main() {
     #if defined (USE_SKINNING)
	     #include <beginnormal_vertex>
       #include <morphnormal_vertex>
       #include <skinbase_vertex>
       #include <skinnormal_vertex>
       #include <defaultnormal_vertex>
     #endif
     #include <begin_vertex>
	   #include <morphtarget_vertex>
	   #include <skinning_vertex>
     #include <project_vertex>
     vec4 tNormal = vec4(normal, 0.0);
     vec4 tPosition = vec4(transformed, 1.0);
     #ifdef USE_INSTANCING
       tNormal = instanceMatrix * tNormal;
       tPosition = instanceMatrix * tPosition;
     #endif
     if (screenspace == 0.0) {
       vec3 newPosition = tPosition.xyz + tNormal.xyz * thickness;
       gl_Position = projectionMatrix * modelViewMatrix * vec4(newPosition, 1.0);
     } else {
       vec4 clipPosition = projectionMatrix * modelViewMatrix * tPosition;
       vec4 clipNormal = projectionMatrix * modelViewMatrix * tNormal;
       vec2 offset = normalize(clipNormal.xy) * thickness / size * clipPosition.w * 2.0;
       clipPosition.xy += offset;
       gl_Position = clipPosition;
     }
   }`;

const fragmentShader = `uniform vec3 color;
   uniform float opacity;
   void main(){
     gl_FragColor = vec4(color, opacity);
     #include <tonemapping_fragment>
     #include <colorspace_fragment>
   }`;

export class OutlinesMaterial extends THREE.ShaderMaterial {
  constructor(parameters: THREE.ShaderMaterialParameters = {}) {
    super({
      ...parameters,
      uniforms: {
        screenspace: { value: false },
        color: { value: new THREE.Color("black") },
        opacity: { value: 1 },
        thickness: { value: 0.05 },
        size: { value: new THREE.Vector2() },
      },
      vertexShader,
      fragmentShader,
    });
  }

  get thickness(): number {
    return this.uniforms.thickness.value as number;
  }
  set thickness(value: number) {
    this.uniforms.thickness.value = value;
  }
  get color(): THREE.Color {
    return this.uniforms.color.value as THREE.Color;
  }
  set color(value: THREE.ColorRepresentation) {
    this.uniforms.color.value.set(value);
  }

  get size(): THREE.Vector2 {
    return this.uniforms.size.value as THREE.Vector2;
  }
  set size(value: THREE.Vector2) {
    this.uniforms.size.value.copy(value);
  }

  get screenspace(): boolean {
    return this.uniforms.screenspace.value as boolean;
  }
  set screenspace(value: boolean) {
    this.uniforms.screenspace.value = value;
  }
}

type OutlinesProps = {
  /** Outline color, default: black */
  color?: THREE.ColorRepresentation;
  /** Line thickness is independent of zoom, default: false */
  screenspace?: boolean;
  /** Outline opacity, default: 1 */
  opacity?: number;
  /** Outline transparency, default: false */
  transparent?: boolean;
  /** Outline thickness, default 0.05 */
  thickness?: number;
  /** Geometry crease angle (0 === no crease), default: Math.PI */
  angle?: number;
  toneMapped?: boolean;
  polygonOffset?: boolean;
  polygonOffsetFactor?: number;
  renderOrder?: number;
  children?: JSX.Element;
  ref?: (group: THREE.Group) => void;
};

export function Outlines(props: OutlinesProps) {
  const parent = useContext(Object3DContext);
  const { scene } = useThree();
  const group = new THREE.Group();
  const [material] = createSignal(new OutlinesMaterial());

  const threeState = useThree();
  const contextSize = new THREE.Vector2();
  const lastContextSize = new THREE.Vector2();

  let oldAngle = 0;
  let oldGeometry: THREE.BufferGeometry | undefined;

  createEffect(() => {
    const groupParent = group.parent;
    if (!(groupParent instanceof THREE.Mesh)) return;

    const angle = props.angle ?? Math.PI;

    if (groupParent.geometry) {
      if (oldAngle !== angle || oldGeometry !== groupParent.geometry) {
        oldAngle = angle;
        oldGeometry = groupParent.geometry;

        // Remove old mesh
        let mesh = group.children[0] as any;
        if (mesh) {
          if (angle) mesh.geometry.dispose();
          group.remove(mesh);
        }

        const mat = material();
        mat.side = THREE.BackSide;

        if (groupParent instanceof THREE.SkinnedMesh) {
          mesh = new THREE.SkinnedMesh();
          mesh.material = mat;
          mesh.bind(groupParent.skeleton, groupParent.bindMatrix);
          group.add(mesh);
        } else if (groupParent instanceof THREE.InstancedMesh) {
          mesh = new THREE.InstancedMesh(
            groupParent.geometry,
            mat,
            groupParent.count,
          );
          mesh.instanceMatrix = groupParent.instanceMatrix;
          group.add(mesh);
        } else {
          mesh = new THREE.Mesh();
          mesh.material = mat;
          group.add(mesh);
        }
        mesh.geometry = angle
          ? toCreasedNormals(groupParent.geometry, angle)
          : groupParent.geometry;
      }
    }
  });

  createEffect(() => {
    const mesh = group.children[0] as THREE.Mesh<
      THREE.BufferGeometry,
      THREE.Material
    >;

    if (mesh) {
      mesh.renderOrder = props.renderOrder ?? 0;
      const mat = material() as any;
      mat.transparent = props.transparent ?? false;
      mat.uniforms.thickness.value = props.thickness ?? 0.05;
      mat.uniforms.color.value.set(props.color ?? "black");
      mat.uniforms.opacity.value = props.opacity ?? 1;
      mat.uniforms.screenspace.value = props.screenspace ?? false;
      mat.toneMapped = props.toneMapped ?? true;
      mat.polygonOffset = props.polygonOffset ?? false;
      mat.polygonOffsetFactor = props.polygonOffsetFactor ?? 0;

      threeState.gl.getDrawingBufferSize(contextSize);
      lastContextSize.copy(contextSize);
      mat.uniforms.size.value.copy(contextSize);
    }
  });

  useFrame(() => {
    const mat = material();
    threeState.gl.getDrawingBufferSize(contextSize);
    if (!contextSize.equals(lastContextSize)) {
      lastContextSize.copy(contextSize);
      mat.size = contextSize;
    }
  });

  createEffect(() => {
    const currentParent = parent || scene;
    currentParent.add(group);
    props.ref?.(group);

    onCleanup(() => {
      const mesh = group.children[0] as THREE.Mesh<
        THREE.BufferGeometry,
        THREE.Material
      >;
      if (mesh) {
        const angle = props.angle ?? Math.PI;
        if (angle) mesh.geometry.dispose();
        group.remove(mesh);
      }
      // Dispose the material to prevent memory leak
      material().dispose();
      group.removeFromParent();
    });
  });

  return createComponent(Object3DContext.Provider, {
    value: group,
    get children() {
      return props.children;
    },
  });
}
