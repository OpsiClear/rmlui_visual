import {
  Component,
  createEffect,
  createMemo,
  createSignal,
  Show,
} from "solid-js";
import { GuiUploadButtonMessage, type Message } from "../WebsocketMessages.ts";
import {
  useMessageSender,
  useViewer,
  type ViewerContextValue,
} from "../context/ViewerContext.tsx";
import { buttonBase, htmlIconWrapper } from "./ComponentStyles.css.ts";
import { toHexColor } from "./colorUtils.ts";
import { useGuiConfig } from "./hooks/index.ts";
import { ViserDisplayComponent } from "./common.tsx";
import { iconNameToSvg } from "../utils/iconResolver.ts";
import { deriveInputAria } from "./ariaAttributes.ts";
import { generateUploadUuid } from "./uploadUuid.ts";

const UploadButtonComponent: Component<{ uuid: string }> = (props) => {
  const viewer = useViewer();
  const sendMessage = useMessageSender();
  const { config, visible, disabled, label } = useGuiConfig<
    GuiUploadButtonMessage
  >(props.uuid);

  let fileUploadRef: HTMLInputElement | undefined;
  const { isUploading, upload } = createFileUpload({
    viewer,
    sendMessage,
    componentUuid: props.uuid,
  });

  // Derive aria-label so an unlabelled upload button still has an
  // announceable name. Mirrors the convention used by Dropdown / NumberInput
  // — see `ariaAttributes.test.ts` for the coverage matrix.
  const buttonAria = createMemo(() =>
    deriveInputAria({
      label: label(),
      disabled: disabled() || isUploading(),
      fallback: "Upload file",
    })
  );
  // Human-readable description of what the file picker accepts. Used as
  // `aria-description` so AT users know what file types are expected
  // before opening the system dialog.
  const fileTypeHint = () => {
    const mime = config()?.props?.mime_type;
    if (!mime) return undefined;
    return `Accepts file types: ${mime}`;
  };

  return (
    <Show when={visible()}>
      <ViserDisplayComponent>
        <input
          type="file"
          style={{ display: "none" }}
          id={`file_upload_${props.uuid}`}
          name="file"
          accept={config()?.props?.mime_type}
          ref={fileUploadRef}
          // The visible <button> below is the real interaction surface; keep
          // this hidden input out of the AT tree.
          aria-hidden="true"
          tabindex={-1}
          onChange={(e) => {
            const input = e.currentTarget;
            if (!input.files) return;
            upload(input.files[0]);
          }}
        />
        <button
          type="button"
          id={props.uuid}
          class={buttonBase}
          aria-label={buttonAria().ariaLabel}
          aria-disabled={buttonAria().ariaDisabled}
          aria-description={fileTypeHint()}
          aria-busy={isUploading() || undefined}
          onClick={() => {
            if (!fileUploadRef) return;
            fileUploadRef.value = fileUploadRef.defaultValue;
            fileUploadRef.click();
          }}
          style={{
            width: "100%",
            height: "var(--viser-component-button-height)",
            "background-color": toHexColor(config()?.props?.color ?? null) ||
              "var(--vscode-button-background)",
            color: "var(--vscode-button-foreground)",
            border: "none",
            "border-radius": "var(--viser-radius-sm)",
            cursor: disabled() || isUploading() ? "not-allowed" : "pointer",
            "pointer-events": disabled() || isUploading() ? "none" : "auto",
            opacity: disabled() || isUploading()
              ? "var(--viser-opacity-disabled)"
              : 1,
            display: "flex",
            "align-items": "center",
            "justify-content": "center",
            gap: "var(--viser-spacing-sm)",
            "font-size": "var(--viser-typography-fontSize-sm)",
            "font-weight": "var(--viser-typography-fontWeight-medium)",
            padding: "0 var(--viser-spacing-lg)",
          }}
          disabled={disabled() || isUploading()}
        >
          <Show when={config()?.props?._icon_name != null}>
            <div
              class={htmlIconWrapper}
              innerHTML={iconNameToSvg(config()?.props?._icon_name ?? "") ?? ""}
            />
          </Show>
          {label()}
        </button>
      </ViserDisplayComponent>
    </Show>
  );
};

function createFileUpload(options: {
  componentUuid: string;
  viewer: ViewerContextValue;
  sendMessage: (message: Message) => void;
}) {
  const { componentUuid, viewer, sendMessage } = options;
  const uploadState = () => viewer.uploadsInProgress()[componentUuid];
  const totalBytes = () => uploadState()?.totalBytes;

  const [isUploading, setIsUploading] = createSignal(false);

  const totalBytesString = () => {
    const bytes = totalBytes();
    if (bytes === undefined) return "";
    let displaySize = bytes;
    const displayUnits = ["B", "K", "M", "G", "T", "P"];
    let displayUnitIndex = 0;
    while (displaySize >= 100 && displayUnitIndex < displayUnits.length - 1) {
      displaySize /= 1024;
      displayUnitIndex += 1;
    }
    return `${displaySize.toFixed(1)}${displayUnits[displayUnitIndex]}`;
  };

  createEffect(() => {
    const state = uploadState();
    if (state === undefined) {
      setIsUploading(false);
      return;
    }

    const { filename } = state;
    if (state.uploadedBytes === 0) {
      console.log(`Uploading ${filename} (${totalBytesString()})`);
      setIsUploading(true);
    } else {
      const progressValue = state.uploadedBytes / state.totalBytes;
      const isDone = progressValue === 1.0;
      if (isDone) {
        console.log(`File ${filename} uploaded successfully.`);
        setIsUploading(false);
      } else {
        console.log(
          `Uploading ${filename}: ${(100 * progressValue).toFixed(1)}%`,
        );
        setIsUploading(true);
      }
    }
  });

  async function upload(file: File) {
    const chunkSize = 512 * 1024;
    const numChunks = Math.ceil(file.size / chunkSize);
    const transferUuid = generateUploadUuid();
    const notificationId = "upload-" + transferUuid;

    viewer.setUploadsInProgress((prev) => ({
      ...prev,
      [componentUuid]: {
        ...prev[componentUuid],
        uploadedBytes: 0,
        totalBytes: file.size,
        filename: file.name,
        notificationId,
      },
    }));

    sendMessage({
      type: "FileTransferStartUpload",
      source_component_uuid: componentUuid,
      transfer_uuid: transferUuid,
      filename: file.name,
      mime_type: file.type,
      size_bytes: file.size,
      part_count: numChunks,
    });

    for (let i = 0; i < numChunks; i++) {
      const start = i * chunkSize;
      const end = (i + 1) * chunkSize;
      const chunk = file.slice(start, end);
      const buffer = await chunk.arrayBuffer();

      sendMessage({
        type: "FileTransferPart",
        source_component_uuid: componentUuid,
        transfer_uuid: transferUuid,
        part_index: i,
        content: new Uint8Array(buffer),
      });
    }
  }

  return {
    isUploading,
    upload,
  };
}

export default UploadButtonComponent;
