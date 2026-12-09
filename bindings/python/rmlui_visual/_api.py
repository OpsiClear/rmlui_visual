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
from ._generated_api import GeneratedGuiApiMixin, GeneratedSceneApiMixin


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


class SceneApi(GeneratedSceneApiMixin):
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
        wireframe: bool | None = None,
        flat_shading: bool | None = None,
        opacity: float | None = None,
        cast_shadow: bool | None = None,
        receive_shadow: bool | None = None,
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
        for key, value in (
            ("wireframe", wireframe),
            ("flat_shading", flat_shading),
            ("opacity", opacity),
            ("cast_shadow", cast_shadow),
            ("receive_shadow", receive_shadow),
        ):
            if value is not None:
                params[key] = value
        if extra:
            params.update(extra)
        self._client._require_op("scene.add_object", params)
        return ObjectHandle(self._client, resolved_id)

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


class GuiApi(GeneratedGuiApiMixin):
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

    def run_operator(self, operator_id: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        return self._backend.run_operator(operator_id, params or {})

    def contains(self, object_id: str) -> bool:
        return self._backend.contains(object_id)

    def type_of(self, object_id: str) -> str:
        return self._backend.type_of(object_id)

    def roots(self) -> list[str]:
        return self._backend.roots()

    def objects(self) -> dict[str, dict[str, Any]]:
        return self._backend.objects()

    def view_state(self) -> dict[str, Any]:
        """Return the current Layer 1 view state received by the remote client."""
        if isinstance(self._backend, RemoteBackend):
            return self._backend.view_state()
        return {"tables": {}, "jobs": {}, "dialog": None, "viewport2d": {}, "viewport2dInvalidations": {}}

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
