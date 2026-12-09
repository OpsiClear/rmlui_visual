export type ViewArea =
  | "PrimarySideBar"
  | "SecondarySideBar"
  | "Panel"
  | "Editor"
  | "Floating";
export type PanelAlignment = "FullWidth" | "EditorWidth" | "Left" | "Right";
export type PanelPosition = "Bottom" | "Left" | "Right";
export type ActivityBarPosition = "Side" | "Top" | "Hidden";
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
  badge?: string;
  alert?: boolean;
  order?: number;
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
  closable?: boolean;
}

export interface EditorGroupLeaf {
  kind: "leaf";
  id: string;
  tabs: EditorTabItem[];
  activeTabId: string | null;
  breadcrumbs: BreadcrumbItem[];
  showTabBar?: boolean;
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
}

export interface ActionPlacement {
  surface: string;
  group: number;
  order: number;
}

export interface ActionDefinition {
  id: string;
  title: string;
  category?: string;
  shortcut?: string;
  keywords?: string;
  placements: ActionPlacement[];
  when?: string;
  enablement?: string;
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
  parent?: string;
  depth: number;
  expanded?: boolean;
  color?: string;
  progress?: CollectionProgress;
  badge?: string;
}

export interface CollectionEmptyAction {
  id: string;
  label: string;
  enabled: boolean;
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
  emptyAction?: CollectionEmptyAction;
}

export type PropertyKind =
  | "Text"
  | "Integer"
  | "Real"
  | "Boolean"
  | "Choice"
  | "Vector"
  | "Color"
  | "Time";
export type PropertyKeyState = "None" | "Unkeyed" | "Animated" | "Keyed";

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
}

export interface Viewport2DState {
  viewId: string;
  revision: number;
  camera: Viewport2DCamera;
  activeTool: Viewport2DTool;
  unitName: string;
  unitsPerWorld: number;
  layers: Viewport2DLayerSpec[];
  vectors: Viewport2DVectorItem[];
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
  tool?: Viewport2DTool;
  geometry?: Pick<Viewport2DGeometry, "kind" | "points"> &
    Partial<Pick<Viewport2DGeometry, "holes" | "label">>;
  visible?: boolean;
  opacity?: number;
}

export interface WorkbenchViewInteractions {
  interactTable: (interaction: TableInteraction) => void;
  sendJobCommand: (command: JobCommand) => void;
  respondDialog: (response: DialogResponse) => boolean;
  sendViewport2DCommand: (command: Viewport2DCommand) => void;
}
