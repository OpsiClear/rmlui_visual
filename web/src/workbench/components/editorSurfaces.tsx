import {
  createEffect,
  createMemo,
  createRenderEffect,
  createSignal,
  For,
  type JSX,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { IconLabel } from "../../icons/WorkbenchIcon.tsx";
import { EditorViewContext, moveEditorRoot, shareEditorDraft } from "../editorDocuments.ts";
import { createEditorWindows } from "../editorWindows.ts";
import { EditorSash, splitTracks } from "../editorWindowsSplit.tsx";
import { t } from "../locale.ts";
import type { EditorTabItem } from "../types.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { EditorToolbarHost, type EditorToolbarModel } from "./EditorToolbar.tsx";

export interface EditorAreaProps {
  store: WorkbenchStore;
  viewport: JSX.Element;
  renderTab?: (tab: EditorTabItem) => JSX.Element;
  canRenderSecondary?: (tab: EditorTabItem) => boolean;
  hideSingleEditorTab?: boolean;
  onViewportContextMenu?: (event: MouseEvent) => void;
}

interface Surface {
  tab: EditorTabItem;
  selectedIn?: string;
}

export function createEditorSurfaces(
  props: EditorAreaProps,
  groupHost: (group: string) => HTMLDivElement | undefined,
  focusEditor: () => void,
) {
  const { store } = props;
  let parking!: HTMLDivElement;
  let suspendedViewport: HTMLDivElement | undefined;
  const [toolbars, setToolbars] = createSignal(new Map<string, EditorToolbarModel>(), { equals: false });
  const toolbar = (id: string) => toolbars().get(id);
  function publishToolbar(id: string, bar: EditorToolbarModel) {
    setToolbars((map) => map.set(id, bar));
    onCleanup(() => setToolbars((map) => {
      if (map.get(id) === bar) map.delete(id);
      return map;
    }));
  }

  function canRenderSecondary(tab: EditorTabItem) {
    if (!props.renderTab || tab.id === "viewer3d" || tab.kind === "viewport3d") return false;
    // Contributed custom views may own singleton controllers rather than a document.
    return props.canRenderSecondary?.(tab) ?? (tab.kind !== "custom" || !tab.viewId);
  }
  const windows = createEditorWindows({ store, focusEditor, canRenderSecondary, toolbar });

  function handleInput(current: Surface | undefined, field: HTMLElement) {
    if (!current?.selectedIn) return;
    const { tab, selectedIn } = current;
    if (tab.kind === "custom" && !tab.viewId && !tab.retained && !tab.dirty &&
      !store.parkedEditorLeaves().length && toolbar(tab.id)?.modified === undefined &&
      (field.isContentEditable || field.matches("textarea, select, input:not([type=search])")) &&
      !field.closest('[role="search"], [role="searchbox"], [role="toolbar"], [data-shortcut-recorder]')) {
      store.updateEditorTab(selectedIn, { ...tab, dirty: true });
    } else if (tab.preview) store.keepEditorTab(selectedIn, tab.id);
  }

  const surfaces = createMemo(() => {
    const result = new Map<string, Surface>();
    for (const group of store.editorLeaves()) {
      for (const tab of group.tabs) {
        result.set(tab.id, { tab, selectedIn: tab.id === group.activeTabId ? group.id : undefined });
      }
    }
    for (const group of store.parkedEditorLeaves()) {
      for (const tab of group.tabs) {
        if (!result.has(tab.id)) result.set(tab.id, { tab });
      }
    }
    const viewport = store.parkedPrimaryViewport();
    if (viewport) result.set(viewport.id, { tab: viewport });
    return result;
  });

  // Solid owns each surface by editor ID. The split tree only supplies hosts;
  // replacing a branch, changing pin metadata or switching tabs cannot remount it.
  function ownSurface(id: string) {
    const current = () => surfaces().get(id);
    const parent = createMemo(() => {
      const floating = windows.host(id);
      if (floating) return floating;
      const group = current()?.selectedIn;
      return group ? groupHost(group) : undefined;
    });
    const copyHost = createMemo(() => windows.copyHost(id));
    const visited = createMemo<boolean>((previous) => previous || !!current()?.selectedIn || windows.showing(id), false);
    const visitedCopy = createMemo<boolean>((previous) => !!copyHost() && (previous || windows.showing(id)), false);
    const resource = createMemo(() => current()?.tab, undefined, {
      equals: (a, b) => a?.kind === b?.kind && a?.viewId === b?.viewId,
    });
    const split = createMemo(() => {
      const tab = current()?.tab;
      return tab?.split && canRenderSecondary(tab) ? tab.split : undefined;
    });
    let drafts: Set<HTMLElement> | undefined;

    function renderDocument(tab: EditorTabItem, copy: boolean) {
      const [otherSide, setOtherSide] = createSignal(false);
      const [ratio, setRatio] = createSignal(0.5);
      function renderPane(second: boolean) {
        const selected = () => second === otherSide();
        const active = () => selected() && (windows.focusedCopy() === id) === copy &&
          store.activeEditorGroup().activeTabId === id;
        const [toolbar, setToolbar] = createSignal<EditorToolbarModel>();
        if (!copy) {
          createEffect(() => {
            const bar = selected() && toolbar();
            if (bar) publishToolbar(id, bar);
          });
        }
        const engage = () => {
          setOtherSide(second);
          windows.engage(id, copy);
        };
        const pane = (
          <div
            class="workbench-editor-view"
            role={split() ? "group" : undefined}
            aria-label={split() ? second ? t("Second editor view") : t("First editor view") : undefined}
            classList={{ "active-pane": !!split() && selected() }}
            onPointerDown={engage}
            onFocusIn={engage}
          >
            <EditorViewContext.Provider value={{ id, active, secondary: copy || second }}>
              <EditorToolbarHost.Provider value={{
                store,
                view: tab.viewId ?? id,
                active,
                floating: () => copy || windows.floating(id),
                register(bar) {
                  setToolbar(bar);
                  return () => setToolbar(undefined);
                },
              }}>
                {props.renderTab?.(tab) ?? (
                  <div class="workbench-editor-empty">
                    <IconLabel text={store.editorTabLabel(current()?.tab ?? tab)} />
                  </div>
                )}
              </EditorToolbarHost.Provider>
            </EditorViewContext.Provider>
          </div>
        ) as HTMLDivElement;
        if (tab.kind === "custom") {
          onMount(() => onCleanup(shareEditorDraft(drafts ??= new Set(), pane)));
        }
        if (second) onCleanup(() => setOtherSide(false));
        return pane;
      }
      return (
        <div
          class="workbench-editor-surface"
          classList={{ "workbench-editor-split": !!split() }}
          style={split() ? splitTracks(split()!, ratio()) : undefined}
        >
          {renderPane(false)}
          <Show when={split()}>
            {(orientation) => (
              <>
                <EditorSash
                  orientation={orientation()}
                  ratio={ratio()}
                  resize={setRatio}
                  label={t("Resize Editor Views")}
                />
                {renderPane(true)}
              </>
            )}
          </Show>
        </div>
      );
    }

    function ownView(copy: boolean, destination: () => HTMLDivElement | undefined) {
      const viewport = id === "viewer3d";
      // A replacement host can reuse the same editor ID, but not the parked camera.
      const viewportOwner = () => {
        const tab = current()?.tab;
        return tab && (tab.closable ? store.viewKinds() : true);
      };
      const root = (
        <div
          class={viewport ? "workbench-editor-viewport" : "workbench-editor-surface"}
          data-editor-id={id}
          hidden={!destination()}
          onInput={(event) => handleInput(current(), event.target as HTMLElement)}
          onContextMenu={(event) => {
            if (!event.defaultPrevented) props.onViewportContextMenu?.(event);
          }}
        >
          {viewport ? (
            <Show when={viewportOwner()} keyed>
              {(_owner) => props.viewport}
            </Show>
          ) : (
            <Show when={visited() && resource()} keyed>
              {(tab) => renderDocument(tab, copy)}
            </Show>
          )}
        </div>
      ) as HTMLDivElement;
      // Child onMount handlers must see the destination, not an inert JSX template.
      createRenderEffect(() => {
        let host = destination();
        // Disconnect a closed canvas so its window bindings pause the frame loop without losing the camera.
        if (!host && viewport && store.parkedPrimaryViewport()) {
          host = suspendedViewport ??= parking.ownerDocument.createElement("div");
        }
        moveEditorRoot(root, host ?? parking);
      });
      onCleanup(() => root.remove());
      return null;
    }
    ownView(false, parent);
    return <Show when={visitedCopy()}>{(_visible) => ownView(true, copyHost)}</Show>;
  }

  function EditorSurfaces() {
    return (
      <>
        <div ref={parking} hidden />
        <For each={[...surfaces().keys()]}>{ownSurface}</For>
      </>
    );
  }

  return { windows, toolbar, EditorSurfaces };
}
