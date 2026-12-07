/**
 * Geometry scene node factories.
 *
 * Handles: Box, Icosphere, Cylinder, Mesh.
 */
import * as THREE from "three";

import type {
  BoxMessage,
  CylinderMessage,
  IcosphereMessage,
  MeshMessage,
} from "../../WebsocketMessages.ts";
import { createStandardMaterial } from "../mesh/MeshUtils.tsx";
import {
  type ObjectFactoryResult,
  tripletListFromFloat32Buffer,
} from "./factoryUtils.ts";

export function createBox(message: BoxMessage): ObjectFactoryResult {
  return {
    makeObject: () => {
      const geometry = new THREE.BoxGeometry(
        message.props.dimensions[0],
        message.props.dimensions[1],
        message.props.dimensions[2],
      );
      const material = createStandardMaterial(message.props);
      const mesh = new THREE.Mesh(geometry, material);
      mesh.castShadow = message.props.cast_shadow;
      mesh.receiveShadow = message.props.receive_shadow === true;
      return mesh;
    },
  };
}

export function createIcosphere(
  message: IcosphereMessage,
): ObjectFactoryResult {
  return {
    makeObject: () => {
      const geometry = new THREE.IcosahedronGeometry(
        message.props.radius,
        message.props.subdivisions ?? 2,
      );
      const material = createStandardMaterial(message.props);
      const mesh = new THREE.Mesh(geometry, material);
      mesh.castShadow = message.props.cast_shadow;
      mesh.receiveShadow = message.props.receive_shadow === true;
      return mesh;
    },
  };
}

export function createCylinder(message: CylinderMessage): ObjectFactoryResult {
  return {
    makeObject: () => {
      const geometry = new THREE.CylinderGeometry(
        message.props.radius,
        message.props.radius,
        message.props.height,
        message.props.radial_segments,
      );
      // Rotate from Three.js Y-axis to Z-axis to match trimesh/viser convention.
      geometry.rotateX(Math.PI / 2);
      const material = createStandardMaterial(message.props);
      const mesh = new THREE.Mesh(geometry, material);
      mesh.castShadow = message.props.cast_shadow;
      mesh.receiveShadow = !!message.props.receive_shadow;
      return mesh;
    },
  };
}

export function createMesh(message: MeshMessage): ObjectFactoryResult {
  return {
    makeObject: () => {
      const vertices = tripletListFromFloat32Buffer(message.props.vertices);
      const faces = tripletListFromFloat32Buffer(message.props.faces);

      const geometry = new THREE.BufferGeometry();
      const posArray = new Float32Array(vertices.flat());
      geometry.setAttribute(
        "position",
        new THREE.BufferAttribute(posArray, 3),
      );

      const indices = new Uint32Array(faces.flat());
      geometry.setIndex(new THREE.BufferAttribute(indices, 1));
      geometry.computeVertexNormals();

      const material = createStandardMaterial(message.props);
      const mesh = new THREE.Mesh(geometry, material);
      mesh.castShadow = message.props.cast_shadow;
      mesh.receiveShadow = message.props.receive_shadow === true;
      return mesh;
    },
  };
}
