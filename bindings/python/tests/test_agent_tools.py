from __future__ import annotations

import base64
import json
import threading
import time
from collections.abc import Callable, Iterator
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import pytest

import rmlui_visual as rv


_NAME = "summarize_sample"
_DESCRIPTION = "Summarize the measurements for a named sample"
_SCHEMA = {
    "type": "object",
    "properties": {"label": {"type": "string"}, "values": {"type": "array", "items": {"type": "number"}}},
    "required": ["label", "values"],
}
_ARGS = {"label": "Café", "values": [1.25, 2, 4.5]}
_MODEL = "local-measurements"
_TOKEN = "py-tool-test"
_RENDER_PROMPT = "Inspect the project viewport"
_CLEAN_PROMPT = "Inspect the underlying image"
_FRAME_PROMPT = "Frame a region"
_ORBIT_PROMPT = "Orbit the active scene"
_ZOOM_PROMPT = "Zoom the current view"
_CAMERA_REQUESTS = {
    _FRAME_PROMPT: {"action": "frame", "x": 11.5, "y": 21, "width": 40, "height": 13},
    _ORBIT_PROMPT: {"action": "orbit", "x": 30, "y": -12.25},
    _ZOOM_PROMPT: {"action": "zoom", "factor": 2.5},
}
_VIEWPORT_URL = (
    "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8A"
    "AQUBAScY42YAAAAASUVORK5CYII="
)


@pytest.fixture
def provider_results(monkeypatch: pytest.MonkeyPatch) -> Iterator[list[str]]:
    results = []

    class Provider(BaseHTTPRequestHandler):
        def do_POST(self) -> None:
            if self.path != "/v1/chat/completions" or "Authorization" in self.headers:
                self.send_error(400)
                return
            body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            last = body["messages"][-1]
            tools = [item["function"] for item in body.get("tools", ()) if item["function"]["name"] == _NAME]
            if body["model"] != _MODEL or not body["stream"]:
                self.send_error(400)
                return
            prompt = last["content"] if last["role"] == "user" and isinstance(last["content"], str) else ""
            if prompt in _CAMERA_REQUESTS:
                schema = next((item["function"]["parameters"] for item in body.get("tools", ())
                               if item["function"]["name"] == "control_viewport"), {})
                actions = schema.get("properties", {}).get("action", {}).get("enum", [])
                args = _CAMERA_REQUESTS[prompt]
                if args["action"] not in actions or ("frame" in actions) == ("orbit" in actions):
                    self.send_error(400, "Wrong camera capabilities")
                    return
                delta = {"tool_calls": [{
                    "index": 0, "id": "camera-call", "type": "function",
                    "function": {"name": "control_viewport", "arguments": json.dumps(args)},
                }]}
            elif last["role"] == "tool" and last["tool_call_id"] == "camera-call":
                results.append(last["content"])
                delta = {"content": "Camera moved"}
            elif prompt in (_RENDER_PROMPT, _CLEAN_PROMPT):
                schemas = {item["function"]["name"]: item["function"]["parameters"] for item in body["tools"]}
                if any(schemas.get(name, {}).get("type") != "object" for name in ("project_state", "render_project")):
                    self.send_error(400, "Project tool schemas unavailable")
                    return
                clean = prompt == _CLEAN_PROMPT
                if clean and schemas["render_project"].get("properties", {}).get("overlays", {}).get("type") != "boolean":
                    self.send_error(400, "No clean capture option")
                    return
                delta = {"tool_calls": [{
                    "index": 0, "id": "render-call", "type": "function",
                    "function": {"name": "render_project", "arguments": '{"overlays":false}' if clean else "{}"},
                }]}
            elif last["role"] == "user" and isinstance(last["content"], list):
                result = body["messages"][-2]
                images = [part["image_url"]["url"] for part in last["content"] if part["type"] == "image_url"]
                if (result.get("tool_call_id") != "render-call" or result["role"] != "tool"
                        or not isinstance(result["content"], str) or "base64" in result["content"]
                        or images != [_VIEWPORT_URL]):
                    self.send_error(400, "Expected a separate project image after the tool result")
                    return
                results.append(result["content"])
                delta = {"content": "Viewport inspected"}
            elif last["role"] == "tool" and last["tool_call_id"] == "sample-call":
                results.append(last["content"])
                delta = {"content": "Sample processed"}
            elif last["role"] == "user" and not tools:
                delta = {"content": "Tool unavailable"}
            elif last["role"] == "user" and tools == [
                {"name": _NAME, "description": _DESCRIPTION, "parameters": _SCHEMA}
            ]:
                delta = {"tool_calls": [{
                    "index": 0, "id": "sample-call", "type": "function",
                    "function": {"name": _NAME, "arguments": json.dumps(_ARGS)},
                }]}
            else:
                self.send_error(400, "Unexpected tool catalog or response")
                return
            finish = "tool_calls" if "tool_calls" in delta else "stop"
            packet = json.dumps({"choices": [{"index": 0, "delta": delta, "finish_reason": finish}]})
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.end_headers()
            self.wfile.write(f"data: {packet}\n\ndata: [DONE]\n\n".encode())

    with ThreadingHTTPServer(("127.0.0.1", 0), Provider) as http:
        monkeypatch.setenv("RMLUI_VISUAL_AGENT_URL", f"http://127.0.0.1:{http.server_port}/v1")
        for key in ("RMLUI_VISUAL_AGENT_API_KEY", "NODE_OPTIONS", "NODE_USE_ENV_PROXY"):
            monkeypatch.delenv(key, raising=False)
        thread = threading.Thread(target=http.serve_forever, args=(0.01,))
        thread.start()
        try:
            yield results
        finally:
            http.shutdown()
            thread.join()


@pytest.fixture
def server(provider_results: list[str], request: pytest.FixtureRequest) -> Iterator[rv.Server]:
    runtime = Path(__file__).resolve().parents[3] / "core" / "session" / "agent" / "main.mjs"
    options = rv.AgentOptions(runtime=runtime, **getattr(request, "param", {}))
    with rv.Server(agent=options) as host:
        host.agent.configure("compatible", _MODEL)
        yield host


def _start_remote(server: rv.Server) -> rv.SessionClient:
    url = server.start_web(share_agent=True, share_agent_tools=True, auth_token=_TOKEN)
    return rv.connect(url, token=_TOKEN)


@pytest.fixture(params=["embedded", "remote"])
def client(request: pytest.FixtureRequest, server: rv.Server) -> Iterator[rv.SessionClient]:
    if request.param == "embedded":
        yield server
    else:
        with _start_remote(server) as remote:
            yield remote


def _step(agent: rv.AgentApi, phase: str, action: Callable[[], None] | None = None) -> rv.AgentSnapshot:
    previous = agent.snapshot()
    assert previous is not None and previous["provider"] == "compatible"
    if action is None:
        agent.send("Summarize the sample")
    else:
        action()
    return _wait_after(agent, previous, phase)


def _wait_after(agent: rv.AgentApi, previous: rv.AgentSnapshot, phase: str) -> rv.AgentSnapshot:
    deadline = time.monotonic() + 5
    while True:
        update = agent.wait_for_update(previous, timeout=max(0, deadline - time.monotonic()))
        assert update is not None, f"Waiting for {phase} after {previous['phase']}: {previous['status']}"
        if update["phase"] != "running":
            assert update["phase"] == phase, update["status"]
            return update
        previous = update


def _summary(args: dict) -> str:
    return f"{args['label']}\nTotal: {sum(args['values'])}"


def test_tool_registration_requires_valid_definition_and_host_opt_in() -> None:
    with rv.Server() as host:
        with pytest.raises(RuntimeError):
            host.agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary)
        agent = host.enable_agent()
        with pytest.raises(ValueError):
            agent.register_tool("not a name", _DESCRIPTION, _SCHEMA, _summary)
        with pytest.raises(ValueError):
            agent.register_tool(_NAME, _DESCRIPTION, {"type": "array"}, _summary)
        with pytest.raises(TypeError):
            agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, None)
        with pytest.raises(TypeError):
            agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary, approval=0)
        with pytest.raises(ValueError):
            host.start_web(share_agent_tools=True, auth_token=_TOKEN)
        url = host.start_web(share_agent=True, auth_token=_TOKEN)
        with rv.connect(url, token=_TOKEN) as remote:
            assert remote.agent.snapshot() is not None
            with pytest.raises(RuntimeError):
                remote.agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary)


def _custom_tool(state: rv.AgentSnapshot | None) -> rv.AgentToolInfo:
    assert state is not None
    return next(tool for tool in state["tools"] if tool["name"] == _NAME)


@pytest.mark.parametrize(("server", "prompt"), [
    ({"viewport": "image2d"}, _FRAME_PROMPT),
    ({"viewport": "scene3d"}, _ORBIT_PROMPT),
], indirect=["server"])
def test_only_embedded_host_can_fulfill_camera_requests(
    server: rv.Server, prompt: str, provider_results: list[str],
) -> None:
    host = server.agent
    revision = server.document_revision
    with _start_remote(server) as peer:
        remote = peer.agent
        review = _step(remote, "approval", lambda: remote.send(prompt))
        tools = {tool["name"]: tool for tool in review["tools"]}
        assert tools["control_viewport"]["source"] == "builtin" and "render_project" not in tools
        approval = review["approval"]
        assert approval is not None and approval["name"] == "control_viewport"
        assert host.pending_viewport_command() is None
        host.approve(approval["id"])
        command = host.pending_viewport_command()
        assert isinstance(command, rv.AgentViewportCommand) and command.call_id != approval["id"]
        running = remote.wait_for_update(review)
        assert running is not None and running["phase"] == "running" and command.call_id not in str(running)
        assert host.pending_project_render() is None
        with pytest.raises(RuntimeError, match="embedded host"):
            remote.pending_viewport_command()
        with pytest.raises(RuntimeError, match="embedded host"):
            remote.complete_viewport_command(command.call_id, {"zoom": 1})
        with pytest.raises(RuntimeError, match="embedded host"):
            remote.fail_viewport_command(command.call_id, "No active view")

        if prompt == _FRAME_PROMPT:
            assert command.action == "frame"
            camera = {"center": [command.x + command.width / 2, command.y + command.height / 2]}
            expected = {"center": [31.5, 27.5]}
        else:
            assert command.action == "orbit"
            camera = {"yaw": 10 + command.x, "pitch": 5 + command.y}
            expected = {"yaw": 40, "pitch": -7.25}
        _step(host, "idle", lambda: host.complete_viewport_command(command.call_id, camera))
        done = _wait_after(remote, running, "idle")
        assert done["messages"][-1]["text"] == "Camera moved" and command.call_id not in str(done)
        assert host.pending_viewport_command() is None and server.document_revision == revision
        result, = provider_results
        assert json.loads(result) == expected


@pytest.mark.parametrize("server", [{"viewport": "image2d"}], indirect=True)
def test_camera_cancellation_and_invalid_results(server: rv.Server, provider_results: list[str]) -> None:
    agent = server.agent

    def zoom() -> rv.AgentViewportCommand:
        review = _step(agent, "approval", lambda: agent.send(_ZOOM_PROMPT))
        assert review["approval"] is not None
        agent.approve(review["approval"]["id"])
        command = agent.pending_viewport_command()
        assert command is not None and command.action == "zoom" and command.factor == 2.5
        return command

    old = zoom()
    _step(agent, "cancelled", agent.cancel)
    assert agent.pending_viewport_command() is None
    current = zoom()
    agent.complete_viewport_command(old.call_id, {"zoom": 2.5})
    for invalid in ([], {"zoom": float("nan")}, {"center": {1: 2}}, {"label": "µ" * 32768}):
        with pytest.raises(ValueError):
            agent.complete_viewport_command(current.call_id, invalid)
    with pytest.raises(ValueError):
        agent.fail_viewport_command(current.call_id, "")
    assert agent.pending_viewport_command() == current
    failed = _step(agent, "error", lambda: agent.fail_viewport_command(current.call_id, "View closed"))
    assert "View closed" in str(failed) and not provider_results
    assert agent.pending_viewport_command() is None


@pytest.mark.parametrize("server", [{"render_project": True, "render_overlays": True}], indirect=True)
def test_render_requests_choose_visible_overlays_or_clean_image(server: rv.Server) -> None:
    agent = server.agent
    for prompt, overlays in ((_RENDER_PROMPT, True), (_CLEAN_PROMPT, False)):
        review = _step(agent, "approval", lambda: agent.send(prompt))
        assert review["approval"] is not None and not agent.project_render_overlays()
        agent.approve(review["approval"]["id"])
        call = agent.pending_project_render()
        assert call and agent.project_render_overlays() is overlays
        done = _step(agent, "idle", lambda: agent.complete_project_render(call, _VIEWPORT_URL))
        assert done["messages"][-1]["text"] == "Viewport inspected"
        assert agent.pending_project_render() is None and not agent.project_render_overlays()


@pytest.mark.parametrize("server", [{"render_project": True}], indirect=True)
def test_only_embedded_host_can_supply_the_requested_viewport(
    server: rv.Server, provider_results: list[str],
) -> None:
    host = server.agent
    with _start_remote(server) as peer:
        remote = peer.agent
        review = _step(remote, "approval", lambda: remote.send(_RENDER_PROMPT))
        approval = review["approval"]
        assert approval is not None and approval["name"] == "render_project"
        assert host.pending_project_render() is None
        host.approve(approval["id"])
        call = host.pending_project_render()
        assert call and call != approval["id"] and not host.project_render_overlays()
        running = remote.wait_for_update(review)
        assert running is not None and running["phase"] == "running" and call not in str(running)
        with pytest.raises(RuntimeError, match="embedded host"):
            remote.pending_project_render()
        with pytest.raises(RuntimeError, match="embedded host"):
            remote.project_render_overlays()
        with pytest.raises(RuntimeError, match="embedded host"):
            remote.complete_project_render(call, _VIEWPORT_URL)
        with pytest.raises(RuntimeError, match="embedded host"):
            remote.fail_project_render(call, "Unavailable")
        with pytest.raises(ValueError, match="file path"):
            host.complete_project_render(call, "viewport.png")
        assert host.pending_project_render() == call
        pixels = base64.b64decode(_VIEWPORT_URL.split(",", 1)[1])
        _step(host, "idle", lambda: host.complete_project_render(call, pixels))
        done = _wait_after(remote, running, "idle")
        assert done["messages"][-1]["text"] == "Viewport inspected"
        assert call not in str(done) and "iVBORw0KGgo" not in str(done)
        assert host.pending_project_render() is None
        caption, = provider_results
        assert caption and "iVBORw0KGgo" not in caption

    review = _step(host, "approval", lambda: host.send(_RENDER_PROMPT))
    assert review["approval"] is not None
    host.approve(review["approval"]["id"])
    next_call = host.pending_project_render()
    assert next_call and next_call != call
    host.complete_project_render(call, _VIEWPORT_URL)
    assert host.pending_project_render() == next_call
    failed = _step(host, "error", lambda: host.fail_project_render(next_call, "No visible viewport"))
    assert "No visible viewport" in str(failed) and host.pending_project_render() is None


def test_host_tool_policy_is_validated_and_copied() -> None:
    with pytest.raises(TypeError):
        rv.AgentOptions(tool_policy=[(_NAME, "ask")])
    for invalid in ({"bad name": "deny"}, {_NAME: "allow"}, {_NAME: "default"}, {_NAME: True}):
        with pytest.raises(ValueError):
            rv.AgentOptions(tool_policy=invalid)

    limits = {"numeric_statistics": "deny", _NAME: "deny", "render_project": "deny", "control_viewport": "deny"}
    options = rv.AgentOptions("", "", tool_policy=limits)
    limits.clear()
    with pytest.raises(TypeError):
        options.tool_policy[_NAME] = "ask"
    with rv.Server() as host:
        with pytest.raises(TypeError, match="render_project"):
            host.enable_agent(render_project=1)
        with pytest.raises(TypeError, match="render_overlays"):
            host.enable_agent(render_overlays=1)
        with pytest.raises(ValueError, match="viewport"):
            host.enable_agent(viewport="desktop")
        agent = host.enable_agent(tool_policy=options.tool_policy, render_project=True, viewport="scene3d")
        state = agent.snapshot()
        assert state is not None
        hidden = {"numeric_statistics", "render_project", "control_viewport"}
        assert hidden.isdisjoint(tool["name"] for tool in state["tools"])
        with pytest.raises(ValueError):
            agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary)


@pytest.mark.parametrize("server", [{
    "tool_policy": {_NAME: "ask", "blocked_sample": "deny"}, "dangerous_access": "enabled",
}], indirect=True)
def test_host_tool_policy_survives_session_reset(
    server: rv.Server, client: rv.SessionClient, provider_results: list[str],
) -> None:
    agent = client.agent
    with pytest.raises(ValueError if client is server else RuntimeError):
        agent.register_tool("blocked_sample", _DESCRIPTION, _SCHEMA, _summary, approval=False)
    agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary, approval=False)
    initial = agent.snapshot()
    assert initial is not None and initial["access"] == "dangerous"
    assert _custom_tool(initial)["alwaysAsk"] and _custom_tool(initial)["effective"] == "ask"
    required = _step(agent, "approval")["approval"]
    assert required is not None and not provider_results
    with pytest.raises(ValueError, match="current assistant request"):
        agent.dangerously_skip_permissions()
    _step(agent, "idle", lambda: agent.reject(required["id"]))
    blocked = _step(agent, "idle", lambda: agent.set_tool_permission(_NAME, "deny"))
    assert _custom_tool(blocked)["effective"] == "deny"
    reset = _step(agent, "idle", agent.reset_permissions)
    assert reset["access"] == "standard" and _custom_tool(reset)["effective"] == "ask"
    with pytest.raises(ValueError, match="session grant"):
        agent.set_tool_permission(_NAME, "allow")
    pending = _step(agent, "approval")["approval"]
    assert pending is not None and not provider_results
    with pytest.raises(ValueError, match="session grant"):
        agent.allow_for_session(pending["id"])
    _step(agent, "idle", lambda: agent.approve(pending["id"]))
    assert provider_results == ["Café\nTotal: 7.75"]


@pytest.mark.parametrize("server", [{"dangerous_access": "available"}], indirect=True)
def test_dangerous_access_is_explicit_shared_and_reversible(
    server: rv.Server, client: rv.SessionClient, provider_results: list[str],
) -> None:
    agent = client.agent
    initial = agent.snapshot()
    assert initial is not None and initial["dangerousAvailable"] and initial["access"] == "standard"
    with pytest.raises(ValueError):
        agent.set_access("dangerous")
    enabled = _step(agent, "idle", agent.dangerously_skip_permissions)
    assert enabled["access"] == "dangerous" and server.agent.snapshot()["access"] == "dangerous"
    dispatch = next(tool for tool in enabled["tools"] if tool["name"] == "run_command")
    assert dispatch["alwaysAsk"] and dispatch["effective"] == "allow"
    with pytest.raises(ValueError, match="session grant"):
        agent.set_tool_permission("run_command", "allow")

    agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary)
    assert _custom_tool(agent.snapshot())["effective"] == "allow"
    _step(agent, "idle")
    assert provider_results == ["Café\nTotal: 7.75"]
    _step(agent, "idle", lambda: agent.set_tool_permission(_NAME, "ask"))
    pending = _step(agent, "approval")["approval"]
    assert pending is not None
    with pytest.raises(ValueError, match="standard"):
        agent.allow_for_session(pending["id"])
    _step(agent, "idle", lambda: agent.reject(pending["id"]))
    blocked = _step(agent, "idle", lambda: agent.set_tool_permission(_NAME, "deny"))
    assert _custom_tool(blocked)["effective"] == "deny"
    assert _step(agent, "idle")["messages"][-1]["text"] == "Tool unavailable"
    restored = _step(agent, "idle", lambda: agent.set_access("standard"))
    assert restored["access"] == "standard" and _custom_tool(restored)["rule"] == "deny"
    assert next(tool for tool in restored["tools"] if tool["name"] == "run_command")["effective"] == "ask"


def test_permissions_use_the_live_registration(server: rv.Server, client: rv.SessionClient) -> None:
    agent = client.agent
    initial = agent.snapshot()
    assert initial is not None
    assert not initial["dangerousAvailable"]
    with pytest.raises(RuntimeError, match="not available"):
        agent.dangerously_skip_permissions()
    tools = {tool["name"]: tool for tool in initial["tools"]}
    assert tools["list_commands"]["source"] == tools["run_command"]["source"] == "builtin"
    assert tools["project_state"]["source"] == "builtin"
    assert {"render_project", "control_viewport"}.isdisjoint(tools)
    assert tools["run_command"]["alwaysAsk"]
    with pytest.raises(ValueError, match="session grant"):
        agent.set_tool_permission("run_command", "allow")

    _step(agent, "idle", lambda: agent.set_access("off"))
    remove = agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary)
    tool = _custom_tool(agent.snapshot())
    assert tool["source"] == ("python" if client is server else "remote")
    assert tool["description"] == _DESCRIPTION and not tool["alwaysAsk"]
    assert tool["rule"] == "default" and tool["effective"] == "deny"
    with pytest.raises(ValueError):
        agent.set_access("allow")
    with pytest.raises(ValueError):
        agent.set_tool_permission(_NAME, "off")
    with pytest.raises(ValueError):
        agent.set_tool_permission("missing_tool", "allow")

    changed = _step(agent, "idle", lambda: agent.set_tool_permission(_NAME, "allow"))
    assert _custom_tool(changed)["rule"] == "allow" and _custom_tool(changed)["effective"] == "deny"
    assert _step(agent, "idle")["messages"][-1]["text"] == "Tool unavailable"
    enabled = _step(agent, "idle", lambda: agent.set_access("standard"))
    assert _custom_tool(enabled)["effective"] == "allow"
    assert _custom_tool(server.agent.snapshot()) == _custom_tool(enabled)

    remove()
    removed = agent.snapshot()
    assert removed is not None and all(entry["name"] != _NAME for entry in removed["tools"])
    agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary)
    replacement = _custom_tool(agent.snapshot())
    assert replacement["id"] != tool["id"]
    assert replacement["rule"] == "default" and replacement["effective"] == "ask"


def test_allow_for_session_and_restrictive_modes(
    client: rv.SessionClient, provider_results: list[str],
) -> None:
    agent = client.agent
    agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary, approval=False)
    review_only = _step(agent, "idle", lambda: agent.set_tool_permission(_NAME, "ask"))
    assert _custom_tool(review_only)["effective"] == "ask"
    pending = _step(agent, "approval")["approval"]
    assert pending is not None
    with pytest.raises(ValueError):
        agent.allow_for_session("expired-request")
    granted = _step(agent, "idle", lambda: agent.allow_for_session(pending["id"]))
    assert _custom_tool(granted)["rule"] == "allow"
    _step(agent, "idle")
    assert provider_results == ["Café\nTotal: 7.75"] * 2

    restricted = _step(agent, "idle", lambda: agent.set_access("ask"))
    assert _custom_tool(restricted)["rule"] == "allow" and _custom_tool(restricted)["effective"] == "ask"
    review = _step(agent, "approval")["approval"]
    assert review is not None
    with pytest.raises(ValueError):
        agent.allow_for_session(review["id"])
    _step(agent, "idle", lambda: agent.reject(review["id"]))
    blocked = _step(agent, "idle", lambda: agent.set_tool_permission(_NAME, "deny"))
    assert _custom_tool(blocked)["effective"] == "deny"
    assert _step(agent, "idle")["messages"][-1]["text"] == "Tool unavailable"
    assert len(provider_results) == 2
    reset = _step(agent, "idle", agent.reset_permissions)
    assert reset["access"] == "standard"
    assert _custom_tool(reset)["rule"] == "default" and _custom_tool(reset)["effective"] == "allow"


def test_tool_approval_result_and_removal(
    server: rv.Server, client: rv.SessionClient, provider_results: list[str],
) -> None:
    calls = []

    def mark_sample(args: dict) -> dict:
        calls.append(args)
        marker = client.scene.add_cube(args["label"])
        return {"created": marker.id, "total": sum(args["values"])}

    agent = client.agent
    remove = agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, mark_sample)
    for duplicate in (_NAME, "numeric_statistics"):
        with pytest.raises(ValueError if client is server else RuntimeError):
            agent.register_tool(duplicate, _DESCRIPTION, _SCHEMA, _summary, approval=False)

    before = server.document_revision
    rejected = _step(agent, "approval")["approval"]
    assert rejected is not None
    _step(agent, "idle", lambda: agent.reject(rejected["id"]))
    pending = _step(agent, "approval")["approval"]
    assert pending is not None and pending["name"] == _NAME and json.loads(pending["arguments"]) == _ARGS
    assert not calls and not provider_results and server.document_revision == before
    done = _step(agent, "idle", lambda: agent.approve(pending["id"]))
    assert done["messages"][-1]["text"] == "Sample processed"
    assert calls == [_ARGS]
    result, = provider_results
    marker, = server.roots()
    assert json.loads(result) == {"created": marker, "total": 7.75}
    assert server.effective_property(marker, "name") == _ARGS["label"]

    remove()
    assert _step(agent, "idle")["messages"][-1]["text"] == "Tool unavailable"
    agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary, approval=False)
    remove()  # A stale disposer must not remove the replacement.
    _step(agent, "idle")
    assert provider_results == [result, "Café\nTotal: 7.75"]


def test_tool_failures_are_private_and_recoverable(client: rv.SessionClient, provider_results: list[str]) -> None:
    cyclic = []
    cyclic.append(cyclic)
    invalid = [RuntimeError("private callback detail"), {"total": float("nan")}, cyclic, "µ" * 32769]

    def measure(_args: dict) -> object:
        if not invalid:
            return "µ" * 32768
        value = invalid.pop()
        if isinstance(value, Exception):
            raise value
        return value

    agent = client.agent
    agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, measure, approval=False)
    for _ in range(len(invalid)):
        failed = _step(agent, "error")
        assert failed["status"] and failed["messages"][-1]["role"] == "tool"
        transcript = str(failed)
        assert "private callback detail" not in transcript and "Traceback" not in transcript
    assert not provider_results
    _step(agent, "idle")
    assert provider_results == ["µ" * 32768]


def test_embedded_update_timeout_during_callback(server: rv.Server, provider_results: list[str]) -> None:
    agent = server.agent
    started, release = threading.Event(), threading.Event()
    running = None

    def measure(args: dict) -> str:
        nonlocal running
        running = agent.snapshot()
        started.set()
        if not release.wait(2):
            raise TimeoutError("Update wait held until the callback finished")
        return _summary(args)

    agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, measure, approval=False)
    previous = agent.snapshot()
    assert previous is not None
    agent.send("Start measurement")
    try:
        assert started.wait(5) and running is not None
        published = agent.wait_for_update(previous, timeout=0)
        assert published is not None and published["phase"] == "running"
        assert agent.wait_for_update(running, timeout=0.05) is None
    finally:
        release.set()
    _wait_after(agent, running, "idle")
    assert provider_results == ["Café\nTotal: 7.75"]


def test_remote_cancel_ignores_late_callback(server: rv.Server, provider_results: list[str]) -> None:
    started, release, returned = threading.Event(), threading.Event(), threading.Event()

    def measure(args: dict) -> str:
        if started.is_set():
            return _summary(args)
        started.set()
        if not release.wait(10):
            raise TimeoutError("Owner could not cancel while the callback was running")
        returned.set()
        return "obsolete result"

    with _start_remote(server) as owner:
        agent = owner.agent
        agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, measure, approval=False)
        agent.send("Start measurement")
        try:
            assert started.wait(5)
            _step(agent, "cancelled", agent.cancel)

            def restart() -> None:
                agent.send("Measure again")
                release.set()

            done = _step(agent, "idle", restart)
        finally:
            release.set()
        assert returned.wait(5) and "obsolete result" not in str(done)
        assert provider_results == ["Café\nTotal: 7.75"]


def test_failed_unregister_releases_remote_tool(
    server: rv.Server, provider_results: list[str], monkeypatch: pytest.MonkeyPatch,
) -> None:
    def broken_pipe(opcode: int, payload: bytes) -> None:
        raise BrokenPipeError("WebSocket write failed")

    with _start_remote(server) as owner:
        remove = owner.agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary)
        pending = _step(server.agent, "approval")
        monkeypatch.setattr(owner._backend._ws, "send_frame", broken_pipe)
        with pytest.raises(BrokenPipeError):
            remove()
        assert _wait_after(server.agent, pending, "cancelled")["approval"] is None
        with rv.connect(server.web_url, token=_TOKEN) as replacement:
            replacement.agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary, approval=False)
            _step(server.agent, "idle")
            assert provider_results == ["Café\nTotal: 7.75"]


def test_remote_tool_ownership_and_disconnect(server: rv.Server, provider_results: list[str]) -> None:
    with _start_remote(server) as peer:
        with rv.connect(server.web_url, token=_TOKEN) as owner:
            owner.agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary)
            with pytest.raises(RuntimeError):
                peer.agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary, approval=False)
            pending = _step(server.agent, "approval")
        cancelled = server.agent.wait_for_update(pending)
        assert cancelled is not None and cancelled["phase"] == "cancelled" and cancelled["approval"] is None
        peer.agent.register_tool(_NAME, _DESCRIPTION, _SCHEMA, _summary, approval=False)
        _step(server.agent, "idle")
        assert provider_results == ["Café\nTotal: 7.75"]
        server.stop_web()
        assert _step(server.agent, "idle")["messages"][-1]["text"] == "Tool unavailable"
