import { batch, createMemo, createRenderEffect, onCleanup } from "solid-js";
import type { Layer1GizmoMode, ViewerContextValue } from "../../session/ViewerContext.tsx";
import { listEditorGroups } from "../../workbench/editorGroups.ts";
import { defaultShortcut } from "../../workbench/shortcutKeys.ts";
import type { ViewLayout } from "../../workbench/viewLayout.ts";

interface ViewportTool {
  id: string;
  title: string;
  icon: string;
  keywords?: string;
  showLabel?: boolean;
  choice?: boolean;
  checked?: () => boolean;
  enabled?: () => boolean;
  visible?: () => boolean;
  run: () => void;
}

function timelineTool(viewer: ViewerContextValue, getLayout: () => ViewLayout | undefined): ViewportTool {
  const store = viewer.workbenchStore;
  const editor = createMemo(() => {
    if (getLayout()?.area("timeline") !== "Editor") return;
    return listEditorGroups(store.editorGroups()).find((group) => group.activeTabId === "timeline");
  });
  const available = () => getLayout()?.viewAvailable("timeline") ??
    (viewer.timelineOverlayController()?.duration() ?? 0) > 0;
  const open = () => {
    const layout = getLayout();
    if (!layout) return viewer.timelinePanelOpen() && available();
    const area = layout.area("timeline");
    if (area === "Editor") return !!editor();
    const container = layout.container("timeline");
    return layout.selectedContainer(area) === container && (layout.stacked(container)
      ? !layout.viewCollapsed("timeline")
      : layout.preferredView(container) === "timeline");
  };
  return {
    id: "local.viewport.timeline", title: "Toggle Timeline", icon: "history",
    visible: () => getLayout() ? !store.editorToolbar() : !!viewer.timelineOverlayController()?.visible(),
    enabled: available,
    checked: open,
    run() {
      const layout = getLayout();
      if (!layout) {
        viewer.setTimelinePanelOpen((show) => !show);
      } else if (layout.area("timeline") === "Editor") {
        const visible = editor();
        if (visible) store.closeEditorTab(visible.id, "timeline");
        else store.openEditorTab({
          id: "timeline", viewId: "timeline", kind: "custom", title: layout.viewTitle("timeline"),
        });
      } else if (open()) {
        store.setAreaCollapsed(layout.area("timeline"), true);
      } else {
        store.revealView("timeline");
      }
    },
  };
}

export function useViewportTools(
  viewer: ViewerContextValue,
  getLayout: () => ViewLayout | undefined,
  saveImage: () => void,
) {
  const { workbenchStore: store, devSettingsStore, mutable: { viewport, interaction } } = viewer;
  const canSwitch = () => !interaction.scenePointerInfo.enabled &&
    !interaction.cameraInteracting && viewport.cameraControl?.enabled !== false;
  const available = () => store.primaryViewportEnabled() &&
    (viewer.messageSource === "standalone" || viewer.websocketConnected() && viewer.layer1SessionActive());
  function inViewport(run: () => void) {
    return () => {
      // A mounted canvas can be parked behind another editor tab.
      if (store.activeEditorGroup().activeTabId !== "viewer3d") {
        const group = store.editorLeaves().find((group) => group.tabs.some((tab) => tab.id === "viewer3d"));
        if (group) store.activateEditorTab(group.id, "viewer3d");
      }
      viewport.canvas?.parentElement?.focus({ preventScroll: true });
      run();
    };
  }
  function mode(tool: Layer1GizmoMode, title: string, icon: string, keywords?: string): ViewportTool {
    return {
      id: `local.gizmo.${tool}`, title, icon, keywords, choice: true, enabled: canSwitch,
      checked: () => !viewer.showOrbitOriginTool() && !viewer.boxSelectArmed() && viewer.layer1GizmoMode() === tool,
      run: inViewport(() => batch(() => {
        viewer.setBoxSelectArmed(false);
        viewer.setShowOrbitOriginTool(false);
        viewer.setLayer1GizmoMode(tool);
      })),
    };
  }
  const transform: ViewportTool[] = [
    mode("select", "Select", "arrow_selector_tool", "pointer hide gizmo"),
    mode("translate", "Translate", "arrow_forward", "move gizmo"),
    mode("rotate", "Rotate", "3d_rotation", "gizmo"),
    mode("scale", "Scale", "fit_screen", "resize gizmo"),
    {
      id: "local.viewport.boxSelect", title: "Box Select", icon: "select_all", keywords: "marquee rectangle",
      checked: viewer.boxSelectArmed, enabled: canSwitch,
      run: inViewport(() => viewer.setBoxSelectArmed((armed) => !armed)),
    },
  ];
  const editingOrbitOrigin = () => viewer.showOrbitOriginTool() && !viewer.boxSelectArmed();
  const guides: ViewportTool[] = [
    {
      id: "local.viewport.grid", title: "Grid", icon: "layers", showLabel: true,
      checked: viewer.showGrid, run: inViewport(() => viewer.setShowGrid((show) => !show)),
    },
    {
      id: "local.viewport.axes", title: "Axes", icon: "hub", showLabel: true,
      checked: viewer.showAxes, run: inViewport(() => viewer.setShowAxes((show) => !show)),
    },
    {
      id: "local.viewport.orbitOrigin", title: "Edit Orbit Origin", icon: "donut_large", keywords: "camera target",
      checked: editingOrbitOrigin, enabled: canSwitch,
      run: inViewport(() => batch(() => {
        // Toggle the visible tool before releasing Box Select's temporary override.
        viewer.setShowOrbitOriginTool(!editingOrbitOrigin());
        viewer.setBoxSelectArmed(false);
      })),
    },
  ];
  const actions: ViewportTool[] = [
    {
      id: "local.viewport.resetView", title: "Reset View", icon: "restart_alt", keywords: "camera",
      run: inViewport(() => viewport.resetCameraView?.()),
    },
    {
      id: "local.viewport.saveImage", title: "Save Image as PNG", icon: "image", keywords: "screenshot capture",
      run: saveImage,
    },
    {
      id: "local.viewport.stats", title: "Rendering Statistics", icon: "scatter_plot", keywords: "stats fps",
      checked: () => devSettingsStore.state.showStats,
      run: inViewport(() => devSettingsStore.actions.setShowStats(!devSettingsStore.state.showStats)),
    },
    timelineTool(viewer, getLayout),
  ];
  const groups = [
    { label: "Transform", tools: transform, visible: () => available() && viewer.layer1SessionActive() },
    { label: "View guides", tools: guides, visible: available },
    { label: "Viewport actions", tools: actions, visible: available },
  ];
  groups.forEach(({ tools, visible }, group) => {
    // Tab edits must not replace live command bindings. Dispatch still checks the current group.
    const registered = createMemo(visible);
    createRenderEffect(() => {
      if (!registered()) return;
      const release = tools.map((tool, order) => store.registerLocalAction({
        id: tool.id, title: tool.title, category: "Viewport",
        keywords: tool.keywords ? `3D viewport ${tool.keywords}` : "3D viewport",
        shortcut: defaultShortcut(tool.id),
        placements: [{ surface: "viewport.tools", group, order }],
        toolbar: tool.choice ? { role: "choice", group: "local.gizmo" }
          : tool.checked ? { role: "toggle" } : { role: "command" },
      }, tool.run, () => ({
        checked: tool.checked?.(), enabled: tool.enabled?.(), visible: visible() && (tool.visible?.() ?? true),
      })));
      onCleanup(() => release.forEach((remove) => remove()));
    });
  });
  return groups;
}
