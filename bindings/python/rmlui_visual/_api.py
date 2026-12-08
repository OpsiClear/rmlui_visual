from __future__ import annotations

import json
from typing import Any, Sequence

import numpy as np

from ._backend import (
    BlobData,
    EmbeddedBackend,
    RemoteBackend,
    blob_bytes_to_numpy,
    to_blob_data,
)


def _to_vec3(value: Sequence[float] | np.ndarray) -> dict[str, Any]:
    coords = [float(value[0]), float(value[1]), float(value[2])]
    return {"$type": "vec3", "value": coords}


def _to_color(value: str | Sequence[float] | np.ndarray) -> dict[str, Any]:
    if isinstance(value, str):
        return {"$type": "color", "value": value}
    channels = [float(c) for c in value]
    if len(channels) == 3:
        channels.append(1.0)
    if len(channels) != 4:
        raise ValueError("Expected RGB or RGBA color")
    rgba = [max(0, min(255, round(c * 255.0))) for c in channels]
    return {"$type": "color", "value": "#{:02X}{:02X}{:02X}{:02X}".format(*rgba)}


def _to_transform(
    position: Sequence[float] | np.ndarray = (0.0, 0.0, 0.0),
    rotation: Sequence[float] | np.ndarray = (0.0, 0.0, 0.0),
    scale: Sequence[float] | np.ndarray = (1.0, 1.0, 1.0),
) -> dict[str, Any]:
    return {
        "$type": "transform",
        "translation": [float(position[0]), float(position[1]), float(position[2])],
        "rotation": [float(rotation[0]), float(rotation[1]), float(rotation[2])],
        "scale": [float(scale[0]), float(scale[1]), float(scale[2])],
    }


def _decode_value(val: Any) -> Any:
    if isinstance(val, dict):
        tag = val.get("$type")
        if tag == "int":
            return int(val["value"])
        if tag == "vec3":
            return tuple(float(c) for c in val["value"])
        if tag == "color":
            return val["value"]
        if tag == "time":
            return int(val["flicks"])
        if tag == "ref":
            return val["id"]
    return val


def _encode_blob(value: Any, mime: str = "") -> BlobData:
    return to_blob_data(value, mime=mime)


class ObjectHandle:
    def __init__(self, client: SessionClient, object_id: str) -> None:
        self._client = client
        self.id = object_id

    @property
    def type(self) -> str:
        return self._client.type_of(self.id)

    @property
    def visible(self) -> bool:
        val = self.get_property("visible")
        return True if val is None else bool(val)

    @visible.setter
    def visible(self, value: bool) -> None:
        self._client.scene.set_visible(self.id, bool(value))

    @property
    def transform(self) -> dict[str, Any] | None:
        return self.get_property("transform")

    @transform.setter
    def transform(self, value: dict[str, Any]) -> None:
        self._client.scene.set_property(self.id, "transform", value)

    def get_property(self, name: str) -> Any:
        return _decode_value(self._client.effective_property(self.id, name))

    def get_array(self, name: str) -> np.ndarray | bytes | None:
        meta = self._client.effective_property(self.id, name)
        raw = self._client.get_property_blob(self.id, name)
        if raw is None or not isinstance(meta, dict):
            return None
        return blob_bytes_to_numpy(raw, str(meta.get("dtype", "bytes")), meta.get("shape", ()))

    def set_property(self, name: str, value: Any) -> None:
        self._client.scene.set_property(self.id, name, value)

    def set_transform(
        self,
        position: Sequence[float] | np.ndarray = (0.0, 0.0, 0.0),
        rotation: Sequence[float] | np.ndarray = (0.0, 0.0, 0.0),
        scale: Sequence[float] | np.ndarray = (1.0, 1.0, 1.0),
    ) -> None:
        self._client.scene.set_transform(self.id, position=position, rotation=rotation, scale=scale)

    def stream(self, name: str, value: Any) -> None:
        self._client.scene.stream(self.id, name, value)

    def clear_stream(self, name: str | None = None) -> None:
        self._client.scene.clear_stream(self.id, name)

    def remove(self) -> None:
        self._client.scene.remove(self.id)


class GuiHandle:
    def __init__(self, client: SessionClient, object_id: str) -> None:
        self._client = client
        self.id = object_id

    @property
    def type(self) -> str:
        return self._client.type_of(self.id)

    @property
    def value(self) -> Any:
        return _decode_value(self._client.effective_property(self.id, "value"))

    @value.setter
    def value(self, val: Any) -> None:
        self._client.scene.set_property(self.id, "value", val)

    @property
    def visible(self) -> bool:
        val = _decode_value(self._client.effective_property(self.id, "visible"))
        return True if val is None else bool(val)

    @visible.setter
    def visible(self, val: bool) -> None:
        self._client.scene.set_visible(self.id, bool(val))

    @property
    def disabled(self) -> bool:
        val = _decode_value(self._client.effective_property(self.id, "disabled"))
        return False if val is None else bool(val)

    @disabled.setter
    def disabled(self, val: bool) -> None:
        self._client.scene.set_property(self.id, "disabled", bool(val))

    @property
    def clicks(self) -> int:
        val = _decode_value(self._client.effective_property(self.id, "clicks"))
        return 0 if val is None else int(val)

    def click(self) -> int:
        next_clicks = self.clicks + 1
        self._client.scene.set_property(self.id, "clicks", {"$type": "int", "value": next_clicks})
        return next_clicks

    def get_property(self, name: str) -> Any:
        return _decode_value(self._client.effective_property(self.id, name))

    def get_array(self, name: str) -> np.ndarray | bytes | None:
        meta = self._client.effective_property(self.id, name)
        raw = self._client.get_property_blob(self.id, name)
        if raw is None or not isinstance(meta, dict):
            return None
        return blob_bytes_to_numpy(raw, str(meta.get("dtype", "bytes")), meta.get("shape", ()))

    def set_property(self, name: str, value: Any) -> None:
        self._client.scene.set_property(self.id, name, value)

    def remove(self) -> None:
        self._client.scene.remove(self.id)


class SceneApi:
    def __init__(self, client: SessionClient) -> None:
        self._client = client

    def _add(
        self,
        type_id: str,
        name: str | None = None,
        *,
        object_id: str | None = None,
        parent: str | ObjectHandle | GuiHandle | None = None,
        position: Sequence[float] | np.ndarray | None = None,
        rotation: Sequence[float] | np.ndarray | None = None,
        scale: Sequence[float] | np.ndarray | None = None,
        visible: bool | None = None,
        color: str | Sequence[float] | np.ndarray | None = None,
        extra: dict[str, Any] | None = None,
    ) -> ObjectHandle:
        resolved_id = object_id or self._client._next_id(type_id)
        params: dict[str, Any] = {"type": type_id, "id": resolved_id}
        if name is not None:
            params["name"] = name
        if parent is not None:
            params["parent"] = parent.id if hasattr(parent, "id") else str(parent)
        if position is not None or rotation is not None or scale is not None:
            params["transform"] = _to_transform(
                position if position is not None else (0.0, 0.0, 0.0),
                rotation if rotation is not None else (0.0, 0.0, 0.0),
                scale if scale is not None else (1.0, 1.0, 1.0),
            )
        if visible is not None:
            params["visible"] = bool(visible)
        if color is not None:
            params["color"] = _to_color(color)
        if extra:
            params.update(extra)
        self._client._require_op("scene.add_object", params)
        return ObjectHandle(self._client, resolved_id)

    def add_cube(self, name: str | None = None, **kwargs: Any) -> ObjectHandle:
        return self._add("cube", name, **kwargs)

    def add_box(
        self,
        name: str | None = None,
        dimensions: Sequence[float] | np.ndarray = (1.0, 1.0, 1.0),
        *,
        wireframe: bool | None = None,
        flat_shading: bool | None = None,
        opacity: float | None = None,
        cast_shadow: bool | None = None,
        receive_shadow: bool | None = None,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra: dict[str, Any] = {"dimensions": _to_vec3(dimensions)}
        for k, v in (
            ("wireframe", wireframe),
            ("flat_shading", flat_shading),
            ("opacity", opacity),
            ("cast_shadow", cast_shadow),
            ("receive_shadow", receive_shadow),
        ):
            if v is not None:
                extra[k] = v
        return self._add("box", name, extra=extra, **kwargs)

    def add_icosphere(
        self,
        name: str | None = None,
        radius: float = 0.5,
        subdivisions: int = 2,
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add(
            "icosphere",
            name,
            extra={"radius": float(radius), "subdivisions": int(subdivisions)},
            **kwargs,
        )

    def add_cylinder(
        self,
        name: str | None = None,
        radius: float = 0.5,
        height: float = 1.0,
        radial_segments: int = 24,
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add(
            "cylinder",
            name,
            extra={
                "radius": float(radius),
                "height": float(height),
                "radial_segments": int(radial_segments),
            },
            **kwargs,
        )

    def add_mesh(
        self,
        name: str | None = None,
        vertices: Any = None,
        faces: Any = None,
        *,
        normals: Any = None,
        uvs: Any = None,
        colors: Any = None,
        wireframe: bool | None = None,
        flat_shading: bool | None = None,
        opacity: float | None = None,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra: dict[str, Any] = {
            "vertices": _encode_blob(np.asarray(vertices, dtype=np.float32)),
            "faces": _encode_blob(np.asarray(faces, dtype=np.uint32)),
        }
        if normals is not None:
            extra["normals"] = _encode_blob(np.asarray(normals, dtype=np.float32))
        if uvs is not None:
            extra["uvs"] = _encode_blob(np.asarray(uvs, dtype=np.float32))
        if colors is not None:
            extra["colors"] = _encode_blob(colors)
        if wireframe is not None:
            extra["wireframe"] = bool(wireframe)
        if flat_shading is not None:
            extra["flat_shading"] = bool(flat_shading)
        if opacity is not None:
            extra["opacity"] = float(opacity)
        return self._add("mesh", name, extra=extra, **kwargs)

    def add_glb(self, name: str | None = None, glb_data: bytes = b"", scale: float = 1.0, **kwargs: Any) -> ObjectHandle:
        return self._add(
            "glb",
            name,
            extra={"data": _encode_blob(glb_data, "model/gltf-binary"), "scale": float(scale)},
            **kwargs,
        )

    def add_point_cloud(
        self,
        name: str | None = None,
        points: Any = None,
        colors: Any = None,
        *,
        point_size: float = 0.05,
        point_shape: str = "square",
        **kwargs: Any,
    ) -> ObjectHandle:
        extra: dict[str, Any] = {
            "points": _encode_blob(np.asarray(points, dtype=np.float32)),
            "point_size": float(point_size),
            "point_shape": str(point_shape),
        }
        if colors is not None:
            extra["colors"] = _encode_blob(colors)
        return self._add("point_cloud", name, extra=extra, **kwargs)

    def add_gaussian_splats(
        self,
        name: str | None = None,
        centers: Any = None,
        rgbs: Any = None,
        opacities: Any = None,
        covariances: Any = None,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra = {
            "centers": _encode_blob(np.asarray(centers, dtype=np.float32)),
            "rgbs": _encode_blob(np.asarray(rgbs, dtype=np.float32)),
            "opacities": _encode_blob(np.asarray(opacities, dtype=np.float32)),
            "covariances": _encode_blob(np.asarray(covariances, dtype=np.float32)),
        }
        return self._add("gaussian_splats", name, extra=extra, **kwargs)

    def add_line_segments(
        self,
        name: str | None = None,
        points: Any = None,
        colors: Any = None,
        line_width: float = 1.0,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra: dict[str, Any] = {
            "points": _encode_blob(np.asarray(points, dtype=np.float32)),
            "line_width": float(line_width),
        }
        if colors is not None:
            extra["colors"] = _encode_blob(colors)
        return self._add("line_segments", name, extra=extra, **kwargs)

    def add_spline_catmull_rom(
        self,
        name: str | None = None,
        points: Any = None,
        *,
        curve_type: str = "centripetal",
        tension: float = 0.5,
        closed: bool = False,
        line_width: float = 1.0,
        segments: int = 64,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra = {
            "points": _encode_blob(np.asarray(points, dtype=np.float32)),
            "curve_type": str(curve_type),
            "tension": float(tension),
            "closed": bool(closed),
            "line_width": float(line_width),
            "segments": int(segments),
        }
        return self._add("spline_catmull_rom", name, extra=extra, **kwargs)

    def add_spline_cubic_bezier(
        self,
        name: str | None = None,
        points: Any = None,
        control_points: Any = None,
        *,
        line_width: float = 1.0,
        segments: int = 64,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra = {
            "points": _encode_blob(np.asarray(points, dtype=np.float32)),
            "control_points": _encode_blob(np.asarray(control_points, dtype=np.float32)),
            "line_width": float(line_width),
            "segments": int(segments),
        }
        return self._add("spline_cubic_bezier", name, extra=extra, **kwargs)

    def add_group(self, name: str | None = None, **kwargs: Any) -> ObjectHandle:
        return self._add("group", name, **kwargs)

    def add_frame(
        self,
        name: str | None = None,
        *,
        show_axes: bool = True,
        axes_length: float = 0.5,
        axes_radius: float = 0.025,
        origin_radius: float = 0.05,
        origin_color: str | Sequence[float] | None = None,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra: dict[str, Any] = {
            "show_axes": bool(show_axes),
            "axes_length": float(axes_length),
            "axes_radius": float(axes_radius),
            "origin_radius": float(origin_radius),
        }
        if origin_color is not None:
            extra["origin_color"] = _to_color(origin_color)
        return self._add("frame", name, extra=extra, **kwargs)

    def add_grid(
        self,
        name: str | None = None,
        *,
        width: float = 10.0,
        height: float = 10.0,
        plane: str = "xy",
        cell_color: str | Sequence[float] | None = None,
        cell_size: float = 0.5,
        section_color: str | Sequence[float] | None = None,
        section_size: float = 1.0,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra: dict[str, Any] = {
            "width": float(width),
            "height": float(height),
            "plane": str(plane),
            "cell_size": float(cell_size),
            "section_size": float(section_size),
        }
        if cell_color is not None:
            extra["cell_color"] = _to_color(cell_color)
        if section_color is not None:
            extra["section_color"] = _to_color(section_color)
        return self._add("grid", name, extra=extra, **kwargs)

    def add_image(
        self,
        name: str | None = None,
        image_bytes: bytes = b"",
        *,
        format: str = "png",
        render_width: float = 1.0,
        render_height: float = 1.0,
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add(
            "image",
            name,
            extra={
                "data": _encode_blob(image_bytes, f"image/{format}"),
                "format": str(format),
                "render_width": float(render_width),
                "render_height": float(render_height),
            },
            **kwargs,
        )

    def add_label(
        self,
        name: str | None = None,
        text: str = "",
        *,
        font_size_mode: str = "screen",
        font_size_scene: float = 0.25,
        font_size_screen: float = 14.0,
        depth_test: bool = True,
        anchor: str = "center",
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add(
            "label",
            name,
            extra={
                "text": str(text),
                "font_size_mode": str(font_size_mode),
                "font_size_scene": float(font_size_scene),
                "font_size_screen": float(font_size_screen),
                "depth_test": bool(depth_test),
                "anchor": str(anchor),
            },
            **kwargs,
        )

    def add_camera_frustum(
        self,
        name: str | None = None,
        *,
        fov: float = 1.04719755,
        aspect: float = 1.77777778,
        scale: float = 0.3,
        line_width: float = 2.0,
        image: Any = None,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra: dict[str, Any] = {
            "fov": float(fov),
            "aspect": float(aspect),
            "scale": float(scale),
            "line_width": float(line_width),
        }
        if image is not None:
            extra["image"] = _encode_blob(image)
        return self._add("camera_frustum", name, extra=extra, **kwargs)

    def add_directional_light(
        self,
        name: str | None = None,
        *,
        intensity: float = 1.0,
        cast_shadow: bool = False,
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add(
            "light_directional",
            name,
            extra={"intensity": float(intensity), "cast_shadow": bool(cast_shadow)},
            **kwargs,
        )

    def add_ambient_light(
        self,
        name: str | None = None,
        *,
        intensity: float = 1.0,
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add("light_ambient", name, extra={"intensity": float(intensity)}, **kwargs)

    def add_hemisphere_light(
        self,
        name: str | None = None,
        *,
        sky_color: str | Sequence[float] = (1.0, 1.0, 1.0, 1.0),
        ground_color: str | Sequence[float] = (0.3, 0.3, 0.3, 1.0),
        intensity: float = 1.0,
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add(
            "light_hemisphere",
            name,
            extra={
                "sky_color": _to_color(sky_color),
                "ground_color": _to_color(ground_color),
                "intensity": float(intensity),
            },
            **kwargs,
        )

    def add_point_light(
        self,
        name: str | None = None,
        *,
        intensity: float = 1.0,
        distance: float = 0.0,
        decay: float = 2.0,
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add(
            "light_point",
            name,
            extra={"intensity": float(intensity), "distance": float(distance), "decay": float(decay)},
            **kwargs,
        )

    def add_spot_light(
        self,
        name: str | None = None,
        *,
        intensity: float = 1.0,
        distance: float = 0.0,
        angle: float = 1.04719755,
        penumbra: float = 0.0,
        decay: float = 2.0,
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add(
            "light_spot",
            name,
            extra={
                "intensity": float(intensity),
                "distance": float(distance),
                "angle": float(angle),
                "penumbra": float(penumbra),
                "decay": float(decay),
            },
            **kwargs,
        )

    def add_environment(
        self,
        name: str | None = None,
        *,
        hdri: str = "",
        background: bool = False,
        background_color: str | Sequence[float] | None = None,
        background_blurriness: float = 0.0,
        background_intensity: float = 1.0,
        environment_intensity: float = 1.0,
        enable_default_lights: bool = True,
        background_image: Any = None,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra: dict[str, Any] = {
            "hdri": str(hdri),
            "background": bool(background),
            "background_blurriness": float(background_blurriness),
            "background_intensity": float(background_intensity),
            "environment_intensity": float(environment_intensity),
            "enable_default_lights": bool(enable_default_lights),
        }
        if background_color is not None:
            extra["background_color"] = _to_color(background_color)
        if background_image is not None:
            extra["background_image"] = _encode_blob(background_image)
        return self._add("scene_environment", name, extra=extra, **kwargs)

    def add_fog(
        self,
        name: str | None = None,
        *,
        enabled: bool = False,
        color: str | Sequence[float] | None = None,
        near: float = 10.0,
        far: float = 50.0,
        **kwargs: Any,
    ) -> ObjectHandle:
        extra: dict[str, Any] = {
            "enabled": bool(enabled),
            "near": float(near),
            "far": float(far),
        }
        if color is not None:
            extra["color"] = _to_color(color)
        return self._add("scene_fog", name, extra=extra, **kwargs)

    def add_post_fx(
        self,
        name: str | None = None,
        *,
        exposure: float = 1.0,
        bloom_intensity: float = 0.0,
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add(
            "viewport_post_fx",
            name,
            extra={"exposure": float(exposure), "bloom_intensity": float(bloom_intensity)},
            **kwargs,
        )

    def add_camera(
        self,
        name: str | None = None,
        *,
        target: Sequence[float] | np.ndarray = (0.0, 0.0, 0.0),
        fov: float = 50.0,
        near: float = 0.1,
        far: float = 1000.0,
        active: bool = False,
        **kwargs: Any,
    ) -> ObjectHandle:
        return self._add(
            "scene_camera",
            name,
            extra={
                "target": _to_vec3(target),
                "fov": float(fov),
                "near": float(near),
                "far": float(far),
                "active": bool(active),
            },
            **kwargs,
        )

    def remove(self, object_or_id: str | ObjectHandle | GuiHandle) -> None:
        obj_id = object_or_id.id if hasattr(object_or_id, "id") else str(object_or_id)
        self._client._require_op("object.delete", {"object": obj_id})

    def set_visible(self, object_or_id: str | ObjectHandle | GuiHandle, visible: bool) -> None:
        obj_id = object_or_id.id if hasattr(object_or_id, "id") else str(object_or_id)
        self._client._require_op("scene.set_visible", {"object": obj_id, "visible": bool(visible)})

    def set_transform(
        self,
        object_or_id: str | ObjectHandle,
        position: Sequence[float] | np.ndarray = (0.0, 0.0, 0.0),
        rotation: Sequence[float] | np.ndarray = (0.0, 0.0, 0.0),
        scale: Sequence[float] | np.ndarray = (1.0, 1.0, 1.0),
    ) -> None:
        obj_id = object_or_id.id if hasattr(object_or_id, "id") else str(object_or_id)
        self.set_property(obj_id, "transform", _to_transform(position, rotation, scale))

    def set_property(self, object_or_id: str | ObjectHandle | GuiHandle, prop: str, value: Any) -> None:
        obj_id = object_or_id.id if hasattr(object_or_id, "id") else str(object_or_id)
        if isinstance(value, (np.ndarray, bytes, bytearray, memoryview)):
            value = _encode_blob(value)
        self._client._require_op("scene.set_property", {"object": obj_id, "property": prop, "value": value})

    def stream(self, object_or_id: str | ObjectHandle | GuiHandle, prop: str, value: Any) -> None:
        obj_id = object_or_id.id if hasattr(object_or_id, "id") else str(object_or_id)
        if prop == "color" and not (isinstance(value, dict) and "$type" in value):
            value = _to_color(value)
        elif isinstance(value, (np.ndarray, bytes, bytearray, memoryview)):
            value = _encode_blob(value)
        self._client._backend.set_stream_override(obj_id, prop, value)

    def clear_stream(self, object_or_id: str | ObjectHandle | GuiHandle, prop: str | None = None) -> None:
        obj_id = object_or_id.id if hasattr(object_or_id, "id") else str(object_or_id)
        if prop is None:
            self._client._backend.clear_stream_overrides(obj_id)
        else:
            self._client._backend.clear_stream_override(obj_id, prop)


class GuiApi:
    def __init__(self, client: SessionClient) -> None:
        self._client = client

    def _add(
        self,
        type_id: str,
        label: str,
        *,
        object_id: str | None = None,
        parent: str | GuiHandle | None = None,
        hint: str = "",
        order: float = 0.0,
        visible: bool = True,
        disabled: bool = False,
        extra: dict[str, Any] | None = None,
    ) -> GuiHandle:
        resolved_id = object_id or self._client._next_id(type_id)
        params: dict[str, Any] = {
            "type": type_id,
            "id": resolved_id,
            "label": str(label),
            "hint": str(hint),
            "order": float(order),
            "visible": bool(visible),
            "disabled": bool(disabled),
        }
        if parent is not None:
            params["parent"] = parent.id if hasattr(parent, "id") else str(parent)
        if extra:
            params.update(extra)
        self._client._require_op("scene.add_object", params)
        return GuiHandle(self._client, resolved_id)

    def add_folder(self, label: str = "Folder", expand_by_default: bool = True, **kwargs: Any) -> GuiHandle:
        return self._add("gui_folder", label, extra={"expand_by_default": bool(expand_by_default)}, **kwargs)

    def add_button(self, label: str = "Button", **kwargs: Any) -> GuiHandle:
        return self._add("gui_button", label, **kwargs)

    def add_checkbox(self, label: str = "Checkbox", initial_value: bool = False, **kwargs: Any) -> GuiHandle:
        return self._add("gui_checkbox", label, extra={"value": bool(initial_value)}, **kwargs)

    def add_number(
        self,
        label: str = "Number",
        initial_value: float = 0.0,
        min: float | None = None,
        max: float | None = None,
        step: float = 0.1,
        **kwargs: Any,
    ) -> GuiHandle:
        extra: dict[str, Any] = {"value": float(initial_value), "step": float(step)}
        if min is not None:
            extra["min"] = float(min)
        if max is not None:
            extra["max"] = float(max)
        return self._add("gui_number", label, extra=extra, **kwargs)

    def add_slider(
        self,
        label: str = "Slider",
        min: float = 0.0,
        max: float = 1.0,
        step: float = 0.01,
        initial_value: float = 0.5,
        **kwargs: Any,
    ) -> GuiHandle:
        return self._add(
            "gui_slider",
            label,
            extra={
                "value": float(initial_value),
                "min": float(min),
                "max": float(max),
                "step": float(step),
            },
            **kwargs,
        )

    def add_vector3(
        self,
        label: str = "Vector3",
        initial_value: Sequence[float] = (0.0, 0.0, 0.0),
        step: float = 0.1,
        **kwargs: Any,
    ) -> GuiHandle:
        return self._add(
            "gui_vector3",
            label,
            extra={"value": _to_vec3(initial_value), "step": float(step)},
            **kwargs,
        )

    def add_text(self, label: str = "Text", initial_value: str = "", **kwargs: Any) -> GuiHandle:
        return self._add("gui_text", label, extra={"value": str(initial_value)}, **kwargs)

    def add_dropdown(
        self,
        label: str = "Dropdown",
        options: Sequence[str] = (),
        initial_value: str = "",
        **kwargs: Any,
    ) -> GuiHandle:
        choice = initial_value or (options[0] if options else "")
        return self._add(
            "gui_dropdown",
            label,
            extra={"value": str(choice), "options": "\n".join(str(o) for o in options)},
            **kwargs,
        )

    def add_color(
        self,
        label: str = "Color",
        initial_value: str | Sequence[float] = (0.78, 0.78, 0.78, 1.0),
        **kwargs: Any,
    ) -> GuiHandle:
        return self._add("gui_color", label, extra={"value": _to_color(initial_value)}, **kwargs)

    def add_markdown(self, content: str = "", label: str = "Markdown", **kwargs: Any) -> GuiHandle:
        return self._add("gui_markdown", label, extra={"content": str(content)}, **kwargs)

    def add_plot(
        self,
        label: str = "Plot",
        x: Any = None,
        y: Any = None,
        *,
        series_labels: str | Sequence[str] = "",
        x_label: str = "",
        y_label: str = "",
        height: float = 180.0,
        **kwargs: Any,
    ) -> GuiHandle:
        labels_str = (
            series_labels if isinstance(series_labels, str) else ", ".join(str(s) for s in series_labels)
        )
        return self._add(
            "gui_plot",
            label,
            extra={
                "x": _encode_blob(np.asarray(x, dtype=np.float32)),
                "y": _encode_blob(np.asarray(y, dtype=np.float32)),
                "series_labels": labels_str,
                "x_label": str(x_label),
                "y_label": str(y_label),
                "height": float(height),
            },
            **kwargs,
        )

    def add_image(
        self,
        label: str = "Image",
        data: Any = b"",
        *,
        format: str = "png",
        caption: str = "",
        max_height: float = 240.0,
        **kwargs: Any,
    ) -> GuiHandle:
        mime = f"image/{format}" if isinstance(data, (bytes, bytearray, memoryview)) else ""
        return self._add(
            "gui_image",
            label,
            extra={
                "data": _encode_blob(data, mime=mime),
                "format": str(format),
                "caption": str(caption),
                "max_height": float(max_height),
            },
            **kwargs,
        )


class SessionClient:
    """Unified thin Python API backed by either EmbeddedBackend (nanobind) or RemoteBackend (WS/HTTP)."""

    def __init__(self, backend: EmbeddedBackend | RemoteBackend) -> None:
        self._backend = backend
        self._id_counter = 0
        self.scene = SceneApi(self)
        self.gui = GuiApi(self)

    def _next_id(self, prefix: str) -> str:
        while True:
            self._id_counter += 1
            candidate = f"{prefix}-{self._id_counter}"
            if not self._backend.contains(candidate):
                return candidate

    def _require_op(self, operator_id: str, params: dict[str, Any]) -> dict[str, Any]:
        result = self._backend.run_operator(operator_id, params)
        if not result.get("done", False):
            msg = result.get("reason") or result.get("error") or f"Operator {operator_id} refused"
            raise RuntimeError(msg)
        return result

    def contains(self, object_id: str) -> bool:
        return self._backend.contains(object_id)

    def type_of(self, object_id: str) -> str:
        return self._backend.type_of(object_id)

    def roots(self) -> list[str]:
        return self._backend.roots()

    def objects(self) -> dict[str, dict[str, Any]]:
        return self._backend.objects()

    def effective_property(self, object_id: str, property_name: str) -> Any:
        return self._backend.effective_property(object_id, property_name)

    def get_property_blob(self, object_id: str, property_name: str) -> bytes | None:
        return self._backend.get_property_blob(object_id, property_name)

    def schema(self) -> dict[str, Any]:
        return json.loads(self._backend.schema_json())

    def undo(self) -> bool:
        return self._backend.undo()

    def redo(self) -> bool:
        return self._backend.redo()

    def close(self) -> None:
        self._backend.close()

    def __enter__(self) -> SessionClient:
        return self

    def __exit__(self, *_exc: object) -> None:
        self.close()


class Server(SessionClient):
    """In-process headless C++ Session with optional live WebBridge server."""

    def __init__(
        self,
        host: str = "127.0.0.1",
        port: int = 0,
        static_dir: str = "",
        auth_token: str = "",
        serve: bool = False,
    ) -> None:
        self._embedded = EmbeddedBackend(
            host=host,
            port=port,
            static_dir=static_dir,
            auth_token=auth_token,
            serve=serve,
        )
        super().__init__(self._embedded)

    def start_web(
        self,
        host: str = "127.0.0.1",
        port: int = 0,
        static_dir: str = "",
        auth_token: str = "",
    ) -> str:
        return self._embedded.start_web(host=host, port=port, static_dir=static_dir, auth_token=auth_token)

    def stop_web(self) -> None:
        self._embedded.stop_web()

    @property
    def web_url(self) -> str:
        return self._embedded.web_url()

    @property
    def web_port(self) -> int:
        return self._embedded.web_port()

    @property
    def modified(self) -> bool:
        return self._embedded.modified()

    @property
    def can_undo(self) -> bool:
        return self._embedded.can_undo()

    @property
    def document_revision(self) -> int:
        return self._embedded.document_revision()

    def save_project(self, path: str) -> None:
        self._embedded.save_project(path)

    def open_project(self, path: str) -> None:
        self._embedded.open_project(path)

    def new_project(self) -> None:
        self._embedded.new_project()

    def tick(self) -> bool:
        return self._embedded.tick()


def connect(url: str, token: str = "", timeout: float = 5.0) -> SessionClient:
    """Connect remotely to a running rmlui_visual WebBridge over HTTP/WebSocket."""
    return SessionClient(RemoteBackend(url=url, token=token, timeout=timeout))
