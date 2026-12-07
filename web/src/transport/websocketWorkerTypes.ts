import type { Message } from "../WebsocketMessages.ts";
import type { Layer1InboundMessage } from "../workbench/protocol/layer1Messages.ts";

export type WsWorkerIncoming =
  | { type: "send"; message: Message }
  | { type: "send_bytes"; bytes: Uint8Array }
  | { type: "set_server"; server: string }
  | { type: "close" };

export interface WorkerConnectionInfo {
  replayBroadcast: boolean;
  broadcastGeneration: number | null;
}

export type WsWorkerOutgoing =
  | ({ type: "connected" } & WorkerConnectionInfo)
  | {
    type: "closed";
    versionMismatch?: boolean;
    clientVersion?: string;
    closeReason?: string;
  }
  | { type: "message_batch"; messages: (Message | Layer1InboundMessage)[] };
