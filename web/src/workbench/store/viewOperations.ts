import { message, t } from "../locale.ts";
import type {
  ActionContext,
  ActivityDestination,
  CollectionSnapshot,
  EditorTabItem,
  ViewArea,
} from "../types.ts";
import { createViewPickers } from "../viewPickers.ts";
import type { LayoutSlice } from "./layoutSlice.ts";
import {
  agentToggleId,
  agentViewId,
  type EditorController,
  type QuickInput,
} from "./storeTypes.ts";

export interface ViewOperationsDeps {
  layoutSlice: LayoutSlice;
  blocked: () => boolean;
  captureEnabled: (id: string) => () => boolean;
  quickInput: QuickInput;
  editors: () => EditorController;
  activityDestinations: () => readonly ActivityDestination[];
  collections: () => Readonly<Record<string, CollectionSnapshot>>;
}

export type ViewOperations = ReturnType<typeof createViewOperations>;

export function createViewOperations(deps: ViewOperationsDeps) {
  const {
    layoutSlice,
    blocked,
    captureEnabled,
    quickInput,
    activityDestinations,
    collections,
  } = deps;
  const {
    readLayout,
    rawLayout,
    sourceLayout,
    isHostLayout,
    layoutVersion,
    mutateLayout,
    presentArea,
    docksLocked,
    zenMode,
    focusedView,
    setFocusedView,
    areaToggleStatus,
  } = layoutSlice;

  const viewFocus = new Map<string, (inside: boolean) => void>();
  function bindViewFocus(id: string, focus: (inside: boolean) => void) {
    viewFocus.set(id, focus);
    return () => {
      if (viewFocus.get(id) === focus) viewFocus.delete(id);
    };
  }

  function viewArea(id: string) {
    const current = readLayout();
    return current.viewAvailable(id) ? current.area(id) : undefined;
  }

  function viewActive(id: string) {
    const current = readLayout();
    // Editor visibility follows the live tab tree, not the initial dock layout.
    // Each visible group has its own selected tab, even when it lacks focus.
    if (current.viewAvailable(id) && current.area(id) === "Editor") {
      const editors = deps.editors();
      const maximized = editors.maximizedEditorGroupId();
      return editors.editorLeaves().some((group) =>
        (!maximized || maximized === group.id) && group.tabs.some((tab) =>
          tab.id === group.activeTabId && (tab.viewId ?? tab.id) === id
        )
      );
    }
    if (!current.open(id)) return false;
    const area = current.area(id);
    const container = current.container(id);
    return current.selectedContainer(area) === container &&
      (current.stacked(container) || current.preferredView(container) === id) &&
      (area === "Editor" || area === "Floating" ||
        areaToggleStatus(area).checked);
  }

  function viewShowing(id: string) {
    return viewActive(id) && !rawLayout().viewCollapsed(id);
  }

  function revealView(id: string, reopen = false) {
    const layout = rawLayout();
    if (docksLocked() || (reopen && blocked())) return false;
    const closed = !layout.viewAvailable(id);
    if (closed && !(reopen && layout.canReopenView(id))) return false;
    return mutateLayout((current) => {
      if (closed) current.setContainerAvailable(current.container(id), true);
      current.reveal(id);
      presentArea(current.area(id));
      return true;
    });
  }

  // A contributed title is interface text. One set while running names host content, such as a document.
  const hostTitles = new Set<string>();
  function clearHostTitles() {
    hostTitles.clear();
  }

  function setViewTitle(id: string, title: string): boolean {
    if (!layoutSlice.setViewTitle(id, title)) return false;
    hostTitles.add(id);
    return true;
  }

  /** The view's title on screen. `viewTitle` stays in English. */
  function viewLabel(id: string): string {
    const title = readLayout().viewTitle(id);
    return hostTitles.has(id) ? title : t(title);
  }

  // A mount names its destination in pickers, but the pane it will reveal in the rail.
  function mountedView(id: string) {
    const current = readLayout();
    return current.isViewMount(id) ? current.viewToReveal(id) : undefined;
  }

  function containerTitle(id: string): string {
    const view = mountedView(id);
    return view ? readLayout().viewTitle(view) : readLayout().containerTitle(id);
  }

  function destinationLabel(id: string): string {
    const current = readLayout();
    const title = current.containerTitle(id);
    // A container created for one view borrows its ID and its title.
    return current.hasView(id) && title === current.viewTitle(id)
      ? viewLabel(id)
      : t(title);
  }

  /** The container's title on screen. `containerTitle` stays in English. */
  function containerLabel(id: string): string {
    const view = mountedView(id);
    return view ? viewLabel(view) : destinationLabel(id);
  }

  /** The tab's title on screen. Documents keep the name their host gave them. */
  function editorTabLabel(tab: EditorTabItem): string {
    const id = tab.viewId ?? tab.id;
    const current = readLayout();
    if (current.hasView(id) && current.viewTitle(id) === tab.title) {
      return viewLabel(id);
    }
    return tab.kind === "viewport3d" && !tab.viewId ? t(tab.title) : tab.title;
  }

  /** Focus the view itself, or the control `inside` it that the user goes on with. */
  function focusView(id: string, inside = false) {
    if (blocked() || !viewActive(id)) return;
    setFocusedView(id);
    viewFocus.get(id)?.(inside);
  }

  function viewTarget(context: ActionContext) {
    if (context.view !== undefined) return context.view;
    // The command palette owns keyboard focus while the user chooses an action.
    const id = focusedView();
    return viewActive(id) ? id : "";
  }

  function viewEnabled(id: string, assistantEnabled?: () => boolean) {
    return !docksLocked() && !readLayout().hostManaged(id) &&
      (id !== agentViewId ||
        (assistantEnabled ?? captureEnabled(agentToggleId))());
  }

  function canMoveView(
    id: string,
    container: string,
    anchorId?: string,
    after = false,
  ) {
    return !blocked() && viewEnabled(id) &&
      readLayout().canPlaceView(id, container, anchorId, after);
  }

  function moveView(
    id: string,
    container: string,
    anchorId?: string,
    after = false,
  ) {
    if (blocked() || !viewEnabled(id)) return false;
    if (
      isHostLayout() &&
      !rawLayout().canPlaceView(id, container, anchorId, after)
    ) return false;
    const moved = mutateLayout((current) => {
      if (!current.placeView(id, container, anchorId, after)) return false;
      const area = current.area(id);
      if (current.selectedContainer(area) === container) presentArea(area);
      return true;
    });
    if (moved) focusView(id);
    return moved;
  }

  function canResetViewLocation(id: string) {
    return !blocked() && viewEnabled(id) &&
      readLayout().canResetViewLocation(id);
  }

  function resetViewLocation(id: string) {
    if (!canResetViewLocation(id)) return false;
    mutateLayout((current) => {
      current.resetViewLocation(id);
      current.reveal(id);
      presentArea(current.area(id));
    });
    focusView(id);
    return true;
  }

  function canDockContainer(id: string, area: ViewArea) {
    return !blocked() && !zenMode() && readLayout().canDockContainer(id, area);
  }

  function dockContainer(id: string, area: ViewArea): boolean {
    if (!canDockContainer(id, area)) return false;
    const focused = focusedView();
    mutateLayout((current) => {
      current.moveContainer(id, area);
      current.setContainerAvailable(id, true);
      // Selection preserves collapsed sections. Reopen a member only if none
      // are open, respecting the provider's preferred view.
      if (!current.selectContainer(area, id)) current.revealContainer(id);
      presentArea(area);
    });
    if (focused && rawLayout().container(focused) === id) focusView(focused);
    return true;
  }

  function canCloseContainer(id: string) {
    return !blocked() && !zenMode() && readLayout().canCloseContainer(id);
  }

  function closeContainer(id: string): boolean {
    if (!canCloseContainer(id)) return false;
    return mutateLayout((current) => {
      current.setContainerAvailable(id, false);
      if (focusedView() && !current.viewAvailable(focusedView())) {
        setFocusedView("");
      }
      return true;
    });
  }

  function canMoveContainer(
    id: string,
    area: ViewArea,
    anchorId?: string,
    after = false,
  ) {
    // An empty dock disables its visibility toggle, not placements into it.
    return !blocked() && !docksLocked() &&
      readLayout().canPlaceContainer(id, area, anchorId, after);
  }

  function placeContainer(
    id: string,
    area: ViewArea,
    anchorId = "",
    after = false,
    reveal?: string,
  ) {
    if (
      blocked() || docksLocked() ||
      (isHostLayout() &&
        !rawLayout().canPlaceContainer(id, area, anchorId, after))
    ) return false;
    return mutateLayout((current) => {
      if (!current.placeContainer(id, area, anchorId, after)) return false;
      if (reveal) current.reveal(reveal);
      if (current.selectedContainer(area) === id) presentArea(area);
      return true;
    });
  }

  function canResetContainerLocation(id: string) {
    return !blocked() && !docksLocked() &&
      readLayout().canResetContainerLocation(id);
  }

  function resetContainerLocation(id: string) {
    if (!canResetContainerLocation(id)) return false;
    return mutateLayout((current) => {
      if (!current.resetContainerLocation(id)) return false;
      const area = current.containerArea(id)!;
      if (current.selectContainer(area, id)) presentArea(area);
      return true;
    });
  }

  function setContainerStacked(
    id: string,
    stacked: boolean,
    preferredViewId?: string,
  ) {
    const layout = rawLayout();
    const area = layout.containerArea(id);
    if (!area || !canMoveContainer(id, area) || layout.stacked(id) === stacked) {
      return false;
    }
    const focused = focusedView();
    const preferred = preferredViewId ??
      (layout.container(focused) === id && viewActive(focused) ? focused : "");
    if (
      preferred &&
      (!layout.open(preferred) || layout.container(preferred) !== id)
    ) return false;
    mutateLayout((current) => {
      current.setStacked(id, stacked);
      if (preferred) current.prefer(preferred);
    });
    if (preferred) focusView(preferred);
    return true;
  }

  function resizeStackPair(first: string, second: string, fraction: number) {
    const layout = rawLayout();
    if (
      blocked() || !Number.isFinite(fraction) || !viewShowing(first) ||
      !viewShowing(second) ||
      layout.hostManaged(first) || layout.hostManaged(second) ||
      !layout.stacked(layout.container(first))
    ) return false;
    const left = layout.stackWeight(first);
    const right = layout.stackWeight(second);
    if (fraction === left / (left + right)) return false;
    return mutateLayout((current) =>
      current.resizeStackPair(first, second, fraction) &&
      (current.stackWeight(first) !== left ||
        current.stackWeight(second) !== right)
    );
  }

  const viewPickers = createViewPickers(
    readLayout,
    activityDestinations,
    collections,
    viewLabel,
    destinationLabel,
  );

  function pickView(
    title: string,
    accept: (id: string) => void,
    include?: (id: string) => boolean,
  ) {
    if (blocked()) return false;
    // Open View can follow an existing view across edits. Placement commands
    // must not reinterpret a row after another layout has taken its place.
    const source = sourceLayout();
    const version = layoutVersion();
    const assistantEnabled = captureEnabled(agentToggleId);
    const eligible = (id: string) =>
      viewEnabled(id, assistantEnabled) && (!include || include(id));
    const items = viewPickers.items(
      (area) => areaToggleStatus(area).enabled,
      eligible,
    );
    if (!items.length && include) return false;
    quickInput.showQuickPick({
      get title() {
        return t(title);
      },
      get placeholder() {
        return t("Search views");
      },
      presentation: "Search",
      items,
      get empty() {
        return items.length ? t("No matching views") : t("No views available");
      },
      onAccept(id) {
        if (
          blocked() || source !== sourceLayout() ||
          (include && version !== layoutVersion()) ||
          !rawLayout().viewAvailable(id) || !eligible(id)
        ) return;
        const area = rawLayout().area(id);
        if (
          area === "Editor" || area === "Floating" ||
          !areaToggleStatus(area).enabled
        ) return;
        accept(id);
      },
    });
    return true;
  }

  function canShowMoveView(id: string) {
    return !blocked() && viewEnabled(id) && viewPickers.canMove(id);
  }

  function showMoveView(id?: string): boolean {
    if (id === undefined) {
      return pickView(message("Move View"), showMoveView, viewPickers.canMove);
    }
    if (blocked() || !viewEnabled(id)) return false;
    const version = layoutVersion();
    const assistantEnabled = captureEnabled(agentToggleId);
    const prompt = viewPickers.movePrompt(id, (move) => {
      if (version !== layoutVersion() || !viewEnabled(id, assistantEnabled)) {
        return;
      }
      if ("area" in move) {
        if (placeContainer(rawLayout().container(id), move.area, "", false, id)) {
          focusView(id);
        }
      } else moveView(id, move.container, move.anchorId, move.after);
    });
    if (!prompt) return false;
    quickInput.showQuickPick(prompt);
    return true;
  }

  return {
    bindViewFocus,
    viewArea,
    viewActive,
    viewShowing,
    revealView,
    clearHostTitles,
    setViewTitle,
    viewLabel,
    containerTitle,
    containerLabel,
    editorTabLabel,
    focusView,
    viewTarget,
    canMoveView,
    moveView,
    canResetViewLocation,
    resetViewLocation,
    canDockContainer,
    dockContainer,
    canCloseContainer,
    closeContainer,
    canMoveContainer,
    placeContainer,
    canResetContainerLocation,
    resetContainerLocation,
    setContainerStacked,
    resizeStackPair,
    pickView,
    canShowMoveView,
    showMoveView,
  };
}
