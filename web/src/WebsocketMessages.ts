// AUTOMATICALLY GENERATED message interfaces, from Python dataclass definitions.
// This file should not be manually modified.
// deno-lint-ignore-file no-explicit-any -- open-ended Python `Any` fields map to TS `any` here.
/** Variant of CameraMessage used for visualizing camera frustums.
 * 
 * OpenCV convention, +Z forward.
 *
 * (automatically generated)
 */
export interface CameraFrustumMessage {
  type: "CameraFrustumMessage";
  name: string;
  scene_id: string;
  props: {'fov': number, 'aspect': number, 'scale': number, 'line_width': number, 'color': [number, number, number], '_format': 'jpeg' | 'png', '_image_data': (Uint8Array<ArrayBuffer> | null), 'cast_shadow': boolean, 'receive_shadow': (boolean | number), 'variant': 'wireframe' | 'filled', 'image_position': 'far' | 'tip'};
}
/** Batched camera frustums message for efficient rendering of many frustums.
 * 
 * Uses instanced rendering internally. For scenarios with 100+ frustums,
 * this is significantly more efficient than individual CameraFrustumMessage.
 * 
 * Positions and orientations follow OpenCV convention (+Z forward) and use
 * `T_parent_local` convention for transforms.
 *
 * (automatically generated)
 */
export interface BatchedCameraFrustumsMessage {
  type: "BatchedCameraFrustumsMessage";
  name: string;
  scene_id: string;
  props: {'batched_wxyzs': Uint8Array<ArrayBuffer>, 'batched_positions': Uint8Array<ArrayBuffer>, 'batched_colors': Uint8Array<ArrayBuffer>, 'fov': number, 'aspect': number, 'scale': number, 'line_width': number, 'batched_fovs': (Uint8Array<ArrayBuffer> | null), 'batched_aspects': (Uint8Array<ArrayBuffer> | null)};
}
/** GlTF message.
 *
 * (automatically generated)
 */
export interface GlbMessage {
  type: "GlbMessage";
  name: string;
  scene_id: string;
  props: {'glb_data': Uint8Array<ArrayBuffer>, 'scale': number, 'cast_shadow': boolean, 'receive_shadow': (boolean | number)};
}
/** Coordinate frame message.
 *
 * (automatically generated)
 */
export interface FrameMessage {
  type: "FrameMessage";
  name: string;
  scene_id: string;
  props: {'show_axes': boolean, 'axes_length': number, 'axes_radius': number, 'origin_radius': number, 'origin_color': [number, number, number]};
}
/** Batched axes message.
 * 
 * Positions and orientations should follow a `T_parent_local` convention, which
 * corresponds to the R matrix and t vector in `p_parent = [R | t] p_local`.
 *
 * (automatically generated)
 */
export interface BatchedAxesMessage {
  type: "BatchedAxesMessage";
  name: string;
  scene_id: string;
  props: {'batched_wxyzs': Uint8Array<ArrayBuffer>, 'batched_positions': Uint8Array<ArrayBuffer>, 'batched_scales': (Uint8Array<ArrayBuffer> | null), 'axes_length': number, 'axes_radius': number};
}
/** Grid message. Helpful for visualizing things like ground planes.
 *
 * (automatically generated)
 */
export interface GridMessage {
  type: "GridMessage";
  name: string;
  scene_id: string;
  props: {'width': number, 'height': number, 'plane': 'xz' | 'xy' | 'yx' | 'yz' | 'zx' | 'zy', 'cell_color': [number, number, number], 'cell_thickness': number, 'cell_size': number, 'section_color': [number, number, number], 'section_thickness': number, 'section_size': number, 'infinite_grid': boolean, 'fade_distance': number, 'fade_strength': number, 'fade_from': 'camera' | 'origin', 'shadow_opacity': number};
}
/** Add a 2D label to the scene.
 *
 * (automatically generated)
 */
export interface LabelMessage {
  type: "LabelMessage";
  name: string;
  scene_id: string;
  props: {'text': string, 'font_size_mode': 'screen' | 'scene', 'font_screen_scale': number, 'font_scene_height': number, 'depth_test': boolean, 'anchor': 'top-left' | 'top-center' | 'top-right' | 'center-left' | 'center-center' | 'center-right' | 'bottom-left' | 'bottom-center' | 'bottom-right'};
}
/** Add a 3D gui element to the scene.
 *
 * (automatically generated)
 */
export interface Gui3DMessage {
  type: "Gui3DMessage";
  name: string;
  scene_id: string;
  props: {'order': number, 'container_uuid': string};
}
/** Point cloud message.
 * 
 * Positions are internally canonicalized to float32, colors to uint8.
 * 
 * Float color inputs should be in the range [0,1], int color inputs should be in the
 * range [0,255].
 *
 * (automatically generated)
 */
export interface PointCloudMessage {
  type: "PointCloudMessage";
  name: string;
  scene_id: string;
  props: {'points': (Uint8Array<ArrayBuffer>), 'colors': Uint8Array<ArrayBuffer>, 'point_size': number, 'point_shape': 'square' | 'diamond' | 'circle' | 'rounded' | 'sparkle', 'precision': 'float16' | 'float32'};
}
/** Directional light message.
 *
 * (automatically generated)
 */
export interface DirectionalLightMessage {
  type: "DirectionalLightMessage";
  name: string;
  scene_id: string;
  props: {'color': [number, number, number], 'intensity': number, 'cast_shadow': boolean};
}
/** Ambient light message.
 *
 * (automatically generated)
 */
export interface AmbientLightMessage {
  type: "AmbientLightMessage";
  name: string;
  scene_id: string;
  props: {'color': [number, number, number], 'intensity': number};
}
/** Hemisphere light message.
 *
 * (automatically generated)
 */
export interface HemisphereLightMessage {
  type: "HemisphereLightMessage";
  name: string;
  scene_id: string;
  props: {'sky_color': [number, number, number], 'ground_color': [number, number, number], 'intensity': number};
}
/** Point light message.
 *
 * (automatically generated)
 */
export interface PointLightMessage {
  type: "PointLightMessage";
  name: string;
  scene_id: string;
  props: {'color': [number, number, number], 'intensity': number, 'distance': number, 'decay': number, 'cast_shadow': boolean};
}
/** Rectangular Area light message.
 *
 * (automatically generated)
 */
export interface RectAreaLightMessage {
  type: "RectAreaLightMessage";
  name: string;
  scene_id: string;
  props: {'color': [number, number, number], 'intensity': number, 'width': number, 'height': number};
}
/** Spot light message.
 *
 * (automatically generated)
 */
export interface SpotLightMessage {
  type: "SpotLightMessage";
  name: string;
  scene_id: string;
  props: {'color': [number, number, number], 'intensity': number, 'distance': number, 'angle': number, 'penumbra': number, 'decay': number, 'cast_shadow': boolean};
}
/** Mesh message.
 * 
 * Vertices are internally canonicalized to float32, faces to uint32.
 *
 * (automatically generated)
 */
export interface MeshMessage {
  type: "MeshMessage";
  name: string;
  scene_id: string;
  props: {'vertices': Uint8Array<ArrayBuffer>, 'faces': Uint8Array<ArrayBuffer>, 'color': [number, number, number], 'wireframe': boolean, 'opacity': (number | null), 'flat_shading': boolean, 'side': 'front' | 'back' | 'double', 'material': 'standard' | 'toon3' | 'toon5', 'cast_shadow': boolean, 'receive_shadow': (boolean | number)};
}
/** Box message.
 *
 * (automatically generated)
 */
export interface BoxMessage {
  type: "BoxMessage";
  name: string;
  scene_id: string;
  props: {'dimensions': [number, number, number], 'color': [number, number, number], 'wireframe': boolean, 'opacity': (number | null), 'flat_shading': boolean, 'side': 'front' | 'back' | 'double', 'material': 'standard' | 'toon3' | 'toon5', 'cast_shadow': boolean, 'receive_shadow': (boolean | number)};
}
/** Icosphere message.
 *
 * (automatically generated)
 */
export interface IcosphereMessage {
  type: "IcosphereMessage";
  name: string;
  scene_id: string;
  props: {'radius': number, 'subdivisions': number, 'color': [number, number, number], 'wireframe': boolean, 'opacity': (number | null), 'flat_shading': boolean, 'side': 'front' | 'back' | 'double', 'material': 'standard' | 'toon3' | 'toon5', 'cast_shadow': boolean, 'receive_shadow': (boolean | number)};
}
/** Cylinder with geometry generated client-side.
 *
 * (automatically generated)
 */
export interface CylinderMessage {
  type: "CylinderMessage";
  name: string;
  scene_id: string;
  props: {'radius': number, 'height': number, 'radial_segments': number, 'color': [number, number, number], 'wireframe': boolean, 'opacity': (number | null), 'flat_shading': boolean, 'side': 'front' | 'back' | 'double', 'material': 'standard' | 'toon3' | 'toon5', 'cast_shadow': boolean, 'receive_shadow': (boolean | number)};
}
/** Skinned mesh message.
 *
 * (automatically generated)
 */
export interface SkinnedMeshMessage {
  type: "SkinnedMeshMessage";
  name: string;
  scene_id: string;
  props: {'vertices': Uint8Array<ArrayBuffer>, 'faces': Uint8Array<ArrayBuffer>, 'color': [number, number, number], 'wireframe': boolean, 'opacity': (number | null), 'flat_shading': boolean, 'side': 'front' | 'back' | 'double', 'material': 'standard' | 'toon3' | 'toon5', 'cast_shadow': boolean, 'receive_shadow': (boolean | number), 'bone_wxyzs': Uint8Array<ArrayBuffer>, 'bone_positions': Uint8Array<ArrayBuffer>, 'skin_indices': Uint8Array<ArrayBuffer>, 'skin_weights': Uint8Array<ArrayBuffer>};
}
/** Message from server->client carrying batched meshes information.
 *
 * (automatically generated)
 */
export interface BatchedMeshesMessage {
  type: "BatchedMeshesMessage";
  name: string;
  scene_id: string;
  props: {'batched_wxyzs': Uint8Array<ArrayBuffer>, 'batched_positions': Uint8Array<ArrayBuffer>, 'batched_scales': (Uint8Array<ArrayBuffer> | null), 'lod': ('auto' | 'off' | [number, number][]), 'vertices': Uint8Array<ArrayBuffer>, 'faces': Uint8Array<ArrayBuffer>, 'batched_colors': Uint8Array<ArrayBuffer>, 'wireframe': boolean, 'opacity': (number | null), 'flat_shading': boolean, 'side': 'front' | 'back' | 'double', 'material': 'standard' | 'toon3' | 'toon5', 'cast_shadow': boolean, 'receive_shadow': boolean};
}
/** Message from server->client carrying batched GLB information.
 *
 * (automatically generated)
 */
export interface BatchedGlbMessage {
  type: "BatchedGlbMessage";
  name: string;
  scene_id: string;
  props: {'batched_wxyzs': Uint8Array<ArrayBuffer>, 'batched_positions': Uint8Array<ArrayBuffer>, 'batched_scales': (Uint8Array<ArrayBuffer> | null), 'lod': ('auto' | 'off' | [number, number][]), 'glb_data': Uint8Array<ArrayBuffer>, 'cast_shadow': boolean, 'receive_shadow': boolean};
}
/** Message for transform gizmos.
 *
 * (automatically generated)
 */
export interface TransformControlsMessage {
  type: "TransformControlsMessage";
  name: string;
  scene_id: string;
  props: {'scale': number, 'line_width': number, 'fixed': boolean, 'active_axes': [boolean, boolean, boolean], 'mode': 'translate' | 'rotate' | 'scale', 'translation_limits': [[number, number], [number, number], [number, number]], 'rotation_limits': [[number, number], [number, number], [number, number]], 'depth_test': boolean, 'opacity': number, 'space': 'world' | 'local'};
}
/** Message for pivot controls gizmo (combined translate + rotate).
 *
 * (automatically generated)
 */
export interface PivotControlsMessage {
  type: "PivotControlsMessage";
  name: string;
  scene_id: string;
  props: {'scale': number, 'line_width': number, 'fixed': boolean, 'active_axes': [boolean, boolean, boolean], 'disable_axes': boolean, 'disable_sliders': boolean, 'disable_rotations': boolean, 'translation_limits': [[number, number], [number, number], [number, number]], 'rotation_limits': [[number, number], [number, number], [number, number]], 'depth_test': boolean, 'opacity': number, 'axis_colors': [[number, number, number], [number, number, number], [number, number, number]], 'hover_color': [number, number, number]};
}
/** Message for rendering 2D images.
 *
 * (automatically generated)
 */
export interface ImageMessage {
  type: "ImageMessage";
  name: string;
  scene_id: string;
  props: {'_format': 'jpeg' | 'png', '_data': Uint8Array<ArrayBuffer>, 'render_width': number, 'render_height': number, 'cast_shadow': boolean, 'receive_shadow': (boolean | number)};
}
/** Message from server->client carrying line segments information.
 *
 * (automatically generated)
 */
export interface LineSegmentsMessage {
  type: "LineSegmentsMessage";
  name: string;
  scene_id: string;
  props: {'points': Uint8Array<ArrayBuffer>, 'line_width': number, 'colors': Uint8Array<ArrayBuffer>};
}
/** Message from server->client carrying Catmull-Rom spline information.
 *
 * (automatically generated)
 */
export interface CatmullRomSplineMessage {
  type: "CatmullRomSplineMessage";
  name: string;
  scene_id: string;
  props: {'points': Uint8Array<ArrayBuffer>, 'curve_type': 'centripetal' | 'chordal' | 'catmullrom', 'tension': number, 'closed': boolean, 'line_width': number, 'color': [number, number, number], 'segments': (number | null)};
}
/** Message from server->client carrying Cubic Bezier spline information.
 *
 * (automatically generated)
 */
export interface CubicBezierSplineMessage {
  type: "CubicBezierSplineMessage";
  name: string;
  scene_id: string;
  props: {'points': Uint8Array<ArrayBuffer>, 'control_points': Uint8Array<ArrayBuffer>, 'line_width': number, 'color': [number, number, number], 'segments': (number | null)};
}
/** Message from server->client carrying splattable Gaussians.
 *
 * (automatically generated)
 */
export interface GaussianSplatsMessage {
  type: "GaussianSplatsMessage";
  name: string;
  scene_id: string;
  props: {'centers': Uint8Array<ArrayBuffer>, 'scales': Uint8Array<ArrayBuffer>, 'wxyzs': Uint8Array<ArrayBuffer>, 'rgbs': Uint8Array<ArrayBuffer>, 'opacities': Uint8Array<ArrayBuffer>};
}
/** Remove a particular node from the scene.
 *
 * (automatically generated)
 */
export interface RemoveSceneNodeMessage {
  type: "RemoveSceneNodeMessage";
  name: string;
  scene_id: string;
}
/** Server -> client: create a new named scene tab.
 *
 * (automatically generated)
 */
export interface CreateSceneMessage {
  type: "CreateSceneMessage";
  scene_id: string;
  label: string;
}
/** Server -> client: remove a scene tab and all its nodes.
 *
 * (automatically generated)
 */
export interface RemoveSceneMessage {
  type: "RemoveSceneMessage";
  scene_id: string;
}
/** Server -> client: switch the active scene tab.
 *
 * (automatically generated)
 */
export interface SetActiveSceneMessage {
  type: "SetActiveSceneMessage";
  scene_id: string;
}
/** GuiFolderMessage(uuid: 'str', container_uuid: 'str', props: 'GuiFolderProps')
 *
 * (automatically generated)
 */
export interface GuiFolderMessage {
  type: "GuiFolderMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, 'label': string, 'visible': boolean, 'expand_by_default': boolean};
}
/** GuiMarkdownMessage(uuid: 'str', container_uuid: 'str', props: 'GuiMarkdownProps')
 *
 * (automatically generated)
 */
export interface GuiMarkdownMessage {
  type: "GuiMarkdownMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, '_markdown': string, 'visible': boolean};
}
/** GuiHtmlMessage(uuid: 'str', container_uuid: 'str', props: 'GuiHtmlProps')
 *
 * (automatically generated)
 */
export interface GuiHtmlMessage {
  type: "GuiHtmlMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, 'content': string, 'visible': boolean};
}
/** GuiProgressBarMessage(uuid: 'str', value: 'float', container_uuid: 'str', props: 'GuiProgressBarProps')
 *
 * (automatically generated)
 */
export interface GuiProgressBarMessage {
  type: "GuiProgressBarMessage";
  uuid: string;
  value: number;
  container_uuid: string;
  props: {'order': number, 'animated': boolean, 'color': ('dark' | 'gray' | 'red' | 'pink' | 'grape' | 'violet' | 'indigo' | 'blue' | 'cyan' | 'green' | 'lime' | 'yellow' | 'orange' | 'teal' | [number, number, number] | null), 'visible': boolean};
}
/** GuiPlotlyMessage(uuid: 'str', container_uuid: 'str', props: 'GuiPlotlyProps')
 *
 * (automatically generated)
 */
export interface GuiPlotlyMessage {
  type: "GuiPlotlyMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, '_plotly_json_str': string, 'aspect': number, 'visible': boolean};
}
/** GuiUplotMessage(uuid: 'str', container_uuid: 'str', props: 'GuiUplotProps')
 *
 * (automatically generated)
 */
export interface GuiUplotMessage {
  type: "GuiUplotMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, 'data': Uint8Array<ArrayBuffer>[], 'mode': (1 | 2 | null), 'title': (string | null), 'series': ({'show'?: boolean, 'class'?: string, 'scale'?: string, 'auto'?: boolean, 'sorted'?: 0 | 1 | -1, 'spanGaps'?: boolean, 'gaps'?: ([number, number][] | never), 'pxAlign'?: (number | boolean), 'label'?: (string | never), 'value'?: (string | never), 'values'?: never, 'paths'?: never, 'points'?: {'show'?: (boolean | never), 'paths'?: never, 'filter'?: (number[] | null | never), 'size'?: number, 'space'?: number, 'width'?: number, 'stroke'?: string, 'dash'?: number[], 'cap'?: string, 'fill'?: string}, 'facets'?: ({'scale': string, 'auto'?: boolean, 'sorted'?: 0 | 1 | -1})[], 'width'?: number, 'stroke'?: string, 'fill'?: string, 'fillTo'?: (number | never), 'dash'?: number[], 'cap'?: string, 'alpha'?: number, 'idxs'?: [number, number], 'min'?: number, 'max'?: number})[], 'bands': (({'series': [number, number], 'fill'?: string, 'dir'?: (1 | -1)})[] | null), 'scales': ({[key: string]: {'time'?: boolean, 'auto'?: (boolean | never), 'range'?: ([(number | null), (number | null)] | never | any), 'from'?: string, 'distr'?: 1 | 2 | 3 | 4 | 100, 'log'?: (10 | 2), 'clamp'?: (number | never), 'asinh'?: number, 'fwd'?: never, 'bwd'?: never, 'min'?: number, 'max'?: number, 'dir'?: (1 | -1), 'ori'?: (0 | 1), 'key'?: string}} | null), 'axes': (({'show'?: boolean, 'scale'?: string, 'side'?: 0 | 1 | 2 | 3, 'size'?: (number | never), 'gap'?: number, 'font'?: string, 'lineGap'?: number, 'stroke'?: string, 'label'?: (string | never), 'labelSize'?: number, 'labelGap'?: number, 'labelFont'?: string, 'space'?: (number | never), 'incrs'?: (number[] | never), 'splits'?: (number[] | never), 'filter'?: never, 'values'?: ((string | number | null)[] | never | string | (string | number | null)[][]), 'rotate'?: (number | never), 'align'?: 1 | 2, 'alignTo'?: 1 | 2, 'grid'?: {'show'?: boolean, 'stroke'?: string, 'width'?: number, 'dash'?: number[], 'cap'?: string, 'filter'?: never}, 'ticks'?: {'show'?: boolean, 'stroke'?: string, 'width'?: number, 'dash'?: number[], 'cap'?: string, 'filter'?: never, 'size'?: number}, 'border'?: {'show'?: boolean, 'stroke'?: string, 'width'?: number, 'dash'?: number[], 'cap'?: string}})[] | null), 'legend': ({'show'?: boolean, 'live'?: boolean, 'isolate'?: boolean, 'markers'?: {'show'?: boolean, 'width'?: (number | never), 'stroke'?: string, 'fill'?: string, 'dash'?: string}, 'mount'?: any, 'idx'?: (number | null), 'idxs'?: (number | null)[], 'values'?: (string | never)[]} | null), 'cursor': ({'show'?: boolean, 'x'?: boolean, 'y'?: boolean, 'left'?: number, 'top'?: number, 'idx'?: (number | null), 'dataIdx'?: never, 'idxs'?: (number | null)[], 'move'?: never, 'points'?: {'show'?: (boolean | never), 'one'?: boolean, 'size'?: (number | never), 'bbox'?: never, 'width'?: (number | never), 'stroke'?: string, 'fill'?: string}, 'bind'?: {'mousedown'?: never, 'mouseup'?: never, 'click'?: never, 'dblclick'?: never, 'mousemove'?: never, 'mouseleave'?: never, 'mouseenter'?: never}, 'drag'?: {'setScale'?: boolean, 'x'?: boolean, 'y'?: boolean, 'dist'?: number, 'uni'?: number, 'click'?: any}, 'sync'?: {'key': string, 'setSeries'?: boolean, 'scales'?: [(string | null), (string | null)], 'match'?: [never, never, any, any, never], 'filters'?: any, 'values'?: [number, number]}, 'focus'?: {'prox': number, 'bias'?: 0 | 1 | -1, 'dist'?: any}, 'hover'?: {'prox'?: (number | null | any), 'bias'?: 0 | 1 | -1, 'skip'?: any[]}, 'lock'?: boolean, 'event'?: never} | null), 'focus': ({'alpha': number} | null), 'aspect': number, 'visible': boolean};
}
/** GuiImageMessage(uuid: 'str', container_uuid: 'str', props: 'GuiImageProps')
 *
 * (automatically generated)
 */
export interface GuiImageMessage {
  type: "GuiImageMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, 'label': (string | null), '_data': (Uint8Array<ArrayBuffer> | null), '_format': 'jpeg' | 'png', 'visible': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none'};
}
/** GuiTabGroupMessage(uuid: 'str', container_uuid: 'str', props: 'GuiTabGroupProps')
 *
 * (automatically generated)
 */
export interface GuiTabGroupMessage {
  type: "GuiTabGroupMessage";
  uuid: string;
  container_uuid: string;
  props: {'_tab_labels': string[], '_tab_icon_names': (string | null)[], '_tab_container_ids': string[], 'order': number, 'visible': boolean};
}
/** GuiButtonMessage(uuid: 'str', value: 'bool', container_uuid: 'str', props: 'GuiButtonProps')
 *
 * (automatically generated)
 */
export interface GuiButtonMessage {
  type: "GuiButtonMessage";
  uuid: string;
  value: boolean;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'color': ('dark' | 'gray' | 'red' | 'pink' | 'grape' | 'violet' | 'indigo' | 'blue' | 'cyan' | 'green' | 'lime' | 'yellow' | 'orange' | 'teal' | [number, number, number] | null), '_icon_name': (string | null), 'has_click_listener': boolean};
}
/** GuiUploadButtonMessage(uuid: 'str', container_uuid: 'str', props: 'GuiUploadButtonProps')
 *
 * (automatically generated)
 */
export interface GuiUploadButtonMessage {
  type: "GuiUploadButtonMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'color': ('dark' | 'gray' | 'red' | 'pink' | 'grape' | 'violet' | 'indigo' | 'blue' | 'cyan' | 'green' | 'lime' | 'yellow' | 'orange' | 'teal' | [number, number, number] | null), '_icon_name': (string | null), 'mime_type': string};
}
/** GuiSliderMessage(uuid: 'str', value: 'float', container_uuid: 'str', props: 'GuiSliderProps')
 *
 * (automatically generated)
 */
export interface GuiSliderMessage {
  type: "GuiSliderMessage";
  uuid: string;
  value: number;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'min': number, 'max': number, 'step': number, 'precision': number, '_marks': (({'value': number, 'label': (string | null)})[] | null), 'has_drag_listener': boolean};
}
/** GuiMultiSliderMessage(uuid: 'str', value: 'tuple[float, ...]', container_uuid: 'str', props: 'GuiMultiSliderProps')
 *
 * (automatically generated)
 */
export interface GuiMultiSliderMessage {
  type: "GuiMultiSliderMessage";
  uuid: string;
  value: number[];
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'min': number, 'max': number, 'step': number, 'min_range': (number | null), 'precision': number, 'fixed_endpoints': boolean, '_marks': (({'value': number, 'label': (string | null)})[] | null)};
}
/** GuiNumberMessage(uuid: 'str', value: 'float', container_uuid: 'str', props: 'GuiNumberProps')
 *
 * (automatically generated)
 */
export interface GuiNumberMessage {
  type: "GuiNumberMessage";
  uuid: string;
  value: number;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'precision': number, 'step': number, 'min': (number | null), 'max': (number | null), 'has_focus_listener': boolean, 'has_blur_listener': boolean};
}
/** GuiRgbMessage(uuid: 'str', value: 'tuple[int, int, int]', container_uuid: 'str', props: 'GuiRgbProps')
 *
 * (automatically generated)
 */
export interface GuiRgbMessage {
  type: "GuiRgbMessage";
  uuid: string;
  value: [number, number, number];
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none'};
}
/** GuiRgbaMessage(uuid: 'str', value: 'tuple[int, int, int, int]', container_uuid: 'str', props: 'GuiRgbaProps')
 *
 * (automatically generated)
 */
export interface GuiRgbaMessage {
  type: "GuiRgbaMessage";
  uuid: string;
  value: [number, number, number, number];
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none'};
}
/** GuiCheckboxMessage(uuid: 'str', value: 'bool', container_uuid: 'str', props: 'GuiCheckboxProps')
 *
 * (automatically generated)
 */
export interface GuiCheckboxMessage {
  type: "GuiCheckboxMessage";
  uuid: string;
  value: boolean;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none'};
}
/** GuiToggleButtonMessage(uuid: 'str', value: 'bool', container_uuid: 'str', props: 'GuiToggleButtonProps')
 *
 * (automatically generated)
 */
export interface GuiToggleButtonMessage {
  type: "GuiToggleButtonMessage";
  uuid: string;
  value: boolean;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'color': ('dark' | 'gray' | 'red' | 'pink' | 'grape' | 'violet' | 'indigo' | 'blue' | 'cyan' | 'green' | 'lime' | 'yellow' | 'orange' | 'teal' | [number, number, number] | null), '_icon_name': (string | null)};
}
/** GuiListMessage(uuid: 'str', value: 'tuple[int, ...] | int | None', container_uuid: 'str', props: 'GuiListProps')
 *
 * (automatically generated)
 */
export interface GuiListMessage {
  type: "GuiListMessage";
  uuid: string;
  value: (number[] | number | null);
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'options': string[], 'multi_select': boolean, 'row_buttons': (string[] | null), 'orientation': 'vertical' | 'horizontal'};
}
/** GuiTableMessage(uuid: 'str', value: 'tuple[int, int] | tuple[int, ...] | int | None', container_uuid: 'str', props: 'GuiTableProps')
 *
 * (automatically generated)
 */
export interface GuiTableMessage {
  type: "GuiTableMessage";
  uuid: string;
  value: ([number, number] | number[] | number | null);
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'columns': string[], 'rows': string[][], 'editable': boolean, 'cell_selectable': boolean, 'boolean_columns': number[], 'row_buttons': (string[] | null), 'cell_buttons': ((string | null)[][] | null), 'dropdown_columns': ({[key: number]: string[]} | null), 'toggle_columns': number[], 'row_selection_radio': boolean};
}
/** GuiVector2Message(uuid: 'str', value: 'tuple[float, float]', container_uuid: 'str', props: 'GuiVector2Props')
 *
 * (automatically generated)
 */
export interface GuiVector2Message {
  type: "GuiVector2Message";
  uuid: string;
  value: [number, number];
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'min': ([number, number] | null), 'max': ([number, number] | null), 'step': number, 'precision': number};
}
/** GuiVector3Message(uuid: 'str', value: 'tuple[float, float, float]', container_uuid: 'str', props: 'GuiVector3Props')
 *
 * (automatically generated)
 */
export interface GuiVector3Message {
  type: "GuiVector3Message";
  uuid: string;
  value: [number, number, number];
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'min': ([number, number, number] | null), 'max': ([number, number, number] | null), 'step': number, 'precision': number};
}
/** GuiTextMessage(uuid: 'str', value: 'str', container_uuid: 'str', props: 'GuiTextProps')
 *
 * (automatically generated)
 */
export interface GuiTextMessage {
  type: "GuiTextMessage";
  uuid: string;
  value: string;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'multiline': boolean, 'has_focus_listener': boolean, 'has_blur_listener': boolean};
}
/** GuiDropdownMessage(uuid: 'str', value: 'str', container_uuid: 'str', props: 'GuiDropdownProps')
 *
 * (automatically generated)
 */
export interface GuiDropdownMessage {
  type: "GuiDropdownMessage";
  uuid: string;
  value: string;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'options': string[], 'searchable': boolean};
}
/** GuiButtonGroupMessage(uuid: 'str', value: 'str', container_uuid: 'str', props: 'GuiButtonGroupProps')
 *
 * (automatically generated)
 */
export interface GuiButtonGroupMessage {
  type: "GuiButtonGroupMessage";
  uuid: string;
  value: string;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'options': string[]};
}
/** GuiMenuMessage(uuid: 'str', value: 'bool', container_uuid: 'str', props: 'GuiMenuProps')
 *
 * (automatically generated)
 */
export interface GuiMenuMessage {
  type: "GuiMenuMessage";
  uuid: string;
  value: boolean;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', '_icon_name': (string | null), 'menu_trigger': 'click' | 'hover' | 'context_menu'};
}
/** GuiActivityBarItemMessage(uuid: 'str', value: 'bool', container_uuid: 'str', props: 'GuiActivityBarItemProps')
 *
 * (automatically generated)
 */
export interface GuiActivityBarItemMessage {
  type: "GuiActivityBarItemMessage";
  uuid: string;
  value: boolean;
  container_uuid: string;
  props: {'order': number, '_icon_name': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'active': boolean, 'linked_container_uuid': (string | null), 'has_click_listener': boolean};
}
/** GuiRadioMessage(uuid: 'str', value: 'str', container_uuid: 'str', props: 'GuiRadioProps')
 *
 * (automatically generated)
 */
export interface GuiRadioMessage {
  type: "GuiRadioMessage";
  uuid: string;
  value: string;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'options': string[], 'orientation': 'horizontal' | 'vertical', 'variant': 'default' | 'segmented'};
}
/** GUI component message for a toolbar container.
 *
 * (automatically generated)
 */
export interface GuiToolbarContainerMessage {
  type: "GuiToolbarContainerMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, 'visible': boolean, 'orientation': 'horizontal' | 'vertical'};
}
/** GUI component message for a toolbar icon button.
 *
 * (automatically generated)
 */
export interface GuiToolbarIconButtonMessage {
  type: "GuiToolbarIconButtonMessage";
  uuid: string;
  value: boolean;
  container_uuid: string;
  props: {'order': number, '_icon_name': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'active': boolean, 'color': ('dark' | 'gray' | 'red' | 'pink' | 'grape' | 'violet' | 'indigo' | 'blue' | 'cyan' | 'green' | 'lime' | 'yellow' | 'orange' | 'teal' | [number, number, number] | null), 'has_click_listener': boolean};
}
/** GUI component message for a toolbar separator.
 *
 * (automatically generated)
 */
export interface GuiToolbarSeparatorMessage {
  type: "GuiToolbarSeparatorMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, 'visible': boolean};
}
/** GUI component message for a toolbar dropdown menu.
 *
 * (automatically generated)
 */
export interface GuiToolbarDropdownMessage {
  type: "GuiToolbarDropdownMessage";
  uuid: string;
  value: string;
  container_uuid: string;
  props: {'order': number, '_icon_name': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'options': string[]};
}
/** GuiDateMessage(uuid: 'str', value: 'str | None', container_uuid: 'str', props: 'GuiDateProps')
 *
 * (automatically generated)
 */
export interface GuiDateMessage {
  type: "GuiDateMessage";
  uuid: string;
  value: (string | null);
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'min_date': (string | null), 'max_date': (string | null), 'clearable': boolean, 'placeholder': string};
}
/** GuiTreeMessage(uuid: 'str', value: 'tuple[str, ...] | str | None', container_uuid: 'str', props: 'GuiTreeProps')
 *
 * (automatically generated)
 */
export interface GuiTreeMessage {
  type: "GuiTreeMessage";
  uuid: string;
  value: (string[] | string | null);
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'data': {[key: string]: any}[], 'selectable': boolean, 'multi_select': boolean, 'default_expanded': boolean, 'row_actions': {[key: string]: any}[]};
}
/** GUI component message for a file browser widget.
 *
 * (automatically generated)
 */
export interface GuiFileBrowserMessage {
  type: "GuiFileBrowserMessage";
  uuid: string;
  value: (string[] | string | null);
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'data': {[key: string]: any}[], 'selectable': boolean, 'multi_select': boolean, 'default_expanded': boolean, 'show_search': boolean, 'show_breadcrumbs': boolean, 'editable': boolean, 'draggable': boolean, 'custom_actions': {[key: string]: any}[], 'row_actions': {[key: string]: any}[]};
}
/** GuiLabelMessage(uuid: 'str', value: 'str', container_uuid: 'str', props: 'GuiLabelProps')
 *
 * (automatically generated)
 */
export interface GuiLabelMessage {
  type: "GuiLabelMessage";
  uuid: string;
  value: string;
  container_uuid: string;
  props: {'order': number, 'visible': boolean, 'color': ('dark' | 'gray' | 'red' | 'pink' | 'grape' | 'violet' | 'indigo' | 'blue' | 'cyan' | 'green' | 'lime' | 'yellow' | 'orange' | 'teal' | [number, number, number] | null), '_icon_name': (string | null)};
}
/** GuiStatusMessage(uuid: 'str', value: 'bool', container_uuid: 'str', props: 'GuiButtonProps')
 *
 * (automatically generated)
 */
export interface GuiStatusMessage {
  type: "GuiStatusMessage";
  uuid: string;
  value: boolean;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'color': ('dark' | 'gray' | 'red' | 'pink' | 'grape' | 'violet' | 'indigo' | 'blue' | 'cyan' | 'green' | 'lime' | 'yellow' | 'orange' | 'teal' | [number, number, number] | null), '_icon_name': (string | null), 'has_click_listener': boolean};
}
/** Message to add a button to the sidebar panel header toolbar.
 *
 * (automatically generated)
 */
export interface GuiToolbarButtonMessage {
  type: "GuiToolbarButtonMessage";
  uuid: string;
  value: boolean;
  container_uuid: string;
  props: {'order': number, 'label': string, 'hint': (string | null), 'visible': boolean, 'disabled': boolean, 'control_layout': 'horizontal' | 'vertical' | 'none', 'color': ('dark' | 'gray' | 'red' | 'pink' | 'grape' | 'violet' | 'indigo' | 'blue' | 'cyan' | 'green' | 'lime' | 'yellow' | 'orange' | 'teal' | [number, number, number] | null), '_icon_name': (string | null), 'priority': number, 'linked_container_uuid': (string | null), 'panel_title': (string | null)};
}
/** Message to add a visual separator/divider to the GUI.
 *
 * (automatically generated)
 */
export interface GuiSeparatorMessage {
  type: "GuiSeparatorMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, 'visible': boolean};
}
/** Message to add a log/console output widget to the GUI.
 *
 * (automatically generated)
 */
export interface GuiLogMessage {
  type: "GuiLogMessage";
  uuid: string;
  container_uuid: string;
  props: {'order': number, 'visible': boolean, 'max_lines': number, 'auto_scroll': boolean, 'max_height': number};
}
/** Sent server->client to remove a GUI element.
 *
 * (automatically generated)
 */
export interface GuiRemoveMessage {
  type: "GuiRemoveMessage";
  uuid: string;
}
/** Message for running some arbitrary Javascript on the client.
 * We use this to set up the Plotly.js package, via the plotly.min.js source
 * code.
 *
 * (automatically generated)
 */
export interface RunJavascriptMessage {
  type: "RunJavascriptMessage";
  source: string;
}
/** Notification message.
 *
 * (automatically generated)
 */
export interface NotificationMessage {
  type: "NotificationMessage";
  mode: 'show' | 'update';
  uuid: string;
  props: {'title': string, 'body': string, 'loading': boolean, 'with_close_button': boolean, 'auto_close_seconds': (number | null), 'color': ('dark' | 'gray' | 'red' | 'pink' | 'grape' | 'violet' | 'indigo' | 'blue' | 'cyan' | 'green' | 'lime' | 'yellow' | 'orange' | 'teal' | [number, number, number] | null)};
}
/** Remove a specific notification.
 *
 * (automatically generated)
 */
export interface RemoveNotificationMessage {
  type: "RemoveNotificationMessage";
  uuid: string;
}
/** Message for a posed viewer camera.
 * Pose is in the form T_world_camera, OpenCV convention, +Z forward.
 * 
 *
 * (automatically generated)
 */
export interface ViewerCameraMessage {
  type: "ViewerCameraMessage";
  wxyz: [number, number, number, number];
  position: [number, number, number];
  fov: number;
  zoom: number;
  near: number;
  far: number;
  image_height: number;
  image_width: number;
}
/** Server -> client: configure the timeline bar.
 *
 * (automatically generated)
 */
export interface TimelineConfigMessage {
  type: "TimelineConfigMessage";
  duration: number;
  fps: number;
  loop: boolean;
  speed: number;
  visible: boolean;
  editor_mode: 'advanced' | 'camera';
}
/** Server -> client: sync playback state.
 *
 * (automatically generated)
 */
export interface TimelinePlaybackStateMessage {
  type: "TimelinePlaybackStateMessage";
  playing: boolean;
  time: number;
  speed: number;
}
/** Client -> server: user scrubbed to a time.
 *
 * (automatically generated)
 */
export interface TimelineSeekMessage {
  type: "TimelineSeekMessage";
  time: number;
}
/** Client -> server: user toggled play/pause.
 *
 * (automatically generated)
 */
export interface TimelinePlayPauseMessage {
  type: "TimelinePlayPauseMessage";
  playing: boolean;
}
/** Client -> server: user changed the playback speed.
 *
 * (automatically generated)
 */
export interface TimelineSetSpeedMessage {
  type: "TimelineSetSpeedMessage";
  speed: number;
}
/** Client -> server: user changed the timeline FPS.
 *
 * (automatically generated)
 */
export interface TimelineSetFpsMessage {
  type: "TimelineSetFpsMessage";
  fps: number;
}
/** Server -> client: remove the timeline bar.
 *
 * (automatically generated)
 */
export interface TimelineRemoveMessage {
  type: "TimelineRemoveMessage";
}
/** Server -> client: authoritative registry of animatable properties.
 *
 * (automatically generated)
 */
export interface AnimationRegistryMessage {
  type: "AnimationRegistryMessage";
  specs: ({'owner_kind': 'scene' | 'scene_node' | 'viewport', 'property_id': string, 'display_name': string, 'category': string, 'group': string, 'ui_order': number, 'keyable': boolean, 'visible_in_editor': boolean, 'value_type': 'float' | 'bool' | 'vec3' | 'quat' | 'color' | 'string', 'editor_kind': 'number' | 'boolean' | 'string' | 'enum' | 'vec3' | 'quat' | 'color', 'component_labels': (string[] | null), 'default_interpolation': 'step' | 'linear' | 'slerp' | 'cubic', 'allowed_interpolations': ('step' | 'linear' | 'slerp' | 'cubic')[], 'status': 'implemented' | 'reserved' | 'unsupported', 'capture_supported': boolean, 'implemented': boolean, 'render_affecting': boolean, 'subgroup': (string | null), 'read_only': boolean, 'advanced': boolean, 'unit': (string | null), 'display_mode': (string | null), 'time_display_preference': ('seconds' | 'frames' | 'timecode' | null), 'applicable_message_types': (string[] | null), 'enum_values': (string[] | null)})[];
}
/** Server -> client: authoritative full-replacement reusable animation snapshot.
 * 
 * Lifecycle semantics:
 * - Create: a new canonical entity appears in `assets` or `camera_bundles`.
 * - Update / rename: the same entity `id` remains present with updated fields.
 * - Remove: the entity is absent from the newest snapshot.
 * - Replay: this message uses one global redundancy key, so only the latest
 * library snapshot survives in the persistent websocket buffer.
 * 
 * There are intentionally no per-entity tombstone messages for library state.
 * 
 *
 * (automatically generated)
 */
export interface AnimationSequenceLibraryMessage {
  type: "AnimationSequenceLibraryMessage";
  assets: ({'id': string, 'name': string, 'duration': number, 'time_settings': {'display_rate': number, 'tick_resolution': number, 'clock_source': 'timeline'}, 'tracks': ({'id': string, 'binding': {'owner_kind': 'scene' | 'scene_node' | 'viewport', 'target_ref': string, 'property_id': string}, 'enabled': boolean, 'sections': ({'id': string, 'sequence_start_time': number, 'sequence_end_time': number, 'source_start_time': number, 'source_end_time': number, 'enabled': boolean, 'loop_mode': 'none' | 'loop', 'ease_in_duration': (number | null), 'ease_out_duration': (number | null), 'blend_in_duration': (number | null), 'blend_out_duration': (number | null), 'channels': ({'id': string, 'channel_type': 'scalar' | 'boolean' | 'string' | 'vec3' | 'quat' | 'color' | 'event_payload', 'keyframes': ({'time': number, 'value': (number | boolean | string | [number, number, number] | [number, number, number, number]), 'interpolation': ('step' | 'linear' | 'slerp' | 'cubic' | null)})[]})[], 'markers': {'id': string, 'local_time': number, 'label': string}[], 'events': ({'id': string, 'local_time': number, 'event_name': string, 'payload': (number | boolean | string | [number, number, number] | [number, number, number, number] | null)})[]})[]})[], 'camera_output_tracks': {'id': string, 'output_kind': 'viewport', 'enabled': boolean, 'sections': {'id': string, 'target_kind': 'camera_bundle', 'camera_bundle_id': string, 'sequence_start_time': number, 'sequence_end_time': number, 'source_start_time': number, 'source_end_time': number, 'enabled': boolean}[]}[], 'markers': {'id': string, 'time': number, 'label': string}[], 'preview_range': ({'start_time': number, 'end_time': number} | null), 'work_range': ({'start_time': number, 'end_time': number} | null)})[];
  camera_bundles: ({'id': string, 'asset_id': string, 'name': string, 'output_kind': 'viewport', 'position_track_id': string, 'wxyz_track_id': string, 'fov_track_id': string, 'scene_time_track_id': (string | null)})[];
}
/** Server -> client: authoritative full-replacement animation snapshot for a scene.
 * 
 * Lifecycle semantics:
 * - Create: a canonical scene entity appears in `document`.
 * - Update / rename: the same entity `id` remains present with updated fields.
 * - Remove entity: the entity is absent from the newest `document` snapshot.
 * - Remove scene document: `document=None`.
 * - Replay: this message deduplicates per `scene_id`, so only the latest
 * scene-local snapshot survives in the persistent websocket buffer.
 * 
 * There are intentionally no per-entity tombstone messages inside a scene
 * document; removal is represented by omission from the newest snapshot.
 * 
 *
 * (automatically generated)
 */
export interface AnimationDocumentMessage {
  type: "AnimationDocumentMessage";
  scene_id: string;
  document: ({'scene_id': string, 'clips': ({'id': string, 'name': string, 'duration': number, 'tracks': ({'id': string, 'binding': {'owner_kind': 'scene' | 'scene_node' | 'viewport', 'scene_id': string, 'target_ref': string, 'property_id': string}, 'keyframes': ({'time': number, 'value': (number | boolean | string | [number, number, number] | [number, number, number, number]), 'interpolation': ('step' | 'linear' | 'slerp' | 'cubic' | null)})[], 'enabled': boolean})[]})[], 'sequence_instances': ({'id': string, 'scene_id': string, 'asset_id': string, 'name': string, 'enabled': boolean, 'speed': number, 'loop': boolean, 'apply_mode': 'restore' | 'keep' | 'preview_only', 'binding_overrides': ({'handle': {'owner_kind': 'scene' | 'scene_node' | 'viewport', 'target_ref': string, 'property_id': string}, 'binding': {'owner_kind': 'scene' | 'scene_node' | 'viewport', 'scene_id': string, 'target_ref': string, 'property_id': string}})[]})[]} | null);
}
/** Client -> server: capture a keyframe for the active animation target.
 *
 * (automatically generated)
 */
export interface AnimationCaptureKeyframeMessage {
  type: "AnimationCaptureKeyframeMessage";
  scene_id: string;
  owner_kind: 'scene' | 'scene_node' | 'viewport';
  target_ref: string;
  property_id: string;
  time: number;
  mode: 'add' | 'overwrite';
}
/** Client -> server: delete an exact keyframe from the active target.
 *
 * (automatically generated)
 */
export interface AnimationDeleteKeyframeMessage {
  type: "AnimationDeleteKeyframeMessage";
  scene_id: string;
  owner_kind: 'scene' | 'scene_node' | 'viewport';
  target_ref: string;
  property_id: string;
  time: number;
}
/** Client -> server: capture a keyframe for an authored camera bundle.
 *
 * (automatically generated)
 */
export interface AnimationCaptureCameraBundleKeyMessage {
  type: "AnimationCaptureCameraBundleKeyMessage";
  scene_id: string;
  camera_bundle_id: string;
  time: number;
  mode: 'add' | 'overwrite';
  ensure_output_asset_id: (string | null);
  ensure_output_track_id: (string | null);
  camera_position: ([number, number, number] | null);
  camera_wxyz: ([number, number, number, number] | null);
  camera_fov: (number | null);
}
/** Client -> server: delete an exact keyframe from an authored camera bundle.
 *
 * (automatically generated)
 */
export interface AnimationDeleteCameraBundleKeyMessage {
  type: "AnimationDeleteCameraBundleKeyMessage";
  scene_id: string;
  camera_bundle_id: string;
  time: number;
}
/** Client -> server: set or overwrite an exact keyframe value.
 *
 * (automatically generated)
 */
export interface AnimationSetKeyframeMessage {
  type: "AnimationSetKeyframeMessage";
  scene_id: string;
  owner_kind: 'scene' | 'scene_node' | 'viewport';
  target_ref: string;
  property_id: string;
  time: number;
  value: (number | boolean | string | [number, number, number] | [number, number, number, number]);
}
/** Client -> server: set interpolation on an exact keyframe.
 *
 * (automatically generated)
 */
export interface AnimationSetKeyframeInterpolationMessage {
  type: "AnimationSetKeyframeInterpolationMessage";
  scene_id: string;
  owner_kind: 'scene' | 'scene_node' | 'viewport';
  target_ref: string;
  property_id: string;
  time: number;
  interpolation: 'step' | 'linear' | 'slerp' | 'cubic';
}
/** Client -> server: create a canonical sequence section.
 *
 * (automatically generated)
 */
export interface AnimationCreateSequenceSectionMessage {
  type: "AnimationCreateSequenceSectionMessage";
  scene_id: string;
  asset_id: string;
  track_id: string;
  sequence_start_time: number;
  sequence_end_time: (number | null);
}
/** Client -> server: duplicate a canonical sequence section.
 *
 * (automatically generated)
 */
export interface AnimationDuplicateSequenceSectionMessage {
  type: "AnimationDuplicateSequenceSectionMessage";
  asset_id: string;
  track_id: string;
  section_id: string;
  sequence_start_time: (number | null);
}
/** Client -> server: split a canonical sequence section.
 *
 * (automatically generated)
 */
export interface AnimationSplitSequenceSectionMessage {
  type: "AnimationSplitSequenceSectionMessage";
  asset_id: string;
  track_id: string;
  section_id: string;
  sequence_time: number;
}
/** Client -> server: create a canonical camera output section.
 *
 * (automatically generated)
 */
export interface AnimationCreateCameraOutputSectionMessage {
  type: "AnimationCreateCameraOutputSectionMessage";
  asset_id: string;
  track_id: string;
  camera_bundle_id: string;
  sequence_start_time: number;
  sequence_end_time: (number | null);
  source_start_time: number;
  source_end_time: (number | null);
}
/** Client -> server: update a canonical sequence section.
 *
 * (automatically generated)
 */
export interface AnimationUpdateSequenceSectionMessage {
  type: "AnimationUpdateSequenceSectionMessage";
  asset_id: string;
  track_id: string;
  section_id: string;
  sequence_start_time: (number | null);
  sequence_end_time: (number | null);
  source_start_time: (number | null);
  source_end_time: (number | null);
  enabled: (boolean | null);
}
/** Client -> server: update a canonical camera output section.
 *
 * (automatically generated)
 */
export interface AnimationUpdateCameraOutputSectionMessage {
  type: "AnimationUpdateCameraOutputSectionMessage";
  asset_id: string;
  track_id: string;
  section_id: string;
  camera_bundle_id: (string | null);
  sequence_start_time: (number | null);
  sequence_end_time: (number | null);
  source_start_time: (number | null);
  source_end_time: (number | null);
  enabled: (boolean | null);
}
/** Client -> server: delete a canonical sequence section.
 *
 * (automatically generated)
 */
export interface AnimationDeleteSequenceSectionMessage {
  type: "AnimationDeleteSequenceSectionMessage";
  asset_id: string;
  track_id: string;
  section_id: string;
}
/** Client -> server: delete a canonical camera output section.
 *
 * (automatically generated)
 */
export interface AnimationDeleteCameraOutputSectionMessage {
  type: "AnimationDeleteCameraOutputSectionMessage";
  asset_id: string;
  track_id: string;
  section_id: string;
}
/** Client -> server: set or update an authored sequence preview/work range.
 *
 * (automatically generated)
 */
export interface AnimationSetSequenceRangeMessage {
  type: "AnimationSetSequenceRangeMessage";
  asset_id: string;
  range_kind: 'preview' | 'work';
  start_time: number;
  end_time: number;
}
/** Client -> server: clear an authored sequence preview/work range.
 *
 * (automatically generated)
 */
export interface AnimationClearSequenceRangeMessage {
  type: "AnimationClearSequenceRangeMessage";
  asset_id: string;
  range_kind: 'preview' | 'work';
}
/** Message for a raycast-like pointer in the scene.
 * 
 * Event types:
 * - "click": Single click event. screen_pos contains one (x, y) coordinate.
 * - "double_click": Double click event. screen_pos contains one (x, y) coordinate.
 * - "right_click": Right click event. screen_pos contains one (x, y) coordinate.
 * - "rect-select": Rectangle selection. screen_pos contains two (x, y) coordinates
 * for the min and max corners.
 * - "polygon-select": Polygon selection. screen_pos contains N (x, y) coordinates
 * defining the polygon vertices in order.
 * - "paint-select": Paint brush selection. screen_pos contains N (x, y) coordinates
 * defining the painted path.
 * 
 * origin is the viewing camera position, in world coordinates.
 * direction is the vector if a ray is projected from the camera through the
 * clicked pixel (only for click events).
 * 
 *
 * (automatically generated)
 */
export interface ScenePointerMessage {
  type: "ScenePointerMessage";
  event_type: 'click' | 'double_click' | 'right_click' | 'rect-select' | 'polygon-select' | 'paint-select';
  ray_origin: ([number, number, number] | null);
  ray_direction: ([number, number, number] | null);
  screen_pos: [number, number][];
  brush_size: (number | null);
  ctrl_key: boolean;
  shift_key: boolean;
  alt_key: boolean;
  meta_key: boolean;
  cancelled: boolean;
}
/** Message to enable/disable scene click events.
 *
 * (automatically generated)
 */
export interface ScenePointerEnableMessage {
  type: "ScenePointerEnableMessage";
  enable: boolean;
  event_type: 'click' | 'double_click' | 'right_click' | 'rect-select' | 'polygon-select' | 'paint-select';
  polygon_mode: 'discrete' | 'continuous';
  brush_size: number;
  brush_color: string;
}
/** Message sent from frontend to backend when a keyboard event occurs.
 *
 * (automatically generated)
 */
export interface KeyboardEventMessage {
  type: "KeyboardEventMessage";
  key: string;
  code: string;
  ctrl_key: boolean;
  shift_key: boolean;
  alt_key: boolean;
  meta_key: boolean;
  repeat: boolean;
}
/** Message to enable/disable keyboard event listening.
 *
 * (automatically generated)
 */
export interface KeyboardEnableMessage {
  type: "KeyboardEnableMessage";
  enable: boolean;
  key: (string | null);
}
/** Environment Map message.
 *
 * (automatically generated)
 */
export interface EnvironmentMapMessage {
  type: "EnvironmentMapMessage";
  hdri: ('apartment' | 'city' | 'dawn' | 'forest' | 'lobby' | 'night' | 'park' | 'studio' | 'sunset' | 'warehouse' | null);
  background: boolean;
  background_blurriness: number;
  background_intensity: number;
  background_wxyz: [number, number, number, number];
  environment_intensity: number;
  environment_wxyz: [number, number, number, number];
}
/** Default light message.
 *
 * (automatically generated)
 */
export interface EnableLightsMessage {
  type: "EnableLightsMessage";
  enabled: boolean;
  cast_shadow: boolean;
}
/** Scene fog message.
 *
 * (automatically generated)
 */
export interface SceneFogMessage {
  type: "SceneFogMessage";
  enabled: boolean;
  color: [number, number, number];
  near: number;
  far: number;
}
/** Server -> client message to set a skinned mesh bone's orientation.
 * 
 * As with all other messages, transforms take the `T_parent_local` convention.
 *
 * (automatically generated)
 */
export interface SetBoneOrientationMessage {
  type: "SetBoneOrientationMessage";
  name: string;
  bone_index: number;
  wxyz: [number, number, number, number];
  scene_id: string;
}
/** Server -> client message to set a skinned mesh bone's position.
 * 
 * As with all other messages, transforms take the `T_parent_local` convention.
 *
 * (automatically generated)
 */
export interface SetBonePositionMessage {
  type: "SetBonePositionMessage";
  name: string;
  bone_index: number;
  position: [number, number, number];
  scene_id: string;
}
/** Server -> client message to batch-update multiple bone poses at once.
 * 
 * Much more efficient than individual SetBoneOrientation/SetBonePosition
 * messages for skeletal animation (reduces 2N messages to 1).
 *
 * (automatically generated)
 */
export interface SetBonePosesMessage {
  type: "SetBonePosesMessage";
  name: string;
  bone_indices: Uint8Array<ArrayBuffer>;
  wxyzs: Uint8Array<ArrayBuffer>;
  positions: Uint8Array<ArrayBuffer>;
  scene_id: string;
}
/** Server -> client message to set the camera's position.
 *
 * (automatically generated)
 */
export interface SetCameraPositionMessage {
  type: "SetCameraPositionMessage";
  position: [number, number, number];
}
/** Server -> client message to set the camera's up direction.
 *
 * (automatically generated)
 */
export interface SetCameraUpDirectionMessage {
  type: "SetCameraUpDirectionMessage";
  up_direction: [number, number, number];
}
/** Server -> client message to set the camera's look-at point.
 *
 * (automatically generated)
 */
export interface SetCameraLookAtMessage {
  type: "SetCameraLookAtMessage";
  look_at: [number, number, number];
}
/** Server -> client message to set the camera's near clipping plane.
 *
 * (automatically generated)
 */
export interface SetCameraNearMessage {
  type: "SetCameraNearMessage";
  near: number;
}
/** Server -> client message to set the camera's far clipping plane.
 *
 * (automatically generated)
 */
export interface SetCameraFarMessage {
  type: "SetCameraFarMessage";
  far: number;
}
/** Server -> client message to set the camera's field of view.
 *
 * (automatically generated)
 */
export interface SetCameraFovMessage {
  type: "SetCameraFovMessage";
  fov: number;
}
/** Server -> client message to set the camera's zoom factor.
 *
 * (automatically generated)
 */
export interface SetCameraZoomMessage {
  type: "SetCameraZoomMessage";
  zoom: number;
}
/** Server -> client message to configure viewport post-processing.
 *
 * (automatically generated)
 */
export interface ViewportPostFxMessage {
  type: "ViewportPostFxMessage";
  exposure: number;
  bloom_intensity: number;
}
/** Server -> client message to set complete camera state at once.
 * 
 * Used for initial camera configuration on new client connections,
 * consolidating 6 separate messages into 1.
 *
 * (automatically generated)
 */
export interface SetCameraStateMessage {
  type: "SetCameraStateMessage";
  position: [number, number, number];
  look_at: [number, number, number];
  up_direction: [number, number, number];
  fov: number;
  zoom: number;
  near: number;
  far: number;
}
/** Server -> client message to gate ViewerCameraMessage sending.
 * 
 * When enabled=False, the client should stop streaming camera updates
 * (except for the initial connection handshake message).
 *
 * (automatically generated)
 */
export interface CameraCallbackEnableMessage {
  type: "CameraCallbackEnableMessage";
  enabled: boolean;
}
/** Server -> client message to set a scene node's orientation.
 * 
 * As with all other messages, transforms take the `T_parent_local` convention.
 *
 * (automatically generated)
 */
export interface SetOrientationMessage {
  type: "SetOrientationMessage";
  name: string;
  wxyz: [number, number, number, number];
  scene_id: string;
}
/** Server -> client message to set a scene node's position.
 * 
 * As with all other messages, transforms take the `T_parent_local` convention.
 *
 * (automatically generated)
 */
export interface SetPositionMessage {
  type: "SetPositionMessage";
  name: string;
  position: [number, number, number];
  scene_id: string;
}
/** Server -> client message to set a scene node's position and orientation atomically.
 * 
 * More efficient than separate SetOrientationMessage + SetPositionMessage
 * when both need to change.
 *
 * (automatically generated)
 */
export interface SetPoseMessage {
  type: "SetPoseMessage";
  name: string;
  wxyz: [number, number, number, number];
  position: [number, number, number];
  scene_id: string;
}
/** Client -> server message when a transform control is updated.
 * 
 * As with all other messages, transforms take the `T_parent_local` convention.
 *
 * (automatically generated)
 */
export interface TransformControlsUpdateMessage {
  type: "TransformControlsUpdateMessage";
  name: string;
  wxyz: [number, number, number, number];
  position: [number, number, number];
  scale: [number, number, number];
}
/** Client -> server message when a transform control drag starts.
 *
 * (automatically generated)
 */
export interface TransformControlsDragStartMessage {
  type: "TransformControlsDragStartMessage";
  name: string;
}
/** Client -> server message when a transform control drag ends.
 *
 * (automatically generated)
 */
export interface TransformControlsDragEndMessage {
  type: "TransformControlsDragEndMessage";
  name: string;
}
/** Client -> server message when a pivot control is updated.
 * 
 * As with all other messages, transforms take the T_parent_local convention.
 *
 * (automatically generated)
 */
export interface PivotControlsUpdateMessage {
  type: "PivotControlsUpdateMessage";
  name: string;
  wxyz: [number, number, number, number];
  position: [number, number, number];
}
/** Client -> server message when a pivot control drag starts.
 *
 * (automatically generated)
 */
export interface PivotControlsDragStartMessage {
  type: "PivotControlsDragStartMessage";
  name: string;
}
/** Client -> server message when a pivot control drag ends.
 *
 * (automatically generated)
 */
export interface PivotControlsDragEndMessage {
  type: "PivotControlsDragEndMessage";
  name: string;
}
/** Server -> client: Enable gizmo for a batched instance.
 * 
 * Creates a TransformControls gizmo AT the specified instance's position.
 * Used for batched objects like BatchedCameraFrustums.
 * 
 *
 * (automatically generated)
 */
export interface InstanceGizmoEnableMessage {
  type: "InstanceGizmoEnableMessage";
  name: string;
  instance_index: number;
  gizmo_uuid: string;
  scale: number;
  depth_test: boolean;
  opacity: number;
  mode: 'translate' | 'rotate' | 'scale';
  space: 'world' | 'local';
  scene_id: string;
}
/** Server -> client: Hide the instance gizmo.
 *
 * (automatically generated)
 */
export interface InstanceGizmoDisableMessage {
  type: "InstanceGizmoDisableMessage";
  name: string;
  gizmo_uuid: string;
  scene_id: string;
}
/** Client -> server: Instance gizmo was dragged.
 * 
 * Sent during gizmo manipulation to update instance transform.
 * 
 *
 * (automatically generated)
 */
export interface InstanceGizmoUpdateMessage {
  type: "InstanceGizmoUpdateMessage";
  name: string;
  gizmo_uuid: string;
  instance_index: number;
  wxyz: [number, number, number, number];
  position: [number, number, number];
  scale: [number, number, number];
}
/** Client -> server: Drag started on instance gizmo.
 *
 * (automatically generated)
 */
export interface InstanceGizmoDragStartMessage {
  type: "InstanceGizmoDragStartMessage";
  name: string;
  gizmo_uuid: string;
  instance_index: number;
}
/** Client -> server: Drag ended on instance gizmo.
 *
 * (automatically generated)
 */
export interface InstanceGizmoDragEndMessage {
  type: "InstanceGizmoDragEndMessage";
  name: string;
  gizmo_uuid: string;
  instance_index: number;
  final_scale: [number, number, number];
}
/** Server -> client: Enable gizmo on a scene node.
 * 
 * This is the unified gizmo system that works with any scene node.
 * 
 *
 * (automatically generated)
 */
export interface SceneNodeGizmoEnableMessage {
  type: "SceneNodeGizmoEnableMessage";
  name: string;
  props: {'mode': 'translate' | 'rotate' | 'scale', 'space': 'world' | 'local', 'scale': number, 'line_width': number, 'depth_test': boolean, 'opacity': number};
  scene_id: string;
}
/** Server -> client: Disable gizmo on a scene node.
 *
 * (automatically generated)
 */
export interface SceneNodeGizmoDisableMessage {
  type: "SceneNodeGizmoDisableMessage";
  name: string;
  scene_id: string;
}
/** Client -> server: Scene node gizmo was dragged.
 *
 * (automatically generated)
 */
export interface SceneNodeGizmoUpdateMessage {
  type: "SceneNodeGizmoUpdateMessage";
  name: string;
  wxyz: [number, number, number, number];
  position: [number, number, number];
}
/** Client -> server: Drag started on scene node gizmo.
 *
 * (automatically generated)
 */
export interface SceneNodeGizmoDragStartMessage {
  type: "SceneNodeGizmoDragStartMessage";
  name: string;
}
/** Client -> server: Drag ended on scene node gizmo.
 *
 * (automatically generated)
 */
export interface SceneNodeGizmoDragEndMessage {
  type: "SceneNodeGizmoDragEndMessage";
  name: string;
}
/** Message for rendering a background image.
 *
 * (automatically generated)
 */
export interface BackgroundImageMessage {
  type: "BackgroundImageMessage";
  format: 'jpeg' | 'png';
  rgb_data: (Uint8Array<ArrayBuffer> | null);
  depth_data: (Uint8Array<ArrayBuffer> | null);
}
/** Set the visibility of a particular node in the scene.
 *
 * (automatically generated)
 */
export interface SetSceneNodeVisibilityMessage {
  type: "SetSceneNodeVisibilityMessage";
  name: string;
  visible: boolean;
  scene_id: string;
}
/** Set the clickability of a particular node in the scene.
 *
 * (automatically generated)
 */
export interface SetSceneNodeClickableMessage {
  type: "SetSceneNodeClickableMessage";
  name: string;
  clickable: boolean;
  scene_id: string;
}
/** Message for clicked objects.
 *
 * (automatically generated)
 */
export interface SceneNodeClickMessage {
  type: "SceneNodeClickMessage";
  name: string;
  instance_index: (number | null);
  ray_origin: [number, number, number];
  ray_direction: [number, number, number];
  screen_pos: [number, number];
}
/** Set the hoverability of a particular node in the scene.
 *
 * (automatically generated)
 */
export interface SetSceneNodeHoverableMessage {
  type: "SetSceneNodeHoverableMessage";
  name: string;
  hoverable: boolean;
  scene_id: string;
}
/** Message for hovered objects.
 * 
 * Sent when hover state CHANGES (enter/leave), not continuously.
 * 
 *
 * (automatically generated)
 */
export interface SceneNodeHoverMessage {
  type: "SceneNodeHoverMessage";
  name: string;
  instance_index: (number | null);
  ray_origin: [number, number, number];
  ray_direction: [number, number, number];
  screen_pos: [number, number];
  is_entering: boolean;
}
/** Reset GUI.
 *
 * (automatically generated)
 */
export interface ResetGuiMessage {
  type: "ResetGuiMessage";
}
/** GuiModalMessage(order: 'float', uuid: 'str', title: 'str', with_close_button: 'bool')
 *
 * (automatically generated)
 */
export interface GuiModalMessage {
  type: "GuiModalMessage";
  order: number;
  uuid: string;
  title: string;
  with_close_button: boolean;
}
/** GuiCloseModalMessage(uuid: 'str')
 *
 * (automatically generated)
 */
export interface GuiCloseModalMessage {
  type: "GuiCloseModalMessage";
  uuid: string;
}
/** Client -> server message when a tree row action button is clicked.
 *
 * (automatically generated)
 */
export interface TreeRowActionMessage {
  type: "TreeRowActionMessage";
  uuid: string;
  action_id: string;
  node_id: string;
}
/** Client -> server message when a file/folder is renamed.
 *
 * (automatically generated)
 */
export interface FileBrowserRenameMessage {
  type: "FileBrowserRenameMessage";
  uuid: string;
  old_path: string;
  new_name: string;
}
/** Client -> server message when files/folders are deleted.
 *
 * (automatically generated)
 */
export interface FileBrowserDeleteMessage {
  type: "FileBrowserDeleteMessage";
  uuid: string;
  paths: string[];
}
/** Client -> server message when a new file/folder is created.
 *
 * (automatically generated)
 */
export interface FileBrowserCreateMessage {
  type: "FileBrowserCreateMessage";
  uuid: string;
  parent_path: string;
  name: string;
  is_folder: boolean;
}
/** Client -> server message when files/folders are moved via drag-and-drop.
 *
 * (automatically generated)
 */
export interface FileBrowserMoveMessage {
  type: "FileBrowserMoveMessage";
  uuid: string;
  source_paths: string[];
  target_path: string;
  position: 'before' | 'after' | 'inside';
}
/** Client -> server message when a custom context menu action is triggered.
 *
 * (automatically generated)
 */
export interface FileBrowserCustomActionMessage {
  type: "FileBrowserCustomActionMessage";
  uuid: string;
  action_id: string;
  paths: string[];
}
/** Client -> server message when a row action button is clicked.
 *
 * (automatically generated)
 */
export interface FileBrowserRowActionMessage {
  type: "FileBrowserRowActionMessage";
  uuid: string;
  action_id: string;
  path: string;
}
/** Server -> client message to open a file in the editor dialog.
 *
 * (automatically generated)
 */
export interface FileEditorOpenMessage {
  type: "FileEditorOpenMessage";
  uuid: string;
  file_path: string;
  content: string;
  language: string;
  readonly: boolean;
}
/** Client -> server message when user saves a file in the editor.
 *
 * (automatically generated)
 */
export interface FileEditorSaveMessage {
  type: "FileEditorSaveMessage";
  uuid: string;
  file_path: string;
  content: string;
}
/** Client -> server message when user closes the editor.
 *
 * (automatically generated)
 */
export interface FileEditorCloseMessage {
  type: "FileEditorCloseMessage";
  uuid: string;
  file_path: string;
  dirty: boolean;
}
/** Sent client<->server when any property of a GUI component is changed.
 *
 * (automatically generated)
 */
export interface GuiUpdateMessage {
  type: "GuiUpdateMessage";
  uuid: string;
  updates: {[key: string]: any};
}
/** Client -> server message when a GUI input receives focus.
 *
 * (automatically generated)
 */
export interface GuiFocusMessage {
  type: "GuiFocusMessage";
  uuid: string;
}
/** Client -> server message when a GUI input loses focus.
 *
 * (automatically generated)
 */
export interface GuiBlurMessage {
  type: "GuiBlurMessage";
  uuid: string;
}
/** Client -> server message when dragging starts on a GUI slider/number input.
 *
 * (automatically generated)
 */
export interface GuiDragStartMessage {
  type: "GuiDragStartMessage";
  uuid: string;
}
/** Client -> server message when dragging ends on a GUI slider/number input.
 *
 * (automatically generated)
 */
export interface GuiDragEndMessage {
  type: "GuiDragEndMessage";
  uuid: string;
}
/** Sent client<->server when any property of a scene node is changed.
 *
 * (automatically generated)
 */
export interface SceneNodeUpdateMessage {
  type: "SceneNodeUpdateMessage";
  name: string;
  updates: {[key: string]: any};
  scene_id: string;
}
/** Message from server->client to configure parts of the GUI.
 *
 * (automatically generated)
 */
export interface ThemeConfigurationMessage {
  type: "ThemeConfigurationMessage";
  titlebar_content: ({'buttons': (({'text': (string | null), 'icon': ('GitHub' | 'Description' | 'Keyboard' | null), 'href': (string | null)})[] | null), 'image': ({'image_url_light': string, 'image_url_dark': (string | null), 'image_alt': string, 'href': (string | null)} | null)} | null);
  show_share_button: boolean;
  left_panel_visible: boolean;
  left_panel_width: 'small' | 'medium' | 'large';
  right_panel_visible: boolean;
  right_panel_layout: 'floating' | 'collapsible' | 'fixed';
  right_panel_width: 'small' | 'medium' | 'large';
  top_panel_visible: boolean;
  vscode_theme: (string | null);
  page_title: string;
  show_hover_info: boolean;
}
/** Message from server->client requesting a render from a specified camera
 * pose.
 *
 * (automatically generated)
 */
export interface GetRenderRequestMessage {
  type: "GetRenderRequestMessage";
  format: 'image/jpeg' | 'image/png';
  height: number;
  width: number;
  quality: number;
  wxyz: [number, number, number, number];
  position: [number, number, number];
  fov: number;
}
/** Message from client->server carrying a render.
 *
 * (automatically generated)
 */
export interface GetRenderResponseMessage {
  type: "GetRenderResponseMessage";
  payload: Uint8Array<ArrayBuffer>;
}
/** Signal that a file is about to be sent.
 * 
 * This message is used to upload files from clients to the server.
 * 
 *
 * (automatically generated)
 */
export interface FileTransferStartUpload {
  type: "FileTransferStartUpload";
  source_component_uuid: string;
  transfer_uuid: string;
  filename: string;
  mime_type: string;
  part_count: number;
  size_bytes: number;
}
/** Signal that a file is about to be sent.
 * 
 * This message is used to send files to clients from the server.
 * 
 *
 * (automatically generated)
 */
export interface FileTransferStartDownload {
  type: "FileTransferStartDownload";
  save_immediately: boolean;
  transfer_uuid: string;
  filename: string;
  mime_type: string;
  part_count: number;
  size_bytes: number;
}
/** Send a file for clients to download or upload files from client.
 *
 * (automatically generated)
 */
export interface FileTransferPart {
  type: "FileTransferPart";
  source_component_uuid: (string | null);
  transfer_uuid: string;
  part_index: number;
  content: Uint8Array<ArrayBuffer>;
}
/** Send a file for clients to download or upload files from client.
 *
 * (automatically generated)
 */
export interface FileTransferPartAck {
  type: "FileTransferPartAck";
  source_component_uuid: (string | null);
  transfer_uuid: string;
  transferred_bytes: number;
  total_bytes: number;
}
/** Message from client->server to connect to the share URL server.
 *
 * (automatically generated)
 */
export interface ShareUrlRequest {
  type: "ShareUrlRequest";
}
/** Message from server->client to indicate that the share URL has been updated.
 *
 * (automatically generated)
 */
export interface ShareUrlUpdated {
  type: "ShareUrlUpdated";
  share_url: (string | null);
}
/** Message from client->server to disconnect from the share URL server.
 *
 * (automatically generated)
 */
export interface ShareUrlDisconnect {
  type: "ShareUrlDisconnect";
  label: (string | null);
}
/** Message from server->client to set the label of the GUI panel.
 *
 * (automatically generated)
 */
export interface SetGuiPanelLabelMessage {
  type: "SetGuiPanelLabelMessage";
  label: (string | null);
}
/** Message to remove a toolbar button.
 *
 * (automatically generated)
 */
export interface GuiRemoveToolbarButtonMessage {
  type: "GuiRemoveToolbarButtonMessage";
  uuid: string;
}
/** Message to append content to a log widget.
 *
 * (automatically generated)
 */
export interface GuiLogUpdateMessage {
  type: "GuiLogUpdateMessage";
  uuid: string;
  content: string;
}
/** Message to clear all content from a log widget.
 *
 * (automatically generated)
 */
export interface GuiLogClearMessage {
  type: "GuiLogClearMessage";
  uuid: string;
}
/** Server -> client message to update module state.
 * 
 * Sent when a module's state changes and needs to be synchronized
 * with connected clients.
 * 
 *
 * (automatically generated)
 */
export interface ModuleStateUpdateMessage {
  type: "ModuleStateUpdateMessage";
  module_id: string;
  state: {[key: string]: any};
}
/** Client -> server message to dispatch an action to a module.
 * 
 * Allows clients to trigger behavior in server-side modules.
 * 
 *
 * (automatically generated)
 */
export interface ModuleActionMessage {
  type: "ModuleActionMessage";
  module_id: string;
  action: string;
  payload: {[key: string]: any};
}
/** Server -> client message to register available modules.
 * 
 * Sent on client connection to inform the client about available modules.
 * 
 *
 * (automatically generated)
 */
export interface ModuleRegisterMessage {
  type: "ModuleRegisterMessage";
  modules: {[key: string]: any}[];
}
/** Server -> client message to enable/disable a module.
 *
 * (automatically generated)
 */
export interface ModuleEnableMessage {
  type: "ModuleEnableMessage";
  module_id: string;
  enabled: boolean;
}
/** Server -> client message to register available apps.
 * 
 * Sent on client connection to inform the client about available apps.
 * 
 *
 * (automatically generated)
 */
export interface AppRegisterMessage {
  type: "AppRegisterMessage";
  apps: {[key: string]: any}[];
}
/** Server -> client message to enable/disable an app.
 *
 * (automatically generated)
 */
export interface AppEnableMessage {
  type: "AppEnableMessage";
  app_id: string;
  enabled: boolean;
}
/** Server -> client message to send app configuration.
 * 
 * Sent when an app's configuration is updated.
 * 
 *
 * (automatically generated)
 */
export interface AppConfigMessage {
  type: "AppConfigMessage";
  app_id: string;
  config: {[key: string]: any};
}
/** Server -> client: Display an image in the viewer.
 *
 * (automatically generated)
 */
export interface ImageViewerShowMessage {
  type: "ImageViewerShowMessage";
  viewer_uuid: string;
  image_uuid: string;
  label: (string | null);
  _format: 'jpeg' | 'png';
  _data: (Uint8Array<ArrayBuffer> | null);
  transfer_uuid: (string | null);
  width: number;
  height: number;
  metadata: ({[key: string]: any} | null);
  enable_zoom: boolean;
  enable_metadata: boolean;
}
/** Server -> client: Update properties of an existing image.
 *
 * (automatically generated)
 */
export interface ImageViewerUpdateMessage {
  type: "ImageViewerUpdateMessage";
  viewer_uuid: string;
  image_uuid: string;
  updates: {[key: string]: any};
}
/** Server -> client: Remove an image from the viewer.
 *
 * (automatically generated)
 */
export interface ImageViewerRemoveMessage {
  type: "ImageViewerRemoveMessage";
  viewer_uuid: string;
  image_uuid: string;
}
/** Server -> client: Set the active/displayed image.
 *
 * (automatically generated)
 */
export interface ImageViewerSetActiveMessage {
  type: "ImageViewerSetActiveMessage";
  viewer_uuid: string;
  image_uuid: string;
}
/** Server -> client: Set up comparison view.
 *
 * (automatically generated)
 */
export interface ImageViewerCompareMessage {
  type: "ImageViewerCompareMessage";
  viewer_uuid: string;
  comparison_uuid: string;
  image_uuids: string[];
  mode: 'side_by_side' | 'overlay' | 'swipe' | 'grid';
  sync_zoom: boolean;
  labels: (string[] | null);
}
/** Server -> client: Histogram data for an image.
 *
 * (automatically generated)
 */
export interface ImageViewerHistogramMessage {
  type: "ImageViewerHistogramMessage";
  viewer_uuid: string;
  image_uuid: string;
  histograms: {[key: string]: number[]};
  bins: number;
}
/** Client <-> server: Sync zoom/pan state.
 *
 * (automatically generated)
 */
export interface ImageViewerZoomMessage {
  type: "ImageViewerZoomMessage";
  viewer_uuid: string;
  image_uuid: string;
  zoom_level: number;
  pan_x: number;
  pan_y: number;
}
/** Client -> server: Request an image edit operation.
 *
 * (automatically generated)
 */
export interface ImageViewerEditMessage {
  type: "ImageViewerEditMessage";
  viewer_uuid: string;
  image_uuid: string;
  operation: string;
  params: {[key: string]: any};
}
/** Client -> server: Request to export/save an image.
 *
 * (automatically generated)
 */
export interface ImageViewerExportMessage {
  type: "ImageViewerExportMessage";
  viewer_uuid: string;
  image_uuid: string;
  format: 'png' | 'jpeg' | 'webp';
  quality: (number | null);
  include_edits: boolean;
}
/** Server -> client: Send viewer configuration.
 *
 * (automatically generated)
 */
export interface ImageViewerConfigMessage {
  type: "ImageViewerConfigMessage";
  viewer_uuid: string;
  enable_editing: boolean;
  enable_export: boolean;
  enable_histogram: boolean;
  enable_metadata: boolean;
  enable_comparison: boolean;
  supported_formats: string[];
}
/** Server -> All clients: authoritative state snapshot or removal.
 * 
 * When ``state`` is a dict, carries the full current state.
 * When ``state`` is None, signals that this shared state was removed.
 * Redundancy key dedup ensures only one entry per state_id in the buffer.
 * 
 *
 * (automatically generated)
 */
export interface SharedStateUpdateMessage {
  type: "SharedStateUpdateMessage";
  state_id: string;
  state: ({[key: string]: any} | null);
}
/** Client -> Server: propose field changes to a shared state.
 * 
 * The server validates, applies, and rebroadcasts as
 * SharedStateUpdateMessage.
 * 
 *
 * (automatically generated)
 */
export interface SharedStateProposeMessage {
  type: "SharedStateProposeMessage";
  state_id: string;
  updates: {[key: string]: any};
}

export type Message = 
  | CameraFrustumMessage
  | BatchedCameraFrustumsMessage
  | GlbMessage
  | FrameMessage
  | BatchedAxesMessage
  | GridMessage
  | LabelMessage
  | Gui3DMessage
  | PointCloudMessage
  | DirectionalLightMessage
  | AmbientLightMessage
  | HemisphereLightMessage
  | PointLightMessage
  | RectAreaLightMessage
  | SpotLightMessage
  | MeshMessage
  | BoxMessage
  | IcosphereMessage
  | CylinderMessage
  | SkinnedMeshMessage
  | BatchedMeshesMessage
  | BatchedGlbMessage
  | TransformControlsMessage
  | PivotControlsMessage
  | ImageMessage
  | LineSegmentsMessage
  | CatmullRomSplineMessage
  | CubicBezierSplineMessage
  | GaussianSplatsMessage
  | RemoveSceneNodeMessage
  | CreateSceneMessage
  | RemoveSceneMessage
  | SetActiveSceneMessage
  | GuiFolderMessage
  | GuiMarkdownMessage
  | GuiHtmlMessage
  | GuiProgressBarMessage
  | GuiPlotlyMessage
  | GuiUplotMessage
  | GuiImageMessage
  | GuiTabGroupMessage
  | GuiButtonMessage
  | GuiUploadButtonMessage
  | GuiSliderMessage
  | GuiMultiSliderMessage
  | GuiNumberMessage
  | GuiRgbMessage
  | GuiRgbaMessage
  | GuiCheckboxMessage
  | GuiToggleButtonMessage
  | GuiListMessage
  | GuiTableMessage
  | GuiVector2Message
  | GuiVector3Message
  | GuiTextMessage
  | GuiDropdownMessage
  | GuiButtonGroupMessage
  | GuiMenuMessage
  | GuiActivityBarItemMessage
  | GuiRadioMessage
  | GuiToolbarContainerMessage
  | GuiToolbarIconButtonMessage
  | GuiToolbarSeparatorMessage
  | GuiToolbarDropdownMessage
  | GuiDateMessage
  | GuiTreeMessage
  | GuiFileBrowserMessage
  | GuiLabelMessage
  | GuiStatusMessage
  | GuiToolbarButtonMessage
  | GuiSeparatorMessage
  | GuiLogMessage
  | GuiRemoveMessage
  | RunJavascriptMessage
  | NotificationMessage
  | RemoveNotificationMessage
  | ViewerCameraMessage
  | TimelineConfigMessage
  | TimelinePlaybackStateMessage
  | TimelineSeekMessage
  | TimelinePlayPauseMessage
  | TimelineSetSpeedMessage
  | TimelineSetFpsMessage
  | TimelineRemoveMessage
  | AnimationRegistryMessage
  | AnimationSequenceLibraryMessage
  | AnimationDocumentMessage
  | AnimationCaptureKeyframeMessage
  | AnimationDeleteKeyframeMessage
  | AnimationCaptureCameraBundleKeyMessage
  | AnimationDeleteCameraBundleKeyMessage
  | AnimationSetKeyframeMessage
  | AnimationSetKeyframeInterpolationMessage
  | AnimationCreateSequenceSectionMessage
  | AnimationDuplicateSequenceSectionMessage
  | AnimationSplitSequenceSectionMessage
  | AnimationCreateCameraOutputSectionMessage
  | AnimationUpdateSequenceSectionMessage
  | AnimationUpdateCameraOutputSectionMessage
  | AnimationDeleteSequenceSectionMessage
  | AnimationDeleteCameraOutputSectionMessage
  | AnimationSetSequenceRangeMessage
  | AnimationClearSequenceRangeMessage
  | ScenePointerMessage
  | ScenePointerEnableMessage
  | KeyboardEventMessage
  | KeyboardEnableMessage
  | EnvironmentMapMessage
  | EnableLightsMessage
  | SceneFogMessage
  | SetBoneOrientationMessage
  | SetBonePositionMessage
  | SetBonePosesMessage
  | SetCameraPositionMessage
  | SetCameraUpDirectionMessage
  | SetCameraLookAtMessage
  | SetCameraNearMessage
  | SetCameraFarMessage
  | SetCameraFovMessage
  | SetCameraZoomMessage
  | ViewportPostFxMessage
  | SetCameraStateMessage
  | CameraCallbackEnableMessage
  | SetOrientationMessage
  | SetPositionMessage
  | SetPoseMessage
  | TransformControlsUpdateMessage
  | TransformControlsDragStartMessage
  | TransformControlsDragEndMessage
  | PivotControlsUpdateMessage
  | PivotControlsDragStartMessage
  | PivotControlsDragEndMessage
  | InstanceGizmoEnableMessage
  | InstanceGizmoDisableMessage
  | InstanceGizmoUpdateMessage
  | InstanceGizmoDragStartMessage
  | InstanceGizmoDragEndMessage
  | SceneNodeGizmoEnableMessage
  | SceneNodeGizmoDisableMessage
  | SceneNodeGizmoUpdateMessage
  | SceneNodeGizmoDragStartMessage
  | SceneNodeGizmoDragEndMessage
  | BackgroundImageMessage
  | SetSceneNodeVisibilityMessage
  | SetSceneNodeClickableMessage
  | SceneNodeClickMessage
  | SetSceneNodeHoverableMessage
  | SceneNodeHoverMessage
  | ResetGuiMessage
  | GuiModalMessage
  | GuiCloseModalMessage
  | TreeRowActionMessage
  | FileBrowserRenameMessage
  | FileBrowserDeleteMessage
  | FileBrowserCreateMessage
  | FileBrowserMoveMessage
  | FileBrowserCustomActionMessage
  | FileBrowserRowActionMessage
  | FileEditorOpenMessage
  | FileEditorSaveMessage
  | FileEditorCloseMessage
  | GuiUpdateMessage
  | GuiFocusMessage
  | GuiBlurMessage
  | GuiDragStartMessage
  | GuiDragEndMessage
  | SceneNodeUpdateMessage
  | ThemeConfigurationMessage
  | GetRenderRequestMessage
  | GetRenderResponseMessage
  | FileTransferStartUpload
  | FileTransferStartDownload
  | FileTransferPart
  | FileTransferPartAck
  | ShareUrlRequest
  | ShareUrlUpdated
  | ShareUrlDisconnect
  | SetGuiPanelLabelMessage
  | GuiRemoveToolbarButtonMessage
  | GuiLogUpdateMessage
  | GuiLogClearMessage
  | ModuleStateUpdateMessage
  | ModuleActionMessage
  | ModuleRegisterMessage
  | ModuleEnableMessage
  | AppRegisterMessage
  | AppEnableMessage
  | AppConfigMessage
  | ImageViewerShowMessage
  | ImageViewerUpdateMessage
  | ImageViewerRemoveMessage
  | ImageViewerSetActiveMessage
  | ImageViewerCompareMessage
  | ImageViewerHistogramMessage
  | ImageViewerZoomMessage
  | ImageViewerEditMessage
  | ImageViewerExportMessage
  | ImageViewerConfigMessage
  | SharedStateUpdateMessage
  | SharedStateProposeMessage;
export type SceneNodeMessage = 
  | CameraFrustumMessage
  | BatchedCameraFrustumsMessage
  | GlbMessage
  | FrameMessage
  | BatchedAxesMessage
  | GridMessage
  | LabelMessage
  | Gui3DMessage
  | PointCloudMessage
  | DirectionalLightMessage
  | AmbientLightMessage
  | HemisphereLightMessage
  | PointLightMessage
  | RectAreaLightMessage
  | SpotLightMessage
  | MeshMessage
  | BoxMessage
  | IcosphereMessage
  | CylinderMessage
  | SkinnedMeshMessage
  | BatchedMeshesMessage
  | BatchedGlbMessage
  | TransformControlsMessage
  | PivotControlsMessage
  | ImageMessage
  | LineSegmentsMessage
  | CatmullRomSplineMessage
  | CubicBezierSplineMessage
  | GaussianSplatsMessage;
export type GuiComponentMessage = 
  | GuiFolderMessage
  | GuiMarkdownMessage
  | GuiHtmlMessage
  | GuiProgressBarMessage
  | GuiPlotlyMessage
  | GuiUplotMessage
  | GuiImageMessage
  | GuiTabGroupMessage
  | GuiButtonMessage
  | GuiUploadButtonMessage
  | GuiSliderMessage
  | GuiMultiSliderMessage
  | GuiNumberMessage
  | GuiRgbMessage
  | GuiRgbaMessage
  | GuiCheckboxMessage
  | GuiToggleButtonMessage
  | GuiListMessage
  | GuiTableMessage
  | GuiVector2Message
  | GuiVector3Message
  | GuiTextMessage
  | GuiDropdownMessage
  | GuiButtonGroupMessage
  | GuiMenuMessage
  | GuiActivityBarItemMessage
  | GuiRadioMessage
  | GuiToolbarContainerMessage
  | GuiToolbarIconButtonMessage
  | GuiToolbarSeparatorMessage
  | GuiToolbarDropdownMessage
  | GuiDateMessage
  | GuiTreeMessage
  | GuiFileBrowserMessage
  | GuiLabelMessage
  | GuiStatusMessage
  | GuiToolbarButtonMessage
  | GuiSeparatorMessage
  | GuiLogMessage;
const typeSetSceneNodeMessage = new Set(['CameraFrustumMessage', 'BatchedCameraFrustumsMessage', 'GlbMessage', 'FrameMessage', 'BatchedAxesMessage', 'GridMessage', 'LabelMessage', 'Gui3DMessage', 'PointCloudMessage', 'DirectionalLightMessage', 'AmbientLightMessage', 'HemisphereLightMessage', 'PointLightMessage', 'RectAreaLightMessage', 'SpotLightMessage', 'MeshMessage', 'BoxMessage', 'IcosphereMessage', 'CylinderMessage', 'SkinnedMeshMessage', 'BatchedMeshesMessage', 'BatchedGlbMessage', 'TransformControlsMessage', 'PivotControlsMessage', 'ImageMessage', 'LineSegmentsMessage', 'CatmullRomSplineMessage', 'CubicBezierSplineMessage', 'GaussianSplatsMessage']);
export function isSceneNodeMessage(message: Message): message is SceneNodeMessage {
    return typeSetSceneNodeMessage.has(message.type);
}
const typeSetGuiComponentMessage = new Set(['GuiFolderMessage', 'GuiMarkdownMessage', 'GuiHtmlMessage', 'GuiProgressBarMessage', 'GuiPlotlyMessage', 'GuiUplotMessage', 'GuiImageMessage', 'GuiTabGroupMessage', 'GuiButtonMessage', 'GuiUploadButtonMessage', 'GuiSliderMessage', 'GuiMultiSliderMessage', 'GuiNumberMessage', 'GuiRgbMessage', 'GuiRgbaMessage', 'GuiCheckboxMessage', 'GuiToggleButtonMessage', 'GuiListMessage', 'GuiTableMessage', 'GuiVector2Message', 'GuiVector3Message', 'GuiTextMessage', 'GuiDropdownMessage', 'GuiButtonGroupMessage', 'GuiMenuMessage', 'GuiActivityBarItemMessage', 'GuiRadioMessage', 'GuiToolbarContainerMessage', 'GuiToolbarIconButtonMessage', 'GuiToolbarSeparatorMessage', 'GuiToolbarDropdownMessage', 'GuiDateMessage', 'GuiTreeMessage', 'GuiFileBrowserMessage', 'GuiLabelMessage', 'GuiStatusMessage', 'GuiToolbarButtonMessage', 'GuiSeparatorMessage', 'GuiLogMessage']);
export function isGuiComponentMessage(message: Message): message is GuiComponentMessage {
    return typeSetGuiComponentMessage.has(message.type);
}
