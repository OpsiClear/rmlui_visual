export type WsWorkerIncoming =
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
  | { type: "message_batch"; messages: unknown[] };
