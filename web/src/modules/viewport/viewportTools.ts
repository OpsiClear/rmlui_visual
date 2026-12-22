import { batch, createMemo, createRenderEffect, onCleanup } from "solid-js";
import type { Layer1GizmoMode, ViewerContextValue } from "../../session/ViewerContext.tsx";
import { listEditorGroups } from "../../workbench/editorGroups.ts";
import { defaultShortcut } from "../../workbench/shortcutKeys.ts";
import type { ViewLayout } from "../../workbench/viewLayout.ts";
import { message } from "../../workbench/locale.ts";

interface ViewportTool {
  id: string;
  title: string;
  icon: string;
  keywords: string;
  showLabel?: boolean;
  choice?: boolean;
  checked?: () => boolean;
  enabled?: () => boolean;
  visible?: () => boolean;
  run: () => void;
}

const viewportKeywords = message("3D viewport");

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
    id: "local.viewport.timeline", title: message("Toggle Timeline"), icon: "history", keywords: viewportKeywords,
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
  function mode(tool: Layer1GizmoMode, title: string, icon: string, keywords: string): ViewportTool {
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
    mode("select", message("Select"), "arrow_selector_tool", message("3D viewport pointer hide gizmo")),
    mode("translate", message("Translate"), "arrow_forward", message("3D viewport move gizmo")),
    mode("rotate", message("Rotate"), "3d_rotation", message("3D viewport gizmo")),
    mode("scale", message("Scale"), "fit_screen", message("3D viewport resize gizmo")),
    {
      id: "local.viewport.boxSelect", title: message("Box Select"), icon: "select_all",
      keywords: message("3D viewport marquee rectangle"),
      checked: viewer.boxSelectArmed, enabled: canSwitch,
      run: inViewport(() => viewer.setBoxSelectArmed((armed) => !armed)),
    },
  ];
  const editingOrbitOrigin = () => viewer.showOrbitOriginTool() && !viewer.boxSelectArmed();
  const guides: ViewportTool[] = [
    {
      id: "local.viewport.grid", title: message("Grid"), icon: "layers", keywords: viewportKeywords, showLabel: true,
      checked: viewer.showGrid, run: inViewport(() => viewer.setShowGrid((show) => !show)),
    },
    {
      id: "local.viewport.axes", title: message("Axes"), icon: "hub", keywords: viewportKeywords, showLabel: true,
      checked: viewer.showAxes, run: inViewport(() => viewer.setShowAxes((show) => !show)),
    },
    {
      id: "local.viewport.orbitOrigin", title: message("Edit Orbit Origin"), icon: "donut_large",
      keywords: message("3D viewport camera target"),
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
      id: "local.viewport.resetView", title: message("Reset View"), icon: "restart_alt",
      keywords: message("3D viewport camera"),
      run: inViewport(() => viewport.resetCameraView?.()),
    },
    {
      id: "local.viewport.saveImage", title: message("Save Image as PNG"), icon: "image",
      keywords: message("3D viewport screenshot capture"),
      run: saveImage,
    },
    {
      id: "local.viewport.stats", title: message("Rendering Statistics"), icon: "scatter_plot",
      keywords: message("3D viewport stats fps"),
      checked: () => devSettingsStore.state.showStats,
      run: inViewport(() => devSettingsStore.actions.setShowStats(!devSettingsStore.state.showStats)),
    },
    timelineTool(viewer, getLayout),
  ];
  const groups = [
    { label: message("Transform"), tools: transform, visible: () => available() && viewer.layer1SessionActive() },
    { label: message("View guides"), tools: guides, visible: available },
    { label: message("Viewport actions"), tools: actions, visible: available },
  ];
  groups.forEach(({ tools, visible }, group) => {
    // Tab edits must not replace live command bindings. Dispatch still checks the current group.
    const registered = createMemo(visible);
    createRenderEffect(() => {
      if (!registered()) return;
      const release = tools.map((tool, order) => store.registerLocalAction({
        id: tool.id, title: tool.title, category: message("Viewport"),
        keywords: tool.keywords,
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
