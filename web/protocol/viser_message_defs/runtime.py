"""General runtime protocol messages."""

from __future__ import annotations

import dataclasses
from typing import ClassVar, Literal

from .._types import LiteralColor
from .core import Message


@dataclasses.dataclass
class RunJavascriptMessage(Message):
    """Message for running some arbitrary Javascript on the client.
    We use this to set up the Plotly.js package, via the plotly.min.js source
    code."""

    # Each invocation is a distinct side effect (e.g. running a snippet), so
    # we opt out of deduplication entirely. The base `Message.get_redundancy_key`
    # caches its first result, so returning a fresh uuid here would silently
    # collapse subsequent messages onto the cached key; declaring
    # `_redundancy_disabled = True` is the canonical opt-out (see
    # `viser/_message_defs/core.py:Message.redundancy_key`).
    _redundancy_disabled: ClassVar[bool] = True

    source: str


@dataclasses.dataclass
class NotificationMessage(Message):
    """Notification message."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("uuid",)

    mode: Literal["show", "update"]
    uuid: str
    props: NotificationProps


@dataclasses.dataclass
class NotificationProps:
    title: str
    """Title of the notification."""
    body: str
    """Body text of the notification."""
    loading: bool
    """Whether to show a loading indicator."""
    with_close_button: bool
    """Whether to show a close button."""
    auto_close_seconds: float | None
    """Time in seconds after which the notification should auto-close, or
    False to disable auto-close."""
    color: LiteralColor | tuple[int, int, int] | None
    """Color of the notification."""


@dataclasses.dataclass
class RemoveNotificationMessage(Message):
    """Remove a specific notification."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("uuid",)

    uuid: str


@dataclasses.dataclass
class ViewerCameraMessage(Message):
    """Message for a posed viewer camera.
    Pose is in the form T_world_camera, OpenCV convention, +Z forward.
    """

    _redundancy_disabled: ClassVar[bool] = True

    wxyz: tuple[float, float, float, float]
    position: tuple[float, float, float]
    fov: float
    zoom: float
    near: float
    far: float
    image_height: int
    image_width: int
