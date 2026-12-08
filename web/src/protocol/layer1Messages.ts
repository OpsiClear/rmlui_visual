import type { ActionContext } from "../workbench/types.ts";
import {
  BLOB_DTYPES,
  type BlobDType,
  type TimelineCommandName,
} from "./generated/contracts.ts";

export type { BlobDType, TimelineCommandName };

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
  };
  customizations?: Record<string, string | null>;
}

export interface LayoutSnapshotMessage {
  type: "LayoutSnapshotMessage";
  snapshot: string;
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

export type Layer1InboundMessage =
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
  | WorkbenchOperatorResultMessage;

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
}

export interface WorkbenchStreamOverrideMessage {
  type: "WorkbenchStreamOverrideMessage";
  object: string;
  property?: string;
  value?: DocumentValueJson | null;
  clear?: boolean;
}

export type Layer1OutboundMessage =
  | WorkbenchActionInvokeMessage
  | WorkbenchOperatorInvokeMessage
  | WorkbenchLayoutUpdateMessage
  | WorkbenchUndoRedoMessage
  | WorkbenchPropertyChangeMessage
  | WorkbenchCollectionInteractionMessage
  | WorkbenchSelectionUpdateMessage
  | WorkbenchTimelineCommandMessage
  | WorkbenchStreamOverrideMessage;

function record(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null &&
    (Object.getPrototypeOf(value) === Object.prototype ||
      Object.getPrototypeOf(value) === null);
}

const string = (value: unknown) => typeof value === "string";
const number = (value: unknown) =>
  typeof value === "number" && Number.isFinite(value);
const strings = (value: unknown) => Array.isArray(value) && value.every(string);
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

export function isLayer1Message(msg: unknown): msg is Layer1InboundMessage {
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
        record(msg.theme.colors) &&
        Object.values(msg.theme.colors).every(string) &&
        (msg.customizations === undefined || record(msg.customizations) &&
            Object.values(msg.customizations).every((value) =>
              value === null || string(value)
            ));
    case "LayoutSnapshotMessage":
      return string(msg.snapshot);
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
      return string(msg.viewId) && Object.hasOwn(msg, "snapshot");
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
        Array.isArray(msg.keyTimesFlicks) &&
        msg.keyTimesFlicks.every((item) => Number.isInteger(item));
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
    default:
      return false;
  }
}
