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
  kind: "viewport3d" | "collection" | "propertyPanel" | "log" | "custom";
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
