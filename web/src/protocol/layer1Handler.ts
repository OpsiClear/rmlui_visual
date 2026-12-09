import { batch, createSignal } from "solid-js";
import { applyUiConfigToRuntime } from "./config/uiConfigLoader.ts";
import {
  parseUiConfig,
  parseUiStatusBarItems,
} from "./config/uiConfigSchema.ts";
import type { ColorCustomizations } from "../theme/colorResolver.ts";
import type { ActionContext } from "../workbench/types.ts";
import type { WorkbenchStore } from "../workbench/workbenchStore.ts";
import type { WorkbenchViewInteractions } from "../workbench/types.ts";
import { applyLayer1ViewMessage, emptyLayer1ViewState } from "./layer1ViewState.ts";
import type { DocumentStore } from "./documentStore.ts";
import type {
  DocumentValueJson,
  Layer1InboundMessage,
  Layer1OutboundMessage,
  TimelineCommandName,
  WorkbenchUndoRedoMessage,
} from "./layer1Messages.ts";

// These IDs are the document view bindings in the shared Studio UI config.
const documentTreeId = "scene.tree";
const outlinerViewId = "inspector.outliner";
const documentInspectorId = "inspector.properties";

export type Layer1BridgeState = ReturnType<typeof createLayer1BridgeState>;

export function createLayer1BridgeState() {
  const [hasLayer1Session, setLayer1Active] = createSignal(false);
  const [documentTree, setDocumentTree] = createSignal(false);
  const [documentInspector, setDocumentInspector] = createSignal(false);
  let suppressLayoutEcho = false;

  return {
    hasLayer1Session,
    setLayer1Active,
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
    hasDocument: false,
    hasConfig: false,
    hasTheme: false,
    hasStatusBar: false,
    previousLayout: undefined as string | undefined,
    publishedCollections: new Set<string>(),
    publishedPanels: new Set<string>(),
  };
}

export interface Layer1HandlerDeps {
  state: Layer1BridgeState;
  workbenchStore: WorkbenchStore;
  documentStore: DocumentStore;
  setServerDefaultVSCodeTheme: (theme: string | null) => void;
  setColorCustomizations: (customizations: ColorCustomizations) => void;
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
  const { state, workbenchStore, documentStore, onDiagnostic } = deps;
  const apply = () =>
    batch(() => {
      state.setLayer1Active(true);
      switch (msg.type) {
        case "WorkbenchConfigMessage": {
          const { config, diagnostics, error } = parseUiConfig(msg.config);
          for (const diagnostic of diagnostics) onDiagnostic?.(diagnostic);
          if (!config) {
            if (error) onDiagnostic?.(error);
            return;
          }
          state.previousLayout ??= workbenchStore.serializeLayout();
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
        case "ThemeTokensMessage":
          state.hasTheme = true;
          deps.setServerDefaultVSCodeTheme(JSON.stringify(msg.theme));
          deps.setColorCustomizations(msg.customizations ?? {});
          break;
        case "LayoutSnapshotMessage":
          state.previousLayout ??= workbenchStore.serializeLayout();
          workbenchStore.restoreLayout(msg.snapshot);
          break;
        case "DocumentSnapshotMessage":
        case "DocumentPatchMessage":
          state.hasDocument = true;
          if (msg.type === "DocumentSnapshotMessage") {
            documentStore.applySnapshot(msg);
          } else documentStore.applyPatch(msg);
          refreshDocumentViews(deps);
          break;
        case "CollectionSnapshotMessage":
        case "PropertyPanelMessage": {
          // The bridge serializes live views with the same schema as config bindings.
          const binding = msg.type === "CollectionSnapshotMessage"
            ? { kind: "collection", collection: msg.snapshot }
            : { kind: "propertyPanel", fields: msg.fields };
          const { config, diagnostics, error } = parseUiConfig({
            schemaVersion: 1,
            views: { [msg.viewId]: binding },
          });
          for (const diagnostic of diagnostics) onDiagnostic?.(diagnostic);
          if (error) onDiagnostic?.(error);
          const normalized = config?.views?.[msg.viewId];
          if (normalized?.kind === "collection" && normalized.collection) {
            state.publishedCollections.add(msg.viewId);
            if (msg.viewId === documentTreeId) state.setDocumentTree(false);
            const collection = normalized.collection;
            workbenchStore.setCollections((collections) => ({
              ...collections,
              [msg.viewId]: { ...collection, id: msg.viewId },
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
          break;
        case "TableSnapshotMessage":
        case "JobsSnapshotMessage":
        case "DialogStateMessage":
        case "Viewport2DStateMessage":
        case "Viewport2DInvalidateMessage": {
          const views = applyLayer1ViewMessage({
            tables: workbenchStore.tables(),
            jobs: workbenchStore.jobs(),
            dialog: workbenchStore.dialog(),
            viewport2d: workbenchStore.viewport2d(),
            viewport2dInvalidations: workbenchStore.viewport2dInvalidations(),
          }, msg);
          workbenchStore.setTables(views.tables);
          workbenchStore.setJobs(views.jobs);
          workbenchStore.setDialog(views.dialog);
          workbenchStore.setViewport2d(views.viewport2d);
          workbenchStore.setViewport2dInvalidations(views.viewport2dInvalidations);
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
      state.setDocumentTree(false);
      state.setDocumentInspector(false);
      const views = emptyLayer1ViewState();
      workbenchStore.setTables(views.tables);
      workbenchStore.setJobs(views.jobs);
      workbenchStore.setDialog(views.dialog);
      workbenchStore.setViewport2d(views.viewport2d);
      workbenchStore.setViewport2dInvalidations(views.viewport2dInvalidations);
      if (state.hasConfig) {
        applyUiConfigToRuntime({ ...deps, config: { schemaVersion: 1 } });
      } else {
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
      state.hasConfig = false;
      state.hasDocument = false;
      state.hasTheme = false;
      state.hasStatusBar = false;
      state.previousLayout = undefined;
      deps.documentStore.reset();
    })
  );
}

export type Layer1Sender = ReturnType<typeof createLayer1Sender>;

export function createLayer1Sender(sendMessage: (msg: unknown) => unknown) {
  const send = (msg: Layer1OutboundMessage) => sendMessage(msg);
  const views: WorkbenchViewInteractions = {
    interactTable: (interaction) => send({ ...interaction, type: "WorkbenchTableInteractionMessage" }),
    sendJobCommand: (command) => send({ ...command, type: "WorkbenchJobCommandMessage" }),
    respondDialog: (response) => send({ ...response, type: "WorkbenchDialogResponseMessage" }) === true,
    sendViewport2DCommand: (command) => send({ ...command, type: "WorkbenchViewport2DCommandMessage" }),
  };
  return {
    ...views,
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
    updateLayout: (snapshot: string) =>
      send({ type: "WorkbenchLayoutUpdateMessage", snapshot }),
    undoRedo: (operation: WorkbenchUndoRedoMessage["operation"]) =>
      send({ type: "WorkbenchUndoRedoMessage", operation }),
    changeProperty: (
      viewId: string,
      fieldId: string,
      value?: unknown,
      draft?: string,
    ) =>
      send({
        type: "WorkbenchPropertyChangeMessage",
        viewId,
        fieldId,
        ...(value === undefined ? {} : { value }),
        ...(draft === undefined ? {} : { draft }),
      }),
    interactCollection: (
      viewId: string,
      rowId: string,
      expandToggle?: boolean,
    ) =>
      send({
        type: "WorkbenchCollectionInteractionMessage",
        viewId,
        rowId,
        ...(expandToggle === undefined ? {} : { expandToggle }),
      }),
    updateSelection: (primary: string, objects: string[]) =>
      send({
        type: "WorkbenchSelectionUpdateMessage",
        primary,
        objects,
      }),
    timelineCommand: (
      command: TimelineCommandName,
      options?: { timeFlicks?: number; frames?: number },
    ) =>
      send({
        type: "WorkbenchTimelineCommandMessage",
        command,
        ...(options?.timeFlicks === undefined
          ? {}
          : { timeFlicks: options.timeFlicks }),
        ...(options?.frames === undefined ? {} : { frames: options.frames }),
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
  const unsubscribeLayout = workbenchStore.onLayoutChange((snapshot) => {
    if (canSend() && !state.isApplyingRemoteLayout()) {
      sender.updateLayout(snapshot);
    }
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
    selectedRows: (viewId: string): ReadonlySet<string> | undefined =>
      (isDocumentTree(viewId) || isOutliner(viewId))
        ? new Set(documentStore.selectedObjectIds())
        : undefined,
    localExpansion: (viewId: string) =>
      isDocumentTree(viewId) || viewId === outlinerViewId,
    isExplicitPanel: (viewId: string) => state.publishedPanels.has(viewId),
    timeUnit: (viewId: string) =>
      isDocumentInspector(viewId) ? "flicks" as const : undefined,
    keyProperty(viewId: string, controlId: string) {
      if (!enabled()) return;
      sender.changeProperty(viewId, controlId, undefined, "");
    },
    interact(
      viewId: string,
      rowId: string,
      expandToggle: boolean,
      additive = false,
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
          nextIds = [rowId];
          nextPrimary = rowId;
        }
        documentStore.setSelection(nextPrimary, nextIds);
        sender.updateSelection(nextPrimary ?? "", nextIds);
        return;
      }
      sender.interactCollection(viewId, rowId, expandToggle || undefined);
    },
    changeProperty(
      viewId: string,
      fieldId: string,
      value: unknown,
      draft: string,
    ) {
      if (!enabled()) return;
      if (!isDocumentInspector(viewId)) {
        sender.changeProperty(viewId, fieldId, value, draft);
        return;
      }
      const id = documentStore.selectedObjectId();
      const objects = documentStore.objects();
      if (id === null || !Object.hasOwn(objects, id) || value === undefined) {
        return;
      }
      const { properties } = objects[id];
      if (!Object.hasOwn(properties, fieldId)) return;
      const edited = documentEditValue(properties[fieldId], value);
      if (edited !== undefined) {
        sender.invokeOperator("doc.setProperty", {
          id,
          property: fieldId,
          value: edited,
        });
      }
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
