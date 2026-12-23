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

/** A camera and the pane it fills, in logical pixels: CSS pixels divided by the
 * interface scale. The pane shows width / zoom by height / zoom graph units. */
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
  /** Direct owner. Once a scene supplies any parent IDs, unassigned items stay outside. */
  groupId?: string;
  shape?: GraphShape;
  color?: GraphColor;
  fill?: GraphColor;
  /** Tint the ordinary card with its accent. Explicit fill and selection take precedence. */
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
  /** Optional paint-only alternatives; label and subtitle retain their full identity. */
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
  /** Omit for automatic routing between card perimeters. */
  points?: readonly GraphPoint[];
  /** Timeline tracks retain authored bends when only one endpoint moves. */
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
  /** Parent group. Nested bounds are fitted from the leaves upward. */
  groupId?: string;
  shape?: "backdrop" | "frame" | "lane" | "boundary" | "header";
  color?: GraphColor;
  dashed?: boolean;
  headerHeight?: number;
  padding?: number;
  /** Fit around members after layout and when a child moves. "drag" retains
   * the authored initial bounds and fits only on descendant moves. */
  fitMembers?: boolean | "drag";
  /** Drag a frame by its background, other groups by their header. Timing lanes are fixed. */
  draggable?: boolean;
}

export interface GraphGuide extends GraphPoint {
  kind: "baseline" | "tick" | "axis" | "bar" | "start" | "end" | "arrow";
  /** Travel with this node. Its activation bars also select it when picked. */
  nodeId?: string;
  x2: number;
  y2: number;
  width: number;
  height: number;
  label?: string;
  /** A chart role colors a bar; neutral or omitted keeps an ordinary activation. */
  colorRole?: GraphColor;
}

/** Geometry is borrowed until the next setScene. IDs are unique across nodes and edges. */
export interface NodeGraphScene {
  width: number;
  height: number;
  nodes: readonly GraphNode[];
  edges: readonly GraphEdge[];
  groups?: readonly GraphGroup[];
  guides?: readonly GraphGuide[];
  /** Draw lifeline guides. Edge behavior is specified independently by route. */
  lifelines?: boolean;
  bounds?: "content" | "scene";
  /** Measure cards and separate rows once, before automatic routing. Explicit
   * routes and timelines always retain their authored coordinates and sizes. */
  intrinsicSizing?: boolean;
  /** Separate overlapping rows before automatic edge routing. */
  separateRows?: boolean;
  edgePicking?: "first" | "nearest";
  /** Defaults to true. Set false to keep the overview visible even when the scene fits. */
  hideMinimapWhenFit?: boolean;
}

export interface GraphPresentation {
  selectedId?: string | null;
  focusId?: string | null;
  /** In incident mode explicit highlights are also visible, but a text match
   * on both endpoints alone does not reveal a connecting edge. */
  links?: "incident" | "all";
  highlightedNodes?: ReadonlySet<string>;
  highlightedEdges?: ReadonlySet<string>;
  pulses?: ReadonlyMap<string, GraphColor>;
  dimOthers?: boolean;
  /** Static paint by displayed node or edge ID. Does not activate or reveal links. */
  diagnostics?: ReadonlyMap<string, "error" | "warning">;
}

export interface GraphHit {
  kind: "node" | "edge";
  id: string;
  /** Zero-based index in scene.guides when the hit was on an attached bar. */
  guideIndex?: number;
}

export interface GraphAnchor extends GraphPoint, GraphHit {
  centerX: number;
  centerY: number;
}

export interface NodeGraphSnapshot {
  camera: GraphCamera;
  /** The painted canvas in CSS pixels, like every coordinate below. */
  width: number;
  height: number;
  animating: boolean;
  /** Painted nodes in canvas-local CSS pixels, in draw order. */
  nodes: (GraphRect & { id: string; label: string })[];
  /** Detailed snapshots project all groups and routes into the same CSS pixels. */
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

export interface NodeGraphViewportOptions {
  canvas: HTMLCanvasElement;
  /** Its width and height attributes are its size at an interface scale of 1. */
  minimap?: HTMLCanvasElement;
  /** Logical pixels, as on the desktop. */
  fitPadding?: number;
  grid?: GraphGrid;
  gridStep?: number;
  onHover?(hit: GraphHit | null): void;
  onSelect?(hit: GraphHit | null): void;
  onActivate?(hit: GraphHit): void;
  onViewportChange?(camera: Readonly<GraphCamera>): void;
}

/** The interface scale enlarges the whole diagram and is not part of the
 * camera's zoom. Screen points are CSS pixels from the canvas's corner. */
export interface NodeGraphViewport {
  setScene(scene: NodeGraphScene): void;
  setPresentation(presentation: GraphPresentation): void;
  setGrid(grid: GraphGrid): void;
  /** Read the workbench theme inherited by the canvas. */
  refreshTheme(): void;
  fit(immediate?: boolean): void;
  /** The current camera and pane, including changes that are not painted yet. */
  view(): GraphView;
  /** Restore a saved center and zoom immediately, cancelling animation and auto-fit. */
  restoreCamera(camera: GraphCamera): void;
  /** Reset zoom about the graph center. */
  setZoom(zoom: number): void;
  zoomBy(factor: number, at?: GraphPoint): void;
  /** Frame the current laid-out node without changing selection or enabling auto-fit. */
  zoomToNode(id: string): boolean;
  flyTo(point: GraphPoint): void;
  worldToScreen(point: GraphPoint): GraphPoint;
  screenToWorld(point: GraphPoint): GraphPoint;
  anchor(id: string): GraphAnchor | null;
  /** Current world bounds, including layout and manual moves. */
  groupBounds(id: string): GraphRect | null;
  clearHover(): void;
  /** Last completed frame. Request details to include group and route geometry. */
  snapshot(details?: boolean): NodeGraphSnapshot | null;
  dispose(): void;
}
