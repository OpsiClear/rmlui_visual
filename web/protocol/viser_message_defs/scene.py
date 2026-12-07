"""Scene-node, camera, interaction, and transform protocol messages."""

from __future__ import annotations

import dataclasses
from typing import ClassVar, Literal, override

import numpy as np
import numpy.typing as npt

from .core import LabelAnchor, Message, _CreateSceneNodeMessage

# The list of scene pointer events supported by the viser frontend.
ScenePointerEventType = Literal[
    "click",
    "double_click",
    "right_click",
    "rect-select",
    "polygon-select",
    "paint-select",
]


@dataclasses.dataclass
class ScenePointerMessage(Message):
    """Message for a raycast-like pointer in the scene.

    Event types:
    - "click": Single click event. screen_pos contains one (x, y) coordinate.
    - "double_click": Double click event. screen_pos contains one (x, y) coordinate.
    - "right_click": Right click event. screen_pos contains one (x, y) coordinate.
    - "rect-select": Rectangle selection. screen_pos contains two (x, y) coordinates
      for the min and max corners.
    - "polygon-select": Polygon selection. screen_pos contains N (x, y) coordinates
      defining the polygon vertices in order.
    - "paint-select": Paint brush selection. screen_pos contains N (x, y) coordinates
      defining the painted path.

    origin is the viewing camera position, in world coordinates.
    direction is the vector if a ray is projected from the camera through the
    clicked pixel (only for click events).
    """

    _redundancy_disabled: ClassVar[bool] = True

    event_type: ScenePointerEventType
    ray_origin: tuple[float, float, float] | None
    ray_direction: tuple[float, float, float] | None
    screen_pos: tuple[tuple[float, float], ...]
    """Screen positions in OpenCV image coordinates (0 to 1).
    (0, 0) is upper-left, (1, 1) is bottom-right.
    - For "click": single (x, y) point
    - For "rect-select": two (x, y) points (min and max corners)
    - For "polygon-select": N (x, y) points defining polygon vertices
    - For "paint-select": N (x, y) points defining the painted path
    """
    brush_size: int | None = None
    """Brush size in pixels for paint-select events."""
    ctrl_key: bool = False
    """Whether the Ctrl key was held."""
    shift_key: bool = False
    """Whether the Shift key was held."""
    alt_key: bool = False
    """Whether the Alt key was held."""
    meta_key: bool = False
    """Whether the Meta (Cmd on Mac) key was held."""
    cancelled: bool = False
    """If True, the user cancelled the selection (e.g., right-click).
    The server should exit the selection mode when this is received."""


@dataclasses.dataclass
class ScenePointerEnableMessage(Message):
    """Message to enable/disable scene click events."""

    enable: bool
    event_type: ScenePointerEventType
    polygon_mode: Literal["discrete", "continuous"] = "discrete"
    brush_size: int = 20
    brush_color: str = "#228be6"
    """Brush color for paint-select mode (CSS color string)."""

    @override
    def redundancy_key(self) -> str:
        return (
            type(self).__name__ + "-" + self.event_type + "-" + str(self.enable).lower()
        )


@dataclasses.dataclass
class KeyboardEventMessage(Message):
    """Message sent from frontend to backend when a keyboard event occurs."""

    _redundancy_disabled: ClassVar[bool] = True

    key: str
    """The key that was pressed (e.g., 'Enter', 'Escape', 'Space', 'KeyA')."""
    code: str
    """The physical key code (e.g., 'Enter', 'Escape', 'Space', 'KeyA')."""
    ctrl_key: bool = False
    """Whether the Ctrl key was held."""
    shift_key: bool = False
    """Whether the Shift key was held."""
    alt_key: bool = False
    """Whether the Alt key was held."""
    meta_key: bool = False
    """Whether the Meta (Cmd on Mac) key was held."""
    repeat: bool = False
    """Whether this is a repeat keypress."""


@dataclasses.dataclass
class KeyboardEnableMessage(Message):
    """Message to enable/disable keyboard event listening."""

    enable: bool
    key: str | None = None
    """Optional specific key to listen for. If None, listens for all keys."""

    @override
    def redundancy_key(self) -> str:
        key_str = self.key if self.key is not None else "all"
        return type(self).__name__ + "-" + key_str + "-" + str(self.enable).lower()


@dataclasses.dataclass
class CameraFrustumMessage(_CreateSceneNodeMessage):
    """Variant of CameraMessage used for visualizing camera frustums.

    OpenCV convention, +Z forward."""

    props: CameraFrustumProps


@dataclasses.dataclass
class CameraFrustumProps:
    fov: float
    """Field of view of the camera (in radians). """
    aspect: float
    """Aspect ratio of the camera (width over height). Synchronized
    """
    scale: float
    """Scale factor for the size of the frustum. """
    line_width: float
    """Width of the frustum lines."""
    color: tuple[int, int, int]
    """Color of the frustum as RGB integers. """
    _format: Literal["jpeg", "png"]
    """Format of the provided image ('jpeg' or 'png'). Synchronized
    """
    _image_data: bytes | None
    """Optional image to be displayed on the frustum. Synchronized
    """
    cast_shadow: bool
    """Whether or not to cast shadows. """
    receive_shadow: bool | float
    """Whether to receive shadows. If True, receives shadows normally. If
    False, no shadows. If a float (0-1), shadows are rendered with a fixed
    opacity regardless of lighting conditions. """
    variant: Literal["wireframe", "filled"] = "wireframe"
    """Variant of the frustum visualization. 'wireframe' shows lines only,
    'filled' adds semi-transparent faces. """
    image_position: Literal["far", "tip"] = "far"
    """Position of the image on the frustum. 'far' places the image on the
    far plane (traditional), 'tip' places it at the camera origin. """


@dataclasses.dataclass
class BatchedCameraFrustumsMessage(_CreateSceneNodeMessage):
    """Batched camera frustums message for efficient rendering of many frustums.

    Uses instanced rendering internally. For scenarios with 100+ frustums,
    this is significantly more efficient than individual CameraFrustumMessage.

    Positions and orientations follow OpenCV convention (+Z forward) and use
    `T_parent_local` convention for transforms."""

    props: BatchedCameraFrustumsProps


@dataclasses.dataclass
class BatchedCameraFrustumsProps:
    batched_wxyzs: npt.NDArray[np.float32]
    """Float array of shape (N,4) representing quaternion rotations (wxyz convention).
    """
    batched_positions: npt.NDArray[np.float32]
    """Float array of shape (N,3) representing positions. Synchronized
    """
    batched_colors: npt.NDArray[np.uint8]
    """Uint8 array of shape (N,3) or (3,) representing RGB colors per frustum
    or a single shared color. Synchronized
    """
    fov: float
    """Shared field of view for all frustums (in radians). Used when batched_fovs is None.
    """
    aspect: float
    """Shared aspect ratio for all frustums (width over height). Used when batched_aspects is None.
    """
    scale: float
    """Scale factor for the size of all frustums.
    """
    line_width: float
    """Width of the frustum lines.
    """
    batched_fovs: npt.NDArray[np.float32] | None = None
    """Optional float array of shape (N,) for per-frustum field of view.
    When provided, frustums are grouped by unique FOV/aspect pairs for efficient rendering.
    """
    batched_aspects: npt.NDArray[np.float32] | None = None
    """Optional float array of shape (N,) for per-frustum aspect ratios.
    When provided, frustums are grouped by unique FOV/aspect pairs for efficient rendering.
    """


@dataclasses.dataclass
class GlbMessage(_CreateSceneNodeMessage):
    """GlTF message."""

    props: GlbProps


@dataclasses.dataclass
class GlbProps:
    glb_data: bytes
    """A binary payload containing the GLB data. """
    scale: float
    """A scale for resizing the GLB asset."""
    cast_shadow: bool
    """Whether or not to cast shadows."""
    receive_shadow: bool | float
    """Whether to receive shadows. If True, receives shadows normally. If
    False, no shadows. If a float (0-1), shadows are rendered with a fixed
    opacity regardless of lighting conditions. """


@dataclasses.dataclass
class FrameMessage(_CreateSceneNodeMessage):
    """Coordinate frame message."""

    props: FrameProps


@dataclasses.dataclass
class FrameProps:
    show_axes: bool
    """Boolean to indicate whether to show the frame as a set of axes +
    origin sphere."""
    axes_length: float
    """Length of each axis."""
    axes_radius: float
    """Radius of each axis."""
    origin_radius: float
    """Radius of the origin sphere."""
    origin_color: tuple[int, int, int]
    """Color of the origin sphere as RGB integers. """


@dataclasses.dataclass
class BatchedAxesMessage(_CreateSceneNodeMessage):
    """Batched axes message.

    Positions and orientations should follow a `T_parent_local` convention, which
    corresponds to the R matrix and t vector in `p_parent = [R | t] p_local`."""

    props: BatchedAxesProps


@dataclasses.dataclass
class BatchedAxesProps:
    batched_wxyzs: npt.NDArray[np.float32]
    """Float array of shape (N,4) representing quaternion rotations.
    """
    batched_positions: npt.NDArray[np.float32]
    """Float array of shape (N,3) representing positions. Synchronized
    """
    batched_scales: npt.NDArray[np.float32] | None
    """Float array of shape (N,) or (N,3) representing uniform or per-axis
    (XYZ) scales."""
    axes_length: float
    """Length of each axis."""
    axes_radius: float
    """Radius of each axis."""


@dataclasses.dataclass
class GridMessage(_CreateSceneNodeMessage):
    """Grid message. Helpful for visualizing things like ground planes."""

    props: GridProps


@dataclasses.dataclass
class GridProps:
    width: float
    """Width of the grid."""
    height: float
    """Height of the grid."""
    plane: Literal["xz", "xy", "yx", "yz", "zx", "zy"]
    """The plane in which the grid is oriented. """
    cell_color: tuple[int, int, int]
    """Color of the grid cells as RGB integers. """
    cell_thickness: float
    """Thickness of the grid lines."""
    cell_size: float
    """Size of each cell in the grid."""
    section_color: tuple[int, int, int]
    """Color of the grid sections as RGB integers. """
    section_thickness: float
    """Thickness of the section lines."""
    section_size: float
    """Size of each section in the grid."""

    infinite_grid: bool
    """Whether the grid should be infinite. If `True`, the width and height are ignored."""
    fade_distance: float
    """Distance at which the grid fades out."""
    fade_strength: float
    """Strength of the fade effect."""
    fade_from: Literal["camera", "origin"]
    """Whether the grid should fade based on distance from the camera or the origin."""

    shadow_opacity: float
    """If true, shadows are casted onto the grid plane. Synchronized
    """


@dataclasses.dataclass
class LabelMessage(_CreateSceneNodeMessage):
    """Add a 2D label to the scene."""

    props: LabelProps


@dataclasses.dataclass
class LabelProps:
    text: str
    """Text content of the label."""
    font_size_mode: Literal["screen", "scene"]
    """Font size mode: 'screen' for screen-space sizing, 'scene' for world-space sizing."""
    font_screen_scale: float
    """Scale factor for screen-space font size. Only used when font_size_mode='screen'."""
    font_scene_height: float
    """Font height in scene units. Only used when font_size_mode='scene'."""
    depth_test: bool
    """Whether to enable depth testing for the label."""
    anchor: LabelAnchor
    """Anchor position of the label relative to its position."""


@dataclasses.dataclass
class Gui3DMessage(_CreateSceneNodeMessage):
    """Add a 3D gui element to the scene."""

    props: Gui3DProps


@dataclasses.dataclass
class Gui3DProps:
    order: float
    """Order value for arranging GUI elements. """
    container_uuid: str
    """Identifier for the container."""


@dataclasses.dataclass
class PointCloudMessage(_CreateSceneNodeMessage):
    """Point cloud message.

    Positions are internally canonicalized to float32, colors to uint8.

    Float color inputs should be in the range [0,1], int color inputs should be in the
    range [0,255]."""

    props: PointCloudProps


@dataclasses.dataclass
class PointCloudProps:
    points: npt.NDArray[np.float16] | npt.NDArray[np.float32]
    """Location of points. Should have shape (N, 3). Synchronized
    """
    colors: npt.NDArray[np.uint8]
    """Colors of points. Should have shape (N, 3) or (3,). Synchronized
    """
    point_size: float
    """Size of each point."""
    point_shape: Literal["square", "diamond", "circle", "rounded", "sparkle"]
    """Shape to draw each point."""
    precision: Literal["float16", "float32"]
    """Precision of the point cloud. Assignments to `points` are automatically casted
    based on the current precision value. Updates to `points` should therefore happen
    *after* updates to `precision`."""

    def __post_init__(self):
        # Check shapes.
        assert len(self.points.shape) == 2
        assert self.colors.shape in ((3,), (self.points.shape[0], 3))
        assert self.points.shape[-1] == 3

        # Check dtypes.
        if self.precision == "float16":
            assert self.points.dtype == np.float16
        else:
            assert self.points.dtype == np.float32
        assert self.colors.dtype == np.uint8


@dataclasses.dataclass
class DirectionalLightMessage(_CreateSceneNodeMessage):
    """Directional light message."""

    props: DirectionalLightProps


@dataclasses.dataclass
class DirectionalLightProps:
    color: tuple[int, int, int]
    """Color of the directional light."""
    intensity: float
    """Intensity of the directional light."""
    cast_shadow: bool
    """If set to true mesh will cast a shadow. """


@dataclasses.dataclass
class AmbientLightMessage(_CreateSceneNodeMessage):
    """Ambient light message."""

    props: AmbientLightProps


@dataclasses.dataclass
class AmbientLightProps:
    color: tuple[int, int, int]
    """Color of the ambient light."""
    intensity: float
    """Intensity of the ambient light."""


@dataclasses.dataclass
class HemisphereLightMessage(_CreateSceneNodeMessage):
    """Hemisphere light message."""

    props: HemisphereLightProps


@dataclasses.dataclass
class HemisphereLightProps:
    sky_color: tuple[int, int, int]
    """Sky color of the hemisphere light."""
    ground_color: tuple[int, int, int]
    """Ground color of the hemisphere light. """
    intensity: float
    """Intensity of the hemisphere light."""


@dataclasses.dataclass
class PointLightMessage(_CreateSceneNodeMessage):
    """Point light message."""

    props: PointLightProps


@dataclasses.dataclass
class PointLightProps:
    color: tuple[int, int, int]
    """Color of the point light."""
    intensity: float
    """Intensity of the point light."""
    distance: float
    """Distance of the point light."""
    decay: float
    """Decay of the point light."""
    cast_shadow: bool
    """If set to true mesh will cast a shadow. """


@dataclasses.dataclass
class RectAreaLightMessage(_CreateSceneNodeMessage):
    """Rectangular Area light message."""

    props: RectAreaLightProps


@dataclasses.dataclass
class RectAreaLightProps:
    color: tuple[int, int, int]
    """Color of the rectangular area light."""
    intensity: float
    """Intensity of the rectangular area light. """
    width: float
    """Width of the rectangular area light."""
    height: float
    """Height of the rectangular area light. """


@dataclasses.dataclass
class SpotLightMessage(_CreateSceneNodeMessage):
    """Spot light message."""

    props: SpotLightProps


@dataclasses.dataclass
class SpotLightProps:
    color: tuple[int, int, int]
    """Color of the spot light."""
    intensity: float
    """Intensity of the spot light."""
    distance: float
    """Distance of the spot light."""
    angle: float
    """Angle of the spot light."""
    penumbra: float
    """Penumbra of the spot light."""
    decay: float
    """Decay of the spot light."""
    cast_shadow: bool
    """If set to true mesh will cast a shadow. """

    def __post_init__(self):
        assert self.angle <= np.pi / 2
        assert self.angle >= 0


@dataclasses.dataclass
class EnvironmentMapMessage(Message):
    """Environment Map message."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    hdri: (
        Literal[
            "apartment",
            "city",
            "dawn",
            "forest",
            "lobby",
            "night",
            "park",
            "studio",
            "sunset",
            "warehouse",
        ]
        | None
    )
    background: bool
    background_blurriness: float
    background_intensity: float
    background_wxyz: tuple[float, float, float, float]
    environment_intensity: float
    environment_wxyz: tuple[float, float, float, float]


@dataclasses.dataclass
class EnableLightsMessage(Message):
    """Default light message."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    enabled: bool
    cast_shadow: bool


@dataclasses.dataclass
class SceneFogMessage(Message):
    """Scene fog message."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    enabled: bool
    color: tuple[int, int, int]
    near: float
    far: float


@dataclasses.dataclass
class MeshMessage(_CreateSceneNodeMessage):
    """Mesh message.

    Vertices are internally canonicalized to float32, faces to uint32."""

    props: MeshProps


@dataclasses.dataclass
class BoxMessage(_CreateSceneNodeMessage):
    """Box message."""

    props: BoxProps


@dataclasses.dataclass
class IcosphereMessage(_CreateSceneNodeMessage):
    """Icosphere message."""

    props: IcosphereProps


@dataclasses.dataclass
class MeshProps:
    vertices: npt.NDArray[np.float32]
    """A numpy array of vertex positions. Should have shape (V, 3).
    """
    faces: npt.NDArray[np.uint32]
    """A numpy array of faces, where each face is represented by indices of
    vertices. Should have shape (F, 3). """
    color: tuple[int, int, int]
    """Color of the mesh as RGB integers. """
    wireframe: bool
    """Boolean indicating if the mesh should be rendered as a wireframe.
    """
    opacity: float | None
    """Opacity of the mesh. None means opaque. """
    flat_shading: bool
    """Whether to do flat shading."""
    side: Literal["front", "back", "double"]
    """Side of the surface to render."""
    material: Literal["standard", "toon3", "toon5"]
    """Material type of the mesh."""
    cast_shadow: bool
    """Whether or not to cast shadows."""
    receive_shadow: bool | float
    """Whether to receive shadows. If True, receives shadows normally. If
    False, no shadows. If a float (0-1), shadows are rendered with a fixed
    opacity regardless of lighting conditions. """

    def __post_init__(self):
        # Check shapes.
        assert self.vertices.shape[-1] == 3
        assert self.faces.shape[-1] == 3


@dataclasses.dataclass
class BoxProps:
    dimensions: tuple[float, float, float]
    """Dimensions of the box (x, y, z). """
    color: tuple[int, int, int]
    """Color of the box as RGB integers. """
    wireframe: bool
    """Boolean indicating if the box should be rendered as a wireframe.
    """
    opacity: float | None
    """Opacity of the box. None means opaque. """
    flat_shading: bool
    """Whether to do flat shading."""
    side: Literal["front", "back", "double"]
    """Side of the surface to render."""
    material: Literal["standard", "toon3", "toon5"]
    """Material type of the box."""
    cast_shadow: bool
    """Whether or not to cast shadows."""
    receive_shadow: bool | float
    """Whether to receive shadows. If True, receives shadows normally. If
    False, no shadows. If a float (0-1), shadows are rendered with a fixed
    opacity regardless of lighting conditions. """


@dataclasses.dataclass
class IcosphereProps:
    radius: float
    """Radius of the icosphere."""
    subdivisions: int
    """Number of subdivisions to use when creating the icosphere. Synchronized
    """
    color: tuple[int, int, int]
    """Color of the icosphere as RGB integers. """
    wireframe: bool
    """Boolean indicating if the icosphere should be rendered as a wireframe.
    """
    opacity: float | None
    """Opacity of the icosphere. None means opaque. """
    flat_shading: bool
    """Whether to do flat shading."""
    side: Literal["front", "back", "double"]
    """Side of the surface to render."""
    material: Literal["standard", "toon3", "toon5"]
    """Material type of the icosphere."""
    cast_shadow: bool
    """Whether or not to cast shadows."""
    receive_shadow: bool | float
    """Whether to receive shadows. If True, receives shadows normally. If
    False, no shadows. If a float (0-1), shadows are rendered with a fixed
    opacity regardless of lighting conditions. """


@dataclasses.dataclass
class CylinderProps:
    radius: float
    """Radius of the cylinder."""
    height: float
    """Height of the cylinder."""
    radial_segments: int
    """Number of segmented faces around the circumference."""
    color: tuple[int, int, int]
    """Color of the cylinder as RGB integers."""
    wireframe: bool
    """Whether to render as wireframe."""
    opacity: float | None
    """Opacity of the cylinder. None means opaque."""
    flat_shading: bool
    """Whether to do flat shading."""
    side: Literal["front", "back", "double"]
    """Side of the surface to render."""
    material: Literal["standard", "toon3", "toon5"]
    """Material type."""
    cast_shadow: bool
    """Whether to cast shadows."""
    receive_shadow: bool | float
    """Whether to receive shadows."""


@dataclasses.dataclass
class CylinderMessage(_CreateSceneNodeMessage):
    """Cylinder with geometry generated client-side."""

    props: CylinderProps


@dataclasses.dataclass
class SkinnedMeshMessage(_CreateSceneNodeMessage):
    """Skinned mesh message."""

    props: SkinnedMeshProps


@dataclasses.dataclass
class SkinnedMeshProps(MeshProps):
    """Mesh message.

    Vertices are internally canonicalized to float32, faces to uint32."""

    bone_wxyzs: npt.NDArray[np.float32]
    """Array of quaternions representing bone orientations (B, 4). Synchronized
    """
    bone_positions: npt.NDArray[np.float32]
    """Array of positions representing bone positions (B, 3). Synchronized
    """
    skin_indices: npt.NDArray[np.uint16]
    """Array of skin indices. Should have shape (V, 4). Synchronized
    """
    skin_weights: npt.NDArray[np.float32]
    """Array of skin weights. Should have shape (V, 4). Synchronized
    """
    cast_shadow: bool
    """Whether or not to cast shadows."""
    receive_shadow: bool | float
    """Whether to receive shadows. If True, receives shadows normally. If
    False, no shadows. If a float (0-1), shadows are rendered with a fixed
    opacity regardless of lighting conditions. """

    def __post_init__(self):
        # Check shapes.
        assert self.bone_wxyzs.shape[-1] == 4
        assert self.bone_positions.shape[-1] == 3
        assert self.bone_wxyzs.shape[0] == self.bone_positions.shape[0]
        assert self.vertices.shape[-1] == 3
        assert self.faces.shape[-1] == 3
        assert self.skin_weights is not None
        assert (
            self.skin_indices.shape
            == self.skin_weights.shape
            == (self.vertices.shape[0], 4)
        )


@dataclasses.dataclass
class BatchedMeshesMessage(_CreateSceneNodeMessage):
    """Message from server->client carrying batched meshes information."""

    props: BatchedMeshesProps


@dataclasses.dataclass
class _BatchedMeshExtraProps:
    batched_wxyzs: npt.NDArray[np.float32]
    """Float array of shape (N, 4) representing quaternion rotations.
    """
    batched_positions: npt.NDArray[np.float32]
    """Float array of shape (N, 3) representing positions."""
    batched_scales: npt.NDArray[np.float32] | None
    """Float array of shape (N,) or (N,3) representing uniform or per-axis
    (XYZ) scales."""
    lod: Literal["auto", "off"] | tuple[tuple[float, float], ...]
    """LOD settings. Either "auto", "off", or a tuple of (distance, ratio) pairs."""

    def __post_init__(self):
        # Check shapes.
        assert self.batched_wxyzs.shape[-1] == 4
        assert self.batched_positions.shape[-1] == 3
        assert self.batched_wxyzs.shape[0] == self.batched_positions.shape[0]
        if self.batched_scales is not None:
            assert self.batched_scales.shape in (
                (self.batched_wxyzs.shape[0],),
                (self.batched_wxyzs.shape[0], 3),
            )


@dataclasses.dataclass
class BatchedMeshesProps(_BatchedMeshExtraProps):
    """Batched meshes message."""

    vertices: npt.NDArray[np.float32]
    """A numpy array of vertex positions. Should have shape (V, 3)."""
    faces: npt.NDArray[np.uint32]
    """A numpy array of faces, where each face is represented by indices of vertices. Should have shape (F, 3)."""
    batched_colors: npt.NDArray[np.uint8]
    """A numpy array of colors, where each color is represented by RGB integers. Should have shape (N, 3) or (3,)."""
    wireframe: bool
    """Boolean indicating if the mesh should be rendered as a wireframe."""
    opacity: float | None
    """Opacity of the mesh. None means opaque."""
    flat_shading: bool
    """Whether to do flat shading."""
    side: Literal["front", "back", "double"]
    """Side of the surface to render."""
    material: Literal["standard", "toon3", "toon5"]
    """Material type of the mesh."""
    cast_shadow: bool
    """Whether or not to cast shadows."""
    receive_shadow: bool
    """Whether or not to receive shadows."""


@dataclasses.dataclass
class BatchedGlbMessage(_CreateSceneNodeMessage):
    """Message from server->client carrying batched GLB information."""

    props: BatchedGlbProps


@dataclasses.dataclass
class BatchedGlbProps(_BatchedMeshExtraProps):
    """Batched GLB message."""

    glb_data: bytes
    """A binary payload containing the GLB data. """
    cast_shadow: bool
    """Whether or not to cast shadows."""
    receive_shadow: bool
    """Whether or not to receive shadows."""


@dataclasses.dataclass
class SetBoneOrientationMessage(Message):
    """Server -> client message to set a skinned mesh bone's orientation.

    As with all other messages, transforms take the `T_parent_local` convention."""

    name: str
    bone_index: int
    wxyz: tuple[float, float, float, float]
    scene_id: str = ""

    @override
    def redundancy_key(self) -> str:
        prefix = f"{self.scene_id}:" if self.scene_id else ""
        return (
            type(self).__name__ + "-" + prefix + self.name + "-" + str(self.bone_index)
        )


@dataclasses.dataclass
class SetBonePositionMessage(Message):
    """Server -> client message to set a skinned mesh bone's position.

    As with all other messages, transforms take the `T_parent_local` convention."""

    name: str
    bone_index: int
    position: tuple[float, float, float]
    scene_id: str = ""

    @override
    def redundancy_key(self) -> str:
        prefix = f"{self.scene_id}:" if self.scene_id else ""
        return (
            type(self).__name__ + "-" + prefix + self.name + "-" + str(self.bone_index)
        )


@dataclasses.dataclass
class SetBonePosesMessage(Message):
    """Server -> client message to batch-update multiple bone poses at once.

    Much more efficient than individual SetBoneOrientation/SetBonePosition
    messages for skeletal animation (reduces 2N messages to 1)."""

    name: str
    bone_indices: npt.NDArray[np.uint32]
    wxyzs: npt.NDArray[np.float32]
    positions: npt.NDArray[np.float32]
    scene_id: str = ""

    @override
    def redundancy_key(self) -> str:
        prefix = f"{self.scene_id}:" if self.scene_id else ""
        return type(self).__name__ + "-" + prefix + self.name


@dataclasses.dataclass
class TransformControlsMessage(_CreateSceneNodeMessage):
    """Message for transform gizmos."""

    props: TransformControlsProps


@dataclasses.dataclass
class TransformControlsProps:
    scale: float
    """Scale of the transform controls."""
    line_width: float
    """Width of the lines used in the gizmo."""
    fixed: bool
    """Boolean indicating if the gizmo should be fixed in position."""
    active_axes: tuple[bool, bool, bool]
    """Tuple of booleans indicating active axes."""
    mode: Literal["translate", "rotate", "scale"]
    """The current gizmo mode: 'translate', 'rotate', or 'scale'."""
    translation_limits: tuple[
        tuple[float, float], tuple[float, float], tuple[float, float]
    ]
    """Limits for translation."""
    rotation_limits: tuple[
        tuple[float, float], tuple[float, float], tuple[float, float]
    ]
    """Limits for rotation."""
    depth_test: bool
    """Boolean indicating if depth testing should be used when rendering.
    Setting to False can be used to render the gizmo even when occluded by
    other objects."""
    opacity: float
    """Opacity of the gizmo."""
    space: Literal["world", "local"]
    """Coordinate space for the gizmo: 'world' keeps axes aligned to world
    coordinates, 'local' rotates axes with the object."""


@dataclasses.dataclass
class SetCameraPositionMessage(Message):
    """Server -> client message to set the camera's position."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    position: tuple[float, float, float]


@dataclasses.dataclass
class SetCameraUpDirectionMessage(Message):
    """Server -> client message to set the camera's up direction."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    up_direction: tuple[float, float, float]


@dataclasses.dataclass
class SetCameraLookAtMessage(Message):
    """Server -> client message to set the camera's look-at point."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    look_at: tuple[float, float, float]


@dataclasses.dataclass
class SetCameraNearMessage(Message):
    """Server -> client message to set the camera's near clipping plane."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    near: float


@dataclasses.dataclass
class SetCameraFarMessage(Message):
    """Server -> client message to set the camera's far clipping plane."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    far: float


@dataclasses.dataclass
class SetCameraFovMessage(Message):
    """Server -> client message to set the camera's field of view."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    fov: float


@dataclasses.dataclass
class SetCameraZoomMessage(Message):
    """Server -> client message to set the camera's zoom factor."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    zoom: float


@dataclasses.dataclass
class ViewportPostFxMessage(Message):
    """Server -> client message to configure viewport post-processing."""

    exposure: float
    bloom_intensity: float

    @override
    def redundancy_key(self) -> str:
        return type(self).__name__


@dataclasses.dataclass
class SetCameraStateMessage(Message):
    """Server -> client message to set complete camera state at once.

    Used for initial camera configuration on new client connections,
    consolidating 6 separate messages into 1."""

    position: tuple[float, float, float]
    look_at: tuple[float, float, float]
    up_direction: tuple[float, float, float]
    fov: float
    zoom: float
    near: float
    far: float

    @override
    def redundancy_key(self) -> str:
        return type(self).__name__


@dataclasses.dataclass
class CameraCallbackEnableMessage(Message):
    """Server -> client message to gate ViewerCameraMessage sending.

    When enabled=False, the client should stop streaming camera updates
    (except for the initial connection handshake message)."""

    enabled: bool

    @override
    def redundancy_key(self) -> str:
        return type(self).__name__


@dataclasses.dataclass
class SetOrientationMessage(Message):
    """Server -> client message to set a scene node's orientation.

    As with all other messages, transforms take the `T_parent_local` convention."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("name",)
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = ("scene_id",)

    name: str
    wxyz: tuple[float, float, float, float]
    scene_id: str = ""


@dataclasses.dataclass
class SetPositionMessage(Message):
    """Server -> client message to set a scene node's position.

    As with all other messages, transforms take the `T_parent_local` convention."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("name",)
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = ("scene_id",)

    name: str
    position: tuple[float, float, float]
    scene_id: str = ""


@dataclasses.dataclass
class SetPoseMessage(Message):
    """Server -> client message to set a scene node's position and orientation atomically.

    More efficient than separate SetOrientationMessage + SetPositionMessage
    when both need to change."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("name",)
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = ("scene_id",)

    name: str
    wxyz: tuple[float, float, float, float]
    position: tuple[float, float, float]
    scene_id: str = ""


@dataclasses.dataclass
class TransformControlsUpdateMessage(Message):
    """Client -> server message when a transform control is updated.

    As with all other messages, transforms take the `T_parent_local` convention."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str
    wxyz: tuple[float, float, float, float]
    position: tuple[float, float, float]
    scale: tuple[float, float, float]


@dataclasses.dataclass
class TransformControlsDragStartMessage(Message):
    """Client -> server message when a transform control drag starts."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str


@dataclasses.dataclass
class TransformControlsDragEndMessage(Message):
    """Client -> server message when a transform control drag ends."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str


# =============================================================================
# Pivot Controls Messages (combined translate + rotate gizmo)
# =============================================================================


@dataclasses.dataclass
class PivotControlsProps:
    """Properties for PivotControls - a combined translate + rotate gizmo."""

    scale: float
    """Scale of the pivot controls."""
    line_width: float
    """Width of the lines used in the gizmo."""
    fixed: bool
    """Boolean indicating if the gizmo should be fixed in position."""
    active_axes: tuple[bool, bool, bool]
    """Tuple of booleans indicating active axes."""
    disable_axes: bool
    """Disable translation axis arrows."""
    disable_sliders: bool
    """Disable translation plane sliders."""
    disable_rotations: bool
    """Disable rotation arcs."""
    translation_limits: tuple[
        tuple[float, float], tuple[float, float], tuple[float, float]
    ]
    """Limits for translation on each axis."""
    rotation_limits: tuple[
        tuple[float, float], tuple[float, float], tuple[float, float]
    ]
    """Limits for rotation around each axis."""
    depth_test: bool
    """Boolean indicating if depth testing should be used when rendering."""
    opacity: float
    """Opacity of the gizmo."""
    axis_colors: tuple[tuple[int, int, int], tuple[int, int, int], tuple[int, int, int]]
    """RGB colors for X, Y, Z axes."""
    hover_color: tuple[int, int, int]
    """RGB color when hovering over a component."""


@dataclasses.dataclass
class PivotControlsMessage(_CreateSceneNodeMessage):
    """Message for pivot controls gizmo (combined translate + rotate)."""

    props: PivotControlsProps


@dataclasses.dataclass
class PivotControlsUpdateMessage(Message):
    """Client -> server message when a pivot control is updated.

    As with all other messages, transforms take the T_parent_local convention."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str
    wxyz: tuple[float, float, float, float]
    position: tuple[float, float, float]


@dataclasses.dataclass
class PivotControlsDragStartMessage(Message):
    """Client -> server message when a pivot control drag starts."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str


@dataclasses.dataclass
class PivotControlsDragEndMessage(Message):
    """Client -> server message when a pivot control drag ends."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str


# =============================================================================
# Instance Gizmo Messages (for batched objects)
# =============================================================================


@dataclasses.dataclass
class InstanceGizmoEnableMessage(Message):
    """Server -> client: Enable gizmo for a batched instance.

    Creates a TransformControls gizmo AT the specified instance's position.
    Used for batched objects like BatchedCameraFrustums.
    """

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("name",)
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = ("scene_id",)

    name: str
    """Batched node name (e.g., '/cameras')."""
    instance_index: int
    """Which instance in the batch to attach gizmo to."""
    gizmo_uuid: str
    """Unique ID for this gizmo session."""
    scale: float
    """Scale factor for gizmo size."""
    depth_test: bool
    """Whether to use depth testing."""
    opacity: float
    """Opacity of the gizmo."""
    mode: Literal["translate", "rotate", "scale"] = "translate"
    """Gizmo manipulation mode."""
    space: Literal["world", "local"] = "local"
    """Coordinate space for gizmo axes."""
    scene_id: str = ""


@dataclasses.dataclass
class InstanceGizmoDisableMessage(Message):
    """Server -> client: Hide the instance gizmo."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("name",)
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = ("scene_id",)

    name: str
    """Batched node name."""
    gizmo_uuid: str
    """UUID of the gizmo to disable."""
    scene_id: str = ""


@dataclasses.dataclass
class InstanceGizmoUpdateMessage(Message):
    """Client -> server: Instance gizmo was dragged.

    Sent during gizmo manipulation to update instance transform.
    """

    _redundancy_disabled: ClassVar[bool] = True

    name: str
    """Batched node name."""
    gizmo_uuid: str
    """UUID of the gizmo."""
    instance_index: int
    """Which instance was manipulated."""
    wxyz: tuple[float, float, float, float]
    """New orientation as quaternion (w, x, y, z)."""
    position: tuple[float, float, float]
    """New position."""
    scale: tuple[float, float, float]
    """New scale."""


@dataclasses.dataclass
class InstanceGizmoDragStartMessage(Message):
    """Client -> server: Drag started on instance gizmo."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str
    """Batched node name."""
    gizmo_uuid: str
    """UUID of the gizmo."""
    instance_index: int
    """Which instance is being dragged."""


@dataclasses.dataclass
class InstanceGizmoDragEndMessage(Message):
    """Client -> server: Drag ended on instance gizmo."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str
    """Batched node name."""
    gizmo_uuid: str
    """UUID of the gizmo."""
    instance_index: int
    """Which instance was dragged."""
    final_scale: tuple[float, float, float]
    """Final scale of the gizmo at drag end (for FOV/aspect mapping)."""


# =============================================================================
# Scene Node Gizmo Messages (unified gizmo for any scene node)
# =============================================================================


@dataclasses.dataclass
class SceneNodeGizmoProps:
    """Configuration for a scene node gizmo."""

    mode: Literal["translate", "rotate", "scale"]
    """Gizmo mode."""
    space: Literal["world", "local"]
    """Coordinate space. Default 'local' for object-specific gizmos."""
    scale: float
    """Scale of the gizmo."""
    line_width: float
    """Width of gizmo lines."""
    depth_test: bool
    """Whether to depth test against scene."""
    opacity: float
    """Opacity of the gizmo."""


@dataclasses.dataclass
class SceneNodeGizmoEnableMessage(Message):
    """Server -> client: Enable gizmo on a scene node.

    This is the unified gizmo system that works with any scene node.
    """

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("name",)
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = ("scene_id",)

    name: str
    """Scene node name."""
    props: SceneNodeGizmoProps
    """Gizmo configuration."""
    scene_id: str = ""


@dataclasses.dataclass
class SceneNodeGizmoDisableMessage(Message):
    """Server -> client: Disable gizmo on a scene node."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("name",)
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = ("scene_id",)

    name: str
    """Scene node name."""
    scene_id: str = ""


@dataclasses.dataclass
class SceneNodeGizmoUpdateMessage(Message):
    """Client -> server: Scene node gizmo was dragged."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str
    """Scene node name."""
    wxyz: tuple[float, float, float, float]
    """New orientation as quaternion (w, x, y, z)."""
    position: tuple[float, float, float]
    """New position."""


@dataclasses.dataclass
class SceneNodeGizmoDragStartMessage(Message):
    """Client -> server: Drag started on scene node gizmo."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str
    """Scene node name."""


@dataclasses.dataclass
class SceneNodeGizmoDragEndMessage(Message):
    """Client -> server: Drag ended on scene node gizmo."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str
    """Scene node name."""


@dataclasses.dataclass
class BackgroundImageMessage(Message):
    """Message for rendering a background image."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    format: Literal["jpeg", "png"]
    rgb_data: bytes | None
    depth_data: bytes | None


@dataclasses.dataclass
class ImageMessage(_CreateSceneNodeMessage):
    """Message for rendering 2D images."""

    props: ImageProps


@dataclasses.dataclass
class ImageProps:
    _format: Literal["jpeg", "png"]
    """Format of the provided image ('jpeg' or 'png'). Synchronized
    """
    _data: bytes
    """Binary data of the image."""
    render_width: float
    """Width at which the image should be rendered in the scene."""
    render_height: float
    """Height at which the image should be rendered in the scene."""
    cast_shadow: bool
    """Whether or not to cast shadows."""
    receive_shadow: bool | float
    """Whether to receive shadows. If True, receives shadows normally. If
    False, no shadows. If a float (0-1), shadows are rendered with a fixed
    opacity regardless of lighting conditions. """


@dataclasses.dataclass
class SetSceneNodeVisibilityMessage(Message):
    """Set the visibility of a particular node in the scene."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("name",)
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = ("scene_id",)

    name: str
    visible: bool
    scene_id: str = ""


@dataclasses.dataclass
class SetSceneNodeClickableMessage(Message):
    """Set the clickability of a particular node in the scene."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("name",)
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = ("scene_id",)

    name: str
    clickable: bool
    scene_id: str = ""


@dataclasses.dataclass
class SceneNodeClickMessage(Message):
    """Message for clicked objects."""

    _redundancy_disabled: ClassVar[bool] = True

    name: str
    instance_index: int | None
    """Instance index. Currently only used for batched axes."""
    ray_origin: tuple[float, float, float]
    ray_direction: tuple[float, float, float]
    screen_pos: tuple[float, float]


@dataclasses.dataclass
class SetSceneNodeHoverableMessage(Message):
    """Set the hoverability of a particular node in the scene."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("name",)
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = ("scene_id",)

    name: str
    hoverable: bool
    scene_id: str = ""


@dataclasses.dataclass
class SceneNodeHoverMessage(Message):
    """Message for hovered objects.

    Sent when hover state CHANGES (enter/leave), not continuously.
    """

    _redundancy_disabled: ClassVar[bool] = True

    name: str
    instance_index: int | None
    """Instance index. Currently only used for batched meshes."""
    ray_origin: tuple[float, float, float]
    ray_direction: tuple[float, float, float]
    screen_pos: tuple[float, float]
    is_entering: bool
    """True when starting to hover, False when leaving hover."""
