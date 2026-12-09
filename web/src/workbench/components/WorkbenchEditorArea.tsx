import {
  createEffect,
  createMemo,
  createSignal,
  For,
  type JSX,
  onCleanup,
  Show,
} from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { listEditorGroups, shouldShowEditorTabBar } from "../editorGroups.ts";
import type {
  EditorGroupLeaf,
  EditorSplitNode,
  EditorTabItem,
} from "../types.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";

interface EditorAreaProps {
  store: WorkbenchStore;
  viewport: JSX.Element;
  renderTab?: (tab: EditorTabItem) => JSX.Element;
  onViewportContextMenu?: (event: MouseEvent) => void;
}

interface EditorTreeProps {
  store: WorkbenchStore;
  node: EditorSplitNode;
  registerBody: (id: string, element: HTMLDivElement) => () => void;
  renderTab?: EditorAreaProps["renderTab"];
}

function EditorTree(props: EditorTreeProps) {
  const leaf = () => props.node.kind === "leaf" ? props.node : undefined;
  const split = () => props.node.kind === "split" ? props.node : undefined;

  return (
    <Show
      when={leaf()}
      fallback={
        <Show when={split()}>
          {(branch) => {
            const horizontal = () => branch().orientation === "horizontal";
            const tracks = () => {
              const ratio = branch().ratio;
              return `minmax(0, ${ratio}fr) var(--border-indicator) minmax(0, ${
                1 - ratio
              }fr)`;
            };
            let element!: HTMLDivElement;
            return (
              <div
                ref={element}
                class="workbench-editor-split"
                style={{
                  [
                    horizontal()
                      ? "grid-template-columns"
                      : "grid-template-rows"
                  ]: tracks(),
                }}
              >
                <EditorTree
                  store={props.store}
                  node={branch().first}
                  registerBody={props.registerBody}
                  renderTab={props.renderTab}
                />
                <div
                  class={`workbench-sash workbench-sash--${
                    horizontal() ? "vertical" : "horizontal"
                  }`}
                  aria-hidden="true"
                  onPointerDown={(event) => {
                    if (event.button !== 0) return;
                    event.currentTarget.setPointerCapture(event.pointerId);
                    event.preventDefault();
                  }}
                  onPointerMove={(event) => {
                    if (
                      !event.currentTarget.hasPointerCapture(event.pointerId)
                    ) return;
                    const bounds = element.getBoundingClientRect();
                    const fraction = horizontal()
                      ? (event.clientX - bounds.left) / bounds.width
                      : (event.clientY - bounds.top) / bounds.height;
                    props.store.resizeEditorSplit(branch().id, fraction);
                  }}
                />
                <EditorTree
                  store={props.store}
                  node={branch().second}
                  registerBody={props.registerBody}
                  renderTab={props.renderTab}
                />
              </div>
            );
          }}
        </Show>
      }
    >
      {(group) => (
        <EditorGroup
          store={props.store}
          group={group()}
          registerBody={props.registerBody}
          renderTab={props.renderTab}
        />
      )}
    </Show>
  );
}

function EditorGroup(
  props: Omit<EditorTreeProps, "node"> & { group: EditorGroupLeaf },
) {
  let body!: HTMLDivElement;
  createEffect(() => onCleanup(props.registerBody(props.group.id, body)));
  const currentTab = createMemo(() =>
    props.group.tabs.find((tab) => tab.id === props.group.activeTabId)
  );

  return (
    <section
      class="workbench-editor-group"
      aria-label="Editor group"
      onPointerDown={() => props.store.setActiveEditorGroup(props.group.id)}
      onFocusIn={() => props.store.setActiveEditorGroup(props.group.id)}
    >
      <Show
        when={shouldShowEditorTabBar(props.group) || !props.group.tabs.length}
      >
        <header class="workbench-editor-tabs">
          <div
            class="workbench-editor-tab-list"
            role="group"
            aria-label="Editor tabs"
          >
            <For each={props.group.tabs}>
              {(tab) => {
                const active = () => props.group.activeTabId === tab.id;
                return (
                  <div
                    class="workbench-editor-tab"
                    classList={{ active: active() }}
                  >
                    <button
                      type="button"
                      class="workbench-editor-tab-label"
                      aria-pressed={active()}
                      title={tab.title}
                      onClick={() =>
                        props.store.activateEditorTab(props.group.id, tab.id)}
                    >
                      <Show when={tab.icon}>
                        <WorkbenchIcon name={tab.icon!} />
                      </Show>
                      <IconLabel text={tab.title} />
                    </button>
                    <Show when={tab.closable !== false}>
                      <button
                        type="button"
                        class="workbench-editor-tab-close"
                        classList={{ dirty: tab.dirty }}
                        aria-label={`Close ${tab.title}`}
                        title={`Close ${tab.title}`}
                        onClick={() =>
                          props.store.closeEditorTab(props.group.id, tab.id)}
                      >
                        <WorkbenchIcon name="close" />
                      </button>
                    </Show>
                  </div>
                );
              }}
            </For>
          </div>
          <div class="workbench-editor-actions">
            <button
              type="button"
              class="workbench-icon-button"
              aria-label="Split Editor Right"
              title="Split Editor Right"
              onClick={() =>
                props.store.splitEditorGroup("horizontal", props.group.id)}
            >
              <WorkbenchIcon name="splitscreen" />
            </button>
          </div>
        </header>
      </Show>
      <Show when={props.group.breadcrumbs.length}>
        <nav class="workbench-breadcrumbs" aria-label="Breadcrumbs">
          <For each={props.group.breadcrumbs}>
            {(item, index) => (
              <>
                <Show when={index() > 0}>
                  <WorkbenchIcon name="chevron_right" />
                </Show>
                <span class="workbench-breadcrumb-label">
                  <Show when={item.icon}>
                    <WorkbenchIcon name={item.icon!} />
                  </Show>
                  <IconLabel text={item.label} />
                </span>
              </>
            )}
          </For>
        </nav>
      </Show>
      <div ref={body} class="workbench-editor-body">
        <Show
          when={currentTab()}
          keyed
          fallback={<div class="workbench-editor-empty">No editor open</div>}
        >
          {(tab) => (
            <Show when={tab.id !== "viewer3d"}>
              <div class="workbench-editor-view">
                {props.renderTab?.(tab) ?? (
                  <div class="workbench-editor-empty">
                    <IconLabel text={tab.title} />
                  </div>
                )}
              </div>
            </Show>
          )}
        </Show>
      </div>
    </section>
  );
}

export function WorkbenchEditorArea(props: EditorAreaProps) {
  const [bodies, setBodies] = createSignal(new Map<string, HTMLDivElement>());
  const registerBody = (id: string, element: HTMLDivElement) => {
    setBodies((previous) => new Map(previous).set(id, element));
    return () => {
      if (bodies().get(id) !== element) return;
      setBodies((previous) => {
        const next = new Map(previous);
        next.delete(id);
        return next;
      });
    };
  };
  const viewerGroup = createMemo(() =>
    listEditorGroups(props.store.editorGroups()).find((group) =>
      group.tabs.some((tab) => tab.id === "viewer3d")
    )
  );

  let parking!: HTMLDivElement;
  let viewport!: HTMLDivElement;
  createEffect(() => {
    const group = viewerGroup();
    const target = group?.activeTabId === "viewer3d" ? bodies().get(group.id) : undefined;
    const parent = target ?? parking;
    if (viewport.parentElement !== parent) parent.appendChild(viewport);
  });

  // The shell owns the viewport. The changing split tree only supplies its DOM parent.
  return (
    <main class="workbench-editor-area">
      <EditorTree
        store={props.store}
        node={props.store.editorGroups()}
        registerBody={registerBody}
        renderTab={props.renderTab}
      />
      <div ref={parking} hidden>
        <div
          ref={viewport}
          class="workbench-editor-viewport"
          hidden={viewerGroup()?.activeTabId !== "viewer3d"}
          onContextMenu={(event) => props.onViewportContextMenu?.(event)}
        >
          {props.viewport}
        </div>
      </div>
    </main>
  );
}
