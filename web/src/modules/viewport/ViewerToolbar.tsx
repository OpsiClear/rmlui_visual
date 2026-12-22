import { type Component, createEffect, createSignal, For, onCleanup, Show } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { useViewer } from "../../session/ViewerContext.tsx";
import { onEditorWindow } from "../../workbench/editorDocuments.ts";
import HoverTooltip from "../../workbench/ui/HoverTooltip.tsx";
import type { ViewLayout } from "../../workbench/viewLayout.ts";
import { t } from "../../workbench/locale.ts";
import { useThree } from "./three/useThree.ts";
import { mountViewportGuide } from "./viewportGuides.ts";
import { useViewportTools } from "./viewportTools.ts";

function downloadCanvasBlob(canvas: HTMLCanvasElement, doc: Document) {
  canvas.toBlob((blob) => {
    if (!blob) return;
    const link = doc.createElement("a");
    link.href = URL.createObjectURL(blob);
    link.download = "render.png";
    doc.body.append(link);
    link.click();
    link.remove();
    URL.revokeObjectURL(link.href);
  });
}

async function saveCanvasAsPng(canvas: HTMLCanvasElement) {
  const doc = canvas.ownerDocument;
  const view = doc.defaultView!;
  if (view === view.top && "showSaveFilePicker" in view) {
    try {
      const { promise, resolve } = Promise.withResolvers<Blob | null>();
      canvas.toBlob(resolve);
      const [handle, blob] = await Promise.all([
        view.showSaveFilePicker({
          suggestedName: "render.png",
          types: [{ accept: { "image/png": [".png"] } }],
        }),
        promise,
      ]);
      if (!blob) return;
      const writer = await handle.createWritable();
      try {
        await writer.write(blob);
        await writer.close();
      } catch (writeError) {
        await writer.abort().catch(() => {});
        throw writeError;
      }
    } catch (error) {
      if (error instanceof view.DOMException && error.name === "AbortError") return;
      if (
        error instanceof view.DOMException &&
        (error.name === "SecurityError" || error.name === "NotAllowedError")
      ) {
        downloadCanvasBlob(canvas, doc);
        return;
      }
      console.error("[ViewportToolbar] Failed to save canvas PNG:", error);
    }
  } else {
    downloadCanvasBlob(canvas, doc);
  }
}

export const ViewerToolbar: Component<{ timelineLayout?: ViewLayout }> = (props) => {
  const viewer = useViewer();
  const store = viewer.workbenchStore;
  const canvas = useThree().gl.domElement;
  const groups = useViewportTools(viewer, () => props.timelineLayout, () => {
    void saveCanvasAsPng(canvas);
  });
  // A detached canvas has no workbench toolbar in its window.
  const [floating, setFloating] = createSignal(false);
  onCleanup(onEditorWindow(canvas, (view) => {
    setFloating(view !== window);
    return () => setFloating(false);
  }));
  return (
    <Show when={!store.editorToolbar() || floating()}>
      <div
        class="rvis-viewport3d-tools"
        role="group"
        aria-label={t("3D viewport tools")}
        data-viewer-toolbar
        onClick={(event) => event.stopPropagation()}
        onPointerDown={(event) => event.stopPropagation()}
      >
        <For each={groups}>{(group) => (
          <Show when={group.visible?.() ?? true}>
            <div
              classList={{ "rvis-viewport3d-transform": group.tools[0].choice }}
              role="group"
              aria-label={t(group.label)}
            >
              <For each={group.tools}>{(tool) => {
                const shortcut = () => store.preferences.shortcut(tool.id);
                return (
                  <Show when={tool.visible?.() ?? true}>
                    <HoverTooltip text={shortcut() ? `${t(tool.title)} (${shortcut()})` : t(tool.title)} popup>
                      <button
                        type="button"
                        class="workbench-icon-button"
                        classList={{ selected: tool.checked?.() }}
                        aria-label={t(tool.title)}
                        aria-keyshortcuts={shortcut()?.replace("Ctrl+", "Control+")}
                        aria-pressed={tool.checked?.()}
                        disabled={tool.enabled?.() === false}
                        onClick={() => store.invokeAction(tool.id)}
                      >
                        <WorkbenchIcon name={tool.icon} />
                        <Show when={tool.showLabel}>
                          <span class="rvis-viewport3d-label">{t(tool.title)}</span>
                        </Show>
                      </button>
                    </HoverTooltip>
                  </Show>
                );
              }}</For>
            </div>
          </Show>
        )}</For>
      </div>
    </Show>
  );
};

export const ViewerHelpers: Component = () => {
  const viewer = useViewer();
  const { scene } = useThree();
  createEffect(() => {
    if (viewer.showGrid()) onCleanup(mountViewportGuide(scene, "grid"));
  });
  createEffect(() => {
    if (viewer.showAxes()) onCleanup(mountViewportGuide(scene, "axes"));
  });
  return null;
};
