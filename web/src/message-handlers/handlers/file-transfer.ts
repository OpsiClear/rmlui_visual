/**
 * File Transfer Message Handler
 *
 * Handles file download/upload messages:
 * - FileTransferStartDownload
 * - FileTransferPart
 * - FileTransferPartAck
 */

import type {
  MessageHandler,
  MessageHandlerContext,
  MessageHandlerFactory,
} from "../types.ts";
import type {
  FileTransferPart,
  FileTransferPartAck,
  FileTransferStartDownload,
  Message,
} from "../../WebsocketMessages.ts";
import { LogCategory, logger } from "../../utils/logger.ts";

/**
 * Message types handled by this handler.
 */
const FILE_TRANSFER_MESSAGE_TYPES = [
  "FileTransferStartDownload",
  "FileTransferPart",
  "FileTransferPartAck",
] as const;

/**
 * Download state tracking.
 */
interface DownloadState {
  metadata: FileTransferStartDownload;
  notificationId: string;
  parts: FileTransferPart[];
  bytesDownloaded: number;
  displayFilesize: string;
}

/**
 * Create file transfer handler.
 *
 * This is a factory because it needs to maintain internal state
 * for tracking download progress.
 */
export const createFileTransferHandler: MessageHandlerFactory = (
  context: MessageHandlerContext,
) => {
  // State for tracking downloads
  const downloadStates: Record<string, DownloadState> = {};

  return {
    handles: FILE_TRANSFER_MESSAGE_TYPES,

    handle(message: Message): void {
      // Handle upload acknowledgment
      if (message.type === "FileTransferPartAck") {
        const msg = message as FileTransferPartAck;

        if (msg.source_component_uuid) {
          const componentId = msg.source_component_uuid;
          context.viewer.setUploadsInProgress((prev) => ({
            ...prev,
            [componentId]: {
              ...prev[componentId],
              uploadedBytes: msg.transferred_bytes,
              totalBytes: msg.total_bytes,
            },
          }));
        }
        return;
      }

      // Handle download messages
      const downloadMsg = message as
        | FileTransferStartDownload
        | FileTransferPart;
      const notificationId = "download-" + downloadMsg.transfer_uuid;

      // Create or update download state
      switch (downloadMsg.type) {
        case "FileTransferStartDownload": {
          let displaySize = downloadMsg.size_bytes;
          const displayUnits = ["B", "K", "M", "G", "T", "P"];
          let displayUnitIndex = 0;

          while (
            displaySize >= 100 && displayUnitIndex < displayUnits.length - 1
          ) {
            displaySize /= 1024;
            displayUnitIndex += 1;
          }

          downloadStates[downloadMsg.transfer_uuid] = {
            metadata: downloadMsg,
            notificationId: notificationId,
            parts: [],
            bytesDownloaded: 0,
            displayFilesize: `${displaySize.toFixed(1)}${
              displayUnits[displayUnitIndex]
            }`,
          };
          break;
        }

        case "FileTransferPart": {
          const downloadState = downloadStates[downloadMsg.transfer_uuid];
          if (!downloadState) {
            logger.error(
              LogCategory.HANDLER,
              "Received part for unknown transfer",
            );
            return;
          }

          if (downloadMsg.part_index !== downloadState.parts.length) {
            logger.error(
              LogCategory.HANDLER,
              "File download message received out of order!",
            );
          }

          downloadState.parts.push(downloadMsg);
          downloadState.bytesDownloaded += downloadMsg.content.length;
          break;
        }
      }

      // Show notification with progress
      const downloadState = downloadStates[downloadMsg.transfer_uuid];
      if (!downloadState) return;

      const progressValue = (100.0 * downloadState.bytesDownloaded) /
        downloadState.metadata.size_bytes;
      const isDone =
        downloadState.bytesDownloaded === downloadState.metadata.size_bytes;

      // Show/update progress notification (read the per-viewer store
      // off the handler context — see R2-W7.8).
      const store = context.viewer.notifications;
      if (!store) {
        logger.warn(
          LogCategory.FILE_TRANSFER,
          "NotificationProvider not mounted",
        );
        return;
      }
      const notificationAction =
        downloadMsg.type === "FileTransferStartDownload"
          ? store.show
          : store.update;

      notificationAction({
        id: notificationId,
        title: isDone ? "Download ready" : "Downloading...",
        message:
          `${downloadState.metadata.filename} (${downloadState.displayFilesize})${
            isDone ? "" : ` - ${progressValue.toFixed(1)}%`
          }`,
        withCloseButton: isDone,
        loading: !isDone,
        autoClose: isDone && downloadState.metadata.save_immediately
          ? 3000
          : false,
        color: "blue",
      });

      // If done: download file and clear state
      if (isDone) {
        const url = globalThis.URL.createObjectURL(
          new Blob(
            // Blob contains the file part contents, sorted by the part index
            downloadState.parts
              .sort((a, b) => a.part_index - b.part_index)
              .map((part) => part.content),
            {
              type: downloadState.metadata.mime_type,
            },
          ),
        );

        // If save_immediately is true, download the file immediately
        // Otherwise, show a notification with a download button
        if (downloadState.metadata.save_immediately) {
          const link = document.createElement("a");
          link.href = url;
          link.download = downloadState.metadata.filename;
          link.click();
          link.remove();
          delete downloadStates[downloadMsg.transfer_uuid];
          URL.revokeObjectURL(url);
        } else {
          // Cleanup function to revoke blob URL and clear state
          const cleanup = () => {
            if (downloadStates[downloadMsg.transfer_uuid]) {
              delete downloadStates[downloadMsg.transfer_uuid];
              URL.revokeObjectURL(url);
            }
          };

          // Schedule cleanup after 5 minutes to prevent memory leak
          // if the notification is never closed
          const cleanupTimer = setTimeout(cleanup, 5 * 60 * 1000);

          // Update notification with download button
          store.update({
            id: notificationId,
            title: "Download ready",
            message:
              `${downloadState.metadata.filename} (${downloadState.displayFilesize})`,
            withCloseButton: true,
            loading: false,
            autoClose: false,
            color: "green",
            action: {
              label: "Download",
              onClick: () => {
                const link = document.createElement("a");
                link.href = url;
                link.download = downloadState.metadata.filename;
                link.click();
                link.remove();
              },
              variant: "filled",
            },
            onClose: () => {
              clearTimeout(cleanupTimer);
              cleanup();
            },
          });
        }
      }
    },
  };
};

export default createFileTransferHandler;
