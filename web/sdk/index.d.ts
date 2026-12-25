// Public TypeScript declarations for @rmlui/visual.
// Runtime code is bundled via web/sdk.mjs buildWorkbench().

export type ThemeMode = "dark" | "light";
export type ColorThemeType = "dark" | "light" | "hc" | "hcLight";

export type BuiltinThemePreset =
  | "dark-2026"
  | "light-2026"
  | "high-contrast-dark"
  | "high-contrast-light"
  | "dark-plus"
  | "light-plus"
  | "dark-modern"
  | "light-modern"
  | "visual-studio-dark"
  | "visual-studio-light"
  | "abyss"
  | "kimbie-dark"
  | "monokai"
  | "monokai-dimmed"
  | "quiet-light"
  | "red"
  | "solarized-dark"
  | "solarized-light"
  | "tomorrow-night-blue";

export type BuiltinThemeId =
  | "Dark2026"
  | "Light2026"
  | "HighContrastDark"
  | "HighContrastLight"
  | "DarkPlus"
  | "LightPlus"
  | "DarkModern"
  | "LightModern"
  | "VisualStudioDark"
  | "VisualStudioLight"
  | "Abyss"
  | "KimbieDark"
  | "Monokai"
  | "MonokaiDimmed"
  | "QuietLight"
  | "Red"
  | "SolarizedDark"
  | "SolarizedLight"
  | "TomorrowNightBlue";

export interface BuiltinColorThemeData {
  id: string;
  preset: BuiltinThemePreset;
  builtin: BuiltinThemeId;
  label: string;
  type: ColorThemeType;
  colors: Record<string, string>;
}

export declare const VSCODE_BUILTIN_THEMES: Record<
  Uncapitalize<BuiltinThemeId>,
  BuiltinColorThemeData
>;

export declare function findBuiltinColorTheme(
  id: string,
): BuiltinColorThemeData | undefined;

export interface VSCodeThemeColors {
  [key: string]: string | undefined;
}

export interface VSCodeTheme {
  name: string;
  preset?: string;
  type: ColorThemeType;
  colors: VSCodeThemeColors;
}

export type ThemeRgba = { r: number; g: number; b: number; a: number };
export type ColorCustomizations = Record<string, string | ThemeRgba | null>;

export declare function fetchVSCodeThemeWithIncludes(
  url: string,
  signal?: AbortSignal,
): Promise<VSCodeTheme>;

export declare function loadVSCodeThemeFromFile(
  file: File,
): Promise<VSCodeTheme>;

export declare function parseThemeJson(json: string): VSCodeTheme;

export declare function resolveThemeVariables(
  theme: {
    type: ColorThemeType;
    colors: Record<string, string | ThemeRgba | undefined>;
  },
  customizations?: ColorCustomizations,
): Record<string, string>;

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

export type ActionTrigger =
  | "click"
  | "shortcut"
  | "menu"
  | "palette"
  | "gesture"
  | "agent"
  | "program";

export interface ActionContext {
  view?: string;
  scope?: string;
  item?: string;
  documentScope?: string;
  documentItem?: string;
}

export interface ActionStatus {
  visible: boolean;
  enabled: boolean;
  checked: boolean;
  disabledReason?: string;
}

export type QuickPickPresentation = "Picker" | "Menu" | "Search";

export interface QuickPickItem {
  id: string;
  title: string;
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

export interface QuickPickPrompt {
  title?: string;
  placeholder: string;
  empty: string;
  presentation: QuickPickPresentation;
  items: QuickPickItem[];
  onAccept: (id: string) => void;
  onDismiss?: () => void;
  grouped?: boolean;
}

export type QuickPickQuery = (
  query: string,
  signal: AbortSignal,
) => Promise<QuickPickItem[]>;

export interface StatusBarItem {
  id: string;
  text: string;
  tooltip?: string;
  command?: string;
  priority?: number;
  alignment: "left" | "right";
  warning?: boolean;
}

export interface StatusBarEntry extends StatusBarItem {
  elementId?: string;
  disabled?: boolean;
  hidden?: boolean;
}

export interface StatusBarMountOptions {
  items?: readonly StatusBarEntry[];
  onAction?: (item: StatusBarEntry) => void;
}

export interface MountedStatusBar {
  update(items: readonly StatusBarEntry[]): void;
  dispose(): void;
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
  layout?: "Inline" | "Stacked" | "Wrapped";
  parent?: string;
  depth: number;
  expanded?: boolean;
  color?: string;
  progress?: CollectionProgress;
  badge?: string;
  disabledReason?: string;
  icon?: string;
  iconLabel?: string;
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
  rowActivation?: boolean;
  emptyAction?: CollectionEmptyAction;
  selectedIds?: string[];
  primaryId?: string;
  gallery?: CollectionGallery;
  activityBadge?: string;
  activityBadgeAlert?: boolean;
}

export interface CollectionRowAttributes {
  className?: string;
  dataset?: Readonly<Record<string, string | undefined>>;
  title?: string;
}

export interface CollectionInteractionEvent {
  action: "select" | "toggle" | "activate";
  row: CollectionRow;
  additive?: boolean;
  shift?: boolean;
}

export interface CollectionMountOptions {
  snapshot?: CollectionSnapshot;
  autoTree?: boolean;
  rowActivation?: boolean;
  rowAttributes?: (
    row: CollectionRow,
    selected: boolean,
  ) => CollectionRowAttributes | undefined;
  onInteract?: (event: CollectionInteractionEvent) => void;
}

export interface MountedCollection {
  update(snapshot: CollectionSnapshot): void;
  setSelection(ids: readonly string[], primaryId?: string): void;
  toggle(id: string): boolean;
  dispose(): void;
}

export declare function mountCollection(
  container: HTMLElement,
  options?: CollectionMountOptions,
): MountedCollection;

export declare function mountStatusBar(
  container: HTMLElement,
  options?: StatusBarMountOptions,
): MountedStatusBar;

export interface CollectionFacet {
  id: string;
  label: string;
  key(index: number): string;
  display(index: number): string;
}

export interface CollectionFacetGroup {
  readonly id: string;
  readonly label: string;
  readonly indices: readonly number[];
}

export interface CollectionFacets {
  reset(size: number, axes: readonly CollectionFacet[]): void;
  groups(): readonly CollectionFacetGroup[];
  control(): CollectionRow;
  choices(): QuickPickItem[];
  apply(id: string): boolean;
  clear(): void;
}

export declare function createCollectionFacets(): CollectionFacets;

export interface MessageTable {
  readonly languages: readonly string[];
  readonly messages: Readonly<Record<string, readonly (string | null)[]>>;
}

export declare function language(): string;
export declare function capitalize(text: string): string;
export declare function message<T extends string>(source: T): T;
export declare function t(
  source: string,
  values?: Readonly<Record<string, string | number>>,
): string;

export type SettingValue = string | number | boolean;

export interface SettingDefinition {
  id: string;
  title: string;
  description?: string;
  section: string;
  default: SettingValue;
  choices?: { value: string; label: string }[];
  minimum?: number;
  maximum?: number;
  step?: number;
  unit?: string;
  keywords?: string;
}

export type ActionStoryHost = "desktop" | "web";

export interface ActionInteraction {
  id: string;
  title: string;
  hosts: readonly ActionStoryHost[];
}

export interface ActionStoryStep {
  title?: string;
  actions: readonly string[];
  triggers: readonly ActionTrigger[];
  result: string;
  expect?: string;
  changes?: readonly string[];
  optional: boolean;
}

export interface ActionStory {
  id: string;
  group?: string;
  role: string;
  want: string;
  benefit: string;
  given?: string;
  when?: string;
  keywords?: string;
  hosts: readonly ActionStoryHost[];
  steps: readonly ActionStoryStep[];
}

export interface ActionStoryCatalog {
  interactions: readonly ActionInteraction[];
  stories: readonly ActionStory[];
}

export type ActionStepState = "idle" | "pending" | "met";

export interface ActionStoryProgress {
  story: string;
  state: "idle" | "active" | "completed";
  steps: ActionStepState[];
  current?: number;
}

export interface ActionStoryMatch {
  story: string;
  step: number;
  state: ActionStepState;
}

export interface ActionRecord {
  sequence: number;
  parent: number;
  action: string;
  trigger: ActionTrigger;
  match?: ActionStoryMatch;
}

export interface ActionRecorder {
  perform<Result>(
    id: string,
    trigger: ActionTrigger,
    run: () => Result,
  ): Result;
  refresh(): void;
  follow(story?: string): void;
  followed(): string | undefined;
  restart(story: string): void;
  available(story: string): boolean;
  progress(): ActionStoryProgress[];
  records(): ActionRecord[];
  dropped(): number;
  clear(): void;
  subscribe(listener: () => void): () => void;
}

export declare function actionStorySentence(story: ActionStory): string;

export interface StoryGuideOptions {
  stories: ActionRecorder & { readonly catalog: ActionStoryCatalog };
  store: {
    contextKeys(): Record<string, unknown>;
    describeAction(id: string): {
      definition: {
        id: string;
        title: string;
        category?: string;
        shortcut?: string;
        placements: { surface: string; group: number; order: number }[];
      };
      status: ActionStatus;
      group: number;
    } | undefined;
  };
  colors: () => { done: string; action: string };
  unavailable?: (action: string) => string | undefined;
  announce?: (text: string) => void;
  onChange: () => void;
}

export interface StoryGuide {
  items(): QuickPickItem[];
  open(story: string): void;
  close(): void;
  story(): string | undefined;
  rows(): CollectionRow[];
  select(row: string): string | undefined;
  focusRow(): string | undefined;
  dispose(): void;
}

export declare function createStoryGuide(
  options: StoryGuideOptions,
): StoryGuide;

export interface ToolHelp {
  label: string;
  description?: string;
  shortcut?: string;
}

export declare function attachToolHelp(
  target: HTMLElement,
  help: ToolHelp,
): () => void;

export interface ConfirmOptions {
  title: string;
  message: string;
  action: string;
  destructive?: boolean;
}

export interface WorkbenchManifest {
  ui: unknown;
  layout?: {
    primaryFraction?: number;
    secondaryFraction?: number;
    panelFraction?: number;
    panelCollapsed?: boolean;
    primaryContainer?: string;
    stackFractions?: Readonly<Record<string, number>>;
    horizontalActivityBar?: string;
    activityBarLabels?: boolean;
    compactRailAction?: string;
    toolHelp?: Readonly<Record<string, string>>;
    activityActions?: Readonly<Record<string, string>>;
    layoutControls?: readonly string[];
    quickOpenAction?: string;
    splitEditorActions?: Readonly<{ right: string; down: string }>;
    themeAction?: string;
    colorThemeAction?: string;
    settingsAction?: string;
    workspaceSettings?: boolean;
    breadcrumbHeight?: number;
    hideSingleEditorTab?: boolean;
    compoundEditorHeader?: boolean;
  };
  policy?: readonly {
    id: string;
    label?: string;
    operation: string;
    area?: string;
    position?: string;
    container?: string;
  }[];
}

export interface WorkbenchSnapshot {
  readonly key: string;
}

export interface WorkbenchStories extends ActionRecorder {
  readonly catalog: ActionStoryCatalog;
}

export interface WorkbenchPresentation {
  zen: boolean;
  activity: {
    position: ActivityBarPosition;
    items: readonly {
      id: string;
      title: string;
      area: ViewArea;
      icon: string;
      activityGroup?: string;
      badge?: string;
      alert?: boolean;
      order?: number;
    }[];
    rail: boolean;
    external: boolean;
    inline: boolean;
  };
  regions: Record<
    "PrimarySideBar" | "SecondarySideBar" | "Panel",
    {
      expanded: boolean;
      occupied: boolean;
      open: boolean;
      selected: string;
    }
  >;
  containers: Record<
    string,
    {
      area: ViewArea | "Closed";
      eligible: boolean;
      button: boolean;
    }
  >;
  saved: {
    readonly activityBarPosition: ActivityBarPosition;
    readonly expanded: Readonly<
      Record<"PrimarySideBar" | "SecondarySideBar" | "Panel", boolean>
    >;
  };
  panelCloseVisible: boolean;
}

export interface WorkbenchControllerOptions {
  commands?: Readonly<Record<string, (context: ActionContext) => void>>;
  stories?: unknown;
}

export interface WorkbenchController {
  readonly store: unknown;
  readonly ui: unknown;
  readonly theme: {
    themeJson: string | null;
    colorCustomizations: ColorCustomizations;
  };
  readonly stories?: WorkbenchStories;
  dispatch(
    id: string,
    context?: ActionContext,
    trigger?: ActionTrigger,
  ): boolean;
  dispatch(id: string, trigger: ActionTrigger): boolean;
  reveal(viewId: string, focus?: boolean): boolean;
  region(area: "PrimarySideBar" | "SecondarySideBar" | "Panel"): {
    expanded: boolean;
    occupied: boolean;
    open: boolean;
    selected: string;
  };
  activity(): WorkbenchPresentation["activity"];
  presentation(): WorkbenchPresentation;
  snapshot(): WorkbenchSnapshot;
  restore(snapshot: WorkbenchSnapshot): void;
  key(): string;
}

export declare function createWorkbenchController(
  manifest: WorkbenchManifest,
  options?: WorkbenchControllerOptions,
): WorkbenchController;

export type SettingsPage = "shortcuts" | "profiles" | "sync";

export interface WorkbenchSlots {
  root: HTMLElement;
  views: Readonly<Record<string, HTMLElement>>;
  toolbar?: HTMLElement;
  breadcrumbs?: HTMLElement;
  breadcrumbsFor?: string;
  status?: HTMLElement;
  commands?: Readonly<Record<string, (context: ActionContext) => void>>;
  stories?: unknown;
  onThemeChange?: (mode: ThemeMode, name: string) => void;
  colorThemePrompt?: (prompt: QuickPickPrompt) => QuickPickPrompt;
  onShowingViews?: (views: ReadonlySet<string>, zen: boolean) => void;
  workspace?: string;
  messages?: MessageTable;
  onSettingsChange?: (values: Readonly<Record<string, SettingValue>>) => void;
  settingsPages?: readonly SettingsPage[];
  textRendering?: "workbench" | "browser";
  layoutControlPresentation?: "menu" | "icons";
  hiddenActivityBarFallback?: "tabs" | "title";
}

export interface RevealOptions {
  focus?: boolean;
  allowDrawer?: boolean;
}

export interface OpenEditorOptions {
  beside?: string;
  direction?: "right" | "down";
  focus?: boolean;
}

export interface MountedWorkbench {
  controller: WorkbenchController;
  reveal(viewId: string, options?: RevealOptions): boolean;
  openEditor(viewId: string, options?: OpenEditorOptions): boolean;
  closeEditor(viewId: string): boolean;
  isEditorOpen(viewId: string): boolean;
  setBadge(containerId: string, badge?: string, alert?: boolean): void;
  setViewTitle(viewId: string, title: string): void;
  setCommandStates(
    states: Readonly<Record<string, Partial<ActionStatus>>>,
  ): void;
  showQuickPick(
    prompt: Omit<QuickPickPrompt, "presentation"> & {
      presentation?: QuickPickPresentation;
      search?: QuickPickQuery;
    },
  ): void;
  confirm(options: ConfirmOptions): Promise<boolean>;
  announce(text: string): void;
  setBuiltinColorTheme(preset: string): boolean;
  showColorThemePicker(): void;
  setting(id: string): SettingValue | undefined;
  setSetting(
    id: string,
    value: SettingValue,
    options?: { session?: boolean },
  ): boolean;
  openSettings(section?: string): boolean;
  dispose(): void;
}

export declare function mountWorkbench(
  manifest: WorkbenchManifest,
  slots: WorkbenchSlots,
): MountedWorkbench;

export interface GraphPoint {
  x: number;
  y: number;
}

export interface GraphRect extends GraphPoint {
  width: number;
  height: number;
}

export interface GraphCamera extends GraphPoint {
  zoom: number;
}

export interface GraphView extends GraphCamera {
  width: number;
  height: number;
}

export type GraphGrid = "none" | "dots" | "lines";
export type GraphColor =
  | "neutral"
  | "accent"
  | "blue"
  | "indigo"
  | "cyan"
  | "teal"
  | "green"
  | "amber"
  | "orange"
  | "red"
  | "purple"
  | "pink"
  | `#${string}`;

export type GraphShape =
  | "card"
  | "rect"
  | "rounded"
  | "diamond"
  | "hexagon"
  | "pill"
  | "timingBand"
  | "figure"
  | "oval"
  | "compartments"
  | "record"
  | "folder"
  | "component"
  | "lollipop"
  | "box3d"
  | "document"
  | "state"
  | "frame"
  | "part"
  | "profile"
  | "person"
  | "lifeline"
  | "flow_process"
  | "flow_io"
  | "flow_subprocess"
  | "flow_store";

export interface GraphNode extends GraphRect {
  id: string;
  label: string;
  groupId?: string;
  shape?: GraphShape;
  color?: GraphColor;
  fill?: GraphColor;
  tintSurface?: boolean;
  dashed?: boolean;
  stacked?: boolean;
  badge?: string;
  hint?: string;
  tag?: string;
  subtitle?: string;
  rows?: readonly string[];
  lowerRows?: readonly string[];
  details?: readonly string[];
  compactTitle?: string;
  compactSubtitle?: string;
}

export type GraphMarker =
  | "none"
  | "filled_arrow"
  | "open_arrow"
  | "solid_triangle"
  | "hollow_triangle"
  | "filled_diamond"
  | "hollow_diamond"
  | "circle_plus"
  | "socket"
  | "dot";

export interface GraphEdge {
  id: string;
  source: string;
  target: string;
  points?: readonly GraphPoint[];
  route?: "bezier" | "polyline" | "orthogonal" | "timeline";
  color?: GraphColor;
  stroke?: "solid" | "dashed" | "dotted";
  weight?: number;
  head?: GraphMarker;
  tail?: GraphMarker;
  label?: string;
  labelMode?: "always" | "auto" | "focus" | "none";
  animateHighlight?: boolean;
}

export interface GraphGroup extends GraphRect {
  id: string;
  label: string;
  groupId?: string;
  shape?: "backdrop" | "frame" | "lane" | "boundary" | "header";
  color?: GraphColor;
  dashed?: boolean;
  headerHeight?: number;
  padding?: number;
  fitMembers?: boolean | "drag";
  draggable?: boolean;
}

export interface GraphGuide extends GraphPoint {
  kind: "baseline" | "tick" | "axis" | "bar" | "start" | "end" | "arrow";
  nodeId?: string;
  x2: number;
  y2: number;
  width: number;
  height: number;
  label?: string;
  colorRole?: GraphColor;
}

export interface NodeGraphScene {
  width: number;
  height: number;
  nodes: readonly GraphNode[];
  edges: readonly GraphEdge[];
  groups?: readonly GraphGroup[];
  guides?: readonly GraphGuide[];
  lifelines?: boolean;
  bounds?: "content" | "scene";
  intrinsicSizing?: boolean;
  separateRows?: boolean;
  edgePicking?: "first" | "nearest";
  hideMinimapWhenFit?: boolean;
}

export interface GraphPresentation {
  selectedId?: string | null;
  focusId?: string | null;
  links?: "incident" | "all";
  highlightedNodes?: ReadonlySet<string>;
  highlightedEdges?: ReadonlySet<string>;
  pulses?: ReadonlyMap<string, GraphColor>;
  dimOthers?: boolean;
  diagnostics?: ReadonlyMap<string, "error" | "warning">;
}

export interface GraphHit {
  kind: "node" | "edge";
  id: string;
  guideIndex?: number;
}

export interface GraphAnchor extends GraphPoint, GraphHit {
  centerX: number;
  centerY: number;
}

export interface NodeGraphSnapshot {
  camera: GraphCamera;
  width: number;
  height: number;
  animating: boolean;
  nodes: (GraphRect & { id: string; label: string })[];
  groups?: (GraphRect & { id: string; groupId?: string })[];
  edges?: {
    id: string;
    source: string;
    target: string;
    points: GraphPoint[];
  }[];
  visibleEdgeIds: string[];
  selectedId: string | null;
  hoverId: string | null;
}

export interface NodeContextAction {
  label: string;
  enabled?(id: string): boolean;
  run(id: string): void;
}

export interface NodeGraphViewportOptions {
  canvas: HTMLCanvasElement;
  minimap?: HTMLCanvasElement;
  fitPadding?: number;
  grid?: GraphGrid;
  gridStep?: number;
  onHover?(hit: GraphHit | null): void;
  onSelect?(hit: GraphHit | null): void;
  onActivate?(hit: GraphHit): void;
  onViewportChange?(camera: Readonly<GraphCamera>): void;
  nodeHelp?: boolean | ((id: string) => readonly string[]);
  nodeContextMenu?: boolean;
  onZoomToNode?(id: string, zoom: () => void): void;
  nodeContextAction?: NodeContextAction | readonly NodeContextAction[];
}

export interface NodeGraphViewport {
  setScene(scene: NodeGraphScene): void;
  setPresentation(presentation: GraphPresentation): void;
  setGrid(grid: GraphGrid): void;
  refreshTheme(): void;
  fit(immediate?: boolean): void;
  view(): GraphView;
  restoreCamera(camera: GraphCamera): void;
  setZoom(zoom: number): void;
  zoomBy(factor: number, at?: GraphPoint): void;
  zoomToNode(id: string): boolean;
  flyTo(point: GraphPoint): void;
  worldToScreen(point: GraphPoint): GraphPoint;
  screenToWorld(point: GraphPoint): GraphPoint;
  anchor(id: string): GraphAnchor | null;
  groupBounds(id: string): GraphRect | null;
  clearHover(): void;
  snapshot(details?: boolean): NodeGraphSnapshot | null;
  dispose(): void;
}

export declare function createNodeGraphViewport(
  options: NodeGraphViewportOptions,
): NodeGraphViewport;
