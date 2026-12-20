from __future__ import annotations

import base64
from copy import deepcopy
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import socket
import ssl
import struct
import threading
import time
from typing import Any, Callable, Sequence
import urllib.parse
import urllib.request
import uuid
import weakref

import msgpack
import numpy as np

from ._agent import (
    AgentOptions,
    AgentSnapshot,
    AgentToolCallback,
    AgentToolInfo,
    AgentViewportCommand,
    _execute_agent_tool,
    _valid_agent_permissions,
)
from ._generated_contracts import (
    MSG_AGENT_SNAPSHOT,
    MSG_AGENT_TOOL,
    MSG_DIALOG_STATE,
    MSG_DOCUMENT_PATCH,
    MSG_DOCUMENT_SNAPSHOT,
    MSG_EVALUATED_VALUES,
    MSG_JOBS_SNAPSHOT,
    MSG_STREAM_FRAME,
    MSG_TABLE_SNAPSHOT,
    MSG_VIEWPORT2D_INVALIDATE,
    MSG_VIEWPORT2D_STATE,
    MSG_WORKBENCH_AGENT_COMMAND,
    MSG_WORKBENCH_AGENT_TOOL,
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
        *,
        agent: bool | AgentOptions = False,
        share_agent: bool = False,
        share_agent_tools: bool = False,
    ) -> None:
        from . import _native  # noqa: PLC0415

        if (share_agent or share_agent_tools) and not serve:
            raise ValueError("share_agent requires serve=True")
        self._native_session = _native.NativeSession()
        self._tick_thread: threading.Thread | None = None
        self._stop_event = threading.Event()
        self._agent_lock = threading.RLock()
        self._agent_cv = threading.Condition()
        self._agent_state: tuple[int, str] | None = None
        self._agent_enabled = False
        self._agent_tools: dict[object, AgentToolCallback] = {}
        self._agent_tool_thread: int | None = None
        if agent is True:
            agent = AgentOptions()
        if isinstance(agent, AgentOptions):
            self.enable_agent(agent)
        elif agent is not False:
            raise TypeError("agent must be a bool or AgentOptions")
        if serve:
            self.start_web(
                host=host, port=port, static_dir=static_dir, auth_token=auth_token,
                share_agent=share_agent, share_agent_tools=share_agent_tools,
            )

    @property
    def _session(self) -> Any:
        if self._native_session is None:
            raise RuntimeError("Session is closed")
        return self._native_session

    def _start_pump(self) -> None:
        if self._tick_thread is not None and self._tick_thread.is_alive():
            return
        self._stop_event.clear()
        stop = self._stop_event
        backend = weakref.ref(self)

        def _pump() -> None:
            while not stop.wait(0.005):
                owner = backend()
                if owner is None:
                    return
                owner.tick()
                del owner

        self._tick_thread = threading.Thread(target=_pump, name="rmlui-session-tick", daemon=True)
        self._tick_thread.start()

    def _stop_pump(self) -> None:
        self._stop_event.set()
        if self._tick_thread is not None:
            self._tick_thread.join()
            self._tick_thread = None

    def enable_agent(self, options: AgentOptions) -> None:
        runtime = os.fspath(options.runtime)
        if runtime and not Path(runtime).is_absolute():
            raise ValueError("Assistant runtime must be an absolute path to main.mjs")
        if not runtime and not os.environ.get("RMLUI_VISUAL_AGENT_RUNTIME"):
            bundled = Path(__file__).resolve().with_name("agent_runtime") / "main.mjs"
            if bundled.is_file():
                runtime = str(bundled)
        with self._agent_lock:
            if self._agent_enabled:
                raise RuntimeError("Assistant is already enabled")
            self._session.enable_agent(
                history=os.fspath(options.history), runtime=runtime,
                tool_policy=options.tool_policy, dangerous_access=options.dangerous_access,
                render_project=options.render_project,
                viewport=options.viewport, render_overlays=options.render_overlays,
            )
            self._agent_enabled = True
            self._publish_agent()
        self._start_pump()

    def agent_snapshot(
        self, after: int | AgentSnapshot | None = None, timeout: float = 0.0,
    ) -> AgentSnapshot | None:
        revision = after["revision"] if isinstance(after, dict) else after
        if self._agent_tool_thread == threading.get_ident():
            if timeout > 0:
                raise RuntimeError("Cannot wait for assistant updates inside a tool callback")
            # A callback can inspect its own in-progress dispatch before it is published.
            state = self._session.agent_snapshot(revision)
        elif revision is None:
            # A remote client may already have received this tick's broadcast.
            with self._agent_lock:
                state = self._agent_state
        else:
            with self._agent_cv:
                if not self._agent_cv.wait_for(
                    lambda: self._agent_state is None or self._agent_state[0] > revision, timeout,
                ):
                    return None
                state = self._agent_state
        return json.loads(state[1]) if state is not None else None

    def _publish_agent(self) -> None:
        # A zero-timeout reader must see committed revisions even while the next tick
        # holds the session lock in a user callback. Decode only for readers, outside both locks.
        state = None
        if self._agent_enabled:
            previous = self._agent_state
            state = self._session.agent_snapshot(previous[0] if previous is not None else None)
            if state is None:
                return
        with self._agent_cv:
            self._agent_state = state
            self._agent_cv.notify_all()

    def agent_command(self, command: dict[str, Any]) -> None:
        with self._agent_lock:
            try:
                self._session.agent_command(json.dumps(command, ensure_ascii=False, separators=(",", ":")))
            finally:
                # Rejecting a stale approval can itself consume a pending cancellation.
                self._publish_agent()
        if self._session.web_running():
            self.tick()

    def pending_viewport_command(self) -> AgentViewportCommand | None:
        with self._agent_lock:
            fields = self._session.pending_viewport_command() if self._agent_enabled else None
        return AgentViewportCommand(*fields) if fields is not None else None

    def viewport_command_result(self, call_id: str, payload: str, *, ok: bool) -> None:
        with self._agent_lock:
            self._session.viewport_command_result(call_id, ok, payload)
            self._publish_agent()
        if self._session.web_running():
            self.tick()

    def pending_project_render(self) -> str | None:
        with self._agent_lock:
            return self._session.pending_project_render() if self._agent_enabled else None

    def project_render_overlays(self) -> bool:
        with self._agent_lock:
            return self._agent_enabled and self._session.project_render_overlays()

    def project_render_result(self, call_id: str, payload: str, *, ok: bool) -> None:
        with self._agent_lock:
            self._session.project_render_result(call_id, ok, payload)
            self._publish_agent()
        if self._session.web_running():
            self.tick()

    def register_agent_tool(
        self, name: str, description: str, schema: str, execute: AgentToolCallback, approval: bool,
    ) -> Callable[[], None]:
        # Keep user callbacks in Python's GC graph, not in a C++ closure that could own its own Server.
        backend = weakref.ref(self)
        key = object()

        def invoke(arguments: str) -> tuple[bool, str]:
            owner = backend()
            if owner is None:
                return False, "Tool is no longer registered"
            owner._agent_tool_thread = threading.get_ident()
            try:
                return _execute_agent_tool(owner._agent_tools[key], arguments, approval)
            finally:
                owner._agent_tool_thread = None

        with self._agent_lock:
            self._session.register_agent_tool(name, description, schema, invoke, approval)
            self._agent_tools[key] = execute
            self._publish_agent()

        def unregister() -> None:
            owner = backend()
            if owner is None:
                return
            with owner._agent_lock:
                if key not in owner._agent_tools:
                    return
                owner._session.unregister_agent_tool(name)
                del owner._agent_tools[key]
                owner._publish_agent()

        return unregister

    def start_web(
        self,
        host: str = "127.0.0.1",
        port: int = 0,
        static_dir: str = "",
        auth_token: str = "",
        *,
        share_agent: bool = False,
        share_agent_tools: bool = False,
    ) -> str:
        if type(share_agent_tools) is not bool:
            raise TypeError("Expected a boolean for share_agent_tools")
        if share_agent_tools and not share_agent:
            raise ValueError("share_agent_tools requires share_agent=True")
        if share_agent and not self._agent_enabled:
            raise ValueError("Enable the assistant before sharing it")
        if share_agent and not auth_token:
            raise ValueError("Sharing the assistant requires auth_token")
        with self._agent_lock:
            self._session.start_web(
                host=host, port=port, static_dir=static_dir, auth_token=auth_token,
                share_agent=share_agent, share_agent_tools=share_agent_tools,
            )
            if self._agent_enabled:
                self._publish_agent()
        self._start_pump()
        return self.web_url()

    def stop_web(self) -> None:
        if not self._agent_enabled:
            self._stop_pump()
        with self._agent_lock:
            if self._agent_tool_thread is not None:
                raise RuntimeError("Cannot stop the web bridge inside a tool callback")
            self._session.stop_web()
            if self._agent_enabled:
                self._publish_agent()

    def close(self) -> None:
        with self._agent_lock:
            if self._agent_tool_thread is not None:
                raise RuntimeError("Cannot close the session inside a tool callback")
        self._stop_pump()
        with self._agent_lock:
            self._agent_enabled = False
            self._native_session = None
            self._agent_tools.clear()
            self._publish_agent()

    def _encode_value(self, value: Any) -> Any:
        if isinstance(value, BlobData):
            return _blob_dict_inline(value)
        return value

    def run_operator(self, operator_id: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        encoded = {k: self._encode_value(v) for k, v in (params or {}).items()}
        result = dict(self._session.run_operator(operator_id, encoded))
        if self._session.web_running():
            self.tick()
        return result

    def set_stream_override(self, object_id: str, property_name: str, value: Any) -> None:
        self._session.set_stream_override(object_id, property_name, self._encode_value(value))
        if self._session.web_running():
            self.tick()

    def clear_stream_override(self, object_id: str, property_name: str) -> bool:
        cleared = bool(self._session.clear_stream_override(object_id, property_name))
        if self._session.web_running():
            self.tick()
        return cleared

    def clear_stream_overrides(self, object_id: str) -> None:
        self._session.clear_stream_overrides(object_id)
        if self._session.web_running():
            self.tick()

    def clear_all_stream_overrides(self) -> None:
        self._session.clear_all_stream_overrides()
        if self._session.web_running():
            self.tick()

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
            self.tick()
        return ok

    def redo(self) -> bool:
        ok = bool(self._session.redo())
        if self._session.web_running():
            self.tick()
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
            self.tick()

    def new_project(self) -> None:
        self._session.new_project()
        if self._session.web_running():
            self.tick()

    def tick(self) -> bool:
        with self._agent_lock:
            if self._agent_tool_thread is not None:
                return False  # A callback's scene edits must not recursively poll WebBridge.
            active = bool(self._session.tick())
            if active and self._agent_enabled:
                self._publish_agent()
            return active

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
            try:
                chunk = self._sock.recv(max(4096, n - len(self._rx_buf)))
            except socket.timeout:
                # The handshake timeout isn't an idle deadline for a long-running provider.
                if self._closed:
                    raise
                continue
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
            self._sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self._sock.close()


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


@dataclass
class _RemoteTool:
    execute: AgentToolCallback
    approval: bool
    state: str = "register"
    error: str | None = None
    call_id: str | None = None
    registration_id: str | None = None


def _remote_registration(tools: list[AgentToolInfo], name: str) -> str | None:
    return next((tool["id"] for tool in tools if tool["name"] == name and tool["source"] == "remote"), None)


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
        self._agent_tools: dict[str, _RemoteTool] = {}

        self._ws = _WsClient(self._ws_url, timeout=timeout)
        self._reader = threading.Thread(target=self._read_loop, name="rmlui-ws-reader", daemon=True)
        self._reader.start()

        with self._cv:
            # Some hosts share an assistant and views without owning a Layer 1 document.
            ready = self._cv.wait_for(
                lambda: self._has_snapshot or self._agent is not None or self._stopped, timeout,
            ) and not self._stopped
        if not ready:
            self.close()
            raise TimeoutError("Timed out waiting for initial DocumentSnapshotMessage or AgentSnapshotMessage")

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
                    replay = batch.get("replayBroadcast") is True
                    if replay:
                        self._reset_view_state()
                    for msg in messages:
                        if isinstance(msg, dict) and not (replay and msg.get("type") == MSG_AGENT_TOOL):
                            self._apply_message(msg)
                    self._cv.notify_all()
        finally:
            self._disconnect()

    def _disconnect(self) -> None:
        with self._cv:
            self._stopped = True
            self._agent_tools.clear()
            self._reset_view_state()
            self._cv.notify_all()

    def _reset_view_state(self) -> None:
        self._agent: AgentSnapshot | None = None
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
        elif mtype == MSG_AGENT_SNAPSHOT:
            state = msg.get("state")
            if not isinstance(state, dict):
                return
            revision = state.get("revision")
            if type(revision) is not int or revision < 0:
                return
            if not isinstance(state.get("phase"), str) or not isinstance(state.get("status"), str):
                return
            if (self._agent is None or revision >= self._agent["revision"]) and _valid_agent_permissions(state):
                self._agent = state
        elif mtype == MSG_AGENT_TOOL:
            self._apply_agent_tool(msg)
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

    def agent_snapshot(
        self, after: int | AgentSnapshot | None = None, timeout: float = 0.0,
    ) -> AgentSnapshot | None:
        with self._cv:
            if self._agent is None:
                return None
            if after is not None:
                revision = after["revision"] if isinstance(after, dict) else after

                def changed() -> bool:
                    state = self._agent
                    if state is None or state["revision"] > revision:
                        return True
                    # A refused command can change only the status of this client.
                    return isinstance(after, dict) and state["revision"] == revision and (
                        state["phase"] != after["phase"] or state["status"] != after["status"]
                    )

                if not self._cv.wait_for(changed, timeout):
                    return None
            current = self._agent
        return deepcopy(current)

    def agent_command(self, command: dict[str, Any]) -> None:
        with self._cv:
            if self._stopped or self._agent is None or not self._token:
                raise RuntimeError("Assistant is not shared by this server")
        self._send_msg({"type": MSG_WORKBENCH_AGENT_COMMAND, "command": command})

    def register_agent_tool(
        self, name: str, description: str, schema: str, execute: AgentToolCallback, approval: bool,
    ) -> Callable[[], None]:
        key = uuid.uuid4().hex
        tool = _RemoteTool(execute, approval)
        with self._cv:
            if self._stopped or self._agent is None or not self._token:
                raise RuntimeError("Assistant is not shared by this server")
            self._agent_tools[key] = tool
        try:
            self._request_agent_tool(key, tool, name=name, description=description, schema=schema, approval=approval)
        except BaseException:
            with self._cv:
                self._agent_tools.pop(key, None)
                abandoned = not self._stopped and tool.error is None
            if abandoned:
                # The host may already own this registration even if its acknowledgement was lost.
                try:
                    self._send_msg({"type": MSG_WORKBENCH_AGENT_TOOL, "op": "unregister", "id": key})
                except OSError:
                    self._ws.close()
            raise
        return lambda: self._unregister_agent_tool(key)

    def _unregister_agent_tool(self, key: str) -> None:
        with self._cv:
            tool = self._agent_tools.get(key)
            if tool is None or tool.state != "registered":
                return
            tool.state = "unregister"
            tool.call_id = None
        try:
            self._request_agent_tool(key, tool)
        except OSError:
            # Only disconnect can guarantee host cleanup after a lost unregister or acknowledgement.
            self.close()
            raise
        finally:
            with self._cv:
                self._agent_tools.pop(key, None)

    def _request_agent_tool(self, key: str, tool: _RemoteTool, **fields: Any) -> None:
        op = tool.state
        with self._cv:
            before = self._agent.get("tools") if self._agent is not None else None
        prior = _remote_registration(before, fields["name"]) if before is not None and op == "register" else None

        def complete() -> bool:
            if self._stopped or tool.error is not None:
                return True
            if tool.state == op:
                return False
            # A direct acknowledgement can precede the catalog broadcast. Older hosts send only the former.
            if before is None:
                return True
            if self._agent is None or "tools" not in self._agent:
                return False
            tools = self._agent["tools"]
            if op == "unregister":
                return all(entry["id"] != tool.registration_id for entry in tools)
            current = _remote_registration(tools, fields["name"])
            if current is None or current == prior:
                return False
            tool.registration_id = current
            return True

        self._send_msg({"type": MSG_WORKBENCH_AGENT_TOOL, "op": op, "id": key, **fields})
        with self._cv:
            if not self._cv.wait_for(complete, self._timeout):
                raise TimeoutError(f"Timed out waiting for assistant tool {op}")
            if self._stopped:
                raise RuntimeError("Disconnected while waiting for an assistant tool acknowledgement")
            if tool.error is not None:
                raise RuntimeError(tool.error)

    def _apply_agent_tool(self, msg: dict[str, Any]) -> None:
        key = msg.get("id")
        if not isinstance(key, str) or (tool := self._agent_tools.get(key)) is None:
            return
        op = msg.get("op")
        if op in ("registered", "unregistered"):
            if (tool.state, op) not in (("register", "registered"), ("unregister", "unregistered")):
                return
            ok, text = msg.get("ok"), msg.get("text")
            if type(ok) is bool and isinstance(text, str):
                tool.state = op
                if not ok:
                    tool.error = text or "Assistant tool request refused"
            return
        call_id = msg.get("callId")
        if tool.state != "registered" or tool.error is not None or not isinstance(call_id, str) or not call_id:
            return
        if op == "cancel" and tool.call_id == call_id:
            tool.call_id = None
        elif op == "call" and tool.call_id is None:
            tool.call_id = call_id
            # A callback can itself wait for an operator acknowledgement on the reader.
            threading.Thread(
                target=self._run_agent_tool, args=(key, call_id, msg.get("arguments")),
                name="rmlui-agent-tool", daemon=True,
            ).start()

    def _run_agent_tool(self, key: str, call_id: str, arguments: object) -> None:
        with self._cv:
            tool = self._agent_tools.get(key)
            if tool is None or tool.call_id != call_id:
                return
            review = tool.approval or (
                tool.registration_id is not None and self._agent is not None and any(
                    entry["id"] == tool.registration_id and entry["effective"] == "ask"
                    for entry in self._agent.get("tools", ())
                )
            )
        ok, text = _execute_agent_tool(tool.execute, arguments, review)
        with self._cv:
            if self._agent_tools.get(key) is not tool or tool.call_id != call_id:
                return
            tool.call_id = None
        try:
            self._send_msg({
                "type": MSG_WORKBENCH_AGENT_TOOL, "op": "result", "id": key,
                "callId": call_id, "ok": ok, "text": text,
            })
        except OSError:
            self._ws.close()

    def view_state(self) -> dict[str, Any]:
        with self._cv:
            state: dict[str, Any] = {
                "tables": self._tables,
                "jobs": self._jobs,
                "dialog": self._dialog,
                "viewport2d": self._viewport2d,
                "viewport2dInvalidations": self._viewport2d_invalidations,
            }
            if self._agent is not None:
                state["agent"] = self._agent
            return deepcopy(state)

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
        self._disconnect()
        self._ws.close()
        if self._reader.is_alive():
            self._reader.join(timeout=1.0)
