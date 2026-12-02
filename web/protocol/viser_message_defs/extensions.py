"""Extended scene, transfer, share, and auxiliary GUI protocol messages."""

from __future__ import annotations

import dataclasses
from typing import ClassVar, Literal, override

import numpy as np
import numpy.typing as npt

from .._types import LiteralColor
from .core import Message, _CreateGuiComponentMessage, _CreateSceneNodeMessage
from .gui import GuiBaseProps, GuiButtonProps


@dataclasses.dataclass
class LineSegmentsMessage(_CreateSceneNodeMessage):
    """Message from server->client carrying line segments information."""

    props: LineSegmentsProps


@dataclasses.dataclass
class LineSegmentsProps:
    points: npt.NDArray[np.float32]
    """A numpy array of shape (N, 2, 3) containing a batched set of line
    segments."""
    line_width: float
    """Width of the lines."""
    colors: npt.NDArray[np.uint8]
    """Numpy array of shape (N, 2, 3) containing a color for each point.
    """


@dataclasses.dataclass
class CatmullRomSplineMessage(_CreateSceneNodeMessage):
    """Message from server->client carrying Catmull-Rom spline information."""

    props: CatmullRomSplineProps


@dataclasses.dataclass
class CatmullRomSplineProps:
    points: npt.NDArray[np.float32]
    """Array with shape (N, 3) defining the spline's path. Synchronized
    """
    curve_type: Literal["centripetal", "chordal", "catmullrom"]
    """Type of the curve ('centripetal', 'chordal', 'catmullrom')."""
    tension: float
    """Tension of the curve. Affects the tightness of the curve."""
    closed: bool
    """Boolean indicating if the spline is closed (forms a loop)."""
    line_width: float
    """Width of the spline line."""
    color: tuple[int, int, int]
    """Color of the spline as RGB integers."""
    segments: int | None
    """Number of segments to divide the spline into."""


@dataclasses.dataclass
class CubicBezierSplineMessage(_CreateSceneNodeMessage):
    """Message from server->client carrying Cubic Bezier spline information."""

    props: CubicBezierSplineProps


@dataclasses.dataclass
class CubicBezierSplineProps:
    points: npt.NDArray[np.float32]
    """Array of shape (N, 3) defining the spline's key points. Synchronized
    """
    control_points: npt.NDArray[np.float32]
    """Array of shape (2*N-2, 3) defining control points for Bezier curve shaping."""
    line_width: float
    """Width of the spline line."""
    color: tuple[int, int, int]
    """Color of the spline as RGB integers."""
    segments: int | None
    """Number of segments to divide the spline into."""


@dataclasses.dataclass
class GaussianSplatsMessage(_CreateSceneNodeMessage):
    """Message from server->client carrying splattable Gaussians."""

    props: GaussianSplatsProps


@dataclasses.dataclass
class GaussianSplatsProps:
    centers: npt.NDArray[np.float32]
    """Gaussian centers as float32. Flattened (N*3,)."""
    scales: npt.NDArray[np.float32]
    """Gaussian scales as float32. Flattened (N*3,)."""
    wxyzs: npt.NDArray[np.float32]
    """Gaussian rotation quaternions (w,x,y,z) as float32. Flattened (N*4,)."""
    rgbs: npt.NDArray[np.uint8]
    """Gaussian RGB colors as uint8. Flattened (N*3,)."""
    opacities: npt.NDArray[np.uint8]
    """Gaussian opacities as uint8. Flattened (N,)."""


@dataclasses.dataclass
class GetRenderRequestMessage(Message):
    """Message from server->client requesting a render from a specified camera
    pose."""

    _redundancy_disabled: ClassVar[bool] = True

    format: Literal["image/jpeg", "image/png"]
    height: int
    width: int
    quality: int

    wxyz: tuple[float, float, float, float]
    position: tuple[float, float, float]
    fov: float


@dataclasses.dataclass
class GetRenderResponseMessage(Message):
    """Message from client->server carrying a render."""

    _redundancy_disabled: ClassVar[bool] = True

    payload: bytes


@dataclasses.dataclass
class FileTransferStartUpload(Message):
    """Signal that a file is about to be sent.

    This message is used to upload files from clients to the server.
    """

    source_component_uuid: str
    transfer_uuid: str
    filename: str
    mime_type: str
    part_count: int
    size_bytes: int

    @override
    def redundancy_key(self) -> str:
        return type(self).__name__ + "-" + self.transfer_uuid


@dataclasses.dataclass
class FileTransferStartDownload(Message):
    """Signal that a file is about to be sent.

    This message is used to send files to clients from the server.
    """

    save_immediately: bool
    transfer_uuid: str
    filename: str
    mime_type: str
    part_count: int
    size_bytes: int

    @override
    def redundancy_key(self) -> str:
        return type(self).__name__ + "-" + self.transfer_uuid


@dataclasses.dataclass
class FileTransferPart(Message):
    """Send a file for clients to download or upload files from client."""

    source_component_uuid: str | None
    transfer_uuid: str
    part_index: int
    content: bytes

    @override
    def redundancy_key(self) -> str:
        return (
            type(self).__name__ + "-" + self.transfer_uuid + "-" + str(self.part_index)
        )


@dataclasses.dataclass
class FileTransferPartAck(Message):
    """Send a file for clients to download or upload files from client."""

    source_component_uuid: str | None
    transfer_uuid: str
    transferred_bytes: int
    total_bytes: int

    @override
    def redundancy_key(self) -> str:
        return (
            type(self).__name__
            + "-"
            + self.transfer_uuid
            + "-"
            + str(self.transferred_bytes)
        )


@dataclasses.dataclass
class ShareUrlRequest(Message):
    """Message from client->server to connect to the share URL server."""

    _redundancy_disabled: ClassVar[bool] = True


@dataclasses.dataclass
class ShareUrlUpdated(Message):
    """Message from server->client to indicate that the share URL has been updated."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    share_url: str | None


@dataclasses.dataclass
class ShareUrlDisconnect(Message):
    """Message from client->server to disconnect from the share URL server."""

    _redundancy_disabled: ClassVar[bool] = True

    label: str | None


@dataclasses.dataclass
class SetGuiPanelLabelMessage(Message):
    """Message from server->client to set the label of the GUI panel."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    label: str | None


@dataclasses.dataclass
class GuiLabelProps:
    order: float
    """Order value for arranging GUI elements."""
    visible: bool
    """Visibility state of the element."""
    color: LiteralColor | tuple[int, int, int] | None
    """Color of the label."""
    _icon_name: str | None
    """(Private) HTML string for the icon to be displayed on the label."""


@dataclasses.dataclass
class GuiLabelMessage(_CreateGuiComponentMessage):
    value: str
    container_uuid: str
    props: GuiLabelProps


@dataclasses.dataclass
class GuiStatusMessage(_CreateGuiComponentMessage):
    value: bool
    container_uuid: str
    props: GuiButtonProps


@dataclasses.dataclass
class GuiToolbarButtonProps(GuiBaseProps):
    """Props for toolbar buttons in the sidebar panel header."""

    color: LiteralColor | tuple[int, int, int] | None
    """Color of the button."""
    _icon_name: str | None
    """(Private) HTML string for the icon to be displayed on the button."""
    priority: int
    """Priority for ordering buttons (lower = earlier in row)."""
    linked_container_uuid: str | None
    """Optional UUID of a container to show as a panel when this button is clicked."""
    panel_title: str | None
    """Optional title to display in the panel header."""


@dataclasses.dataclass
class GuiToolbarButtonMessage(_CreateGuiComponentMessage):
    """Message to add a button to the sidebar panel header toolbar."""

    value: bool
    container_uuid: str
    props: GuiToolbarButtonProps


@dataclasses.dataclass
class GuiRemoveToolbarButtonMessage(Message):
    """Message to remove a toolbar button."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("uuid",)

    uuid: str


@dataclasses.dataclass
class GuiSeparatorProps:
    """Props for separator/divider elements."""

    order: float
    """Order value for arranging GUI elements."""
    visible: bool
    """Visibility state of the separator."""


@dataclasses.dataclass
class GuiSeparatorMessage(_CreateGuiComponentMessage):
    """Message to add a visual separator/divider to the GUI."""

    container_uuid: str
    props: GuiSeparatorProps


@dataclasses.dataclass
class GuiLogProps:
    """Props for log/console output elements."""

    order: float
    """Order value for arranging GUI elements."""
    visible: bool
    """Visibility state of the log."""
    max_lines: int
    """Maximum number of lines to display (older lines are removed)."""
    auto_scroll: bool
    """Whether to automatically scroll to the bottom when new content is added."""
    max_height: int
    """Maximum height of the log widget in pixels."""


@dataclasses.dataclass
class GuiLogMessage(_CreateGuiComponentMessage):
    """Message to add a log/console output widget to the GUI."""

    container_uuid: str
    props: GuiLogProps


@dataclasses.dataclass
class GuiLogUpdateMessage(Message):
    """Message to append content to a log widget."""

    uuid: str
    """UUID of the log widget to update."""
    content: str
    """Content to append to the log."""

    @override
    def redundancy_key(self) -> str | None:
        # Each log update is unique, don't deduplicate
        return None


@dataclasses.dataclass
class GuiLogClearMessage(Message):
    """Message to clear all content from a log widget."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("uuid",)

    uuid: str
    """UUID of the log widget to clear."""
