import { batch, createSignal } from "solid-js";
import { applyUiConfigToRuntime, syncPrimaryViewport } from "./config/uiConfigLoader.ts";
import {
  parseUiConfig,
  parseUiStatusBarItems,
  parseUiViewBinding,
} from "./config/uiConfigSchema.ts";
import type { ColorCustomizations } from "../theme/colorResolver.ts";
import type { ActionContext } from "../workbench/types.ts";
import type { WorkbenchStore } from "../workbench/workbenchStore.ts";
import type { WorkbenchViewInteractions } from "../workbench/types.ts";
import { applyLayer1ViewMessage, emptyLayer1ViewState } from "./layer1ViewState.ts";
import type { EditorSessionUpdate } from "./editorSession.ts";
import { EditorSessionRelay } from "./editorSessionRelay.ts";
import type { DocumentStore } from "./documentStore.ts";
import type {
  DocumentValueJson,
  Layer1InboundMessage,
  Layer1OutboundMessage,
  WorkbenchOperatorResultMessage,
  WorkbenchTimelineCommandMessage,
  WorkbenchUndoRedoMessage,
} from "./layer1Messages.ts";
import { AgentSnapshot, AgentCommand, isAgentCommand } from "./agent.ts";

// These IDs are the document view bindings in the shared Studio UI config.
const documentTreeId = "scene.tree";
const outlinerViewId = "inspector.outliner";
const documentInspectorId = "inspector.properties";

class DockLayoutRelay {
  private confirmed?: string;
  private pending?: { version: number; snapshot: string };
  private acknowledged = 0;

  send(store: WorkbenchStore, sender: Layer1Sender, snapshot: string) {
    // A config alone does not imply that the host owns the live dock layout.
    if (!this.confirmed) {
      sender.updateLayout(snapshot);
      return;
    }
    const version = store.layoutVersion();
    if (sender.updateLayout(snapshot, String(version)) !== false) this.pending = { version, snapshot };
  }

  apply(store: WorkbenchStore, snapshot: string, requestId?: string) {
    if (requestId !== undefined) {
      const pending = this.pending;
      const version = Number(requestId);
      if (!pending || !(version > this.acknowledged && version <= pending.version)) return;
      this.acknowledged = version;
      if (version === pending.version) this.pending = undefined;
      // A prior edit may be the last commit on disconnect, but must not undo a newer click.
      // Reapply the final answer if the host normalized it or a peer changed the layout in between.
      if (version < pending.version || (version === store.layoutVersion() && snapshot === pending.snapshot)) {
        this.confirmed = snapshot;
        return;
      }
    }
    if (store.restoreLayout(snapshot)) this.confirmed = snapshot;
  }

  disconnect(store: WorkbenchStore) {
    if (!this.pending) return;
    this.acknowledged = this.pending.version;
    this.pending = undefined;
    if (this.confirmed && store.serializeLayout() !== this.confirmed) store.restoreLayout(this.confirmed);
  }

  reset() {
    if (this.pending) this.acknowledged = this.pending.version;
    this.pending = undefined;
    this.confirmed = undefined;
  }
}

export type Layer1BridgeState = ReturnType<typeof createLayer1BridgeState>;

export function createLayer1BridgeState() {
  const [hasLayer1Session, setLayer1Active] = createSignal(false);
  const [agentSnapshot, setAgentSnapshot] = createSignal<AgentSnapshot | null>(null);
  const [documentTree, setDocumentTree] = createSignal(false);
  const [documentInspector, setDocumentInspector] = createSignal(false);
  const [hasDocument, setHasDocument] = createSignal(false);
  let suppressLayoutEcho = false;

  return {
    hasLayer1Session,
    setLayer1Active,
    // A resumed socket need not replay the transcript. Hide it until the session is live again.
    agentSnapshot: () => hasLayer1Session() ? agentSnapshot() : null,
    setAgentSnapshot,
    layout: new DockLayoutRelay(),
    editors: new EditorSessionRelay(),
    isApplyingRemoteLayout: () => suppressLayoutEcho,
    withRemoteLayout<T>(apply: () => T): T {
      const previous = suppressLayoutEcho;
      suppressLayoutEcho = true;
      try {
        return apply();
      } finally {
        suppressLayoutEcho = previous;
      }
    },
    documentTree,
    setDocumentTree,
    documentInspector,
    setDocumentInspector,
    get hasDocument() { return hasDocument(); },
    set hasDocument(value: boolean) { setHasDocument(value); },
    hasConfig: false,
    hasTheme: false,
    hasStatusBar: false,
    sessionEstablished: false,
    previousLayout: undefined as string | undefined,
    publishedCollections: new Set<string>(),
    publishedPanels: new Set<string>(),
    assistantDrafts: new Map<string, string>(),
  };
}

export interface Layer1HandlerDeps {
  state: Layer1BridgeState;
  workbenchStore: WorkbenchStore;
  documentStore: DocumentStore;
  setServerDefaultVSCodeTheme: (theme: string | null) => void;
  setServerLiveTheme?: (theme: string | null) => void;
  setColorCustomizations: (customizations: ColorCustomizations) => void;
  onOperatorResult?: (message: WorkbenchOperatorResultMessage) => void;
  onDiagnostic?: (message: string) => void;
}

function refreshInspector(
  { state, documentStore, workbenchStore }: Pick<
    Layer1HandlerDeps,
    "state" | "documentStore" | "workbenchStore"
  >,
) {
  if (state.documentInspector()) {
    workbenchStore.setPropertyPanels((panels) => ({
      ...panels,
      [documentInspectorId]: documentStore.toPropertyFields(),
    }));
  }
}

function refreshDocumentViews(deps: Layer1HandlerDeps) {
  const { state, workbenchStore, documentStore } = deps;
  if (!state.hasDocument) return;
  if (state.documentTree()) {
    workbenchStore.setCollections((collections) => {
      const current = collections[documentTreeId];
      return {
        ...collections,
        [documentTreeId]: {
          ...current,
          ...documentStore.toCollectionSnapshot(
            documentTreeId,
            current?.label ?? "Scene",
          ),
        },
      };
    });
  }
  refreshInspector(deps);
}

export function handleLayer1Message(
  msg: Layer1InboundMessage,
  deps: Layer1HandlerDeps,
): void {
  // Peer-only tool traffic belongs to the SDK, not the shared workbench session.
  if (msg.type === "AgentToolMessage") return;
  const { state, workbenchStore, documentStore, onDiagnostic } = deps;
  const apply = () =>
    batch(() => {
      state.setLayer1Active(true);
      state.sessionEstablished = true;
      switch (msg.type) {
        case "WorkbenchConfigMessage": {
          const { config, diagnostics, error } = parseUiConfig(msg.config);
          for (const diagnostic of diagnostics) onDiagnostic?.(diagnostic);
          if (!config) {
            if (error) onDiagnostic?.(error);
            return;
          }
          state.previousLayout ??= workbenchStore.serializeLayout();
          state.layout.reset();
          state.editors.reset(workbenchStore);
          const result = applyUiConfigToRuntime({ ...deps, config });
          for (const diagnostic of result.diagnostics) {
            onDiagnostic?.(diagnostic);
          }
          state.hasConfig = true;
          state.publishedCollections.clear();
          state.publishedPanels.clear();
          state.setDocumentTree(
            config.views?.[documentTreeId]?.kind === "collection",
          );
          state.setDocumentInspector(
            config.views?.[documentInspectorId]?.kind === "propertyPanel",
          );
          refreshDocumentViews(deps);
          break;
        }
        case "ThemeTokensMessage": {
          const applyTheme = state.hasTheme
            ? (deps.setServerLiveTheme ?? deps.setServerDefaultVSCodeTheme)
            : deps.setServerDefaultVSCodeTheme;
          state.hasTheme = true;
          applyTheme(JSON.stringify(msg.theme));
          deps.setColorCustomizations(msg.customizations ?? {});
          break;
        }
        case "AgentSnapshotMessage":
          // A refusal can update this client's status without advancing shared state.
          state.setAgentSnapshot((previous) =>
            previous && previous.revision > msg.state.revision ? previous : msg.state
          );
          break;
        case "ActionStateSnapshotMessage":
          workbenchStore.setRemoteActionStatuses(msg.states);
          break;
        case "ContextKeysSnapshotMessage":
          workbenchStore.setRemoteContextKeys(msg.keys);
          break;
        case "LayoutSnapshotMessage":
          if (msg.snapshot) {
            state.previousLayout ??= workbenchStore.serializeLayout();
            state.layout.apply(workbenchStore, msg.snapshot, msg.requestId);
          }
          if (msg.editorSession === null) {
            state.editors.reset(workbenchStore);
            if (state.hasDocument) syncPrimaryViewport(workbenchStore, documentStore);
          } else if (msg.editorSession) state.editors.apply(workbenchStore, msg.editorSession);
          break;
        case "DocumentSnapshotMessage":
        case "DocumentPatchMessage":
          state.hasDocument = true;
          if (msg.type === "DocumentSnapshotMessage") {
            documentStore.applySnapshot(msg);
          } else documentStore.applyPatch(msg);
          syncPrimaryViewport(workbenchStore, documentStore);
          refreshDocumentViews(deps);
          break;
        case "CollectionSnapshotMessage":
        case "PropertyPanelMessage": {
          // The bridge serializes live views with the same schema as config bindings.
          const binding = msg.type === "CollectionSnapshotMessage"
            ? { kind: "collection", collection: msg.snapshot }
            : { kind: "propertyPanel", fields: msg.fields };
          const { binding: normalized, diagnostics, error } = parseUiViewBinding(binding, msg.viewId);
          for (const diagnostic of diagnostics) onDiagnostic?.(diagnostic);
          if (error) onDiagnostic?.(error);
          if (normalized?.kind === "collection" && normalized.collection) {
            state.publishedCollections.add(msg.viewId);
            if (msg.viewId === documentTreeId) state.setDocumentTree(false);
            const collection = normalized.collection;
            workbenchStore.setCollections((collections) => ({
              ...collections,
              [msg.viewId]: {
                ...collection,
                id: msg.viewId,
                // Live snapshots omit empty selections. Never revive a local selection.
                selectedIds: collection.selectedIds ??
                  (collection.primaryId ? [collection.primaryId] : []),
              },
            }));
          } else if (
            normalized?.kind === "propertyPanel" && normalized.fields
          ) {
            state.publishedPanels.add(msg.viewId);
            if (msg.viewId === documentInspectorId) {
              state.setDocumentInspector(false);
            }
            const fields = normalized.fields;
            workbenchStore.setPropertyPanels((panels) => ({
              ...panels,
              [msg.viewId]: fields,
            }));
          }
          break;
        }
        case "SelectionSnapshotMessage":
          documentStore.applySelection(msg);
          refreshInspector(deps);
          break;
        case "EvaluatedValuesMessage":
          documentStore.applyEvaluated(msg);
          refreshInspector(deps);
          break;
        case "TimelineStateMessage":
          documentStore.applyTimelineState(msg);
          break;
        case "StreamFrameMessage":
          documentStore.applyStreamFrame(msg);
          break;
        case "WorkbenchOperatorResultMessage":
          deps.onOperatorResult?.(msg);
          if (!msg.done && (msg.error || msg.reason)) {
            onDiagnostic?.(`Operator ${msg.id}: ${msg.error || msg.reason}`);
          }
          break;
        case "TableSnapshotMessage":
        case "JobsSnapshotMessage":
        case "DialogStateMessage":
        case "Viewport2DStateMessage":
        case "Viewport2DInvalidateMessage": {
          const previousInvalidations = workbenchStore.viewport2dInvalidations();
          const views = applyLayer1ViewMessage({
            tables: workbenchStore.tables(),
            jobs: workbenchStore.jobs(),
            dialog: workbenchStore.dialog(),
            viewport2d: workbenchStore.viewport2d(),
            viewport2dInvalidations: previousInvalidations,
          }, msg);
          workbenchStore.setTables(views.tables);
          workbenchStore.setJobs(views.jobs);
          workbenchStore.setDialog(views.dialog);
          workbenchStore.setViewport2d(views.viewport2d);
          workbenchStore.setViewport2dInvalidations(views.viewport2dInvalidations);
          if (msg.type === "Viewport2DInvalidateMessage" && views.viewport2dInvalidations !== previousInvalidations) {
            workbenchStore.recordViewport2dInvalidation(msg.viewId, msg.layerId, {
              revision: msg.revision,
              fullLayer: !msg.dirtyWorldBounds,
              rects: msg.dirtyWorldBounds ? [msg.dirtyWorldBounds] : [],
            });
          }
          break;
        }
        case "StatusBarSnapshotMessage": {
          const { items, diagnostics, error } = parseUiStatusBarItems(
            msg.items,
            "statusBar",
          );
          for (const diagnostic of diagnostics) onDiagnostic?.(diagnostic);
          if (error) {
            onDiagnostic?.(error);
            break;
          }
          state.hasStatusBar = true;
          workbenchStore.setStatusBarItems(
            (items ?? []).map((item) => ({
              ...item,
              alignment: item.alignment ?? "left",
            })),
          );
          break;
        }
      }
    });
  if (
    msg.type === "WorkbenchConfigMessage" ||
    msg.type === "LayoutSnapshotMessage"
  ) {
    state.withRemoteLayout(apply);
  } else {
    apply();
  }
}

export function resetLayer1Session(deps: Layer1HandlerDeps): void {
  const { state, workbenchStore } = deps;
  state.withRemoteLayout(() =>
    batch(() => {
      state.setLayer1Active(false);
      state.setAgentSnapshot(null);
      state.assistantDrafts.clear();
      state.layout.reset();
      state.editors.reset(workbenchStore);
      state.setDocumentTree(false);
      state.setDocumentInspector(false);
      const views = emptyLayer1ViewState();
      workbenchStore.setTables(views.tables);
      workbenchStore.setJobs(views.jobs);
      workbenchStore.setDialog(views.dialog);
      workbenchStore.setViewport2d(views.viewport2d);
      workbenchStore.setViewport2dInvalidations(views.viewport2dInvalidations);
      if (state.hasConfig) {
        applyUiConfigToRuntime({ ...deps, config: null });
      } else {
        if (state.hasDocument) workbenchStore.setPrimaryViewportEnabled(false);
        if (state.publishedCollections.size) {
          workbenchStore.setCollections((collections) =>
            Object.fromEntries(
              Object.entries(collections).filter(([id]) =>
                !state.publishedCollections.has(id)
              ),
            )
          );
        }
        if (state.publishedPanels.size) {
          workbenchStore.setPropertyPanels((panels) =>
            Object.fromEntries(
              Object.entries(panels).filter(([id]) =>
                !state.publishedPanels.has(id)
              ),
            )
          );
        }
        if (state.hasStatusBar) {
          workbenchStore.setStatusBarItems([]);
        }
      }
      if (state.previousLayout !== undefined) {
        workbenchStore.restoreLayout(state.previousLayout);
      }
      if (state.hasConfig || state.hasTheme) {
        deps.setServerDefaultVSCodeTheme(null);
        deps.setColorCustomizations({});
      }
      state.publishedCollections.clear();
      state.publishedPanels.clear();
      workbenchStore.clearRemoteActionStatuses();
      workbenchStore.setRemoteContextKeys({});
      state.hasConfig = false;
      state.hasDocument = false;
      state.hasTheme = false;
      state.hasStatusBar = false;
      state.sessionEstablished = false;
      state.previousLayout = undefined;
      deps.documentStore.reset();
    })
  );
}

export type Layer1Sender = ReturnType<typeof createLayer1Sender>;

export function createLayer1Sender(sendMessage: (msg: unknown) => unknown) {
  let editorTarget: (() => string | undefined) | undefined;
  const send = (msg: Layer1OutboundMessage) => {
    const editorId = editorTarget?.();
    if (editorId !== undefined) msg.editorId = editorId;
    return sendMessage(msg);
  };
  const views: WorkbenchViewInteractions = {
    interactTable: (interaction) => send({ ...interaction, type: "WorkbenchTableInteractionMessage" }),
    sendJobCommand: (command) => send({ ...command, type: "WorkbenchJobCommandMessage" }),
    respondDialog: (response) => send({ ...response, type: "WorkbenchDialogResponseMessage" }) === true,
    sendViewport2DCommand: (command) => send({ ...command, type: "WorkbenchViewport2DCommandMessage" }),
  };
  return {
    ...views,
    sendAgentCommand: (command: AgentCommand) =>
      isAgentCommand(command) && send({ type: "WorkbenchAgentCommandMessage", command }) === true,
    bindEditorTarget: (target: () => string | undefined) => {
      editorTarget = target;
      return () => {
        if (editorTarget === target) editorTarget = undefined;
      };
    },
    invokeAction: (id: string, context?: ActionContext) =>
      send({
        type: "WorkbenchActionInvokeMessage",
        id,
        ...(context === undefined ? {} : { context }),
      }),
    invokeOperator: (
      id: string,
      params?: Record<string, unknown>,
      context?: ActionContext,
    ) =>
      send({
        type: "WorkbenchOperatorInvokeMessage",
        id,
        ...(params === undefined ? {} : { params }),
        ...(context === undefined ? {} : { context }),
      }),
    updateLayout: (snapshot: string, requestId?: string) =>
      send({ type: "WorkbenchLayoutUpdateMessage", snapshot, ...(requestId === undefined ? {} : { requestId }) }),
    updateEditors: (editorSession: EditorSessionUpdate) =>
      send({ type: "WorkbenchLayoutUpdateMessage", snapshot: "", editorSession }),
    undoRedo: (operation: WorkbenchUndoRedoMessage["operation"]) =>
      send({ type: "WorkbenchUndoRedoMessage", operation }),
    changeProperty: (
      viewId: string,
      fieldId: string,
      value?: unknown,
      draft?: string,
    ): boolean =>
      send({
        type: "WorkbenchPropertyChangeMessage",
        viewId,
        fieldId,
        ...(value === undefined ? {} : { value }),
        ...(draft === undefined ? {} : { draft }),
      }) !== false,
    interactCollection: (
      viewId: string,
      rowId: string,
      expandToggle?: boolean,
      options?: { ctrl?: boolean; shift?: boolean; activate?: boolean; scope?: string },
    ) =>
      expandToggle && options?.activate ? false : send({
        type: "WorkbenchCollectionInteractionMessage",
        viewId,
        rowId,
        ...(expandToggle === undefined ? {} : { expandToggle }),
        ...(options?.activate ? { activate: true } : {}),
        ...(options?.scope ? { scope: options.scope } : {}),
        ...(options?.ctrl ? { ctrl: true } : {}),
        ...(options?.shift ? { shift: true } : {}),
      }),
    updateSelection: (primary: string, objects: string[]) =>
      send({
        type: "WorkbenchSelectionUpdateMessage",
        primary,
        objects,
      }),
    timelineCommand: (
      command: WorkbenchTimelineCommandMessage["command"],
      options?: Omit<WorkbenchTimelineCommandMessage, "type" | "command">,
    ) =>
      send({
        type: "WorkbenchTimelineCommandMessage",
        command,
        ...(options?.timeFlicks === undefined
          ? {}
          : { timeFlicks: options.timeFlicks }),
        ...(options?.frames === undefined ? {} : { frames: options.frames }),
        ...(options?.sequenceId === undefined ? {} : { sequenceId: options.sequenceId }),
        ...(options?.selection === undefined ? {} : { selection: options.selection }),
      }),
    sendStreamOverride: (
      object: string,
      property: string,
      value: DocumentValueJson,
    ) =>
      send({
        type: "WorkbenchStreamOverrideMessage",
        object,
        property,
        value,
      }),
    clearStreamOverride: (object: string, property?: string) =>
      send({
        type: "WorkbenchStreamOverrideMessage",
        object,
        ...(property === undefined ? {} : { property }),
        clear: true,
      }),
  };
}

export function bindLayer1Workbench(
  workbenchStore: WorkbenchStore,
  state: Layer1BridgeState,
  sender: Layer1Sender,
  connected: () => boolean,
  documentStore: DocumentStore,
): () => void {
  const canSend = () => connected() && state.hasLayer1Session();
  const unbindEditorTarget = sender.bindEditorTarget(() => state.editors.commandTarget(workbenchStore));
  const unsubscribeLayout = workbenchStore.onLayoutChange((snapshot) => {
    if (canSend() && !state.isApplyingRemoteLayout()) {
      state.layout.send(workbenchStore, sender, snapshot);
    }
  });
  // Host snapshots do not notify editor listeners. Their acknowledgement can
  // flush a queued local edit while ordinary dock-layout echoes are suppressed.
  const unsubscribeEditors = state.editors.bind(workbenchStore, (update) => {
    if (!canSend()) return false;
    sender.updateEditors(update);
    return true;
  });
  const unsubscribeAction = workbenchStore.onActionInvoke((id, context) => {
    if (canSend() && !workbenchStore.isBuiltInAction(id)) {
      const selected = documentStore.selectedObjectId();
      sender.invokeAction(
        id,
        selected === null ? context : {
          ...context,
          documentItem: context.documentItem ?? selected,
        },
      );
    }
  });
  return () => {
    unsubscribeLayout();
    unsubscribeAction();
    unsubscribeEditors();
    unbindEditorTarget();
  };
}

export function createLayer1ViewInteractions(
  workbenchStore: WorkbenchStore,
  documentStore: DocumentStore,
  state: Layer1BridgeState,
  sender: Layer1Sender,
  connected: () => boolean,
) {
  const enabled = () => connected() && state.hasLayer1Session();
  const isDocumentTree = (viewId: string) =>
    viewId === documentTreeId && state.documentTree();
  const isOutliner = (viewId: string) =>
    viewId === outlinerViewId && state.hasDocument;
  const isDocumentInspector = (viewId: string) =>
    viewId === documentInspectorId && state.documentInspector();

  return {
    enabled,
    editorTarget: (view: string, id?: string) => state.editors.target(view, id),
    interactTable: (...args: Parameters<WorkbenchViewInteractions["interactTable"]>) => {
      if (enabled()) sender.interactTable(...args);
    },
    sendJobCommand: (...args: Parameters<WorkbenchViewInteractions["sendJobCommand"]>) => {
      if (enabled()) sender.sendJobCommand(...args);
    },
    respondDialog: (...args: Parameters<WorkbenchViewInteractions["respondDialog"]>) => {
      return enabled() && sender.respondDialog(...args);
    },
    sendViewport2DCommand: (...args: Parameters<WorkbenchViewInteractions["sendViewport2DCommand"]>) => {
      if (enabled()) sender.sendViewport2DCommand(...args);
    },
    selectedRow: (viewId: string) =>
      (isDocumentTree(viewId) || isOutliner(viewId))
        ? documentStore.selectedObjectId()
        : undefined,
    selectedRows(viewId: string): ReadonlySet<string> | undefined {
      if (!isDocumentTree(viewId) && viewId !== outlinerViewId) return;
      // Subscribe even if the outliner mounted before the first document.
      const ids = documentStore.selectedObjectIds();
      if (viewId !== outlinerViewId || state.hasDocument) return new Set(ids);
      const collection = workbenchStore.collections()[viewId];
      if (state.publishedCollections.has(viewId)) {
        return new Set(collection?.selectedIds);
      }
    },
    localExpansion: (viewId: string) =>
      isDocumentTree(viewId) || viewId === outlinerViewId,
    isExplicitPanel: (viewId: string) => state.publishedPanels.has(viewId),
    propertySelection(viewId: string) {
      if (viewId !== documentInspectorId) return;
      if (!isDocumentInspector(viewId)) return documentStore.selectedObjectIds();
      const primary = documentStore.selectedObjectId();
      return primary ? [primary] : [];
    },
    timeUnit: (viewId: string) =>
      isDocumentInspector(viewId) ? "flicks" as const : undefined,
    keyProperty(viewId: string, controlId: string) {
      if (!enabled()) return;
      sender.changeProperty(viewId, controlId, undefined, "");
    },
    activateRow(viewId: string, rowId: string, ctrl = false, shift = false) {
      if (!enabled()) return;
      const collection = workbenchStore.collections()[viewId];
      if (!collection?.rowActivation || collection.state !== "Ready") return;
      const row = collection.rows.find((item) => item.id === rowId);
      if (!row || row.disabledReason) return;
      // Activation targets the cursor, not the current document or outliner selection.
      sender.interactCollection(viewId, rowId, undefined, { activate: true, scope: collection.scope, ctrl, shift });
    },
    interact(
      viewId: string,
      rowId: string,
      expandToggle: boolean,
      additive = false,
      shift = false,
      range?: string[],
    ) {
      if (!enabled()) return;
      if (
        isDocumentTree(viewId) && !expandToggle &&
        Object.hasOwn(documentStore.objects(), rowId)
      ) {
        batch(() => {
          documentStore.setSelectedObjectId(rowId);
          refreshInspector({ state, documentStore, workbenchStore });
        });
      } else if (
        isOutliner(viewId) && !expandToggle &&
        Object.hasOwn(documentStore.objects(), rowId)
      ) {
        let nextIds: string[];
        let nextPrimary: string | null;
        if (additive) {
          const current = documentStore.selectedObjectIds();
          if (current.includes(rowId)) {
            nextIds = current.filter((id) => id !== rowId);
            nextPrimary = nextIds.at(-1) ?? null;
          } else {
            nextIds = [...current, rowId];
            nextPrimary = rowId;
          }
        } else {
          nextIds = shift && range ? range : [rowId];
          nextPrimary = rowId;
        }
        batch(() => {
          documentStore.setSelection(nextPrimary, nextIds);
          refreshInspector({ state, documentStore, workbenchStore });
        });
        sender.updateSelection(nextPrimary ?? "", nextIds);
        return;
      }
      sender.interactCollection(viewId, rowId, expandToggle || undefined, {
        scope: workbenchStore.collections()[viewId]?.scope,
        ctrl: additive || undefined,
        shift: shift || undefined,
      });
    },
    changeProperty(
      viewId: string,
      fieldId: string,
      value: unknown,
      draft: string,
    ): boolean {
      if (!enabled()) return false;
      if (!isDocumentInspector(viewId)) {
        return sender.changeProperty(viewId, fieldId, value, draft);
      }
      const id = documentStore.selectedObjectId();
      const objects = documentStore.objects();
      if (id === null || !Object.hasOwn(objects, id) || value === undefined) {
        return false;
      }
      const { properties } = objects[id];
      if (!Object.hasOwn(properties, fieldId)) return false;
      const edited = documentEditValue(properties[fieldId], value);
      if (edited !== undefined) {
        return sender.invokeOperator("doc.setProperty", {
          id,
          property: fieldId,
          value: edited,
        }) !== false;
      }
      return false;
    },
  };
}

function documentEditValue(
  original: DocumentValueJson,
  value: unknown,
): DocumentValueJson | undefined {
  if (Array.isArray(value)) {
    if (
      !value.every((channel) =>
        typeof channel === "number" && Number.isFinite(channel)
      )
    ) return;
    if (
      typeof original === "object" && !Array.isArray(original) &&
      original.$type === "transform"
    ) {
      if (value.length !== 9) return;
      const [tx, ty, tz, rx, ry, rz, sx, sy, sz] = value;
      return {
        $type: "transform",
        translation: [tx, ty, tz],
        rotation: [rx, ry, rz],
        scale: [sx, sy, sz],
      };
    }
    if (value.length !== 3) return;
    return { $type: "vec3", value: [value[0], value[1], value[2]] };
  }
  if (typeof original !== "object") {
    if (typeof value === "number" && !Number.isFinite(value)) return;
    if (typeof value === typeof original) return value as DocumentValueJson;
    return;
  }
  if (Array.isArray(original)) return;
  switch (original.$type) {
    case "int":
      if (typeof value === "number" && Number.isSafeInteger(value)) {
        return { $type: "int", value };
      }
      break;
    case "time":
      if (typeof value === "number" && Number.isSafeInteger(value)) {
        return { $type: "time", flicks: value };
      }
      break;
    case "color":
      if (
        typeof value === "string" &&
        /^#[0-9a-f]{6}(?:[0-9a-f]{2})?$/i.test(value)
      ) return { $type: "color", value };
      break;
    case "ref":
      if (typeof value === "string") return { $type: "ref", id: value };
      break;
  }
}
