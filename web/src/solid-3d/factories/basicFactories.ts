/**
 * Basic scene node factories.
 *
 * Handles: Frame, Grid, PointCloud, LineSegments, Image, Label, Gui3D.
 */
import * as THREE from "three";

// @ts-expect-error troika-three-text does not ship TypeScript type definitions.
import { Text as TroikaText } from "troika-three-text";

import type {
  FrameMessage,
  GridMessage,
  Gui3DMessage,
  ImageMessage,
  LabelMessage,
  LineSegmentsMessage,
  PointCloudMessage,
} from "../../WebsocketMessages.ts";
import { type ObjectFactoryResult, rgbToInt } from "./factoryUtils.ts";

const LABEL_FONT = "./Inter-VariableFont_slnt,wght.ttf";
const LABEL_TEXT_COLOR = 0x000000;
const LABEL_BACKGROUND_COLOR = 0xffffff;
const LABEL_BACKGROUND_OPACITY = 0.85;
const LABEL_BACKGROUND_PADDING_X = 0.2;
const LABEL_BACKGROUND_PADDING_Y = 0.2;

export function createFrame(message: FrameMessage): ObjectFactoryResult {
  return {
    makeObject: () => {
      const group = new THREE.Group();

      if (message.props.show_axes) {
        const axesLength = message.props.axes_length;
        const axesRadius = message.props.axes_radius;

        const xGeom = new THREE.CylinderGeometry(
          axesRadius,
          axesRadius,
          axesLength,
          8,
        );
        const xMat = new THREE.MeshBasicMaterial({ color: 0xff0000 });
        const xAxis = new THREE.Mesh(xGeom, xMat);
        xAxis.rotation.z = -Math.PI / 2;
        xAxis.position.x = axesLength / 2;
        group.add(xAxis);

        const yGeom = new THREE.CylinderGeometry(
          axesRadius,
          axesRadius,
          axesLength,
          8,
        );
        const yMat = new THREE.MeshBasicMaterial({ color: 0x00ff00 });
        const yAxis = new THREE.Mesh(yGeom, yMat);
        yAxis.position.y = axesLength / 2;
        group.add(yAxis);

        const zGeom = new THREE.CylinderGeometry(
          axesRadius,
          axesRadius,
          axesLength,
          8,
        );
        const zMat = new THREE.MeshBasicMaterial({ color: 0x0000ff });
        const zAxis = new THREE.Mesh(zGeom, zMat);
        zAxis.rotation.x = Math.PI / 2;
        zAxis.position.z = axesLength / 2;
        group.add(zAxis);
      }

      if (message.props.origin_radius > 0) {
        const originGeom = new THREE.SphereGeometry(
          message.props.origin_radius,
          16,
          16,
        );
        const originMat = new THREE.MeshBasicMaterial({
          color: rgbToInt(message.props.origin_color),
        });
        const origin = new THREE.Mesh(originGeom, originMat);
        group.add(origin);
      }

      return group;
    },
  };
}

export function createGrid(message: GridMessage): ObjectFactoryResult {
  return {
    makeObject: () => {
      const gridGroup = new THREE.Group();

      const gridQuaternion = new THREE.Quaternion().setFromEuler(
        message.props.plane == "xz"
          ? new THREE.Euler(0.0, 0.0, 0.0)
          : message.props.plane == "xy"
          ? new THREE.Euler(Math.PI / 2.0, 0.0, 0.0)
          : message.props.plane == "yx"
          ? new THREE.Euler(0.0, Math.PI / 2.0, Math.PI / 2.0)
          : message.props.plane == "yz"
          ? new THREE.Euler(0.0, 0.0, Math.PI / 2.0)
          : message.props.plane == "zx"
          ? new THREE.Euler(0.0, Math.PI / 2.0, 0.0)
          : new THREE.Euler(-Math.PI / 2.0, 0.0, -Math.PI / 2.0),
      );

      const gridHelper = new THREE.GridHelper(
        message.props.width * 2,
        Math.round(message.props.width * 2 / message.props.cell_size),
        message.props.cell_color !== null
          ? rgbToInt(message.props.cell_color)
          : 0x888888,
        message.props.section_color !== null
          ? rgbToInt(message.props.section_color)
          : 0x444444,
      );
      gridHelper.quaternion.copy(gridQuaternion);
      gridGroup.add(gridHelper);

      return gridGroup;
    },
  };
}

export function createPointCloud(
  message: PointCloudMessage,
): ObjectFactoryResult {
  return {
    makeObject: () => {
      const geometry = new THREE.BufferGeometry();

      const pointsData = message.props.points;
      if (message.props.precision === "float16") {
        geometry.setAttribute(
          "position",
          new THREE.Float16BufferAttribute(
            new Uint16Array(
              pointsData.buffer.slice(
                pointsData.byteOffset,
                pointsData.byteOffset + pointsData.byteLength,
              ),
            ),
            3,
          ),
        );
      } else {
        geometry.setAttribute(
          "position",
          new THREE.Float32BufferAttribute(
            new Float32Array(
              pointsData.buffer.slice(
                pointsData.byteOffset,
                pointsData.byteOffset + pointsData.byteLength,
              ),
            ),
            3,
          ),
        );
      }

      const colorsData = message.props.colors;
      const colorsUint8 = new Uint8Array(
        colorsData.buffer.slice(
          colorsData.byteOffset,
          colorsData.byteOffset + colorsData.byteLength,
        ),
      );

      let material: THREE.PointsMaterial;
      if (colorsUint8.length > 3) {
        geometry.setAttribute(
          "color",
          new THREE.BufferAttribute(colorsUint8, 3, true),
        );
        material = new THREE.PointsMaterial({
          size: message.props.point_size,
          vertexColors: true,
        });
      } else if (colorsUint8.length === 3) {
        const color = (colorsUint8[0] << 16) | (colorsUint8[1] << 8) |
          colorsUint8[2];
        material = new THREE.PointsMaterial({
          size: message.props.point_size,
          color,
        });
      } else {
        material = new THREE.PointsMaterial({
          size: message.props.point_size,
          color: 0xffffff,
        });
      }

      return new THREE.Points(geometry, material);
    },
    computeClickInstanceIndexFromInstanceId: (instanceId) => instanceId ?? null,
  };
}

export function createLineSegments(
  message: LineSegmentsMessage,
): ObjectFactoryResult {
  return {
    makeObject: () => {
      const pointsData = message.props.points;
      const posArray = new Float32Array(
        pointsData.buffer.slice(
          pointsData.byteOffset,
          pointsData.byteOffset + pointsData.byteLength,
        ),
      );

      const geometry = new THREE.BufferGeometry();
      geometry.setAttribute(
        "position",
        new THREE.BufferAttribute(posArray, 3),
      );

      const colorsData = message.props.colors;
      const colorsUint8 = new Uint8Array(
        colorsData.buffer.slice(
          colorsData.byteOffset,
          colorsData.byteOffset + colorsData.byteLength,
        ),
      );

      let material: THREE.LineBasicMaterial;
      if (colorsUint8.length === 3) {
        const color = (colorsUint8[0] << 16) | (colorsUint8[1] << 8) |
          colorsUint8[2];
        material = new THREE.LineBasicMaterial({
          color,
          linewidth: message.props.line_width,
        });
      } else {
        const colorArray = new Float32Array(colorsUint8.length);
        for (let i = 0; i < colorsUint8.length; i++) {
          colorArray[i] = colorsUint8[i] / 255;
        }
        geometry.setAttribute(
          "color",
          new THREE.BufferAttribute(colorArray, 3),
        );
        material = new THREE.LineBasicMaterial({
          vertexColors: true,
          linewidth: message.props.line_width,
        });
      }

      return new THREE.LineSegments(geometry, material);
    },
  };
}

/**
 * Optional injection seam for tests. Production code uses `THREE.TextureLoader`
 * directly; tests can override the constructor to capture the load lifecycle
 * and assert that mid-flight cancellations dispose resources correctly.
 */
export type ImageTextureLoaderLike = {
  load: (
    url: string,
    onLoad: (texture: THREE.Texture) => void,
    onProgress: undefined,
    onError: (error: unknown) => void,
  ) => void;
};

export type ImageTextureLoaderFactory = () => ImageTextureLoaderLike;

let textureLoaderFactory: ImageTextureLoaderFactory = () =>
  new THREE.TextureLoader();

/**
 * Test-only seam. Lets unit tests substitute a fake loader to drive
 * load / error callbacks deterministically.
 */
export function __setImageTextureLoaderFactoryForTesting(
  factory: ImageTextureLoaderFactory | null,
): void {
  textureLoaderFactory = factory ?? (() => new THREE.TextureLoader());
}

export function createImage(message: ImageMessage): ObjectFactoryResult {
  // Cancellation pattern mirrors `createGlb`. Track every resource the
  // async load callback may produce so a cleanup that fires before the
  // load resolves can still tear them down. The blob URL and texture
  // must each be released exactly once regardless of which branch
  // (success / error / cancel) executes first.
  let cancelled = false;
  let loadedTexture: THREE.Texture | null = null;
  let pendingObjectUrl: string | null = null;

  return {
    makeObject: () => {
      const props = message.props;
      const geometry = new THREE.PlaneGeometry(
        props.render_width,
        props.render_height,
      );
      const material = new THREE.MeshBasicMaterial({
        transparent: true,
        side: THREE.DoubleSide,
        toneMapped: false,
      });

      const mesh = new THREE.Mesh(geometry, material);
      mesh.rotation.set(Math.PI, 0.0, 0.0);
      mesh.castShadow = props.cast_shadow;
      mesh.receiveShadow = props.receive_shadow === true;

      if (props._format !== null && props._data !== null) {
        const imageUrl = URL.createObjectURL(
          new Blob([props._data], { type: "image/" + props._format }),
        );
        pendingObjectUrl = imageUrl;

        // If `cleanup` already fired before this synchronous code runs,
        // skip the loader entirely and release the URL we just minted.
        if (cancelled) {
          URL.revokeObjectURL(imageUrl);
          pendingObjectUrl = null;
          return mesh;
        }

        const loader = textureLoaderFactory();
        loader.load(
          imageUrl,
          (texture) => {
            // Race: cleanup may have fired between `load()` returning
            // and this callback running. If so, dispose the texture we
            // just received instead of attaching it to a stale mesh.
            if (cancelled) {
              texture.dispose();
              if (pendingObjectUrl !== null) {
                URL.revokeObjectURL(pendingObjectUrl);
                pendingObjectUrl = null;
              }
              return;
            }
            loadedTexture = texture;
            material.map = texture;
            material.needsUpdate = true;
            if (pendingObjectUrl !== null) {
              URL.revokeObjectURL(pendingObjectUrl);
              pendingObjectUrl = null;
            }
          },
          undefined,
          (error) => {
            console.error(
              "[SceneTree] Failed to load ImageMessage texture:",
              error,
            );
            if (pendingObjectUrl !== null) {
              URL.revokeObjectURL(pendingObjectUrl);
              pendingObjectUrl = null;
            }
          },
        );
      }

      return mesh;
    },
    cleanup: () => {
      cancelled = true;
      if (loadedTexture !== null) {
        loadedTexture.dispose();
        loadedTexture = null;
      }
      if (pendingObjectUrl !== null) {
        URL.revokeObjectURL(pendingObjectUrl);
        pendingObjectUrl = null;
      }
    },
  };
}

export function createLabel(message: LabelMessage): ObjectFactoryResult {
  return {
    makeObject: () => {
      const group = new THREE.Group();
      const props = message.props;

      const text = new TroikaText();
      text.text = props.text;
      text.font = LABEL_FONT;

      const anchorParts = props.anchor.split("-");
      const anchorYMap: Record<string, string> = {
        "top": "top",
        "center": "middle",
        "bottom": "bottom",
      };
      const anchorXMap: Record<string, string> = {
        "left": "left",
        "center": "center",
        "right": "right",
      };
      text.anchorY = anchorYMap[anchorParts[0]] ?? "middle";
      text.anchorX = anchorXMap[anchorParts[1]] ?? "center";

      const baseFontSize = props.font_size_mode === "screen"
        ? 0.3 * (props.font_screen_scale ?? 1.0)
        : props.font_scene_height ?? 0.1;
      text.fontSize = baseFontSize;
      text.color = LABEL_TEXT_COLOR;
      text.depthTest = props.depth_test ?? true;
      text.renderOrder = 10000;

      let background: THREE.Mesh | null = null;
      text.sync(() => {
        if (!background || !text.textRenderInfo) return;
        const bounds = text.textRenderInfo.blockBounds;
        if (!bounds) return;
        const width = (bounds[2] - bounds[0]) +
          LABEL_BACKGROUND_PADDING_X * 2 * baseFontSize;
        const height = (bounds[3] - bounds[1]) +
          LABEL_BACKGROUND_PADDING_Y * 2 * baseFontSize;
        background.scale.set(width, height, 1);
        const centerX = (bounds[0] + bounds[2]) / 2;
        const centerY = (bounds[1] + bounds[3]) / 2;
        background.position.set(centerX, centerY, -0.001);
      });

      group.add(text);

      const bgGeometry = new THREE.PlaneGeometry(1, 1);
      const bgMaterial = new THREE.MeshBasicMaterial({
        color: LABEL_BACKGROUND_COLOR,
        transparent: true,
        opacity: LABEL_BACKGROUND_OPACITY,
        depthTest: props.depth_test ?? true,
        depthWrite: false,
      });
      background = new THREE.Mesh(bgGeometry, bgMaterial);
      background.renderOrder = 9999;
      group.add(background);

      (group as any)._labelText = text;
      (group as any)._labelBackground = background;

      return group;
    },
    unmountWhenInvisible: true,
  };
}

export function createGui3D(_message: Gui3DMessage): ObjectFactoryResult {
  return {
    makeObject: () => new THREE.Group(),
    unmountWhenInvisible: true,
  };
}
