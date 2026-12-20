from __future__ import annotations

import base64
from dataclasses import dataclass, field
import inspect
import json
import math
from os import PathLike
import re
from types import MappingProxyType
from typing import TYPE_CHECKING, Any, Callable, Literal, Mapping, Sequence, TypeAlias, TypedDict, get_args

if TYPE_CHECKING:
    from ._backend import EmbeddedBackend, RemoteBackend


AgentDangerousAccess: TypeAlias = Literal["disabled", "available", "enabled"]
AgentToolPolicy: TypeAlias = Literal["ask", "deny"]
AgentViewportKind: TypeAlias = Literal["none", "image2d", "scene3d"]


@dataclass(frozen=True)
class AgentViewportCommand:
    """An authorized movement of the active camera, not a document edit.

    Both camera kinds support fit, pan (x/y logical pixels, positive moves
    content right/down) and zoom (factor about the view center). Image views
    also support center and frame in world coordinates, with x/y at the top
    left of a frame. Scene views support orbit (x/y yaw/pitch deltas in degrees).
    """

    call_id: str
    action: Literal["fit", "pan", "zoom", "center", "frame", "orbit"]
    x: float = 0.0
    y: float = 0.0
    width: float = 0.0
    height: float = 0.0
    factor: float = 1.0


@dataclass(frozen=True)
class AgentOptions:
    """Embedded host settings. History defaults to memory; runtime overrides the bundled main.mjs.

    tool_policy is copied at construction and applies to exact tool names from all
    sources, including remote clients. "ask" requires review on every call, even
    for approval=False. "deny" omits a built-in or refuses a custom registration.
    Session permissions and resets cannot weaken these limits.

    dangerous_access defaults to "disabled". "available" lets any trusted client
    sharing this assistant explicitly skip ordinary tool approvals. "enabled"
    also starts the session in that mode. This affects all conversations and
    clients, is not saved in history, and does not change the provider sandbox.

    Set render_project=True only when this embedded host can render the project
    viewport. Poll agent.pending_project_render() and complete or fail each
    authorized request. No desktop or application window is captured automatically.
    With render_overlays=True, support both visible annotations/overlays without
    labels and a clean capture, as indicated by agent.project_render_overlays().

    Independently set viewport to "image2d" or "scene3d" when the host can
    apply agent.pending_viewport_command() to its active camera. The default
    "none" does not offer camera control.
    """

    history: str | PathLike[str] = ""
    runtime: str | PathLike[str] = ""
    tool_policy: Mapping[str, AgentToolPolicy] | None = field(default=None, hash=False)
    dangerous_access: AgentDangerousAccess = "disabled"
    render_project: bool = False
    viewport: AgentViewportKind = "none"
    render_overlays: bool = False

    def __post_init__(self) -> None:
        if type(self.render_project) is not bool:
            raise TypeError("Expected a boolean for render_project")
        if type(self.render_overlays) is not bool:
            raise TypeError("Expected a boolean for render_overlays")
        if not isinstance(self.viewport, str) or self.viewport not in get_args(AgentViewportKind):
            raise ValueError("Expected 'none', 'image2d' or 'scene3d' for viewport")
        if not isinstance(self.dangerous_access, str) or self.dangerous_access not in get_args(AgentDangerousAccess):
            raise ValueError("Expected 'disabled', 'available' or 'enabled' for dangerous_access")
        if self.tool_policy is None:
            return
        if not isinstance(self.tool_policy, Mapping):
            raise TypeError("Expected a mapping of tool names to host policies")
        limits = dict(self.tool_policy)
        for name, rule in limits.items():
            if not _valid_tool_name(name):
                raise ValueError("Invalid assistant tool name in tool_policy")
            if not isinstance(rule, str) or rule not in ("ask", "deny"):
                raise ValueError("Expected 'ask' or 'deny' in tool_policy")
        object.__setattr__(self, "tool_policy", MappingProxyType(limits))


class AgentProvider(TypedDict):
    id: str
    label: str
    login: bool


class AgentConversation(TypedDict):
    id: str
    title: str


class AgentMessage(TypedDict):
    role: str
    text: str
    images: int


class AgentApproval(TypedDict):
    id: str
    name: str
    arguments: str


AgentAccessSetting: TypeAlias = Literal["standard", "ask", "off"]
AgentAccess: TypeAlias = Literal[AgentAccessSetting, "dangerous"]
AgentToolSource: TypeAlias = Literal["builtin", "host", "python", "remote"]
AgentToolRule: TypeAlias = Literal["default", "ask", "allow", "deny"]
AgentToolEffective: TypeAlias = Literal["ask", "allow", "deny"]


class AgentToolInfo(TypedDict):
    """One registration. Its id and session rule expire when the tool is removed.

    alwaysAsk prevents a session grant. Check effective to see whether review
    applies now: dangerous mode can skip ordinary review without a grant.
    """

    id: str
    name: str
    description: str
    source: AgentToolSource
    rule: AgentToolRule
    effective: AgentToolEffective
    alwaysAsk: bool


class _AgentPermissions(TypedDict, total=False):
    # Older hosts omit the catalog or do not advertise dangerous access.
    access: AgentAccess
    tools: list[AgentToolInfo]
    dangerousAvailable: bool


class AgentSnapshot(_AgentPermissions):
    revision: int
    conversation: str
    provider: str
    model: str
    phase: str
    status: str
    account: str
    connected: bool
    canUndo: bool
    models: list[str]
    conversations: list[AgentConversation]
    messages: list[AgentMessage]
    approval: AgentApproval | None
    providers: list[AgentProvider]


AgentToolResult: TypeAlias = str | int | float | bool | None | list[Any] | tuple[Any, ...] | dict[str, Any]
AgentToolCallback: TypeAlias = Callable[[dict[str, Any]], AgentToolResult]

_TOOL_BYTES = 65536
_ACCESS = get_args(AgentAccessSetting)
_RULES = get_args(AgentToolRule)
_SOURCES = get_args(AgentToolSource)
_EFFECTIVE = get_args(AgentToolEffective)


def _valid_tool_name(name: object) -> bool:
    return isinstance(name, str) and re.fullmatch(r"[A-Za-z0-9_-]{1,64}", name) is not None


def _valid_tool_description(description: object) -> bool:
    return (
        isinstance(description, str) and 0 < len(description) <= 4096 and not description.isspace()
        and (description.isascii() or len(description.encode("utf-8")) <= 4096)
    )


def _valid_agent_id(value: object) -> bool:
    return isinstance(value, str) and re.fullmatch(r"[A-Za-z0-9_.-]{1,128}", value) is not None


def _valid_agent_permissions(state: dict[str, Any]) -> bool:
    if "access" not in state and "tools" not in state:
        return "dangerousAvailable" not in state
    access, tools = state.get("access"), state.get("tools")
    available = state.get("dangerousAvailable", False)
    if type(available) is not bool or not isinstance(tools, list) or len(tools) > 64:
        return False
    if access not in _ACCESS and not (available and access == "dangerous"):
        return False
    approval = state.get("approval")
    pending = None
    if state.get("phase") == "approval":
        if (
            not isinstance(approval, dict) or not _valid_agent_id(approval.get("id"))
            or not _valid_tool_name(approval.get("name")) or not isinstance(approval.get("arguments"), str)
        ):
            return False
        pending = approval["name"]
    elif approval is not None:
        return False
    ids: set[str] = set()
    names: set[str] = set()
    for tool in tools:
        if not isinstance(tool, dict) or len(tool) != 7:
            return False
        key, name = tool.get("id"), tool.get("name")
        if not _valid_agent_id(key) or not _valid_tool_name(name) or key in ids or name in names:
            return False
        if not _valid_tool_description(tool.get("description")) or tool.get("source") not in _SOURCES:
            return False
        rule, effective, always = tool.get("rule"), tool.get("effective"), tool.get("alwaysAsk")
        if rule not in _RULES or effective not in _EFFECTIVE or type(always) is not bool:
            return False
        if always and rule == "allow":
            return False
        if access == "off" or rule == "deny":
            if effective != "deny":
                return False
        elif access == "ask" or rule == "ask" or (always and access != "dangerous"):
            if effective != "ask":
                return False
        elif access == "dangerous" and not always:
            if effective != "allow":
                return False
        elif effective == "deny" or rule not in ("default", effective):
            return False
        if name == pending and effective == "ask":
            pending = None
        ids.add(key)
        names.add(name)
    return pending is None


def _check_tool_keys(value: object) -> None:
    if isinstance(value, dict):
        for key, child in value.items():
            if not isinstance(key, str):
                raise ValueError("Expected string keys in tool JSON")
            _check_tool_keys(child)
    elif isinstance(value, (list, tuple)):
        for child in value:
            _check_tool_keys(child)


def _tool_json(value: object) -> str:
    # The encoder detects cycles, but silently converts numeric keys to strings.
    text = json.dumps(value, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
    if len(text) <= _TOOL_BYTES:
        _check_tool_keys(value)
    return text


def _view_error(error: str) -> str:
    if (not isinstance(error, str) or not error or error.isspace()
            or len(error) > _TOOL_BYTES or len(error.encode("utf-8")) > _TOOL_BYTES):
        raise ValueError("Expected a nonblank viewport error of at most 64 KiB")
    return error


def _finite_number(value: str) -> float:
    number = float(value)
    if not math.isfinite(number):
        raise ValueError("Expected a finite number")
    return number


def _execute_agent_tool(execute: AgentToolCallback, arguments: object, approval: bool) -> tuple[bool, str]:
    limit = _TOOL_BYTES if approval else 1024 * 1024
    try:
        if not isinstance(arguments, str) or len(arguments.encode("utf-8")) > limit:
            return False, "Invalid tool arguments"
        args = json.loads(arguments, parse_float=_finite_number, parse_constant=_finite_number)
        if not isinstance(args, dict):
            return False, "Tool arguments must be a JSON object"
    except (ValueError, RecursionError):
        return False, "Invalid tool arguments"

    # Nothing from a Python exception (including its message) may reach the provider.
    try:
        result = execute(args)
        if inspect.iscoroutine(result):
            result.close()
            return False, "Expected a synchronous tool callback"
        text = result if isinstance(result, str) else _tool_json(result)
        if len(text) > _TOOL_BYTES or len(text.encode("utf-8")) > _TOOL_BYTES:
            return False, "Tool result exceeds 64 KiB"
        return True, text
    except BaseException:
        return False, "Tool callback failed"


def _image_urls(images: Sequence[bytes | str]) -> list[str]:
    if isinstance(images, (str, bytes)) or len(images) > 4:
        raise ValueError("Pass a sequence of up to four PNG or JPEG images")
    urls: list[str] = []
    size = 0
    for image in images:
        if isinstance(image, bytes):
            if image.startswith(b"\x89PNG\r\n\x1a\n"):
                mime = "image/png"
            elif image.startswith(b"\xff\xd8\xff"):
                mime = "image/jpeg"
            else:
                raise ValueError("Expected PNG or JPEG image bytes")
            size += len(image)
        elif isinstance(image, str) and image.startswith(("data:image/png;base64,", "data:image/jpeg;base64,")):
            length = len(image) - image.index(",") - 1
            if not length or length % 4:
                raise ValueError("Expected a base64-encoded PNG or JPEG")
            padding = 2 if image.endswith("==") else 1 if image.endswith("=") else 0
            size += length // 4 * 3 - padding
        else:
            raise ValueError("Expected PNG or JPEG bytes or a base64 data URL, not a file path")
        if size > 8 * 1024 * 1024:
            raise ValueError("Images exceed 8 MiB in total")
        if isinstance(image, bytes):
            image = f"data:{mime};base64," + base64.b64encode(image).decode("ascii")
        urls.append(image)
    return urls


class AgentApi:
    """One session's assistant. Commands are asynchronous; read snapshots for progress and approvals."""

    def __init__(self, backend: EmbeddedBackend | RemoteBackend) -> None:
        self._backend = backend

    def snapshot(self) -> AgentSnapshot | None:
        """Return an independent wire-format snapshot, or None if not enabled or shared."""
        return self._backend.agent_snapshot()

    def wait_for_update(self, after: int | AgentSnapshot, timeout: float = 5.0) -> AgentSnapshot | None:
        """Wait for a newer revision, or None on timeout or disconnect.

        Pass the previous snapshot rather than its revision to also detect remote command
        refusals, which can change the status without advancing the session revision.
        """
        return self._backend.agent_snapshot(after, timeout)

    def _view_host(self) -> EmbeddedBackend:
        from ._backend import EmbeddedBackend  # noqa: PLC0415

        if not isinstance(self._backend, EmbeddedBackend):
            raise RuntimeError("Only the embedded host can fulfill camera and render requests")
        return self._backend

    def pending_viewport_command(self) -> AgentViewportCommand | None:
        """Return a copy of the embedded host's authorized camera request, or None.

        Check the active view and, before applying deferred work, recheck the
        pending call_id. Move only that camera, never the document or selection.
        Complete or fail the request once. Keep its ID private to the host.
        """
        return self._view_host().pending_viewport_command()

    def complete_viewport_command(self, call_id: str, state: dict[str, Any]) -> None:
        """Report the resulting camera state as a provider-safe JSON object (at most 64 KiB).

        Omit labels, paths and private metadata. Stale request IDs are ignored.
        """
        host = self._view_host()
        if not isinstance(state, dict):
            raise ValueError("Expected a viewport state JSON object")
        try:
            payload = _tool_json(state)
        except (TypeError, ValueError, RecursionError) as error:
            raise ValueError("Expected finite JSON viewport state with string keys") from error
        if len(payload) > _TOOL_BYTES or len(payload.encode("utf-8")) > _TOOL_BYTES:
            raise ValueError("Viewport state exceeds 64 KiB")
        host.viewport_command_result(call_id, payload, ok=True)

    def fail_viewport_command(self, call_id: str, error: str) -> None:
        """Give a shareable reason if the requested camera move cannot be applied."""
        self._view_host().viewport_command_result(call_id, _view_error(error), ok=False)

    def pending_project_render(self) -> str | None:
        """Return the embedded host's current authorized render ID, or None.

        With AgentOptions(render_project=True), poll from the host's render
        loop. Do not capture anything before a request, or send the ID to clients.
        """
        return self._view_host().pending_project_render()

    def project_render_overlays(self) -> bool:
        """Whether the pending capture should include visible annotations and overlays.

        Never include labels or application UI. False means a clean capture or no
        active request; check pending_project_render() before capturing a frame.
        """
        return self._view_host().project_render_overlays()

    def complete_project_render(self, call_id: str, image: bytes | str) -> None:
        """Supply the requested project viewport to the model for this turn only.

        Pass PNG or JPEG bytes or an inline base64 data URL, never a file path.
        Exclude other windows, chrome and private overlays. Use the ID returned
        by pending_project_render() for this frame, not a newer request's ID.
        Stale IDs are ignored. The four-image, 8 MiB turn limit includes both
        these renders and any images attached to the prompt.
        """
        self._view_host().project_render_result(call_id, _image_urls((image,))[0], ok=True)

    def fail_project_render(self, call_id: str, error: str) -> None:
        """Decline a pending render, e.g. if no project viewport is visible.

        Give a short, shareable reason without private paths or exception details.
        """
        self._view_host().project_render_result(call_id, _view_error(error), ok=False)

    def _permission_state(self, *, reviewing: bool = False) -> AgentSnapshot:
        state = self.snapshot()
        if state is None or "access" not in state or "tools" not in state:
            raise RuntimeError("This host does not support assistant tool permissions")
        if not reviewing and state["phase"] in ("running", "approval"):
            raise ValueError("Stop the current assistant request first")
        return state

    @staticmethod
    def _permission_tool(state: AgentSnapshot, name: str, rule: AgentToolRule) -> AgentToolInfo:
        if _valid_tool_name(name):
            for tool in state["tools"]:
                if tool["name"] == name:
                    if rule == "allow" and tool["alwaysAsk"]:
                        raise ValueError("This tool cannot receive a session grant")
                    return tool
        raise ValueError("Unknown assistant tool")

    def set_access(self, access: AgentAccessSetting) -> None:
        """Set shared session access while idle: standard, ask on each call, or off (chat only).

        Each exits dangerous mode and preserves individual rules. Denied tools stay blocked.
        """
        if not isinstance(access, str) or access not in _ACCESS:
            raise ValueError("Expected 'standard', 'ask' or 'off' for assistant tool access")
        self._permission_state()
        self._backend.agent_command({"op": "access", "access": access})

    def dangerously_skip_permissions(self) -> None:
        """Skip ordinary approvals for current and future eligible tools, including SDK callbacks.

        Tools may edit the project or disclose data without review. This requires
        explicit host opt-in and applies across all conversations and authenticated
        clients in this session only. Host limits and explicit ask/deny rules remain.
        Use set_access("standard") to restore approvals without clearing rules.
        """
        if self._permission_state().get("dangerousAvailable") is not True:
            raise RuntimeError("Dangerous assistant access is not available on this host")
        self._backend.agent_command({"op": "dangerouslySkipPermissions"})

    def set_tool_permission(self, name: str, rule: AgentToolRule) -> None:
        """Set default, ask, allow or deny on the current registration while idle.

        Only allow tools you trust to run without further review. Changes apply to
        this session, across conversations and connected clients.
        """
        if not isinstance(rule, str) or rule not in _RULES:
            raise ValueError("Expected 'default', 'ask', 'allow' or 'deny' for a tool rule")
        tool = self._permission_tool(self._permission_state(), name, rule)
        self._backend.agent_command({"op": "permission", "tool": tool["id"], "rule": rule})

    def reset_permissions(self) -> None:
        """Restore standard access and every tool's registration default while idle."""
        self._permission_state()
        self._backend.agent_command({"op": "resetPermissions"})

    def allow_for_session(self, approval: str) -> None:
        """Approve the reviewed request and allow this registration for the session in standard mode."""
        state = self._permission_state(reviewing=True)
        pending = state.get("approval")
        if (not _valid_agent_id(approval) or state["phase"] != "approval"
                or not isinstance(pending, dict) or pending.get("id") != approval):
            raise ValueError("This approval is no longer pending")
        if state["access"] != "standard":
            raise ValueError("Allow for session requires standard tool access")
        self._permission_tool(state, pending["name"], "allow")
        self._backend.agent_command({"op": "allow", "approval": approval})

    def register_tool(
        self,
        name: str,
        description: str,
        schema: dict[str, Any],
        execute: AgentToolCallback,
        *,
        approval: bool = True,
    ) -> Callable[[], None]:
        """Register a synchronous callback and return an idempotent unregister function.

        Validate the argument object in the callback. Return text or finite JSON data
        (at most 64 KiB encoded). Approval is the registration default; disable it
        only for trusted read-only tools. Session permissions may override it.
        Embedded callbacks run on the session thread; remote callbacks run locally on
        a worker and require a server started with share_agent=True, share_agent_tools=True
        and an auth_token. On hosts with tool permissions, the registration is visible
        in snapshot()["tools"] on return. Re-registering a name starts with fresh rules.
        """
        if not _valid_tool_name(name):
            raise ValueError("Expected a tool name of 1–64 ASCII letters, digits, underscores or hyphens")
        if not _valid_tool_description(description):
            raise ValueError("Expected a nonblank tool description of at most 4096 UTF-8 bytes")
        if not isinstance(schema, dict) or schema.get("type") != "object":
            raise ValueError("Expected a tool schema with type 'object'")
        if not callable(execute) or inspect.iscoroutinefunction(execute) or inspect.iscoroutinefunction(execute.__call__):
            raise TypeError("Expected a synchronous callable for execute")
        if type(approval) is not bool:
            raise TypeError("Expected a boolean for approval")
        try:
            encoded = _tool_json(schema)
        except (TypeError, ValueError, RecursionError) as error:
            raise ValueError("Expected a finite JSON tool schema") from error
        if len(encoded.encode("utf-8")) > _TOOL_BYTES:
            raise ValueError("Tool schema exceeds 64 KiB")
        return self._backend.register_agent_tool(name, description, encoded, execute, approval)

    def configure(self, provider: str, model: str = "") -> None:
        self._backend.agent_command({"op": "configure", "provider": provider, "model": model})

    def send(self, text: str, *, selection: bool = False, images: Sequence[bytes | str] = ()) -> None:
        """Send a prompt, optionally including the selection and explicit PNG/JPEG bytes or data URLs."""
        if not text.strip() or len(text.encode("utf-8")) > 65536:
            raise ValueError("Expected a nonblank prompt of at most 65536 UTF-8 bytes")
        self._backend.agent_command({"op": "send", "text": text, "selection": selection, "images": _image_urls(images)})

    def new(self) -> None:
        self._backend.agent_command({"op": "new"})

    def branch(self) -> None:
        self._backend.agent_command({"op": "branch"})

    def switch(self, conversation: str) -> None:
        self._backend.agent_command({"op": "switch", "conversation": conversation})

    def status(self) -> None:
        """Ask the selected provider to refresh account status and available models."""
        self._backend.agent_command({"op": "status"})

    def login(self) -> None:
        self._backend.agent_command({"op": "login"})

    def logout(self) -> None:
        self._backend.agent_command({"op": "logout"})

    def cancel(self) -> None:
        self._backend.agent_command({"op": "cancel"})

    def approve(self, approval: str) -> None:
        """Approve only the request whose id and arguments you reviewed in the snapshot."""
        self._backend.agent_command({"op": "approve", "approval": approval})

    def reject(self, approval: str) -> None:
        self._backend.agent_command({"op": "reject", "approval": approval})

    def undo(self) -> None:
        """Undo the last eligible assistant edit, not an unrelated session edit."""
        self._backend.agent_command({"op": "undo"})
