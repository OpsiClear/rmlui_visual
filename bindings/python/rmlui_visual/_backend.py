from __future__ import annotations

import base64
from copy import deepcopy
from dataclasses import dataclass
import hashlib
import json
import os
import socket
import ssl
import struct
import threading
import time
from typing import Any, Sequence
import urllib.parse
import urllib.request

import msgpack
import numpy as np

from ._generated_contracts import (
    MSG_DIALOG_STATE,
    MSG_DOCUMENT_PATCH,
    MSG_DOCUMENT_SNAPSHOT,
    MSG_EVALUATED_VALUES,
    MSG_JOBS_SNAPSHOT,
    MSG_STREAM_FRAME,
    MSG_TABLE_SNAPSHOT,
    MSG_VIEWPORT2D_INVALIDATE,
    MSG_VIEWPORT2D_STATE,
    MSG_WORKBENCH_OPERATOR_INVOKE,
    MSG_WORKBENCH_OPERATOR_RESULT,
    MSG_WORKBENCH_STREAM_OVERRIDE,
    MSG_WORKBENCH_UNDO_REDO,
)


_DTYPE_NAMES: dict[np.dtype[Any], str] = {
    np.dtype(np.float32): "float32",
    np.dtype(np.float64): "float64",
    np.dtype(np.int8): "int8",
    np.dtype(np.uint8): "uint8",
    np.dtype(np.int16): "int16",
    np.dtype(np.uint16): "uint16",
    np.dtype(np.int32): "int32",
    np.dtype(np.uint32): "uint32",
    np.dtype(np.int64): "int64",
    np.dtype(np.uint64): "uint64",
}

_NAME_TO_NP: dict[str, np.dtype[Any]] = {v: k for k, v in _DTYPE_NAMES.items()}
_NAME_TO_NP["bytes"] = np.dtype(np.uint8)


@dataclass(frozen=True)
class BlobData:
    data: bytes
    dtype: str
    shape: list[int]
    mime: str = ""

    @property
    def byte_size(self) -> int:
        return len(self.data)


def to_blob_data(value: Any, mime: str = "") -> BlobData:
    if isinstance(value, BlobData):
        return value if not mime else BlobData(value.data, value.dtype, list(value.shape), mime)
    if isinstance(value, np.ndarray):
        arr = np.ascontiguousarray(value)
        dtype_name = _DTYPE_NAMES.get(arr.dtype)
        if dtype_name is None:
            raise TypeError(f"Unsupported numpy dtype for Blob: {arr.dtype}")
        return BlobData(arr.tobytes(order="C"), dtype_name, [int(d) for d in arr.shape], mime)
    if isinstance(value, (bytes, bytearray, memoryview)):
        raw = bytes(value)
        return BlobData(raw, "bytes", [len(raw)], mime)
    raise TypeError(f"Expected ndarray or bytes-like object for Blob, got {type(value).__name__}")


def blob_bytes_to_numpy(raw: bytes, dtype: str, shape: Sequence[int]) -> np.ndarray | bytes:
    if dtype == "bytes":
        return raw
    np_dtype = _NAME_TO_NP.get(dtype)
    if np_dtype is None:
        raise ValueError(f"Unsupported blob dtype: {dtype}")
    arr = np.frombuffer(raw, dtype=np_dtype)
    if shape:
        arr = arr.reshape(tuple(int(d) for d in shape))
    return arr.copy()


def _blob_dict_inline(blob: BlobData) -> dict[str, Any]:
    out: dict[str, Any] = {
        "$type": "blob",
        "dtype": blob.dtype,
        "shape": list(blob.shape),
        "data": blob.data,
    }
    if blob.mime:
        out["mime"] = blob.mime
    return out


class EmbeddedBackend:
    """In-process headless C++ Session backend via nanobind."""

    def __init__(
        self,
        host: str = "127.0.0.1",
        port: int = 0,
        static_dir: str = "",
        auth_token: str = "",
        serve: bool = False,
    ) -> None:
        from . import _native  # noqa: PLC0415

        self._session = _native.NativeSession()
        self._tick_thread: threading.Thread | None = None
        self._stop_event = threading.Event()
        if serve:
            self.start_web(host=host, port=port, static_dir=static_dir, auth_token=auth_token)

    def start_web(
        self,
        host: str = "127.0.0.1",
        port: int = 0,
        static_dir: str = "",
        auth_token: str = "",
    ) -> str:
        self._session.start_web(host=host, port=port, static_dir=static_dir, auth_token=auth_token)
        if self._tick_thread is None or not self._tick_thread.is_alive():
            self._stop_event.clear()

            def _pump() -> None:
                while not self._stop_event.wait(0.005):
                    try:
                        self._session.tick()
                    except Exception:
                        break

            self._tick_thread = threading.Thread(target=_pump, name="rmlui-session-tick", daemon=True)
            self._tick_thread.start()
        return self.web_url()

    def stop_web(self) -> None:
        self._stop_event.set()
        if self._tick_thread is not None:
            self._tick_thread.join(timeout=1.0)
            self._tick_thread = None
        self._session.stop_web()

    def close(self) -> None:
        self.stop_web()

    def _encode_value(self, value: Any) -> Any:
        if isinstance(value, BlobData):
            return _blob_dict_inline(value)
        return value

    def run_operator(self, operator_id: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        encoded = {k: self._encode_value(v) for k, v in (params or {}).items()}
        result = dict(self._session.run_operator(operator_id, encoded))
        if self._session.web_running():
            self._session.tick()
        return result

    def set_stream_override(self, object_id: str, property_name: str, value: Any) -> None:
        self._session.set_stream_override(object_id, property_name, self._encode_value(value))
        if self._session.web_running():
            self._session.tick()

    def clear_stream_override(self, object_id: str, property_name: str) -> bool:
        cleared = bool(self._session.clear_stream_override(object_id, property_name))
        if self._session.web_running():
            self._session.tick()
        return cleared

    def clear_stream_overrides(self, object_id: str) -> None:
        self._session.clear_stream_overrides(object_id)
        if self._session.web_running():
            self._session.tick()

    def clear_all_stream_overrides(self) -> None:
        self._session.clear_all_stream_overrides()
        if self._session.web_running():
            self._session.tick()

    def effective_property(self, object_id: str, property_name: str) -> Any:
        return self._session.effective_property(object_id, property_name)

    def get_property(self, object_id: str, property_name: str) -> Any:
        return self._session.get_property(object_id, property_name)

    def get_property_blob(self, object_id: str, property_name: str) -> bytes | None:
        return self._session.get_property_blob(object_id, property_name)

    def contains(self, object_id: str) -> bool:
        return bool(self._session.contains(object_id))

    def type_of(self, object_id: str) -> str:
        return str(self._session.type_of(object_id))

    def roots(self) -> list[str]:
        return list(self._session.roots())

    def objects(self) -> dict[str, dict[str, Any]]:
        return dict(self._session.objects())

    def schema_json(self) -> str:
        return str(self._session.scene_schema_json())

    def undo(self) -> bool:
        ok = bool(self._session.undo())
        if self._session.web_running():
            self._session.tick()
        return ok

    def redo(self) -> bool:
        ok = bool(self._session.redo())
        if self._session.web_running():
            self._session.tick()
        return ok

    def can_undo(self) -> bool:
        return bool(self._session.can_undo())

    def can_redo(self) -> bool:
        return bool(self._session.can_redo())

    def modified(self) -> bool:
        return bool(self._session.modified())

    def document_revision(self) -> int:
        return int(self._session.document_revision())

    def stream_revision(self) -> int:
        return int(self._session.stream_revision())

    def save_project(self, path: str) -> None:
        self._session.save_project(path)

    def open_project(self, path: str) -> None:
        self._session.open_project(path)
        if self._session.web_running():
            self._session.tick()

    def new_project(self) -> None:
        self._session.new_project()
        if self._session.web_running():
            self._session.tick()

    def tick(self) -> bool:
        return bool(self._session.tick())

    def web_port(self) -> int:
        return int(self._session.web_port())

    def web_url(self) -> str:
        return str(self._session.web_url())


class _WsClient:
    """Minimal stdlib RFC 6455 binary WebSocket client."""

    def __init__(self, ws_url: str, timeout: float = 5.0) -> None:
        parsed = urllib.parse.urlparse(ws_url)
        host = parsed.hostname or "127.0.0.1"
        port = parsed.port or (443 if parsed.scheme == "wss" else 80)
        path = parsed.path or "/"
        if parsed.query:
            path = f"{path}?{parsed.query}"

        raw_sock = socket.create_connection((host, port), timeout=timeout)
        if parsed.scheme == "wss":
            ctx = ssl.create_default_context()
            self._sock: socket.socket = ctx.wrap_socket(raw_sock, server_hostname=host)
        else:
            self._sock = raw_sock
        self._sock.settimeout(timeout)

        key = base64.b64encode(os.urandom(16)).decode("ascii")
        host_header = f"{host}:{port}"
        request = (
            f"GET {path} HTTP/1.1\r\n"
            f"Host: {host_header}\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            f"Sec-WebSocket-Key: {key}\r\n"
            "Sec-WebSocket-Version: 13\r\n\r\n"
        ).encode("ascii")
        self._sock.sendall(request)

        buf = bytearray()
        while b"\r\n\r\n" not in buf:
            chunk = self._sock.recv(4096)
            if not chunk:
                raise ConnectionError("EOF during WebSocket handshake")
            buf.extend(chunk)
        header_end = buf.index(b"\r\n\r\n")
        head_text = buf[:header_end].decode("latin1")
        status_line = head_text.splitlines()[0] if head_text else ""
        if "101" not in status_line:
            self._sock.close()
            raise ConnectionError(f"WebSocket handshake failed: {status_line}")

        self._rx_buf = bytearray(buf[header_end + 4 :])
        self._send_lock = threading.Lock()
        self._closed = False

    def _read_exact(self, n: int) -> bytes:
        while len(self._rx_buf) < n:
            chunk = self._sock.recv(max(4096, n - len(self._rx_buf)))
            if not chunk:
                raise EOFError("WebSocket closed")
            self._rx_buf.extend(chunk)
        out = bytes(self._rx_buf[:n])
        del self._rx_buf[:n]
        return out

    def send_frame(self, opcode: int, payload: bytes) -> None:
        mask_key = os.urandom(4)
        length = len(payload)
        header = bytearray([0x80 | opcode])
        if length <= 125:
            header.append(0x80 | length)
        elif length <= 65535:
            header.append(0x80 | 126)
            header.extend(struct.pack("!H", length))
        else:
            header.append(0x80 | 127)
            header.extend(struct.pack("!Q", length))
        header.extend(mask_key)
        masked = bytes(b ^ mask_key[i & 3] for i, b in enumerate(payload))
        with self._send_lock:
            if not self._closed:
                self._sock.sendall(bytes(header) + masked)

    def _recv_single_frame(self) -> tuple[bool, int, bytes]:
        b0, b1 = self._read_exact(2)
        fin = bool(b0 & 0x80)
        opcode = b0 & 0x0F
        masked = bool(b1 & 0x80)
        length = b1 & 0x7F
        if length == 126:
            (length,) = struct.unpack("!H", self._read_exact(2))
        elif length == 127:
            (length,) = struct.unpack("!Q", self._read_exact(8))
        mask = self._read_exact(4) if masked else b""
        payload = self._read_exact(length) if length else b""
        if masked:
            payload = bytes(b ^ mask[i & 3] for i, b in enumerate(payload))
        return fin, opcode, payload

    def recv_frame(self) -> tuple[int, bytes]:
        while True:
            fin, opcode, payload = self._recv_single_frame()
            if fin or opcode >= 0x8:
                return opcode, payload
            fragments = [payload]
            while True:
                cont_fin, cont_opcode, cont_payload = self._recv_single_frame()
                if cont_opcode == 0x8:
                    return 0x8, cont_payload
                if cont_opcode == 0x9:
                    try:
                        self.send_frame(0xA, cont_payload)
                    except OSError:
                        return 0x8, b""
                    continue
                if cont_opcode == 0xA:
                    continue
                if cont_opcode != 0x0:
                    raise EOFError(f"Unexpected continuation frame opcode {cont_opcode:#x}")
                fragments.append(cont_payload)
                if cont_fin:
                    return opcode, b"".join(fragments)

    def close(self) -> None:
        if self._closed:
            return
        try:
            self.send_frame(0x8, struct.pack("!H", 1000))
        except OSError:
            pass
        self._closed = True
        try:
            self._sock.close()
        except OSError:
            pass


def _wire_values_equal(a: Any, b: Any) -> bool:
    if (type(a) is bool) != (type(b) is bool):
        return False
    if isinstance(a, dict) and isinstance(b, dict):
        if a.keys() != b.keys():
            return False
        return all(_wire_values_equal(a[k], b[k]) for k in a)
    if isinstance(a, (list, tuple)) and isinstance(b, (list, tuple)):
        return len(a) == len(b) and all(_wire_values_equal(x, y) for x, y in zip(a, b))
    return a == b


class RemoteBackend:
    """Remote HTTP + WebSocket/MessagePack client connecting to a live WebBridge."""

    def __init__(self, url: str, token: str = "", timeout: float = 5.0) -> None:
        parsed = urllib.parse.urlparse(url)
        if not parsed.scheme:
            parsed = urllib.parse.urlparse(f"http://{url}")
        http_scheme = {"ws": "http", "wss": "https"}.get(parsed.scheme, parsed.scheme)
        ws_scheme = {"http": "ws", "https": "wss"}.get(parsed.scheme, parsed.scheme)
        query_token = urllib.parse.parse_qs(parsed.query).get("token", [""])[0]
        self._token = token or query_token
        self._http_base = f"{http_scheme}://{parsed.netloc}"
        ws_query = f"?token={urllib.parse.quote(self._token)}" if self._token else ""
        self._ws_url = f"{ws_scheme}://{parsed.netloc}/{ws_query}"
        self._timeout = timeout

        self._cv = threading.Condition()
        self._connected = False
        self._stopped = False
        self._has_snapshot = False
        self._doc_revision = 0
        self._roots: list[str] = []
        self._objects: dict[str, dict[str, Any]] = {}
        self._evaluated: dict[str, dict[str, Any]] = {}
        self._stream_seq = 0
        self._reset_view_state()
        self._stream: dict[str, dict[str, Any]] = {}
        self._uploaded_hashes: set[str] = set()
        self._next_req_id = 0
        self._pending_results: dict[str, dict[str, Any]] = {}

        self._ws = _WsClient(self._ws_url, timeout=timeout)
        self._reader = threading.Thread(target=self._read_loop, name="rmlui-ws-reader", daemon=True)
        self._reader.start()

        with self._cv:
            deadline = time.monotonic() + timeout
            while not self._has_snapshot and not self._stopped:
                remaining = deadline - time.monotonic()
                if remaining <= 0 or not self._cv.wait(remaining):
                    break
            if not self._has_snapshot:
                self.close()
                raise TimeoutError("Timed out waiting for initial DocumentSnapshotMessage")

    def _headers(self, extra: dict[str, str] | None = None) -> dict[str, str]:
        headers = dict(extra or {})
        if self._token:
            headers["Authorization"] = f"Bearer {self._token}"
        return headers

    def _http_get(self, path: str) -> bytes:
        req = urllib.request.Request(f"{self._http_base}{path}", headers=self._headers(), method="GET")
        with urllib.request.urlopen(req, timeout=self._timeout) as resp:
            return resp.read()

    def _http_post(self, path: str, body: bytes) -> bytes:
        req = urllib.request.Request(
            f"{self._http_base}{path}",
            data=body,
            headers=self._headers({"Content-Type": "application/octet-stream"}),
            method="POST",
        )
        with urllib.request.urlopen(req, timeout=self._timeout) as resp:
            return resp.read()

    def _read_loop(self) -> None:
        try:
            while not self._stopped:
                try:
                    opcode, payload = self._ws.recv_frame()
                except (EOFError, OSError):
                    break
                if opcode == 0x8:
                    break
                if opcode == 0x9:
                    try:
                        self._ws.send_frame(0xA, payload)
                    except OSError:
                        break
                    continue
                if opcode != 0x2:
                    continue
                try:
                    batch = msgpack.unpackb(payload, raw=False)
                except (ValueError, msgpack.UnpackException):
                    continue
                if not isinstance(batch, dict):
                    continue
                messages = batch.get("messages", [])
                if not isinstance(messages, list):
                    continue
                with self._cv:
                    if batch.get("replayBroadcast") is True:
                        self._reset_view_state()
                    for msg in messages:
                        if isinstance(msg, dict):
                            self._apply_message(msg)
                    self._cv.notify_all()
        finally:
            with self._cv:
                self._stopped = True
                self._reset_view_state()
                self._cv.notify_all()

    def _reset_view_state(self) -> None:
        self._tables: dict[str, dict[str, Any]] = {}
        self._jobs: dict[str, dict[str, Any]] = {}
        self._dialog: dict[str, Any] | None = None
        self._viewport2d: dict[str, dict[str, Any]] = {}
        self._viewport2d_invalidations: dict[str, dict[str, dict[str, Any]]] = {}

    def _apply_message(self, msg: dict[str, Any]) -> None:
        mtype = msg.get("type")
        if mtype == MSG_DOCUMENT_SNAPSHOT:
            self._doc_revision = int(msg.get("revision", 0))
            self._roots = list(msg.get("roots", []))
            self._objects = {k: dict(v) for k, v in msg.get("objects", {}).items()}
            self._evaluated.clear()
            self._stream_seq = 0
            self._stream.clear()
            self._has_snapshot = True
        elif mtype == MSG_DOCUMENT_PATCH:
            self._doc_revision = int(msg.get("revision", self._doc_revision))
            self._roots = list(msg.get("roots", self._roots))
            if msg.get("replaced"):
                self._objects = {k: dict(v) for k, v in msg.get("objects", {}).items()}
                self._evaluated.clear()
                self._stream_seq = 0
                self._stream.clear()
                return
            for ch in msg.get("changes", []):
                cid = ch.get("id")
                if ch.get("removed"):
                    if cid in self._objects:
                        del self._objects[cid]
                    self._evaluated.pop(cid, None)
                    self._stream.pop(cid, None)
            for oid, obj in msg.get("objects", {}).items():
                self._objects[oid] = dict(obj)
            for oid, patch in msg.get("propertyPatches", {}).items():
                existing = self._objects.get(oid)
                if existing is None:
                    continue
                props = dict(existing.get("properties", {}))
                for pname, pval in patch.items():
                    if pval is None:
                        props.pop(pname, None)
                    else:
                        props[pname] = pval
                existing["properties"] = props
        elif mtype == MSG_EVALUATED_VALUES:
            self._evaluated = dict(msg.get("values", {}))
        elif mtype == MSG_STREAM_FRAME:
            self._stream_seq = int(msg.get("sequence", self._stream_seq))
            self._stream = dict(msg.get("overrides", {}))
        elif mtype == MSG_WORKBENCH_OPERATOR_RESULT:
            req_id = msg.get("requestId")
            if req_id:
                self._pending_results[str(req_id)] = dict(msg)
        elif mtype in (MSG_TABLE_SNAPSHOT, MSG_JOBS_SNAPSHOT, MSG_VIEWPORT2D_STATE, MSG_VIEWPORT2D_INVALIDATE):
            view_id = msg.get("viewId")
            revision = msg.get("revision")
            if not isinstance(view_id, str) or type(revision) is not int or revision < 0:
                return
            state = {key: value for key, value in msg.items() if key != "type"}
            if mtype == MSG_TABLE_SNAPSHOT:
                if state.pop("removed", False) is True:
                    self._tables.pop(view_id, None)
                elif isinstance(state.get("rows"), list):
                    self._tables[view_id] = state
            elif mtype == MSG_JOBS_SNAPSHOT and isinstance(state.get("entries"), list):
                self._jobs[view_id] = state
            elif mtype == MSG_VIEWPORT2D_STATE and isinstance(state.get("layers"), list):
                previous = self._viewport2d.get(view_id, {}).get("layers", [])
                floors = {
                    layer["id"]: layer["revision"]
                    for layer in previous
                    if isinstance(layer, dict) and isinstance(layer.get("id"), str)
                    and type(layer.get("revision")) is int
                }
                layers = []
                for layer in state["layers"]:
                    if not isinstance(layer, dict) or not isinstance(layer.get("id"), str):
                        continue
                    incoming = layer.get("revision", 0)
                    if type(incoming) is not int or incoming < 0:
                        continue
                    layers.append(dict(layer, revision=max(incoming, floors.get(layer["id"], 0))))
                state["layers"] = layers
                self._viewport2d[view_id] = state
                pending = self._viewport2d_invalidations.get(view_id, {})
                retained = {
                    layer["id"]: pending[layer["id"]] for layer in layers if layer["id"] in pending
                }
                if retained:
                    self._viewport2d_invalidations[view_id] = retained
                else:
                    self._viewport2d_invalidations.pop(view_id, None)
            elif mtype == MSG_VIEWPORT2D_INVALIDATE:
                layer_id = state.get("layerId")
                if not isinstance(layer_id, str):
                    return
                viewport = self._viewport2d.get(view_id)
                for layer in viewport["layers"] if viewport else []:
                    if layer["id"] == layer_id and revision >= layer["revision"]:
                        layer["revision"] = revision
                        self._viewport2d_invalidations.setdefault(view_id, {})[layer_id] = state
                        break
        elif mtype == MSG_DIALOG_STATE and isinstance(msg.get("open"), bool):
            self._dialog = {key: value for key, value in msg.items() if key != "type"} if msg["open"] else None

    def view_state(self) -> dict[str, Any]:
        with self._cv:
            return deepcopy({
                "tables": self._tables,
                "jobs": self._jobs,
                "dialog": self._dialog,
                "viewport2d": self._viewport2d,
                "viewport2dInvalidations": self._viewport2d_invalidations,
            })

    def _encode_wire_value(self, value: Any) -> Any:
        if isinstance(value, np.ndarray) or isinstance(value, (bytes, bytearray, memoryview)):
            value = to_blob_data(value)
        if isinstance(value, BlobData):
            digest = hashlib.sha256(value.data).hexdigest()
            if digest not in self._uploaded_hashes:
                resp = json.loads(self._http_post("/blobs", value.data).decode("utf-8"))
                digest = resp["hash"]
                self._uploaded_hashes.add(digest)
            out: dict[str, Any] = {
                "$type": "blob",
                "hash": digest,
                "dtype": value.dtype,
                "shape": list(value.shape),
                "byteSize": value.byte_size,
            }
            if value.mime:
                out["mime"] = value.mime
            return out
        return value

    def _send_msg(self, payload: dict[str, Any]) -> None:
        self._ws.send_frame(0x2, msgpack.packb(payload, use_bin_type=True))

    def _send_with_ack(self, payload: dict[str, Any]) -> dict[str, Any]:
        with self._cv:
            self._next_req_id += 1
            req_id = f"py-{self._next_req_id}"
            payload = dict(payload, requestId=req_id)
        self._send_msg(payload)
        with self._cv:
            deadline = time.monotonic() + self._timeout
            while req_id not in self._pending_results and not self._stopped:
                remaining = deadline - time.monotonic()
                if remaining <= 0 or not self._cv.wait(remaining):
                    break
            res = self._pending_results.pop(req_id, None)
            if res is None:
                return {
                    "done": False,
                    "reason": "Timed out waiting for operator confirmation",
                    "error": "",
                    "created": [],
                }
            return {
                "done": bool(res.get("done")),
                "reason": str(res.get("reason", "")),
                "error": str(res.get("error", "")),
                "created": list(res.get("created", [])),
            }

    def run_operator(self, operator_id: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        encoded = {k: self._encode_wire_value(v) for k, v in (params or {}).items()}
        return self._send_with_ack({
            "type": MSG_WORKBENCH_OPERATOR_INVOKE,
            "id": operator_id,
            "params": encoded,
        })

    def set_stream_override(self, object_id: str, property_name: str, value: Any) -> None:
        encoded = self._encode_wire_value(value)
        with self._cv:
            prev_seq = self._stream_seq
        self._send_msg({
            "type": MSG_WORKBENCH_STREAM_OVERRIDE,
            "object": object_id,
            "property": property_name,
            "value": encoded,
        })
        with self._cv:
            deadline = time.monotonic() + self._timeout
            while self._stream_seq == prev_seq and not self._stopped:
                remaining = deadline - time.monotonic()
                if remaining <= 0 or not self._cv.wait(remaining):
                    break

    def clear_stream_override(self, object_id: str, property_name: str) -> bool:
        with self._cv:
            prev_seq = self._stream_seq
            if property_name not in self._stream.get(object_id, {}):
                return False
        self._send_msg({
            "type": MSG_WORKBENCH_STREAM_OVERRIDE,
            "object": object_id,
            "property": property_name,
            "clear": True,
        })
        with self._cv:
            deadline = time.monotonic() + self._timeout
            while self._stream_seq == prev_seq and not self._stopped:
                remaining = deadline - time.monotonic()
                if remaining <= 0 or not self._cv.wait(remaining):
                    break
        return True

    def clear_stream_overrides(self, object_id: str) -> None:
        with self._cv:
            prev_seq = self._stream_seq
            if object_id not in self._stream:
                return
        self._send_msg({"type": MSG_WORKBENCH_STREAM_OVERRIDE, "object": object_id, "clear": True})
        with self._cv:
            deadline = time.monotonic() + self._timeout
            while self._stream_seq == prev_seq and not self._stopped:
                remaining = deadline - time.monotonic()
                if remaining <= 0 or not self._cv.wait(remaining):
                    break

    def clear_all_stream_overrides(self) -> None:
        with self._cv:
            prev_seq = self._stream_seq
            if not self._stream:
                return
        self._send_msg({"type": MSG_WORKBENCH_STREAM_OVERRIDE, "object": "", "clear": True})
        with self._cv:
            deadline = time.monotonic() + self._timeout
            while self._stream_seq == prev_seq and not self._stopped:
                remaining = deadline - time.monotonic()
                if remaining <= 0 or not self._cv.wait(remaining):
                    break

    def effective_property(self, object_id: str, property_name: str) -> Any:
        with self._cv:
            if object_id in self._stream and property_name in self._stream[object_id]:
                return self._stream[object_id][property_name]
            if object_id in self._evaluated and property_name in self._evaluated[object_id]:
                return self._evaluated[object_id][property_name]
            return self._objects.get(object_id, {}).get("properties", {}).get(property_name)

    def get_property(self, object_id: str, property_name: str) -> Any:
        with self._cv:
            return self._objects.get(object_id, {}).get("properties", {}).get(property_name)

    def get_property_blob(self, object_id: str, property_name: str) -> bytes | None:
        meta = self.effective_property(object_id, property_name)
        if isinstance(meta, dict) and meta.get("$type") == "blob" and isinstance(meta.get("hash"), str):
            return self._http_get(f"/blobs/{meta['hash']}")
        return None

    def contains(self, object_id: str) -> bool:
        with self._cv:
            return object_id in self._objects

    def type_of(self, object_id: str) -> str:
        with self._cv:
            return str(self._objects.get(object_id, {}).get("type", ""))

    def roots(self) -> list[str]:
        with self._cv:
            return list(self._roots)

    def objects(self) -> dict[str, dict[str, Any]]:
        with self._cv:
            return {k: dict(v) for k, v in self._objects.items()}

    def schema_json(self) -> str:
        return self._http_get("/schema.json").decode("utf-8")

    def undo(self) -> bool:
        return bool(self._send_with_ack({"type": MSG_WORKBENCH_UNDO_REDO, "operation": "undo"}).get("done"))

    def redo(self) -> bool:
        return bool(self._send_with_ack({"type": MSG_WORKBENCH_UNDO_REDO, "operation": "redo"}).get("done"))

    def web_url(self) -> str:
        return self._http_base + "/"

    def close(self) -> None:
        with self._cv:
            self._stopped = True
            self._reset_view_state()
            self._cv.notify_all()
        self._ws.close()
        if self._reader.is_alive():
            self._reader.join(timeout=1.0)
