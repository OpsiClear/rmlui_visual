import { createMemo, lazy, Match, onCleanup, Show, Suspense, Switch } from "solid-js";
import type { PropertyField, PropertyKeyState, PropertyPanelPresentation, Viewport2DState } from "../workbench/types.ts";
import { agentViewId, type WorkbenchStore } from "../workbench/workbenchStore.ts";
import { useEditorView } from "../workbench/editorDocuments.ts";
import type { createLayer1ViewInteractions } from "../protocol/layer1Handler.ts";
import {
  type CollectionInteraction,
  CollectionView,
} from "../modules/scene/CollectionView.tsx";
import { LogView } from "../workbench/views/LogView.tsx";
import { t } from "../workbench/locale.ts";
import { useViewer } from "../session/ViewerContext.tsx";
import { accessibleIconName } from "../icons/iconNames.ts";
import { IconLabel } from "../icons/WorkbenchIcon.tsx";

const LazyTableView = lazy(async () => {
  const mod = await import("../workbench/views/TableView.tsx");
  return { default: mod.TableView };
});
const LazyJobsView = lazy(async () => {
  const mod = await import("../workbench/views/JobsView.tsx");
  return { default: mod.JobsView };
});
const LazyDocumentGuiPanel = lazy(async () => {
  const mod = await import("../modules/inspector/DocumentGuiPanel.tsx");
  return { default: mod.DocumentGuiPanel };
});
const LazyPropertyPanelView = lazy(async () => {
  const mod = await import("../modules/inspector/PropertyPanelView.tsx");
  return { default: mod.PropertyPanelView };
});
const LazyTimelineBar = lazy(async () => {
  const mod = await import("../modules/timeline/TimelineBar.tsx");
  return { default: mod.TimelineBar };
});
const LazyViewport2DView = lazy(async () => {
  const mod = await import("../modules/viewport2d/Viewport2DView.tsx");
  return { default: mod.Viewport2DView };
});
const LazyAssistant = lazy(async () => {
  const mod = await import("./chrome/Assistant.tsx");
  return { default: mod.Assistant };
});

const noInvalidations = {};

const toggleKey = (key?: PropertyKeyState): PropertyKeyState | undefined => {
  if (!key || key === "None") return key;
  return key === "Keyed" ? "Animated" : "Keyed";
};

function AssistantPanel() {
  const viewer = useViewer();
  return (
    <Show when={viewer.layer1State.agentSnapshot()}>
      {(snapshot) => (
        <Suspense fallback={<div class="workbench-view-empty" role="status">{t("Loading")}</div>}>
          <LazyAssistant
            state={snapshot()}
            drafts={viewer.layer1State.assistantDrafts}
            send={(command) => viewer.websocketConnected() && viewer.layer1Sender.sendAgentCommand(command)}
          />
        </Suspense>
      )}
    </Show>
  );
}

function TimelinePanel(props: { store: WorkbenchStore }) {
  const viewer = useViewer();
  const activeController = () => {
    const controller = viewer.timelineOverlayController();
    return controller?.visible() && controller.duration() > 0 ? controller : null;
  };
  const addSequence = () => {
    const action = props.store.describeAction("sequence.add");
    return action?.status.visible ? action : undefined;
  };
  const disabledReason = () => {
    const reason = addSequence()?.status.disabledReason;
    return reason && t(reason);
  };

  return (
    <div class="workbench-timeline-panel">
      <Show
        when={activeController()}
        keyed
        fallback={
          <div class="workbench-view-empty workbench-view-empty--compact">
            <span role="status">{t("No sequence yet.")}</span>
            <Show when={addSequence()}>
              {(action) => (
                <button
                  type="button"
                  class="workbench-view-action"
                  disabled={!action().status.enabled}
                  title={disabledReason()}
                  aria-label={accessibleIconName(t(action().definition.title), t("Add Sequence"))}
                  aria-description={disabledReason()}
                  onClick={() => props.store.invokeAction(action().definition.id)}
                >
                  <IconLabel text={t(action().definition.title)} />
                </button>
              )}
            </Show>
          </div>
        }
      >
        {(controller) => (
          <Suspense fallback={<div class="workbench-view-empty workbench-view-empty--compact" role="status">{t("Loading")}</div>}>
            <LazyTimelineBar {...controller} />
          </Suspense>
        )}
      </Show>
    </div>
  );
}

export function createWorkbenchViewRenderer(
  store: WorkbenchStore,
  standalone: boolean,
  live?: ReturnType<typeof createLayer1ViewInteractions>,
  server: () => string = () => "",
) {
  function editField(
    viewId: string,
    id: string,
    edit: (field: PropertyField) => PropertyField,
  ) {
    store.setPropertyPanels((panels) => {
      const fields = panels[viewId];
      if (!fields) return panels;
      return {
        ...panels,
        [viewId]: fields.map((field) => field.id === id ? edit(field) : field),
      };
    });
  }

  function actionContext(view: string, item?: string) {
    const snapshot = store.collections()[view];
    const primary = snapshot?.gallery && !snapshot.tree
      ? snapshot.primaryId || snapshot.selectedIds?.at(-1) : snapshot?.primaryId;
    return { view, scope: snapshot?.scope, item: item ?? primary };
  }

  function interact(viewId: string, interaction: CollectionInteraction) {
    if (interaction.type === "action") {
      store.invokeAction(interaction.id, actionContext(viewId, interaction.item));
    } else if (interaction.type === "activate") {
      live?.activateRow(viewId, interaction.id, interaction.additive, interaction.shift);
    } else {
      live?.interact(
        viewId,
        interaction.id,
        interaction.type === "expand",
        interaction.type === "select" ? Boolean(interaction.additive) : false,
        interaction.type === "select" ? Boolean(interaction.shift) : false,
        interaction.type === "select" ? interaction.range : undefined,
      );
    }
    if (standalone && interaction.type === "expand") {
      store.setCollections((collections) => {
        const collection = collections[viewId];
        if (!collection) return collections;
        return {
          ...collections,
          [viewId]: {
            ...collection,
            rows: collection.rows.map((row) =>
              row.id === interaction.id
                ? { ...row, expanded: interaction.expanded }
                : row
            ),
          },
        };
      });
    }
  }

  return (id: string, visibleTitle?: () => string | undefined) => {
    const editor = useEditorView();
    const controlsRoot = id.startsWith("inspector.controls:") ? id.slice("inspector.controls:".length) : undefined;
    const objectInspector = id === "inspector.properties";
    const targetId = () => live?.editorTarget(id, editor.id) ?? store.viewBindings()[id] ?? id;
    const fields = () =>
      Object.hasOwn(store.propertyPanels(), id)
        ? store.propertyPanels()[id]
        : undefined;
    const collectionActions = (slot: string) =>
      store.actionsAt(`collection.${id}.${slot}`, actionContext(id));
    const propertyActions = (slot: string) =>
      store.actionsAt(`property.${id}.${slot}`, actionContext(id));
    const onAction = (action: string) => store.invokeAction(action, actionContext(id));
    const collection = () => {
      const collections = store.collections();
      if (!Object.hasOwn(collections, id)) return;
      const snapshot = collections[id];
      // Keep a contributed chooser mounted when its empty state gives way to an inspector.
      if (snapshot.state === "Empty" && !snapshot.tree && store.viewKinds()[id] === "propertyPanel" &&
        fields()?.length && !collectionActions("menu").length) return;
      return snapshot;
    };
    const emptyState = () => {
      const snapshot = collection();
      return snapshot?.state && snapshot.state !== "Ready" ? snapshot : undefined;
    };
    const emptyAction = () => {
      const state = emptyState();
      if (state?.state === "Loading") return;
      const action = state?.emptyAction;
      if (!action || (!standalone && !live?.enabled())) return;
      const status = store.describeAction(action.id, actionContext(id))?.status;
      if (!status?.visible) return;
      return status.enabled ? action : { ...action, enabled: false, disabledReason: status.disabledReason };
    };
    const lines = () =>
      Object.hasOwn(store.logs(), id) ? store.logs()[id] : undefined;
    const changeField = (fieldId: string, value: unknown, draft: string) => {
      const previous = fields()?.find((field) => field.id === fieldId);
      editField(id, fieldId, (field) => ({
        ...field,
        draft,
        ...(value === undefined ? {} : { value }),
      }));
      if (live && !standalone && previous && !live.changeProperty(id, fieldId, value, draft)) {
        editField(id, fieldId, () => previous);
      }
    };
    const changeComponent = (
      fieldId: string,
      index: number,
      value: number | undefined,
      draft: string,
    ) => {
      const previous = fields()?.find((field) => field.id === fieldId);
      editField(id, fieldId, (field) => ({
        ...field,
        value: value === undefined
          ? field.value
          : field.components?.map((component, position) => {
            if (position === index) return value;
            if (Array.isArray(field.value)) {
              return field.value[position] ?? null;
            }
            const current = Number(component.draft);
            return component.draft.trim() !== "" && Number.isFinite(current)
              ? current
              : null;
          }),
        components: field.components?.map((component, position) =>
          position === index ? { ...component, draft } : component
        ),
      }));
      const field = fields()?.find((field) => field.id === fieldId);
      const component = field?.components?.[index];
      const sent = !live || standalone || (live.isExplicitPanel(id) && component?.suffix
        ? live.changeProperty(
          id,
          `${fieldId}-${component.suffix}`,
          value,
          draft,
        )
        : live.changeProperty(
          id,
          fieldId,
          value === undefined ? undefined : field?.value,
          draft,
        ));
      if (!sent && previous) editField(id, fieldId, () => previous);
    };
    const changeKey = (fieldId: string, index?: number) => {
      const field = fields()?.find((item) => item.id === fieldId);
      const component = index === undefined
        ? undefined
        : field?.components?.[index];
      if (!standalone) {
        live?.keyProperty(
          id,
          component?.suffix
            ? `${fieldId}-${component.suffix}-key`
            : `${fieldId}-key`,
        );
        return;
      }
      editField(
        id,
        fieldId,
        (field) =>
          index === undefined ? { ...field, key: toggleKey(field.key) } : {
            ...field,
            components: field.components?.map((component, position) =>
              position === index
                ? { ...component, key: toggleKey(component.key) }
                : component
            ),
          },
      );
    };
    const renderProperties = (presentation?: PropertyPanelPresentation) => (
      <Suspense fallback={<div class="workbench-view-empty" role="status">{t("Loading")}</div>}>
        <LazyPropertyPanelView
          fields={fields() ?? []}
          presentation={presentation}
          liveDrafts={presentation === "multiline" && !standalone}
          selection={live?.propertySelection(id)}
          objectInspector={objectInspector}
          emptyMessage={objectInspector ? t("Select an object to edit its properties.") : undefined}
          readOnly={!standalone && !live?.enabled()}
          timeUnit={live?.timeUnit(id)}
          onFieldChange={changeField}
          onComponentChange={changeComponent}
          onKey={changeKey}
          actionsAt={propertyActions}
          onAction={onAction}
        />
      </Suspense>
    );
    return (
      <Switch fallback={<span>{store.viewLabel(id)}</span>}>
        <Match when={id === agentViewId && !standalone && store.agentAvailable()}>
          <AssistantPanel />
        </Match>
        <Match when={id === "timeline" && store.viewKinds()[id] === "custom"}>
          <TimelinePanel store={store} />
        </Match>
        <Match when={store.viewKinds()[id] === "viewport2d"}>
          <Show
            keyed
            when={Object.hasOwn(store.viewport2d(), targetId()) && targetId()}
            fallback={<div class="workbench-view-empty">{t("Waiting for viewport…")}</div>}
          >
            {(viewId) => {
              // The tab strip can still read the outgoing toolbar while Solid disposes this canvas.
              const state = createMemo<Viewport2DState>((previous) => {
                const views = store.viewport2d();
                return Object.hasOwn(views, viewId) ? views[viewId] : previous;
              }, store.viewport2d()[viewId]);
              let retired = false;
              onCleanup(() => retired = true);
              const current = () => !retired && targetId() === viewId && Object.hasOwn(store.viewport2d(), viewId);
              return (
                <Suspense fallback={<div class="workbench-view-empty" role="status">{t("Waiting for viewport…")}</div>}>
                  <LazyViewport2DView
                    state={state()}
                    connected={live?.enabled() ?? false}
                    consumeInvalidations={() => current() ? store.consumeViewport2dInvalidations(viewId) : noInvalidations}
                    readInvalidations={(sinceSeq) =>
                      current() ? store.readViewport2dInvalidations(viewId, sinceSeq) : { seq: sinceSeq, invalidations: noInvalidations }
                    }
                    invalidations={Object.hasOwn(store.viewport2dInvalidations(), viewId)
                      ? store.viewport2dInvalidations()[viewId]
                      : noInvalidations}
                    server={server()}
                    sendViewport2DCommand={(command) => {
                      if (current() && command.viewId === viewId) live?.sendViewport2DCommand(command);
                    }}
                  />
                </Suspense>
              );
            }}
          </Show>
        </Match>
        <Match when={store.viewKinds()[id] === "table"}>
          <Show
            when={store.tables()[targetId()]}
            fallback={
              <div class="workbench-view-empty" role={emptyState()?.state === "Error" ? "alert" : "status"}>
                {emptyState()?.message || (standalone || emptyState()?.state === "Empty"
                  ? t("No results yet.")
                  : live?.enabled() ? t("Loading rows…") : t("Waiting for connection…"))}
              </div>
            }
          >
            {(snapshot) => (
              <Suspense fallback={<div class="workbench-view-empty" role="status">{t("Loading rows…")}</div>}>
                <LazyTableView
                  snapshot={snapshot()}
                  connected={standalone || !!live?.enabled()}
                  scope={collection()?.scope}
                  companionPrimaryId={collection()?.primaryId}
                  label={collection()?.label}
                  summary={collection()?.state === "Ready" ? collection()?.message : undefined}
                  emptyState={emptyState()?.state}
                  emptyMessage={emptyState()?.message}
                  emptyAction={emptyAction()}
                  actionsAt={(slot, item) => store.actionsAt(`table.${id}.${slot}`, actionContext(id, item))}
                  onAction={(action, item) => {
                    if (standalone || live?.enabled()) store.invokeAction(action, actionContext(id, item));
                  }}
                  interactTable={(value) => live?.interactTable(value)}
                />
              </Suspense>
            )}
          </Show>
        </Match>
        <Match when={store.viewKinds()[id] === "jobs" && targetId()} keyed>
          {(queue) => (
            <Suspense
              fallback={
                <div
                  class="workbench-view-empty workbench-view-empty--guide wb-jobs-empty"
                  role="region"
                  aria-label={t("Jobs")}
                  aria-busy
                >
                  <span role="status">{t("Loading jobs...")}</span>
                </div>
              }
            >
              <LazyJobsView
                snapshot={store.jobs()[queue] ?? { viewId: queue, revision: 0, entries: [] }}
                emptyState={emptyState()?.state ?? (
                  !standalone && live?.enabled() && !store.jobs()[queue] && !collection() ? "Loading" : undefined
                )}
                emptyMessage={emptyState()?.message}
                emptyAction={emptyAction()}
                openAction={(item) => standalone || live?.enabled()
                  ? store.actionsAt(`jobs.${id}.open`, actionContext(id, item))[0]
                  : undefined}
                onAction={(action, item) => store.invokeAction(action, actionContext(id, item))}
                sendJobCommand={(value) => live?.sendJobCommand(value)}
              />
            </Suspense>
          )}
        </Match>
        <Match when={id === "inspector.controls" || controlsRoot !== undefined}>
          <Suspense fallback={<div class="workbench-view-empty" role="status">{t("Loading")}</div>}>
            <LazyDocumentGuiPanel
              emptyMessage={emptyState()?.message || (controlsRoot ? t("No controls in this view.") : t("No controls in this document."))}
              rootId={controlsRoot}
            />
          </Suspense>
        </Match>
        <Match when={collection()}>
          {(snapshot) => (
            <CollectionView
              collection={snapshot()}
              visibleTitle={visibleTitle?.()}
              secondaryEmptyAction={store.viewKinds()[id] === "propertyPanel"}
              standalone={standalone || live?.localExpansion(id)}
              selectedRow={live?.selectedRow(id)}
              selectedRows={live?.selectedRows(id)}
              onInteract={(interaction) => interact(id, interaction)}
              onPreview={(item) => {
                if (!snapshot().gallery || !live?.enabled() || !store.preferences.values().enablePreview) return false;
                const context = { view: id, scope: snapshot().scope, item };
                const action = store.actionsAt(`quickOpen.preview.${id}`, context)[0];
                return !!action?.status.enabled && store.invokeAction(action.definition.id, context);
              }}
              fields={fields()}
              readOnly={!standalone && !live?.enabled()}
              onFieldChange={changeField}
              renderProperties={renderProperties}
              actionsAt={collectionActions}
              onAction={onAction}
            />
          )}
        </Match>
        <Match when={fields()}>{renderProperties()}</Match>
        <Match when={lines()}>
          {(entries) => <LogView lines={entries()} />}
        </Match>
      </Switch>
    );
  };
}
