import type {
  BlobDType,
  DocumentObjectJson,
  DocumentValueJson,
} from "../protocol/layer1Messages.ts";
import type { AgentSnapshot } from "../protocol/agent.ts";
import type { SceneTypeSchema } from "../protocol/generated/sceneTypes.ts";
import type { Layer1ViewState } from "../protocol/layer1ViewState.ts";

export type Vec3 = readonly [number, number, number];

export type ColorInput = string | readonly [number, number, number] | readonly [
  number,
  number,
  number,
  number,
];

export type TypedArrayInput =
  | Uint8Array
  | Int8Array
  | Uint16Array
  | Int16Array
  | Uint32Array
  | Int32Array
  | Float32Array
  | Float64Array
  | BigInt64Array
  | BigUint64Array;

export interface BlobSpec {
  data: TypedArrayInput | ArrayBuffer;
  dtype?: BlobDType;
  shape?: number[];
  mime?: string;
}

export type BlobInput = TypedArrayInput | ArrayBuffer | BlobSpec;

export interface SceneSchema {
  version?: number;
  types: SceneTypeSchema[];
}

export interface OperatorResult {
  done: boolean;
  reason: string;
  error: string;
  created: string[];
}

export interface WebSocketLike {
  readonly readyState: number;
  binaryType: string;
  send(data: string | ArrayBuffer | Uint8Array<ArrayBuffer>): void;
  close(code?: number, reason?: string): void;
  addEventListener(type: string, listener: (event: unknown) => void): void;
}

export interface ClientOptions {
  token?: string;
  timeoutMs?: number;
  fetchFn?: typeof fetch;
  webSocketFactory?: (url: string, protocols: string[]) => WebSocketLike;
}

export interface ClientStateSnapshot extends Layer1ViewState {
  agent: AgentSnapshot | null;
  documentRevision: number;
  streamSequence: number;
  roots: string[];
  objects: Record<string, DocumentObjectJson>;
  evaluatedValues: Record<string, Record<string, DocumentValueJson>>;
  streamValues: Record<string, Record<string, DocumentValueJson>>;
}

export type DocumentListener = (state: ClientStateSnapshot) => void;
