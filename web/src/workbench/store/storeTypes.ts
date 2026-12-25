import type { createSignal } from "solid-js";
import type { createEditorController } from "../editorController.ts";
import type {
  createQuickInput,
  QuickPickPrefix,
  QuickPickSearch,
} from "../quickPickProviders.ts";
import type {
  ActionListener,
  createWorkbenchActions,
} from "../workbenchActions.ts";

export type EditorController = ReturnType<typeof createEditorController>;
export type QuickInput = ReturnType<typeof createQuickInput>;
export type WorkbenchActions = ReturnType<typeof createWorkbenchActions>;
import type {
  ActivityBarPosition,
  ContainerContribution,
  QuickPickMatchedItem,
  ViewContribution,
} from "../types.ts";
import type { ViewLayout } from "../viewLayout.ts";

export type SignalCreator = typeof createSignal;
export type SideBarArea = "PrimarySideBar" | "SecondarySideBar";
export type DockArea = SideBarArea | "Panel";

export interface AreaControl {
  available: () => boolean;
  visible: () => boolean;
  onToggle?: (open: boolean) => void;
}

export type LayoutListener = (snapshot: string) => void;

export interface WorkbenchStoreOptions {
  initialPrimaryViewport?: boolean;
  // Embedded hosts can supply external panels or reveal them to leave Zen.
  // A self-contained workbench owns all dock availability and chrome guards.
  ownsDockLayout?: boolean;
  activityBarLabels?: boolean;
  reservedShortcuts?: ReadonlySet<string>;
  splitEditorActions?: Readonly<{ right: string; down: string }>;
  /** Actions to report when an activity icon is clicked, keyed by container. */
  activityActions?: Readonly<Record<string, string>>;
  onLayoutChange?: LayoutListener;
  onActionInvoke?: ActionListener;
}

export interface SavedChrome {
  readonly activityBarPosition: ActivityBarPosition;
  readonly expanded: Readonly<Record<DockArea, boolean>>;
}

export interface WorkbenchSnapshot {
  readonly key: string;
}

export interface LayoutState {
  layout: ViewLayout;
  key: string;
  zen?: SavedChrome;
  remembered: ActivityBarPosition;
  focus: string;
}

export interface WorkbenchLayoutContributions {
  views: readonly ViewContribution[];
  containers?: readonly ContainerContribution[];
}

export interface WorkbenchQuickPick {
  prompt: QuickPickSearch;
  query: string;
  results: QuickPickMatchedItem[];
  selectedIndex: number | null;
  prefix?: QuickPickPrefix;
  marked?: ReadonlySet<string>;
  error?: string;
}

export const DEFAULT_LAYOUT_WIDTH = 1000;
export const agentViewId = "workbench.agent";
export const agentToggleId = `${agentViewId}.toggle`;
