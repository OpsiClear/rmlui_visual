export type ViewArea =
  | "PrimarySideBar"
  | "SecondarySideBar"
  | "Panel"
  | "Editor"
  | "Floating";
export type PanelAlignment = "FullWidth" | "EditorWidth" | "Left" | "Right";
export type PanelPosition = "Bottom" | "Left" | "Right" | "Top";
export type ActivityBarPosition = "Side" | "Top" | "Bottom" | "Hidden";
export type SideBarPosition = "Left" | "Right";

export interface ViewContribution {
  id: string;
  defaultArea: ViewArea;
  openByDefault?: boolean;
  title?: string;
  moveTargets?: string[];
  fixedContainer?: boolean;
}

export interface ContainerPolicy {
  fixedArea?: boolean;
  privateViews?: boolean;
  explicitMembers?: boolean;
  sidebarsOnly?: boolean;
  hostManaged?: boolean;
}

export interface ContainerContribution {
  id: string;
  defaultArea: ViewArea;
  views: string[];
  title?: string;
  policy?: ContainerPolicy;
  stacked?: boolean;
}

export interface PanelSize {
  fraction: number;
  maximized: boolean;
}

export interface ActivityDestination {
  id: string;
  title: string;
  area: ViewArea;
  icon?: string;
  activityGroup?: string;
  badge?: string;
  alert?: boolean;
  order?: number;
}

/** Shows and hides one dock. Labels are English keys. */
export interface LayoutButton {
  id: string;
  area: Exclude<ViewArea, "Editor" | "Floating">;
  label: string;
  toggle: string;
}

export interface BreadcrumbItem {
  id: string;
  label: string;
  icon?: string;
}

export interface EditorTabItem {
  id: string;
  title: string;
  icon?: string;
  kind: "viewport3d" | "collection" | "propertyPanel" | "log" | "custom" | "table" | "jobs" | "viewport2d";
  viewId?: string;
  dirty?: boolean;
  viewDirty?: boolean;
  // Closing a retained view leaves the document and any edits in its host.
  retained?: boolean;
  closable?: boolean;
  pinned?: boolean;
  preview?: boolean;
  split?: SplitOrientation;
  source?: { view: string; item: string };
  readonly breadcrumbLabels?: Readonly<Record<string, string>>;
}

export interface EditorGroupLeaf {
  kind: "leaf";
  id: string;
  tabs: EditorTabItem[];
  activeTabId: string | null;
  selectedTabIds?: readonly string[];
  selectionAnchorId?: string;
  breadcrumbs: BreadcrumbItem[];
  showTabBar?: boolean;
  locked?: boolean;
}

export type SplitOrientation = "horizontal" | "vertical";

export interface EditorSplitBranch {
  kind: "split";
  id: string;
  orientation: SplitOrientation;
  ratio: number;
  first: EditorSplitNode;
  second: EditorSplitNode;
}

export type EditorSplitNode = EditorGroupLeaf | EditorSplitBranch;
export type QuickPickPresentation = "Picker" | "Menu" | "Search";

export interface QuickPickItem {
  id: string;
  title: string;
  /** English title of a translated item. Searched and ranked like the title, never shown. */
  alias?: string;
  category?: string;
  shortcut?: string;
  enabled?: boolean;
  keywords?: string;
  disabledReason?: string;
  detail?: string;
  priority?: number;
  checked?: boolean;
}

export interface QuickPickMatchRange {
  start: number;
  end: number;
}

export interface QuickPickMatchedItem {
  item: QuickPickItem;
  index: number;
  titleMatches: QuickPickMatchRange[];
  categoryMatches: QuickPickMatchRange[];
}

export interface QuickPickPrompt {
  title?: string;
  placeholder: string;
  empty: string;
  presentation: QuickPickPresentation;
  items: QuickPickItem[];
  onAccept: (id: string) => void;
  onDismiss?: () => void;
  /** Until something is typed, head each category's rows with its name instead of prefixing their titles. */
  grouped?: boolean;
}

export interface ActionPlacement {
  surface: string;
  group: number;
  order: number;
}

export type ToolbarPresentation =
  | { role: "command" }
  | { role: "choice"; group: string }
  | { role: "toggle"; uncheckedIcon?: string };

export interface ActionDefinition {
  id: string;
  title: string;
  category?: string;
  shortcut?: string;
  keywords?: string;
  placements: ActionPlacement[];
  when?: string;
  enablement?: string;
  toolbar?: ToolbarPresentation;
}

export interface ActionStatus {
  visible: boolean;
  enabled: boolean;
  checked: boolean;
  disabledReason?: string;
}

export interface ActionContext {
  view?: string;
  scope?: string;
  item?: string;
  documentScope?: string;
  documentItem?: string;
}

/** What started a dispatch. Only code calling an action itself is a `program`. */
export type ActionTrigger = "click" | "shortcut" | "menu" | "palette" | "gesture" | "agent" | "program";

export interface ActionPresentation {
  definition: ActionDefinition;
  status: ActionStatus;
  group: number;
}

export interface MenuBarMenu {
  id: string;
  title: string;
  surface: string;
}

export interface StatusBarItem {
  id: string;
  text: string;
  tooltip?: string;
  command?: string;
  priority?: number;
  alignment: "left" | "right";
  warning?: boolean;
}

export type CollectionState = "Ready" | "Loading" | "Empty" | "Error";

export interface CollectionProgress {
  completed: number;
  total: number;
}

export interface CollectionRow {
  id: string;
  title: string;
  detail?: string;
  /** Inline by default. Stacked gives each field one line; Wrapped shows the full selectable text. */
  layout?: "Inline" | "Stacked" | "Wrapped";
  parent?: string;
  depth: number;
  expanded?: boolean;
  color?: string;
  progress?: CollectionProgress;
  badge?: string;
  disabledReason?: string;
  /** Drawn in place of the color swatch and tinted with `color`, such as "$(check_circle)". */
  icon?: string;
  /** What the icon means, for screen readers and the row's tooltip. */
  iconLabel?: string;
  /** Starts a new part of the list: a line and a little space above the row, unless it is the first one. */
  separated?: boolean;
}

export interface CollectionEmptyAction {
  id: string;
  label: string;
  enabled: boolean;
}

export interface CollectionThumbnail {
  row: string;
  width: number;
  height: number;
  rgba: Uint8Array;
}

export interface CollectionGallery {
  title: string;
  filterHint: string;
  section: string;
  detailsTitle: string;
  details: [string, string][];
  thumbnails: CollectionThumbnail[];
  search: [string, string][];
}

export interface CollectionSnapshot {
  id: string;
  label: string;
  state: CollectionState;
  message?: string;
  rows: CollectionRow[];
  tree?: boolean;
  filtering?: boolean;
  multiple?: boolean;
  scope?: string;
  rowActions?: boolean;
  /** Enter and double-click activate instead of selecting. */
  rowActivation?: boolean;
  emptyAction?: CollectionEmptyAction;
  selectedIds?: string[];
  primaryId?: string;
  gallery?: CollectionGallery;
  activityBadge?: string;
  activityBadgeAlert?: boolean;
}

export type PropertyKind =
  | "Text"
  | "Integer"
  | "Real"
  | "Boolean"
  | "Choice"
  | "Vector"
  | "Color"
  | "Time"
  | "ImagePreview";
export type PropertyKeyState = "None" | "Unkeyed" | "Animated" | "Keyed";
export type PropertyPanelPresentation = "embedded" | "multiline";

export interface PropertyChoice {
  value: string;
  label: string;
}

export interface PropertyComponent {
  suffix: string;
  label: string;
  draft: string;
  placeholder?: string;
  key?: PropertyKeyState;
}

export interface PropertyImagePreview {
  width: number;
  height: number;
  rgb: Uint8Array;
  alt: string;
}

export interface PropertyField {
  id: string;
  label: string;
  kind: PropertyKind;
  draft: string;
  value?: unknown;
  min?: number;
  max?: number;
  choices?: PropertyChoice[];
  components?: PropertyComponent[];
  key?: PropertyKeyState;
  enabled?: boolean;
  placeholder?: string;
  image?: PropertyImagePreview;
}

export interface TitleBarConfig {
  visible: boolean;
  appIcon: string;
  title: string;
  commandCenter: boolean;
  layoutControls: boolean;
  menus: MenuBarMenu[];
}
export interface TableColumn {
  id: string;
  label: string;
  numeric: boolean;
  sortable: boolean;
  widthDp: number;
}

export interface TableCell {
  text: string;
  numericValue?: number;
}

export interface TableRow {
  id: string;
  cells: TableCell[];
  selected: boolean;
  badge: string;
}

export interface TableQuery {
  sortColumn: string;
  filterText: string;
  ascending: boolean;
  offset: number;
  limit: number;
}

export interface TableSnapshot {
  viewId: string;
  revision: number;
  columns: TableColumn[];
  rows: TableRow[];
  totalRows: number;
  totalUnfiltered: number;
  query: TableQuery;
  selectedIds: string[];
  primaryId: string;
  anchorId: string;
}

export interface JobEntry {
  id: string;
  label: string;
  phase: string;
  error: string;
  fraction: number;
  running: boolean;
  cancelled: boolean;
  cancellable: boolean;
  finished: boolean;
  indeterminate?: boolean;
  etaSeconds?: number | null;
}

export interface JobsSnapshot {
  viewId: string;
  revision: number;
  entries: JobEntry[];
}

export interface DialogState {
  id: string;
  kind: "info" | "confirm" | "prompt" | "file";
  title: string;
  message: string;
  promptValue: string;
  placeholder: string;
  filters: string;
  defaultPath: string;
  fileMode: "openFile" | "openFolder" | "saveFile";
  actions: { id: string; label: string; primary: boolean; destructive: boolean }[];
  revision: number;
  open: boolean;
}

export interface TableInteraction {
  viewId: string;
  scope?: string;
  rowId?: string;
  ctrl?: boolean;
  shift?: boolean;
  // Omitted query fields use the defaults of a new query.
  query?: Partial<TableQuery>;
}

export interface JobCommand {
  viewId: string;
  jobId: string;
  command: string;
}

export interface DialogResponse {
  dialogId: string;
  revision?: number;
  actionId?: string;
  inputText?: string;
  selectedPath?: string;
  cancelled?: boolean;
}

export interface Point2D {
  x: number;
  y: number;
}

export type Rgba8 = [number, number, number, number];

export interface Viewport2DCamera {
  centerX: number;
  centerY: number;
  zoom: number;
  rotationDeg: number;
  planeZ: number;
  planeT: number;
}

export type Viewport2DTool =
  | "select"
  | "rect"
  | "ellipse"
  | "polygon"
  | "polyline"
  | "points"
  | "brush"
  | "vertexEdit"
  | "measure";

export interface Viewport2DGeometry {
  kind: "point" | "points" | "rect" | "ellipse" | "polygon" | "polyline";
  points: Point2D[];
  holes: Point2D[][];
  label: string;
}

export interface Viewport2DChannelLut {
  id: string;
  label: string;
  minVal: number;
  maxVal: number;
  gamma: number;
  opacity: number;
  tint: Rgba8;
  visible: boolean;
}

export interface Viewport2DLayerSpec {
  id: string;
  label: string;
  kind: "pyramid" | "labelMask" | "vector";
  visible: boolean;
  opacity: number;
  blend: "normal" | "additive";
  width: number;
  height: number;
  pixelSize: number;
  tileSize: number;
  levelScales: number[];
  maxLevel: number;
  channels: Viewport2DChannelLut[];
  palette: Rgba8[];
  outlineWidthPx: number;
  tileUrlTemplate: string;
  revision: number;
  overviewSourcePixelLimit?: number;
  /** Full-layer RGBA8 preview and navigator at (0, 0, 0), scoped to the current plane and layer revision. */
  overviewTileUrlTemplate?: string;
}

export interface Viewport2DVectorItem {
  id: string;
  layerId: string;
  label: string;
  geometry: Viewport2DGeometry;
  fill: Rgba8;
  stroke: Rgba8;
  selectedFill: Rgba8;
  selectedStroke: Rgba8;
  strokePx: number;
  radiusPx: number;
  selected: boolean;
  hitTestable: boolean;
  editable?: boolean;
  /** Opt in to a literal, non-interactive caption at this world-space point. */
  labelAnchor?: Point2D;
}

export interface Viewport2DState {
  viewId: string;
  revision: number;
  camera: Viewport2DCamera;
  activeTool: Viewport2DTool;
  unitName: string;
  unitsPerWorld: number;
  /** Physical spacing per world axis; scalar units remain the fallback for older clients. */
  micronsPerWorld?: Point2D;
  sourceScaleCaption?: string;
  layers: Viewport2DLayerSpec[];
  vectors: Viewport2DVectorItem[];
  reportSize?: boolean;
  readOnly?: boolean;
  emptyMessage?: string;
  fitLayerId?: string;
  /** A changed host epoch supersedes any unacknowledged navigation on this surface. */
  cameraEpoch?: number;
  modified?: boolean;
}

export type Viewport2DBounds = { minX: number; minY: number; maxX: number; maxY: number };

export interface PendingViewport2DInvalidation {
  revision: number;
  rects: Viewport2DBounds[];
  fullLayer: boolean;
}

export interface Viewport2DInvalidation {
  viewId: string;
  layerId: string;
  revision: number;
  dirtyWorldBounds?: Viewport2DBounds;
}

export interface Viewport2DCommand {
  viewId: string;
  command: string;
  layerId?: string;
  itemId?: string;
  camera?: Viewport2DCamera;
  cameraEpoch?: number;
  stateRevision?: number;
  tool?: Viewport2DTool;
  geometry?: Pick<Viewport2DGeometry, "kind" | "points"> &
    Partial<Pick<Viewport2DGeometry, "holes" | "label">>;
  visible?: boolean;
  opacity?: number;
  width?: number;
  height?: number;
}

export interface WorkbenchViewInteractions {
  interactTable: (interaction: TableInteraction) => void;
  sendJobCommand: (command: JobCommand) => void;
  respondDialog: (response: DialogResponse) => boolean;
  sendViewport2DCommand: (command: Viewport2DCommand) => void;
}
