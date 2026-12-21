import type {
  ActionContext,
  DialogResponse,
  DialogState,
  JobCommand,
  JobsSnapshot,
  TableInteraction,
  TableSnapshot,
  Viewport2DCommand,
  Viewport2DInvalidation,
  Viewport2DState,
} from "../workbench/types.ts";
import {
  BLOB_DTYPES,
  type BlobDType,
  TIMELINE_COMMANDS,
  type TimelineCommandName,
} from "./generated/contracts.ts";
import type { ThemePresetColors } from "../theme/types.ts";
import { record } from "./record.ts";
import { type EditorSessionSnapshot, type EditorSessionUpdate, isEditorLayout } from "./editorSession.ts";
import {
  type AgentCommand,
  type AgentSnapshot,
  type AgentToolMessage,
  isAgentCommand,
  isAgentSnapshot,
  isAgentToolMessage,
  isWorkbenchAgentToolMessage,
  type WorkbenchAgentToolMessage,
} from "./agent.ts";

export type { BlobDType, TimelineCommandName };
export type { DialogState, JobsSnapshot, TableSnapshot, Viewport2DInvalidation, Viewport2DState };

type Vec3 = [number, number, number];

export interface DocumentBlobValueJson {
  $type: "blob";
  hash: string;
  dtype: BlobDType;
  shape: number[];
  byteSize: number;
  mime?: string;
}

export type DocumentValueJson =
  | boolean
  | number
  | string
  | number[]
  | { $type: "int"; value: number }
  | { $type: "vec3"; value: Vec3 }
  | { $type: "transform"; translation: Vec3; rotation: Vec3; scale: Vec3 }
  | { $type: "color"; value: string }
  | { $type: "ref"; id: string }
  | { $type: "time"; flicks: number }
  | DocumentBlobValueJson;

export interface DocumentObjectJson {
  id: string;
  type: string;
  parent: string;
  children: string[];
  properties: Record<string, DocumentValueJson>;
}

export interface DocumentChangeEntryJson {
  id: string;
  created: boolean;
  removed: boolean;
  moved: boolean;
  properties: string[];
}

export interface WorkbenchConfigMessage {
  type: "WorkbenchConfigMessage";
  config: unknown;
}

export interface ThemeTokensMessage {
  type: "ThemeTokensMessage";
  theme: {
    name?: string;
    type?: "dark" | "light" | "hc" | "hcLight";
    colors: Record<string, string>;
    presetColors?: ThemePresetColors;
  };
  customizations?: Record<string, string | null>;
}

export interface LayoutSnapshotMessage {
  type: "LayoutSnapshotMessage";
  snapshot: string;
  // Present only on the requesting connection, never in replay or peer broadcasts.
  requestId?: string;
  editorSession?: EditorSessionSnapshot | null;
}

export interface DocumentSnapshotMessage {
  type: "DocumentSnapshotMessage";
  revision: number;
  roots: string[];
  objects: Record<string, DocumentObjectJson>;
}

export interface DocumentPatchMessage {
  type: "DocumentPatchMessage";
  revision: number;
  replaced: boolean;
  roots: string[];
  changes: DocumentChangeEntryJson[];
  objects: Record<string, DocumentObjectJson>;
  propertyPatches?: Record<string, Record<string, DocumentValueJson | null>>;
}

export interface CollectionSnapshotMessage {
  type: "CollectionSnapshotMessage";
  viewId: string;
  snapshot: unknown;
}

export interface PropertyPanelMessage {
  type: "PropertyPanelMessage";
  viewId: string;
  fields: unknown[];
}

export interface SelectionSnapshotMessage {
  type: "SelectionSnapshotMessage";
  primary: string;
  objects: string[];
}

export interface TimelineStateMessage {
  type: "TimelineStateMessage";
  sequenceId: string;
  timeFlicks: number;
  startFlicks: number;
  durationFlicks: number;
  rateNumerator: number;
  rateDenominator: number;
  playing: boolean;
  loop: boolean;
  keyTimesFlicks: number[];
  canPlay?: boolean;
  // Only hosts sharing an editable sequence expose a timeline selection.
  selection?: { primary: string; objects: string[] };
}

export interface EvaluatedValuesMessage {
  type: "EvaluatedValuesMessage";
  revision: number;
  timeFlicks: number;
  values: Record<string, Record<string, DocumentValueJson>>;
}

export interface StatusBarSnapshotMessage {
  type: "StatusBarSnapshotMessage";
  items: unknown[];
}

export interface StreamFrameMessage {
  type: "StreamFrameMessage";
  sequence: number;
  overrides: Record<string, Record<string, DocumentValueJson>>;
}

export interface WorkbenchOperatorResultMessage {
  type: "WorkbenchOperatorResultMessage";
  requestId?: string;
  id: string;
  done: boolean;
  reason: string;
  error: string;
  created: string[];
}

export interface TableSnapshotMessage extends TableSnapshot {
  type: "TableSnapshotMessage";
  removed?: boolean;
}

export interface JobsSnapshotMessage extends JobsSnapshot {
  type: "JobsSnapshotMessage";
}

export interface DialogStateMessage extends DialogState {
  type: "DialogStateMessage";
}

export interface Viewport2DStateMessage extends Viewport2DState {
  type: "Viewport2DStateMessage";
  removed?: boolean;
}

export interface Viewport2DInvalidateMessage extends Viewport2DInvalidation {
  type: "Viewport2DInvalidateMessage";
}

export interface ActionStateEntryJson {
  visible: boolean;
  enabled: boolean;
  checked: boolean;
  disabledReason?: string;
}

export interface ActionStateSnapshotMessage {
  type: "ActionStateSnapshotMessage";
  states: Record<string, ActionStateEntryJson>;
}

export interface ContextKeysSnapshotMessage {
  type: "ContextKeysSnapshotMessage";
  keys: Record<string, boolean | number | string>;
}

export interface AgentSnapshotMessage {
  type: "AgentSnapshotMessage";
  state: AgentSnapshot;
}

export type Layer1ViewMessage =
  | TableSnapshotMessage
  | JobsSnapshotMessage
  | DialogStateMessage
  | Viewport2DStateMessage
  | Viewport2DInvalidateMessage;

export type Layer1InboundMessage =
  | Layer1ViewMessage
  | WorkbenchConfigMessage
  | ThemeTokensMessage
  | LayoutSnapshotMessage
  | DocumentSnapshotMessage
  | DocumentPatchMessage
  | CollectionSnapshotMessage
  | PropertyPanelMessage
  | SelectionSnapshotMessage
  | TimelineStateMessage
  | EvaluatedValuesMessage
  | StatusBarSnapshotMessage
  | StreamFrameMessage
  | WorkbenchOperatorResultMessage
  | ActionStateSnapshotMessage
  | ContextKeysSnapshotMessage
  | AgentSnapshotMessage
  | AgentToolMessage;

export interface WorkbenchActionInvokeMessage {
  type: "WorkbenchActionInvokeMessage";
  id: string;
  context?: ActionContext;
}

export interface WorkbenchOperatorInvokeMessage {
  type: "WorkbenchOperatorInvokeMessage";
  id: string;
  requestId?: string;
  params?: Record<string, unknown>;
  context?: ActionContext;
}

export interface WorkbenchLayoutUpdateMessage {
  type: "WorkbenchLayoutUpdateMessage";
  snapshot: string;
  requestId?: string;
  editorSession?: EditorSessionUpdate;
}

export interface WorkbenchUndoRedoMessage {
  type: "WorkbenchUndoRedoMessage";
  operation: "undo" | "redo";
  requestId?: string;
}

export interface WorkbenchPropertyChangeMessage {
  type: "WorkbenchPropertyChangeMessage";
  viewId: string;
  fieldId: string;
  value?: unknown;
  draft?: string;
}

export interface WorkbenchCollectionInteractionMessage {
  type: "WorkbenchCollectionInteractionMessage";
  viewId: string;
  rowId: string;
  expandToggle?: boolean;
  activate?: boolean;
  scope?: string;
  ctrl?: boolean;
  shift?: boolean;
}

export interface WorkbenchSelectionUpdateMessage {
  type: "WorkbenchSelectionUpdateMessage";
  primary: string;
  objects: string[];
}

export interface WorkbenchTimelineCommandMessage {
  type: "WorkbenchTimelineCommandMessage";
  command: TimelineCommandName;
  timeFlicks?: number;
  frames?: number;
  sequenceId?: string;
  selection?: { primary: string; objects: readonly string[] };
}

export interface WorkbenchStreamOverrideMessage {
  type: "WorkbenchStreamOverrideMessage";
  object: string;
  property?: string;
  value?: DocumentValueJson | null;
  clear?: boolean;
}

export interface WorkbenchAgentCommandMessage {
  type: "WorkbenchAgentCommandMessage";
  command: AgentCommand;
}

export interface WorkbenchTableInteractionMessage extends TableInteraction {
  type: "WorkbenchTableInteractionMessage";
}

export interface WorkbenchJobCommandMessage extends JobCommand {
  type: "WorkbenchJobCommandMessage";
}

export interface WorkbenchDialogResponseMessage extends DialogResponse {
  type: "WorkbenchDialogResponseMessage";
}

export interface WorkbenchViewport2DCommandMessage extends Viewport2DCommand {
  type: "WorkbenchViewport2DCommandMessage";
}

export type Layer1OutboundMessage = { editorId?: string } & (
  | WorkbenchTableInteractionMessage
  | WorkbenchJobCommandMessage
  | WorkbenchDialogResponseMessage
  | WorkbenchViewport2DCommandMessage
  | WorkbenchActionInvokeMessage
  | WorkbenchOperatorInvokeMessage
  | WorkbenchLayoutUpdateMessage
  | WorkbenchUndoRedoMessage
  | WorkbenchPropertyChangeMessage
  | WorkbenchCollectionInteractionMessage
  | WorkbenchSelectionUpdateMessage
  | WorkbenchTimelineCommandMessage
  | WorkbenchStreamOverrideMessage
  | WorkbenchAgentCommandMessage
  | WorkbenchAgentToolMessage
);

const string = (value: unknown) => typeof value === "string";
const number = (value: unknown) =>
  typeof value === "number" && Number.isFinite(value);
const strings = (value: unknown) => Array.isArray(value) && value.every(string);
const themeColors = (value: unknown): value is Record<string, string> =>
  record(value) && Object.values(value).every(string);
const vec3 = (value: unknown) =>
  Array.isArray(value) && value.length === 3 && value.every(number);

const BLOB_DTYPE_SET = new Set<string>(BLOB_DTYPES);

function isNonNegativeInt(value: unknown): boolean {
  return typeof value === "number" && Number.isInteger(value) && value >= 0;
}

function documentValue(value: unknown): boolean {
  if (typeof value === "boolean" || string(value) || number(value)) return true;
  if (Array.isArray(value)) return value.every(number);
  if (!record(value)) return false;
  switch (value.$type) {
    case "int":
      return Number.isInteger(value.value);
    case "vec3":
      return vec3(value.value);
    case "transform":
      return vec3(value.translation) && vec3(value.rotation) &&
        vec3(value.scale);
    case "color":
      return string(value.value);
    case "ref":
      return string(value.id);
    case "time":
      return Number.isInteger(value.flicks);
    case "blob":
      return string(value.hash) && /^[0-9a-f]{64}$/.test(value.hash) &&
        string(value.dtype) && BLOB_DTYPE_SET.has(value.dtype) &&
        Array.isArray(value.shape) && value.shape.every(isNonNegativeInt) &&
        isNonNegativeInt(value.byteSize) &&
        (value.mime === undefined || string(value.mime));
    default:
      return false;
  }
}

function documentState(msg: Record<string, unknown>): boolean {
  return typeof msg.revision === "number" && Number.isInteger(msg.revision) &&
    msg.revision >= 0 && strings(msg.roots) && record(msg.objects) &&
    Object.entries(msg.objects).every(([id, object]) =>
      record(object) && object.id === id && string(object.type) &&
      string(object.parent) && strings(object.children) &&
      record(object.properties) &&
      Object.values(object.properties).every(documentValue)
    );
}

type Check = (value: unknown) => boolean;
const bool = (value: unknown) => typeof value === "boolean";
const int32 = (value: unknown) =>
  typeof value === "number" && Number.isInteger(value) &&
  value >= -2147483648 && value <= 2147483647;
const positive = (value: unknown) => typeof value === "number" && value > 0 && Number.isFinite(value);
const optional = (check: Check): Check => (value) => value === undefined || check(value);
const arrayOf = (check: Check): Check => (value) => Array.isArray(value) && value.every(check);
const oneOf = (...options: string[]): Check => (value) => typeof value === "string" && options.includes(value);
const shape = (fields: Record<string, Check>): Check => (value) =>
  record(value) && Object.entries(fields).every(([key, check]) => check(value[key]));

const timelineSelection = (value: unknown) =>
  record(value) && typeof value.primary === "string" && Array.isArray(value.objects) &&
  value.objects.every((id) => typeof id === "string" && id !== "") &&
  (value.objects.length === 0 ? value.primary === "" : value.objects.includes(value.primary));

const queryFields = {
  sortColumn: string, filterText: string, ascending: bool, offset: isNonNegativeInt, limit: isNonNegativeInt,
};
const tableQueryPatch = shape(Object.fromEntries(
  Object.entries(queryFields).map(([key, check]) => [key, optional(check)]),
));
const tableColumn = shape({ id: string, label: string, numeric: bool, sortable: bool, widthDp: number });
const tableCell = shape({ text: string, numericValue: optional(number) });
const tableRow = shape({ id: string, cells: arrayOf(tableCell), selected: bool, badge: string });
const jobEntry = shape({
  id: string, label: string, phase: string, error: string, fraction: number, running: bool,
  cancelled: bool, cancellable: bool, finished: bool,
});
const dialogAction = shape({ id: string, label: string, primary: bool, destructive: bool });
const viewportTool = oneOf("select", "rect", "ellipse", "polygon", "polyline", "points", "brush", "vertexEdit", "measure");
const cameraEpoch = optional((value) =>
  typeof value === "number" && Number.isInteger(value) && value >= 0 && value <= 0xffffffff);
const stateRevision = optional((value) =>
  typeof value === "number" && Number.isSafeInteger(value) && value >= 0);
const viewportCamera = shape({
  centerX: number, centerY: number, zoom: positive, rotationDeg: number, planeZ: int32, planeT: int32,
});
const point = shape({ x: number, y: number });
const geometryFields = {
  kind: oneOf("point", "points", "rect", "ellipse", "polygon", "polyline"),
  points: arrayOf(point),
};
const holes = arrayOf(arrayOf(point));
const geometry = shape({ ...geometryFields, holes, label: string });
const color = (value: unknown) =>
  Array.isArray(value) && value.length === 4 && value.every((byte) => isNonNegativeInt(byte) && byte <= 255);
const channel = shape({
  id: string, label: string, minVal: number, maxVal: number, gamma: number, opacity: number, tint: color, visible: bool,
});

export function isViewport2DOverviewSourcePixelLimit(value: unknown): boolean {
  return typeof value === "number" && Number.isInteger(value) && value > 0 && value <= 64 * 1024 * 1024;
}

const layer = shape({
  id: string, label: string, kind: oneOf("pyramid", "labelMask", "vector"), visible: bool, opacity: number,
  blend: oneOf("normal", "additive"), width: number, height: number, pixelSize: number,
  tileSize: int32, levelScales: arrayOf(number), maxLevel: int32,
  channels: arrayOf(channel), palette: arrayOf(color), outlineWidthPx: number, tileUrlTemplate: string,
  revision: isNonNegativeInt,
  overviewSourcePixelLimit: optional(isViewport2DOverviewSourcePixelLimit),
  overviewTileUrlTemplate: optional(string),
});
const vector = shape({
  id: string, layerId: string, label: string, geometry, fill: color, stroke: color, selectedFill: color,
  selectedStroke: color, strokePx: number, radiusPx: number, selected: bool, hitTestable: bool,
  labelAnchor: optional(point),
});
const versionedView = { viewId: string, revision: isNonNegativeInt };

const viewChecks: Record<Layer1ViewMessage["type"], Check> = {
  TableSnapshotMessage: shape({
    ...versionedView, columns: arrayOf(tableColumn), rows: arrayOf(tableRow), totalRows: isNonNegativeInt,
    totalUnfiltered: isNonNegativeInt, query: shape(queryFields), selectedIds: strings,
    primaryId: string, anchorId: string, removed: optional(bool),
  }),
  JobsSnapshotMessage: shape({ ...versionedView, entries: arrayOf(jobEntry) }),
  DialogStateMessage: shape({
    id: string, kind: oneOf("info", "confirm", "prompt", "file"), title: string, message: string,
    promptValue: string, placeholder: string, filters: string, defaultPath: string,
    fileMode: oneOf("openFile", "openFolder", "saveFile"), actions: arrayOf(dialogAction),
    revision: isNonNegativeInt, open: bool,
  }),
  Viewport2DStateMessage: shape({
    ...versionedView, camera: viewportCamera, cameraEpoch, activeTool: viewportTool, unitName: string, unitsPerWorld: number,
    micronsPerWorld: optional(shape({ x: positive, y: positive })), sourceScaleCaption: optional(string),
    layers: arrayOf(layer), vectors: arrayOf(vector),
    reportSize: optional(bool), readOnly: optional(bool), emptyMessage: optional(string), fitLayerId: optional(string),
    modified: optional(bool), removed: optional(bool),
  }),
  Viewport2DInvalidateMessage: shape({
    ...versionedView, layerId: string,
    dirtyWorldBounds: optional(shape({ minX: number, minY: number, maxX: number, maxY: number })),
  }),
};

export function isLayer1ViewMessage(msg: unknown): msg is Layer1ViewMessage {
  return record(msg) && typeof msg.type === "string" && Object.hasOwn(viewChecks, msg.type) &&
    viewChecks[msg.type as Layer1ViewMessage["type"]](msg);
}

export function isLayer1InboundMessage(msg: unknown): msg is Layer1InboundMessage {
  if (!record(msg)) return false;
  switch (msg.type) {
    case "WorkbenchConfigMessage":
      return Object.hasOwn(msg, "config");
    case "ThemeTokensMessage":
      return record(msg.theme) &&
        (msg.theme.name === undefined || string(msg.theme.name)) &&
        (msg.theme.type === undefined ||
          ["dark", "light", "hc", "hcLight"].includes(
            msg.theme.type as string,
          )) &&
        themeColors(msg.theme.colors) &&
        (msg.theme.presetColors === undefined || record(msg.theme.presetColors) &&
          Object.values(msg.theme.presetColors).every(themeColors)) &&
        (msg.customizations === undefined || record(msg.customizations) &&
            Object.values(msg.customizations).every((value) =>
              value === null || string(value)
            ));
    case "LayoutSnapshotMessage":
      return string(msg.snapshot) && (msg.requestId === undefined || string(msg.requestId)) &&
        (msg.editorSession == null || isEditorLayout(msg.editorSession, true));
    case "DocumentSnapshotMessage":
      return documentState(msg);
    case "DocumentPatchMessage":
      return typeof msg.replaced === "boolean" && Array.isArray(msg.changes) &&
        msg.changes.every((change) =>
          record(change) && string(change.id) &&
          typeof change.created === "boolean" &&
          typeof change.removed === "boolean" &&
          typeof change.moved === "boolean" &&
          strings(change.properties)
        ) &&
        (msg.propertyPatches === undefined ||
          (record(msg.propertyPatches) &&
            Object.values(msg.propertyPatches).every((props) =>
              record(props) &&
              Object.values(props).every((val) =>
                val === null || documentValue(val)
              )
            ))) &&
        documentState(msg);
    case "CollectionSnapshotMessage":
      return string(msg.viewId) && record(msg.snapshot) &&
        (msg.snapshot.rowActivation === undefined || bool(msg.snapshot.rowActivation));
    case "PropertyPanelMessage":
      return string(msg.viewId) && Array.isArray(msg.fields);
    case "SelectionSnapshotMessage":
      return string(msg.primary) && strings(msg.objects);
    case "TimelineStateMessage":
      return string(msg.sequenceId) &&
        Number.isInteger(msg.timeFlicks) &&
        Number.isInteger(msg.startFlicks) &&
        Number.isInteger(msg.durationFlicks) &&
        Number.isInteger(msg.rateNumerator) &&
        Number.isInteger(msg.rateDenominator) &&
        typeof msg.playing === "boolean" &&
        typeof msg.loop === "boolean" &&
        (msg.canPlay === undefined || bool(msg.canPlay)) &&
        Array.isArray(msg.keyTimesFlicks) &&
        msg.keyTimesFlicks.every((item) => Number.isInteger(item)) &&
        (msg.selection === undefined || timelineSelection(msg.selection));
    case "EvaluatedValuesMessage":
      return typeof msg.revision === "number" &&
        Number.isInteger(msg.revision) &&
        msg.revision >= 0 &&
        Number.isInteger(msg.timeFlicks) &&
        record(msg.values) &&
        Object.values(msg.values).every((props) =>
          record(props) && Object.values(props).every(documentValue)
        );
    case "StatusBarSnapshotMessage":
      return Array.isArray(msg.items);
    case "StreamFrameMessage":
      return typeof msg.sequence === "number" &&
        Number.isInteger(msg.sequence) &&
        msg.sequence >= 0 &&
        record(msg.overrides) &&
        Object.values(msg.overrides).every((props) =>
          record(props) && Object.values(props).every(documentValue)
        );
    case "WorkbenchOperatorResultMessage":
      return (msg.requestId === undefined || string(msg.requestId)) &&
        string(msg.id) &&
        typeof msg.done === "boolean" &&
        string(msg.reason) &&
        string(msg.error) &&
        strings(msg.created);
    case "ActionStateSnapshotMessage":
      return record(msg.states) &&
        Object.values(msg.states).every((entry) =>
          record(entry) && bool(entry.visible) && bool(entry.enabled) &&
          bool(entry.checked) && optional(string)(entry.disabledReason)
        );
    case "ContextKeysSnapshotMessage":
      return record(msg.keys) &&
        Object.values(msg.keys).every((val) =>
          bool(val) || number(val) || string(val)
        );
    case "AgentSnapshotMessage":
      return isAgentSnapshot(msg.state);
    case "AgentToolMessage":
      return isAgentToolMessage(msg);
    default:
      return isLayer1ViewMessage(msg);
  }
}

export function isViewport2DDimension(value: unknown): boolean {
  return typeof value === "number" && Number.isInteger(value) && value > 0 && value <= 65535;
}

const viewportCommand = shape({
  viewId: string, command: string, layerId: optional(string), itemId: optional(string),
  camera: optional(viewportCamera), cameraEpoch, stateRevision, tool: optional(viewportTool), visible: optional(bool), opacity: optional(number),
  geometry: optional(shape({ ...geometryFields, holes: optional(holes), label: optional(string) })),
  width: optional(isViewport2DDimension), height: optional(isViewport2DDimension),
});

const timelineCommand = shape({
  command: oneOf(...TIMELINE_COMMANDS), timeFlicks: optional(Number.isInteger), frames: optional(Number.isInteger),
  sequenceId: optional(string), selection: optional(timelineSelection),
});

const collectionInteraction = shape({
  viewId: string, rowId: string, scope: optional(string), expandToggle: optional(bool),
  activate: optional(bool), ctrl: optional(bool), shift: optional(bool),
});

const outboundChecks: Record<Layer1OutboundMessage["type"], Check> = {
  WorkbenchActionInvokeMessage: shape({ id: string, context: optional(record) }),
  WorkbenchOperatorInvokeMessage: shape({
    id: string, context: optional(record), params: optional(record), requestId: optional(string),
  }),
  WorkbenchLayoutUpdateMessage: shape({
    snapshot: string, requestId: optional(string), editorSession: optional((value) => isEditorLayout(value, false)),
  }),
  WorkbenchUndoRedoMessage: shape({ operation: oneOf("undo", "redo"), requestId: optional(string) }),
  WorkbenchPropertyChangeMessage: shape({ viewId: string, fieldId: string, draft: optional(string) }),
  WorkbenchCollectionInteractionMessage: (msg) => record(msg) && collectionInteraction(msg) &&
    (!msg.activate || (!msg.expandToggle && Boolean(msg.viewId) && Boolean(msg.rowId))),
  WorkbenchSelectionUpdateMessage: shape({ primary: string, objects: strings }),
  WorkbenchTimelineCommandMessage: (msg) => record(msg) && timelineCommand(msg) &&
    (msg.command !== "selectItems" || msg.selection !== undefined) &&
    (msg.command !== "selectItems" && msg.command !== "chooseSequence" || Boolean(msg.sequenceId)),
  WorkbenchStreamOverrideMessage: shape({
    object: string, property: optional(string), clear: optional(bool),
    value: optional((value) => value === null || documentValue(value)),
  }),
  WorkbenchAgentCommandMessage: shape({ command: isAgentCommand }),
  WorkbenchAgentToolMessage: isWorkbenchAgentToolMessage,
  WorkbenchTableInteractionMessage: (msg) => record(msg) &&
    (Boolean(msg.rowId) || msg.query !== undefined) && shape({
      viewId: string, scope: optional(string), rowId: optional(string),
      ctrl: optional(bool), shift: optional(bool), query: optional(tableQueryPatch),
    })(msg),
  WorkbenchJobCommandMessage: shape({ viewId: string, jobId: string, command: string }),
  WorkbenchDialogResponseMessage: shape({
    dialogId: string, revision: optional(isNonNegativeInt), actionId: optional(string), inputText: optional(string),
    selectedPath: optional(string), cancelled: optional(bool),
  }),
  WorkbenchViewport2DCommandMessage: (msg) => record(msg) && viewportCommand(msg) &&
    (msg.command !== "resize" || (msg.width !== undefined && msg.height !== undefined)),
};

export function isLayer1Message(msg: unknown): msg is Layer1InboundMessage | Layer1OutboundMessage {
  return isLayer1InboundMessage(msg) ||
    (record(msg) && typeof msg.type === "string" && (msg.editorId === undefined || string(msg.editorId)) &&
      Object.hasOwn(outboundChecks, msg.type) &&
      outboundChecks[msg.type as Layer1OutboundMessage["type"]](msg));
}
