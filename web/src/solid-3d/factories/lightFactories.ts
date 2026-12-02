/**
 * Light scene node factories.
 *
 * Handles: DirectionalLight, AmbientLight, HemisphereLight, PointLight,
 * SpotLight, RectAreaLight.
 */
import * as THREE from "three";

import type {
  AmbientLightMessage,
  DirectionalLightMessage,
  HemisphereLightMessage,
  PointLightMessage,
  RectAreaLightMessage,
  SpotLightMessage,
} from "../../WebsocketMessages.ts";
import { type ObjectFactoryResult, rgbToInt } from "./factoryUtils.ts";

export function createDirectionalLight(
  message: DirectionalLightMessage,
): ObjectFactoryResult {
  return {
    makeObject: () =>
      new THREE.DirectionalLight(
        rgbToInt(message.props.color),
        message.props.intensity,
      ),
  };
}

export function createAmbientLight(
  message: AmbientLightMessage,
): ObjectFactoryResult {
  return {
    makeObject: () =>
      new THREE.AmbientLight(
        rgbToInt(message.props.color),
        message.props.intensity,
      ),
  };
}

export function createHemisphereLight(
  message: HemisphereLightMessage,
): ObjectFactoryResult {
  return {
    makeObject: () =>
      new THREE.HemisphereLight(
        rgbToInt(message.props.sky_color),
        rgbToInt(message.props.ground_color),
        message.props.intensity,
      ),
  };
}

export function createPointLight(
  message: PointLightMessage,
): ObjectFactoryResult {
  return {
    makeObject: () =>
      new THREE.PointLight(
        rgbToInt(message.props.color),
        message.props.intensity,
        message.props.distance,
        message.props.decay,
      ),
  };
}

export function createSpotLight(
  message: SpotLightMessage,
): ObjectFactoryResult {
  return {
    makeObject: () =>
      new THREE.SpotLight(
        rgbToInt(message.props.color),
        message.props.intensity,
        message.props.distance,
        message.props.angle,
        message.props.penumbra,
        message.props.decay,
      ),
  };
}

export function createRectAreaLight(
  message: RectAreaLightMessage,
): ObjectFactoryResult {
  return {
    makeObject: () =>
      new THREE.RectAreaLight(
        rgbToInt(message.props.color),
        message.props.intensity,
        message.props.width,
        message.props.height,
      ),
  };
}
