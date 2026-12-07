"""Timeline and animation protocol messages."""

from __future__ import annotations

import dataclasses
from typing import Literal, override

from .core import Message


@dataclasses.dataclass
class TimelineConfigMessage(Message):
    """Server -> client: configure the timeline bar."""

    duration: float
    fps: float
    loop: bool
    speed: float
    visible: bool
    editor_mode: Literal["advanced", "camera"] = "advanced"

    @override
    def redundancy_key(self) -> str:
        return "TimelineConfig"


@dataclasses.dataclass
class TimelinePlaybackStateMessage(Message):
    """Server -> client: sync playback state."""

    playing: bool
    time: float
    speed: float

    @override
    def redundancy_key(self) -> str:
        return "TimelinePlayback"


@dataclasses.dataclass
class TimelineSeekMessage(Message):
    """Client -> server: user scrubbed to a time."""

    time: float

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class TimelinePlayPauseMessage(Message):
    """Client -> server: user toggled play/pause."""

    playing: bool

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class TimelineSetSpeedMessage(Message):
    """Client -> server: user changed the playback speed."""

    speed: float

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class TimelineSetFpsMessage(Message):
    """Client -> server: user changed the timeline FPS."""

    fps: float

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class TimelineRemoveMessage(Message):
    """Server -> client: remove the timeline bar."""

    @override
    def redundancy_key(self) -> str:
        return "TimelineConfig"


AnimationValue = (
    float | bool | str | tuple[float, float, float] | tuple[float, float, float, float]
)
AnimationInterpolation = Literal["step", "linear", "slerp", "cubic"]
AnimationOwnerKind = Literal["scene", "scene_node", "viewport"]
AnimationPropertyStatus = Literal["implemented", "reserved", "unsupported"]
AnimationValueType = Literal["float", "bool", "vec3", "quat", "color", "string"]
AnimationEditorKind = Literal[
    "number",
    "boolean",
    "string",
    "enum",
    "vec3",
    "quat",
    "color",
]
AnimationClockSource = Literal["timeline"]
AnimationSequenceApplyMode = Literal["restore", "keep", "preview_only"]
AnimationSectionLoopMode = Literal["none", "loop"]
AnimationTimeDisplayPreference = Literal["seconds", "frames", "timecode"]
AnimationChannelType = Literal[
    "scalar",
    "boolean",
    "string",
    "vec3",
    "quat",
    "color",
    "event_payload",
]


@dataclasses.dataclass
class AnimationRegistrySpecSnapshot:
    owner_kind: AnimationOwnerKind
    property_id: str
    display_name: str
    category: str
    group: str
    ui_order: float
    keyable: bool
    visible_in_editor: bool
    value_type: AnimationValueType
    editor_kind: AnimationEditorKind
    component_labels: tuple[str, ...] | None
    default_interpolation: AnimationInterpolation
    allowed_interpolations: tuple[AnimationInterpolation, ...]
    status: AnimationPropertyStatus
    capture_supported: bool
    implemented: bool
    render_affecting: bool
    subgroup: str | None = None
    read_only: bool = False
    advanced: bool = False
    unit: str | None = None
    display_mode: str | None = None
    time_display_preference: AnimationTimeDisplayPreference | None = None
    applicable_message_types: tuple[str, ...] | None = None
    enum_values: tuple[str, ...] | None = None


@dataclasses.dataclass
class AnimationBindingSnapshot:
    owner_kind: AnimationOwnerKind
    scene_id: str
    target_ref: str
    property_id: str


@dataclasses.dataclass
class AnimationKeyframeSnapshot:
    time: float
    value: AnimationValue
    interpolation: AnimationInterpolation | None


@dataclasses.dataclass
class AnimationTrackSnapshot:
    id: str
    binding: AnimationBindingSnapshot
    keyframes: tuple[AnimationKeyframeSnapshot, ...]
    enabled: bool


@dataclasses.dataclass
class AnimationClipSnapshot:
    id: str
    name: str
    duration: float
    tracks: tuple[AnimationTrackSnapshot, ...]


@dataclasses.dataclass
class AnimationTimeSettingsSnapshot:
    display_rate: float
    tick_resolution: float
    clock_source: AnimationClockSource


@dataclasses.dataclass
class AnimationBindingHandleSnapshot:
    owner_kind: AnimationOwnerKind
    target_ref: str
    property_id: str


@dataclasses.dataclass
class AnimationSequenceMarkerSnapshot:
    id: str
    time: float
    label: str


@dataclasses.dataclass
class AnimationSequenceRangeSnapshot:
    start_time: float
    end_time: float


@dataclasses.dataclass
class AnimationSectionMarkerSnapshot:
    id: str
    local_time: float
    label: str


@dataclasses.dataclass
class AnimationSectionEventSnapshot:
    id: str
    local_time: float
    event_name: str
    payload: AnimationValue | None = None


@dataclasses.dataclass
class AnimationChannelSnapshot:
    id: str
    channel_type: AnimationChannelType
    keyframes: tuple[AnimationKeyframeSnapshot, ...]


@dataclasses.dataclass
class AnimationSectionSnapshot:
    id: str
    sequence_start_time: float
    sequence_end_time: float
    source_start_time: float
    source_end_time: float
    enabled: bool
    loop_mode: AnimationSectionLoopMode
    ease_in_duration: float | None = None
    ease_out_duration: float | None = None
    blend_in_duration: float | None = None
    blend_out_duration: float | None = None
    channels: tuple[AnimationChannelSnapshot, ...] = ()
    markers: tuple[AnimationSectionMarkerSnapshot, ...] = ()
    events: tuple[AnimationSectionEventSnapshot, ...] = ()


@dataclasses.dataclass
class AnimationSequenceTrackSnapshot:
    id: str
    binding: AnimationBindingHandleSnapshot
    enabled: bool
    sections: tuple[AnimationSectionSnapshot, ...]


@dataclasses.dataclass
class AnimationCameraOutputSectionSnapshot:
    id: str
    target_kind: Literal["camera_bundle"]
    camera_bundle_id: str
    sequence_start_time: float
    sequence_end_time: float
    source_start_time: float
    source_end_time: float
    enabled: bool


@dataclasses.dataclass
class AnimationCameraOutputTrackSnapshot:
    id: str
    output_kind: Literal["viewport"]
    enabled: bool
    sections: tuple[AnimationCameraOutputSectionSnapshot, ...]


@dataclasses.dataclass
class AnimationSequenceAssetSnapshot:
    id: str
    name: str
    duration: float
    time_settings: AnimationTimeSettingsSnapshot
    tracks: tuple[AnimationSequenceTrackSnapshot, ...] = ()
    camera_output_tracks: tuple[AnimationCameraOutputTrackSnapshot, ...] = ()
    markers: tuple[AnimationSequenceMarkerSnapshot, ...] = ()
    preview_range: AnimationSequenceRangeSnapshot | None = None
    work_range: AnimationSequenceRangeSnapshot | None = None


@dataclasses.dataclass
class AnimationCameraBundleSnapshot:
    id: str
    asset_id: str
    name: str
    output_kind: Literal["viewport"]
    position_track_id: str
    wxyz_track_id: str
    fov_track_id: str
    scene_time_track_id: str | None = None


@dataclasses.dataclass
class AnimationBindingOverrideSnapshot:
    handle: AnimationBindingHandleSnapshot
    binding: AnimationBindingSnapshot


@dataclasses.dataclass
class AnimationSequenceInstanceSnapshot:
    id: str
    scene_id: str
    asset_id: str
    name: str
    enabled: bool
    speed: float
    loop: bool
    apply_mode: AnimationSequenceApplyMode
    binding_overrides: tuple[AnimationBindingOverrideSnapshot, ...] = ()


@dataclasses.dataclass
class AnimationDocumentSnapshot:
    scene_id: str
    clips: tuple[AnimationClipSnapshot, ...]
    sequence_instances: tuple[AnimationSequenceInstanceSnapshot, ...] = ()


@dataclasses.dataclass
class AnimationRegistryMessage(Message):
    """Server -> client: authoritative registry of animatable properties."""

    specs: tuple[AnimationRegistrySpecSnapshot, ...]

    @override
    def redundancy_key(self) -> str:
        return "AnimationRegistry"


@dataclasses.dataclass
class AnimationSequenceLibraryMessage(Message):
    """Server -> client: authoritative full-replacement reusable animation snapshot.

    Lifecycle semantics:
    - Create: a new canonical entity appears in `assets` or `camera_bundles`.
    - Update / rename: the same entity `id` remains present with updated fields.
    - Remove: the entity is absent from the newest snapshot.
    - Replay: this message uses one global redundancy key, so only the latest
      library snapshot survives in the persistent websocket buffer.

    There are intentionally no per-entity tombstone messages for library state.
    """

    assets: tuple[AnimationSequenceAssetSnapshot, ...]
    camera_bundles: tuple[AnimationCameraBundleSnapshot, ...] = ()

    @override
    def redundancy_key(self) -> str:
        return "AnimationSequenceLibrary"


@dataclasses.dataclass
class AnimationDocumentMessage(Message):
    """Server -> client: authoritative full-replacement animation snapshot for a scene.

    Lifecycle semantics:
    - Create: a canonical scene entity appears in `document`.
    - Update / rename: the same entity `id` remains present with updated fields.
    - Remove entity: the entity is absent from the newest `document` snapshot.
    - Remove scene document: `document=None`.
    - Replay: this message deduplicates per `scene_id`, so only the latest
      scene-local snapshot survives in the persistent websocket buffer.

    There are intentionally no per-entity tombstone messages inside a scene
    document; removal is represented by omission from the newest snapshot.
    """

    scene_id: str
    document: AnimationDocumentSnapshot | None

    @override
    def redundancy_key(self) -> str:
        scene_suffix = self.scene_id if self.scene_id else "__default__"
        return f"AnimationDocument-{scene_suffix}"


@dataclasses.dataclass
class AnimationCaptureKeyframeMessage(Message):
    """Client -> server: capture a keyframe for the active animation target."""

    scene_id: str
    owner_kind: AnimationOwnerKind
    target_ref: str
    property_id: str
    time: float
    mode: Literal["add", "overwrite"]

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationDeleteKeyframeMessage(Message):
    """Client -> server: delete an exact keyframe from the active target."""

    scene_id: str
    owner_kind: AnimationOwnerKind
    target_ref: str
    property_id: str
    time: float

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationCaptureCameraBundleKeyMessage(Message):
    """Client -> server: capture a keyframe for an authored camera bundle."""

    scene_id: str
    camera_bundle_id: str
    time: float
    mode: Literal["add", "overwrite"]
    ensure_output_asset_id: str | None = None
    ensure_output_track_id: str | None = None
    camera_position: tuple[float, float, float] | None = None
    camera_wxyz: tuple[float, float, float, float] | None = None
    camera_fov: float | None = None

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationDeleteCameraBundleKeyMessage(Message):
    """Client -> server: delete an exact keyframe from an authored camera bundle."""

    scene_id: str
    camera_bundle_id: str
    time: float

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationSetKeyframeMessage(Message):
    """Client -> server: set or overwrite an exact keyframe value."""

    scene_id: str
    owner_kind: AnimationOwnerKind
    target_ref: str
    property_id: str
    time: float
    value: AnimationValue

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationSetKeyframeInterpolationMessage(Message):
    """Client -> server: set interpolation on an exact keyframe."""

    scene_id: str
    owner_kind: AnimationOwnerKind
    target_ref: str
    property_id: str
    time: float
    interpolation: AnimationInterpolation

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationCreateSequenceSectionMessage(Message):
    """Client -> server: create a canonical sequence section."""

    scene_id: str
    asset_id: str
    track_id: str
    sequence_start_time: float
    sequence_end_time: float | None = None

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationDuplicateSequenceSectionMessage(Message):
    """Client -> server: duplicate a canonical sequence section."""

    asset_id: str
    track_id: str
    section_id: str
    sequence_start_time: float | None = None

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationSplitSequenceSectionMessage(Message):
    """Client -> server: split a canonical sequence section."""

    asset_id: str
    track_id: str
    section_id: str
    sequence_time: float

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationCreateCameraOutputSectionMessage(Message):
    """Client -> server: create a canonical camera output section."""

    asset_id: str
    track_id: str
    camera_bundle_id: str
    sequence_start_time: float
    sequence_end_time: float | None = None
    source_start_time: float = 0.0
    source_end_time: float | None = None

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationUpdateSequenceSectionMessage(Message):
    """Client -> server: update a canonical sequence section."""

    asset_id: str
    track_id: str
    section_id: str
    sequence_start_time: float | None = None
    sequence_end_time: float | None = None
    source_start_time: float | None = None
    source_end_time: float | None = None
    enabled: bool | None = None

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationUpdateCameraOutputSectionMessage(Message):
    """Client -> server: update a canonical camera output section."""

    asset_id: str
    track_id: str
    section_id: str
    camera_bundle_id: str | None = None
    sequence_start_time: float | None = None
    sequence_end_time: float | None = None
    source_start_time: float | None = None
    source_end_time: float | None = None
    enabled: bool | None = None

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationDeleteSequenceSectionMessage(Message):
    """Client -> server: delete a canonical sequence section."""

    asset_id: str
    track_id: str
    section_id: str

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationDeleteCameraOutputSectionMessage(Message):
    """Client -> server: delete a canonical camera output section."""

    asset_id: str
    track_id: str
    section_id: str

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationSetSequenceRangeMessage(Message):
    """Client -> server: set or update an authored sequence preview/work range."""

    asset_id: str
    range_kind: Literal["preview", "work"]
    start_time: float
    end_time: float

    @override
    def redundancy_key(self) -> str | None:
        return None


@dataclasses.dataclass
class AnimationClearSequenceRangeMessage(Message):
    """Client -> server: clear an authored sequence preview/work range."""

    asset_id: str
    range_kind: Literal["preview", "work"]

    @override
    def redundancy_key(self) -> str | None:
        return None
