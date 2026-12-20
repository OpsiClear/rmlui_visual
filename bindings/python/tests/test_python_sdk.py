from __future__ import annotations

import base64
import hashlib
import json
import socket
import subprocess
import threading
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

import msgpack
import numpy as np
import pytest

import rmlui_visual as rv
from rmlui_visual._backend import RemoteBackend, _WsClient, _wire_values_equal


def test_remote_layer1_view_state() -> None:
    fixtures = Path(__file__).resolve().parents[3] / "tests" / "parity"
    protocol = json.loads((fixtures / "protocol_cases.json").read_text(encoding="utf-8"))
    table = json.loads((fixtures / "table_cases.json").read_text(encoding="utf-8"))["steps"][-1]["snapshot"]
    viewport = json.loads((fixtures / "viewport2d_cases.json").read_text(encoding="utf-8"))
    messages = {message["type"]: message for message in protocol["inbound"]}
    jobs = messages["JobsSnapshotMessage"]
    dialog = messages["DialogStateMessage"]
    backend = RemoteBackend.__new__(RemoteBackend)
    backend._cv = threading.Condition()
    backend._reset_view_state()
    client = rv.SessionClient(backend)
    for message in (table, jobs, dialog, viewport["state"], viewport["invalidation"]):
        backend._apply_message(message)

    state = client.view_state()
    assert state["tables"]["metrics"]["selectedIds"] == ["a", "b", "c"]
    assert state["jobs"]["tasks"]["revision"] == 1
    assert state["dialog"]["id"] == "save"
    layer = state["viewport2d"]["map"]["layers"][0]
    assert layer["revision"] == 3
    assert layer["tileUrlTemplate"] == "/tiles/base/{level}/{x}/{y}"
    assert state["viewport2dInvalidations"]["map"]["base"]["dirtyWorldBounds"]["minY"] == 1
    state["viewport2d"]["map"]["layers"].clear()
    assert client.view_state()["viewport2d"]["map"]["layers"]

    backend._apply_message({**viewport["invalidation"], "revision": 2})
    backend._apply_message(viewport["state"])
    retained = client.view_state()
    assert retained["viewport2d"]["map"]["layers"][0]["revision"] == 3
    assert retained["viewport2dInvalidations"]["map"]["base"]["revision"] == 3
    backend._apply_message({**viewport["state"], "layers": []})
    backend._apply_message(viewport["state"])
    assert client.view_state()["viewport2d"]["map"]["layers"][0]["revision"] == 1

    backend._apply_message({**table, "removed": True})
    backend._apply_message({**dialog, "open": False})
    assert client.view_state()["tables"] == {}
    assert client.view_state()["dialog"] is None
    backend._reset_view_state()
    assert client.view_state() == {
        "tables": {}, "jobs": {}, "dialog": None, "viewport2d": {}, "viewport2dInvalidations": {},
    }


def test_reader_skips_non_mapping_batches_and_runs_shutdown_cleanup() -> None:
    applied = []
    frames = iter([
        (2, msgpack.packb(["unexpected"])),
        (2, msgpack.packb({"messages": [{"type": "valid"}]})),
        (8, b""),
    ])

    class Socket:
        def recv_frame(self):
            return next(frames)

    backend = RemoteBackend.__new__(RemoteBackend)
    backend._cv = threading.Condition()
    backend._stopped = False
    backend._agent_tools = {}
    backend._ws = Socket()
    backend._apply_message = applied.append
    backend._read_loop()
    assert applied == [{"type": "valid"}]
    assert backend._stopped
    assert backend.view_state()["viewport2d"] == {}

    def fail_frame():
        raise RuntimeError("unexpected reader failure")

    backend._stopped = False
    backend._ws.recv_frame = fail_frame
    with pytest.raises(RuntimeError, match="unexpected reader failure"):
        backend._read_loop()
    assert backend._stopped


def _exercise_shared_api(client: rv.SessionClient, server_view: rv.Server) -> None:
    schema = client.schema()
    assert len(schema["types"]) == 42
    type_ids = {t["id"] for t in schema["types"]}
    assert {
        "cube",
        "box",
        "mesh",
        "point_cloud",
        "gaussian_splats",
        "gui_slider",
        "scene_environment",
        "scene_fog",
        "viewport_post_fx",
        "scene_camera",
        "gui_plot",
        "gui_image",
        "gui_range_slider",
        "gui_scatter",
        "gui_channel_list",
        "gui_file_picker",
    }.issubset(type_ids)

    cube = client.scene.add_cube("Hero", position=(1.0, 2.0, 3.0), color="#ff5500")
    box = client.scene.add_box("Crate", dimensions=(2.0, 3.0, 4.0), parent=cube)
    assert client.contains(cube.id)
    assert client.contains(box.id)
    assert box.visible is True
    box.visible = False
    assert box.visible is False

    verts = np.array([[0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [0.0, 1.0, 0.0]], dtype=np.float32)
    faces = np.array([[0, 1, 2]], dtype=np.uint32)
    mesh = client.scene.add_mesh("Tri", vertices=verts, faces=faces, wireframe=True)
    reloaded_verts = mesh.get_array("vertices")
    reloaded_faces = mesh.get_array("faces")
    assert isinstance(reloaded_verts, np.ndarray) and np.array_equal(reloaded_verts, verts)
    assert isinstance(reloaded_faces, np.ndarray) and np.array_equal(reloaded_faces, faces)

    pts = np.array([[0.0, 0.0, 0.0], [3.0, 4.0, 5.0]], dtype=np.float32)
    cols = np.array([[255, 0, 0], [0, 255, 0]], dtype=np.uint8)
    cloud = client.scene.add_point_cloud("Cloud", points=pts, colors=cols, point_size=0.1)
    assert np.array_equal(cloud.get_array("points"), pts)
    assert np.array_equal(cloud.get_array("colors"), cols)

    splats = client.scene.add_gaussian_splats(
        "Splats",
        centers=pts,
        rgbs=np.ones((2, 3), dtype=np.float32),
        opacities=np.ones((2, 1), dtype=np.float32),
        covariances=np.ones((2, 6), dtype=np.float32),
    )
    frame = client.scene.add_frame("Axes", axes_length=1.2)
    grid = client.scene.add_grid("Floor", plane="xz")
    light = client.scene.add_directional_light("Sun", intensity=2.0)
    assert all(client.contains(h.id) for h in (splats, frame, grid, light))

    folder = client.gui.add_folder("Controls")
    range_slider = client.gui.add_range_slider(
        "Window", range=(1.0, 5.0, 0.0), bounds_min=0.0, bounds_max=6.0, parent=folder
    )
    assert range_slider.type == "gui_range_slider"
    assert range_slider.get_property("range") == (1.0, 5.0, 0.0)
    client.scene.set_property(range_slider, "range", {"$type": "vec3", "value": [2.0, 4.0, 0.0]})
    assert range_slider.get_property("range") == (2.0, 4.0, 0.0)
    assert client.undo()
    assert range_slider.get_property("range") == (1.0, 5.0, 0.0)
    slider = client.gui.add_slider("Exposure", min=0.0, max=4.0, step=0.1, initial_value=1.5, parent=folder)
    btn = client.gui.add_button("Step", parent=folder)
    assert btn.clicks == 0
    assert btn.click() == 1
    assert btn.clicks == 1
    env = client.scene.add_environment("StudioEnv", hdri="studio", background=True)
    fog = client.scene.add_fog("Mist", enabled=True, near=2.0, far=20.0)
    post_fx = client.scene.add_post_fx("Post", exposure=1.2, bloom_intensity=0.25)
    cam = client.scene.add_camera("HeroCam", position=(3.0, 4.0, 5.0), target=(0.0, 0.0, 0.0), active=True)
    plot_x = np.array([0.0, 1.0, 2.0], dtype=np.float32)
    plot_y = np.array([0.2, 0.5, 0.9], dtype=np.float32)
    plot = client.gui.add_plot("Loss", x=plot_x, y=plot_y, series_labels=["loss"], parent=folder)
    assert np.array_equal(plot.get_array("x"), plot_x)
    assert np.array_equal(plot.get_array("y"), plot_y)
    thumb = np.zeros((2, 2, 3), dtype=np.uint8)
    gui_img = client.gui.add_image("Thumb", data=thumb, caption="preview", parent=folder)
    assert np.array_equal(gui_img.get_array("data"), thumb)
    assert all(client.contains(h.id) for h in (env, fog, post_fx, cam, plot, gui_img))
    assert float(slider.value) == pytest.approx(1.5)
    slider.value = 2.75
    assert float(slider.value) == pytest.approx(2.75)

    # Stream overrides must NOT advance Document revision or touch UndoStack/modified on Server.
    rev_before = server_view.document_revision
    mod_before = server_view.modified
    live_pts = np.array([[9.0, 8.0, 7.0], [6.0, 5.0, 4.0]], dtype=np.float32)
    cloud.stream("points", live_pts)
    assert np.array_equal(cloud.get_array("points"), live_pts)
    assert server_view.document_revision == rev_before
    assert server_view.modified == mod_before
    cloud.clear_stream("points")
    assert np.array_equal(cloud.get_array("points"), pts)

    # Undo/redo works consistently.
    assert client.undo()
    assert float(slider.value) == pytest.approx(1.5)
    assert client.redo()
    assert float(slider.value) == pytest.approx(2.75)

    mesh.remove()
    assert not client.contains(mesh.id)


def test_embedded_server_parity_and_rvis_v3(tmp_path: Path) -> None:
    with rv.Server() as server:
        _exercise_shared_api(server, server)

        proj_file = tmp_path / "embedded.rvis-project"
        server.save_project(str(proj_file))
        assert proj_file.read_bytes()[:4] == b"RVIS"

        server.new_project()
        assert server.roots() == []
        server.open_project(str(proj_file))
        cloud_ids = [oid for oid, obj in server.objects().items() if obj["type"] == "point_cloud"]
        assert len(cloud_ids) == 1
        restored = rv.ObjectHandle(server, cloud_ids[0])
        pts = restored.get_array("points")
        assert isinstance(pts, np.ndarray) and pts.shape == (2, 3)


def test_embedded_agent_opt_in_and_history(tmp_path: Path) -> None:
    history = tmp_path / "assistant.json"
    with rv.Server() as server:
        assert server.agent.snapshot() is None
        assert server.agent.wait_for_update(0) is None
        with pytest.raises(RuntimeError, match="not enabled"):
            server.agent.new()
        with pytest.raises(ValueError, match="absolute"):
            server.enable_agent(runtime="main.mjs")

        for invalid in ("dangerous", True):
            with pytest.raises(ValueError, match="dangerous_access"):
                server.enable_agent(dangerous_access=invalid)
        agent = server.enable_agent(history=history, dangerous_access="enabled")
        initial = agent.snapshot()
        assert initial is not None and initial["access"] == "dangerous"
        providers = {item["id"]: item for item in initial["providers"]}
        assert not providers["compatible"]["login"]
        agent.configure("compatible", "local-model")
        configured = agent.wait_for_update(initial["revision"], timeout=0)
        assert configured is not None and configured["model"] == "local-model"
        assert agent.wait_for_update(configured, timeout=0) is None

        agent.branch()
        branched = agent.snapshot()
        assert branched is not None and branched["conversation"] != initial["conversation"]
        agent.switch(initial["conversation"])
        with pytest.raises(ValueError, match="file path"):
            agent.send("Inspect", images=["local-file.png"])
        assert not server.modified

    with rv.Server(agent=rv.AgentOptions(history=history)) as reopened:
        state = reopened.agent.snapshot()
        assert state is not None and state["conversation"] == initial["conversation"]
        assert state["access"] == "standard" and not state["dangerousAvailable"]
        assert branched["conversation"] in {item["id"] for item in state["conversations"]}
        assert (state["provider"], state["model"]) == ("compatible", "local-model")
        assert state["messages"] == []


def test_agent_sharing_requires_opt_in_and_auth() -> None:
    with rv.Server() as server:
        with pytest.raises(ValueError, match="Enable"):
            server.start_web(share_agent=True, auth_token="py-token")
        server.enable_agent()
        with pytest.raises(ValueError, match="auth_token"):
            server.start_web(share_agent=True)
        server.start_web(auth_token="py-token")
        with rv.connect(server.web_url, token="py-token") as remote:
            assert remote.agent.snapshot() is None
            assert remote.agent.wait_for_update(0) is None
            with pytest.raises(RuntimeError, match="not shared"):
                remote.agent.new()


def test_connect_to_assistant_and_views_without_document() -> None:
    fixture = Path(__file__).resolve().parents[3] / "tests" / "parity" / "protocol_cases.json"
    messages = {msg["type"]: msg for msg in json.loads(fixture.read_text(encoding="utf-8"))["inbound"]}
    agent = messages["AgentSnapshotMessage"]
    agent["state"].pop("access", None)
    agent["state"].pop("tools", None)
    agent["state"].pop("dangerousAvailable", None)
    jobs = messages["JobsSnapshotMessage"]
    replay = msgpack.packb({"replayBroadcast": True, "messages": [jobs, agent]}, use_bin_type=True)

    class Host(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def do_GET(self) -> None:
            key = self.headers["Sec-WebSocket-Key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
            accept = base64.b64encode(hashlib.sha1(key.encode("ascii")).digest()).decode("ascii")
            self.send_response(101)
            self.send_header("Connection", "Upgrade")
            self.send_header("Upgrade", "websocket")
            self.send_header("Sec-WebSocket-Accept", accept)
            self.end_headers()
            self.wfile.write(b"\x82\x7e" + len(replay).to_bytes(2, "big") + replay)
            self.connection.settimeout(3)
            self.rfile.read(1)  # Keep the connection open until the SDK closes it.
            self.close_connection = True

    with HTTPServer(("127.0.0.1", 0), Host) as host:
        host.timeout = 3
        thread = threading.Thread(target=host.handle_request)
        thread.start()
        try:
            with rv.connect(f"http://127.0.0.1:{host.server_port}", token="py-token", timeout=2) as remote:
                assert remote.agent.snapshot() == agent["state"]
                with pytest.raises(RuntimeError, match="permissions"):
                    remote.agent.set_access("off")
                with pytest.raises(RuntimeError, match="permissions"):
                    remote.agent.set_tool_permission("document_summary", "deny")
                with pytest.raises(RuntimeError, match="permissions"):
                    remote.agent.reset_permissions()
                with pytest.raises(RuntimeError, match="permissions"):
                    remote.agent.allow_for_session(agent["state"]["approval"]["id"])
                assert remote.view_state()["jobs"][jobs["viewId"]]["entries"] == jobs["entries"]
                assert remote.roots() == [] and remote.objects() == {}
            assert remote.agent.snapshot() is None
        finally:
            thread.join()


def test_remote_agent_ignores_ambiguous_or_invalid_permissions() -> None:
    backend = RemoteBackend.__new__(RemoteBackend)
    backend._cv = threading.Condition()
    backend._reset_view_state()
    agent = rv.AgentApi(backend)
    tool = {
        "id": "grant-1", "name": "run_action", "source": "host", "description": "Run a workbench action",
        "rule": "default", "effective": "ask", "alwaysAsk": True,
    }
    state = {"revision": 7, "phase": "idle", "status": "", "access": "standard", "tools": [tool]}
    backend._apply_message({"type": "AgentSnapshotMessage", "state": state})
    with pytest.raises(ValueError, match="session grant"):
        agent.set_tool_permission("run_action", "allow")

    with pytest.raises(RuntimeError, match="not available"):
        agent.dangerously_skip_permissions()
    invalid = [
        {"tools": []}, {"access": "standard"}, {"access": "unknown", "tools": []},
        {"dangerousAvailable": True}, {"access": "dangerous", "tools": []},
        {"access": "standard", "dangerousAvailable": 1, "tools": []},
        {"access": "dangerous", "dangerousAvailable": False, "tools": []},
        {"access": "dangerous", "dangerousAvailable": True, "tools": [dict(tool, alwaysAsk=False)]},
        {"access": "dangerous", "dangerousAvailable": True, "tools": [dict(tool, rule="ask", effective="allow")]},
        {"access": "standard", "tools": [tool, dict(tool, id="grant-2")]},
        {"access": "standard", "tools": [tool, dict(tool, name="another_action")]},
    ]
    for key, value in (
        ("id", ""), ("name", "not a name"), ("source", "unknown"), ("description", "µ" * 2049),
        ("rule", "unknown"), ("effective", "default"), ("alwaysAsk", 1), ("rule", "allow"),
        ("effective", "allow"), ("schema", "{}"),
    ):
        invalid.append({"access": "standard", "tools": [{**tool, key: value}]})
    for permissions in invalid:
        update = {"revision": 8, "phase": "idle", "status": "", **permissions}
        backend._apply_message({"type": "AgentSnapshotMessage", "state": update})
        assert agent.snapshot() == state

    review = {**state, "revision": 8, "phase": "approval"}
    for name in ("missing_tool", "run_action"):
        review["approval"] = {"id": "call-1", "name": name, "arguments": "{}"}
        backend._apply_message({"type": "AgentSnapshotMessage", "state": review})
        if name == "missing_tool":
            assert agent.snapshot() == state
    with pytest.raises(ValueError, match="session grant"):
        agent.allow_for_session("call-1")


def test_remote_agent_replay_updates_and_refusal() -> None:
    with rv.Server(agent=True, serve=True, share_agent=True, auth_token="py-token") as server:
        server.agent.configure("compatible", "local-model")
        with rv.connect(server.web_url, token="py-token") as remote:
            initial = remote.agent.snapshot()
            assert initial is not None and initial["model"] == "local-model"
            initial["conversations"].clear()
            assert remote.view_state()["agent"]["conversations"]

            remote.agent.new()
            created = remote.agent.wait_for_update(initial["revision"])
            assert created is not None and created["conversation"] != initial["conversation"]
            server_state = server.agent.snapshot()
            assert server_state is not None and server_state["conversation"] == created["conversation"]

            remote.agent.approve("expired-request")
            refused = remote.agent.wait_for_update(created)
            assert refused is not None and refused["phase"] == "error" and refused["status"]
            assert refused["conversation"] == created["conversation"]
            assert server.agent.snapshot() == server_state

            server.agent.switch(initial["conversation"])
            restored = remote.agent.wait_for_update(refused)
            assert restored is not None and restored["conversation"] == initial["conversation"]
        assert remote.agent.snapshot() is None


def test_remote_client_parity_with_auth_and_streams() -> None:
    import time

    with rv.Server(host="127.0.0.1", port=0, auth_token="py-token", serve=True) as server:
        with rv.connect(server.web_url, token="py-token") as remote:
            _exercise_shared_api(remote, server)
            t0 = time.monotonic()
            refused = remote.run_operator("object.delete", {"object": "missing-object"})
            assert not refused["done"] and (refused["reason"] or refused["error"])
            assert not remote.redo()
            assert (time.monotonic() - t0) < 1.0


def test_remote_python_client_against_live_dawn_studio() -> None:
    repo_root = Path(__file__).resolve().parents[3]
    studio_exe = repo_root / "build-dawn" / "Release" / "rmlui_visual_studio.exe"
    font_path = repo_root / "examples" / "notes" / "resources" / "IBMPlexSans-Regular.ttf"
    if not studio_exe.exists() or not font_path.exists():
        pytest.skip("Dawn Studio executable not built")

    proc = subprocess.Popen(
        [
            str(studio_exe),
            str(font_path),
            "--offscreen",
            "--web-bridge",
            "0",
            "--web-token",
            "studio-py",
            "--print-port",
            "--max-seconds",
            "20",
        ],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    try:
        port: int | None = None
        assert proc.stdout is not None
        for _ in range(50):
            line = proc.stdout.readline()
            if not line:
                break
            if line.startswith("WEB_BRIDGE_PORT="):
                port = int(line.split("=", 1)[1].strip())
                break
        assert port is not None and port > 0, f"Studio did not print port (rc={proc.poll()})"

        with rv.connect(f"http://127.0.0.1:{port}", token="studio-py") as remote:
            schema = remote.schema()
            assert len(schema["types"]) == 42

            box = remote.scene.add_box("LiveBox", dimensions=(1.5, 1.0, 1.0), color="#ee4444")
            verts = np.array([[0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [0.0, 1.0, 0.0]], dtype=np.float32)
            faces = np.array([[0, 1, 2]], dtype=np.uint32)
            mesh = remote.scene.add_mesh("LiveMesh", vertices=verts, faces=faces, color="#44ee44")
            pts = np.array([[0.0, 0.0, 0.0], [1.0, 1.0, 0.0]], dtype=np.float32)
            cloud = remote.scene.add_point_cloud("LiveCloud", points=pts, point_size=0.2)
            splats = remote.scene.add_gaussian_splats(
                "LiveSplats",
                centers=pts,
                rgbs=np.ones((2, 3), dtype=np.float32),
                opacities=np.ones((2, 1), dtype=np.float32),
                covariances=np.ones((2, 6), dtype=np.float32) * 0.1,
            )
            light = remote.scene.add_directional_light("LiveSun", intensity=1.2, position=(1.0, 2.0, 3.0))
            assert all(remote.contains(h.id) for h in (box, mesh, cloud, splats, light))

            # Stream transform & points without adding undo steps (undo still undoes add_directional_light).
            box.stream(
                "transform",
                {
                    "$type": "transform",
                    "translation": [2.0, 0.5, 0.0],
                    "rotation": [0.0, 0.0, 0.0],
                    "scale": [1.0, 1.0, 1.0],
                },
            )
            live_pts = np.array([[3.0, 0.0, 0.0], [4.0, 1.0, 0.0]], dtype=np.float32)
            cloud.stream("points", live_pts)
            assert np.array_equal(cloud.get_array("points"), live_pts)

            # Verify undo removes the last committed operator (light), proving streams bypassed UndoStack.
            assert remote.undo()
            assert not remote.contains(light.id)
            assert proc.poll() is None

        if proc.stdin is not None:
            proc.stdin.close()
        rc = proc.wait(timeout=10)
        assert rc == 0, f"Studio exited with {rc}: stderr={proc.stderr.read() if proc.stderr else ''}"
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5)


def test_shared_protocol_parity_fixtures() -> None:
    repo_root = Path(__file__).resolve().parents[3]
    proto_cases = json.loads((repo_root / "tests" / "parity" / "protocol_cases.json").read_text(encoding="utf-8"))

    backend = RemoteBackend.__new__(RemoteBackend)
    backend._cv = threading.Condition()
    backend._stopped = False
    backend._agent_tools = {}
    backend._has_snapshot = False
    backend._doc_revision = 0
    backend._roots = []
    backend._objects = {}
    backend._evaluated = {}
    backend._stream_seq = 0
    backend._stream = {}
    backend._uploaded_hashes = set()
    backend._pending_results = {}
    backend._reset_view_state()

    for msg in proto_cases["inbound"]:
        backend._apply_message(msg)

    assert backend._pending_results["req-1"]["done"] is True
    assert backend._doc_revision == 2
    assert backend.roots() == ["cube-1"]
    assert backend.get_property("cube-1", "size") == 2.5
    assert backend.effective_property("cube-1", "size") == 3.0
    assert backend.effective_property("cube-1", "vec") == {"$type": "vec3", "value": [9, 8, 7]}


def test_ws_fragmentation_wire_equality_and_evaluated_reset() -> None:
    assert not _wire_values_equal(False, 0)
    assert not _wire_values_equal(0, False)
    assert _wire_values_equal({"$type": "int", "value": 3}, {"$type": "int", "value": 3})
    assert not _wire_values_equal({"$type": "vec3", "value": [1, 2, 3]}, {"$type": "vec3", "value": [1, 2, 4]})

    left, right = socket.socketpair()
    try:
        ws = _WsClient.__new__(_WsClient)
        ws._sock = right
        ws._rx_buf = bytearray()
        ws._closed = False
        ws._send_lock = threading.Lock()
        # Send fragmented binary message: FIN=0 op=0x2 ("hel"), interleaved Ping op=0x9 ("p"), FIN=1 op=0x0 ("lo").
        left.sendall(bytes([0x02, 3]) + b"hel")
        left.sendall(bytes([0x89, 1]) + b"p")
        left.sendall(bytes([0x80, 2]) + b"lo")
        op, payload = ws.recv_frame()
        assert op == 0x2 and payload == b"hello"
        # Verify interleaved Ping elicited Pong frame back from right -> left.
        pong = left.recv(64)
        assert (pong[0] & 0x0F) == 0xA

        backend = RemoteBackend.__new__(RemoteBackend)
        backend._cv = threading.Condition()
        backend._stopped = False
        backend._has_snapshot = False
        backend._doc_revision = 0
        backend._roots = []
        backend._objects = {}
        backend._evaluated = {"x": {"scale": 5}}
        backend._stream_seq = 0
        backend._stream = {}
        backend._uploaded_hashes = set()
        backend._apply_message({"type": "DocumentPatchMessage", "revision": 1, "replaced": True, "roots": [], "objects": {}})
        assert backend._evaluated == {}
    finally:
        left.close()
        right.close()
