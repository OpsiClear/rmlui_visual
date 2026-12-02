"""Module, app, image-viewer, and shared-state protocol messages."""

from __future__ import annotations

import dataclasses
from typing import Any, ClassVar, Literal, override

from .core import Message

# =============================================================================
# Module System Messages
# =============================================================================


@dataclasses.dataclass
class ModuleStateUpdateMessage(Message):
    """Server -> client message to update module state.

    Sent when a module's state changes and needs to be synchronized
    with connected clients.
    """

    module_id: str
    """ID of the module whose state is being updated."""
    state: dict[str, Any]
    """Serialized module state as a dictionary."""

    @override
    def redundancy_key(self) -> str:
        return f"ModuleStateUpdate-{self.module_id}"


@dataclasses.dataclass
class ModuleActionMessage(Message):
    """Client -> server message to dispatch an action to a module.

    Allows clients to trigger behavior in server-side modules.
    """

    module_id: str
    """ID of the target module."""
    action: str
    """Name of the action to dispatch."""
    payload: dict[str, Any]
    """Action payload data."""

    @override
    def redundancy_key(self) -> str | None:
        # Event-style message — never deduplicate (each action dispatch is unique).
        return None


@dataclasses.dataclass
class ModuleRegisterMessage(Message):
    """Server -> client message to register available modules.

    Sent on client connection to inform the client about available modules.
    """

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    modules: tuple[dict[str, Any], ...]
    """Tuple of module info dictionaries with module_id, display_name, version, enabled."""


@dataclasses.dataclass
class ModuleEnableMessage(Message):
    """Server -> client message to enable/disable a module."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("module_id",)

    module_id: str
    """ID of the module to enable/disable."""
    enabled: bool
    """Whether the module should be enabled."""


# =============================================================================
# App System Messages
# =============================================================================


@dataclasses.dataclass
class AppRegisterMessage(Message):
    """Server -> client message to register available apps.

    Sent on client connection to inform the client about available apps.
    """

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    apps: tuple[dict[str, Any], ...]
    """Tuple of app info dictionaries with app_id, display_name, version, dependencies."""


@dataclasses.dataclass
class AppEnableMessage(Message):
    """Server -> client message to enable/disable an app."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("app_id",)

    app_id: str
    """ID of the app to enable/disable."""
    enabled: bool
    """Whether the app should be enabled."""


@dataclasses.dataclass
class AppConfigMessage(Message):
    """Server -> client message to send app configuration.

    Sent when an app's configuration is updated.
    """

    app_id: str
    """ID of the app."""
    config: dict[str, Any]
    """App configuration data."""

    @override
    def redundancy_key(self) -> str:
        return f"AppConfig-{self.app_id}"


# =============================================================================
# Image Viewer App Messages
# =============================================================================


@dataclasses.dataclass
class ImageViewerImageInfo:
    """Metadata for a single image in the viewer."""

    uuid: str
    """Unique identifier for this image."""
    name: str
    """Display name for the image."""
    source: Literal["file", "api"]
    """Whether image came from filesystem or Python API."""
    path: str | None
    """File path if from filesystem, None otherwise."""
    width: int
    """Image width in pixels."""
    height: int
    """Image height in pixels."""
    channels: int
    """Number of color channels."""
    file_size: int | None
    """File size in bytes, if from filesystem."""


@dataclasses.dataclass
class ImageViewerShowMessage(Message):
    """Server -> client: Display an image in the viewer."""

    viewer_uuid: str
    """Unique ID for the viewer instance."""
    image_uuid: str
    """Unique ID for this image."""
    label: str | None
    """Optional label for the image."""
    _format: Literal["jpeg", "png"]
    """Image encoding format."""
    _data: bytes | None
    """Binary image data (None if using chunked transfer)."""
    transfer_uuid: str | None
    """UUID for chunked transfer if _data is None."""
    width: int
    """Image width in pixels."""
    height: int
    """Image height in pixels."""
    metadata: dict[str, Any] | None
    """Image metadata (EXIF, custom data, etc.)."""
    enable_zoom: bool
    """Whether zoom/pan controls are enabled."""
    enable_metadata: bool
    """Whether to show metadata panel."""

    @override
    def redundancy_key(self) -> str:
        return f"ImageViewerShow-{self.viewer_uuid}-{self.image_uuid}"


@dataclasses.dataclass
class ImageViewerUpdateMessage(Message):
    """Server -> client: Update properties of an existing image."""

    viewer_uuid: str
    """Viewer instance UUID."""
    image_uuid: str
    """Image UUID to update."""
    updates: dict[str, Any]
    """Fields to update (label, zoom, pan, etc.)."""

    @override
    def redundancy_key(self) -> str:
        return f"ImageViewerUpdate-{self.viewer_uuid}-{self.image_uuid}"


@dataclasses.dataclass
class ImageViewerRemoveMessage(Message):
    """Server -> client: Remove an image from the viewer."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("viewer_uuid", "image_uuid")

    viewer_uuid: str
    """Viewer instance UUID."""
    image_uuid: str
    """Image UUID to remove."""


@dataclasses.dataclass
class ImageViewerSetActiveMessage(Message):
    """Server -> client: Set the active/displayed image."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("viewer_uuid",)

    viewer_uuid: str
    """Viewer instance UUID."""
    image_uuid: str
    """Image UUID to set as active."""


@dataclasses.dataclass
class ImageViewerCompareMessage(Message):
    """Server -> client: Set up comparison view."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("viewer_uuid",)

    viewer_uuid: str
    """Viewer instance UUID."""
    comparison_uuid: str
    """Unique ID for this comparison view."""
    image_uuids: tuple[str, ...]
    """UUIDs of images to compare."""
    mode: Literal["side_by_side", "overlay", "swipe", "grid"]
    """Comparison mode."""
    sync_zoom: bool
    """Whether to sync zoom/pan across images."""
    labels: tuple[str, ...] | None
    """Optional labels for each image."""


@dataclasses.dataclass
class ImageViewerHistogramMessage(Message):
    """Server -> client: Histogram data for an image."""

    viewer_uuid: str
    """Viewer instance UUID."""
    image_uuid: str
    """Image UUID this histogram is for."""
    histograms: dict[str, tuple[float, ...]]
    """Channel histograms: {'r': (...), 'g': (...), 'b': (...), 'luminance': (...)}."""
    bins: int
    """Number of histogram bins."""

    @override
    def redundancy_key(self) -> str:
        return f"ImageViewerHistogram-{self.viewer_uuid}-{self.image_uuid}"


@dataclasses.dataclass
class ImageViewerZoomMessage(Message):
    """Client <-> server: Sync zoom/pan state."""

    viewer_uuid: str
    """Viewer instance UUID."""
    image_uuid: str
    """Image UUID."""
    zoom_level: float
    """Zoom level (1.0 = 100%)."""
    pan_x: float
    """Pan offset X (normalized -1 to 1)."""
    pan_y: float
    """Pan offset Y (normalized -1 to 1)."""

    @override
    def redundancy_key(self) -> str:
        return f"ImageViewerZoom-{self.viewer_uuid}-{self.image_uuid}"


@dataclasses.dataclass
class ImageViewerEditMessage(Message):
    """Client -> server: Request an image edit operation."""

    _redundancy_disabled: ClassVar[bool] = True

    viewer_uuid: str
    """Viewer instance UUID."""
    image_uuid: str
    """Image UUID to edit."""
    operation: str
    """Edit operation: rotate, flip_h, flip_v, crop, brightness, contrast, etc."""
    params: dict[str, Any]
    """Operation parameters."""


@dataclasses.dataclass
class ImageViewerExportMessage(Message):
    """Client -> server: Request to export/save an image."""

    _redundancy_disabled: ClassVar[bool] = True

    viewer_uuid: str
    """Viewer instance UUID."""
    image_uuid: str
    """Image UUID to export."""
    format: Literal["png", "jpeg", "webp"]
    """Export format."""
    quality: int | None
    """Quality for lossy formats (1-100)."""
    include_edits: bool
    """Whether to include pending edits."""


@dataclasses.dataclass
class ImageViewerConfigMessage(Message):
    """Server -> client: Send viewer configuration."""

    viewer_uuid: str
    """Viewer instance UUID."""
    enable_editing: bool
    """Whether editing features are enabled."""
    enable_export: bool
    """Whether export functionality is enabled."""
    enable_histogram: bool
    """Whether histogram display is enabled."""
    enable_metadata: bool
    """Whether metadata panel is enabled."""
    enable_comparison: bool
    """Whether comparison mode is enabled."""
    supported_formats: tuple[str, ...]
    """Supported image file extensions."""

    @override
    def redundancy_key(self) -> str:
        return f"ImageViewerConfig-{self.viewer_uuid}"


# =============================================================================
# Shared State Messages
# =============================================================================


@dataclasses.dataclass
class SharedStateUpdateMessage(Message):
    """Server -> All clients: authoritative state snapshot or removal.

    When ``state`` is a dict, carries the full current state.
    When ``state`` is None, signals that this shared state was removed.
    Redundancy key dedup ensures only one entry per state_id in the buffer.
    """

    state_id: str
    """Unique identifier for this shared state instance."""
    state: dict[str, Any] | None
    """Full state dict, or None to signal removal."""

    @override
    def redundancy_key(self) -> str:
        return f"SharedStateUpdateMessage-{self.state_id}"


@dataclasses.dataclass
class SharedStateProposeMessage(Message):
    """Client -> Server: propose field changes to a shared state.

    The server validates, applies, and rebroadcasts as
    SharedStateUpdateMessage.
    """

    state_id: str
    """Unique identifier for the target shared state."""
    updates: dict[str, Any]
    """Mapping from field name to proposed new value."""

    @override
    def redundancy_key(self) -> str | None:
        return None
