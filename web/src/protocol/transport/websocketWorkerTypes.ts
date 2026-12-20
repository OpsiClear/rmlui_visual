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
    closeCode?: number;
    closeReason?: string;
  }
  | { type: "message_batch"; messages: unknown[] }
  | { type: "send_failed" };
