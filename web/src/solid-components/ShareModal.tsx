/**
 * ShareModal - Modal for sharing the Viser instance via Cloudflare Tunnels.
 *
 * Provides functionality to:
 * - Request a shareable URL
 * - Copy the URL to clipboard
 * - Display a QR code for the URL
 * - Disconnect the share connection
 */
import {
  Component,
  createEffect,
  createSignal,
  onCleanup,
  Show,
} from "solid-js";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "./HoverTooltip.tsx";
import { useMessageSender, useViewer } from "../context/ViewerContext.tsx";
import QRCode from "./QRCode.tsx";
import { buttonBase, inputBase } from "./ComponentStyles.css.ts";
import { clearResetTimeout, scheduleResetTimeout } from "./timeoutUtils.ts";
import ViserDialog from "./ViserDialog.tsx";

interface ShareModalProps {
  /** Whether the modal is open */
  open: boolean;
  /** Callback when open state changes */
  onOpenChange: (open: boolean) => void;
}

export const ShareModal: Component<ShareModalProps> = (props) => {
  const viewer = useViewer();
  const sendMessage = useMessageSender();
  const shareUrl = () => viewer.shareUrl();
  const setShareUrl = viewer.setShareUrl;

  const [doingSomething, setDoingSomething] = createSignal(false);
  const [showQrCode, setShowQrCode] = createSignal(false);
  const [copied, setCopied] = createSignal(false);
  let copiedTimeoutId: number | undefined;

  // Reset loading state when URL arrives
  createEffect(() => {
    if (shareUrl() !== null) {
      setDoingSomething(false);
    }
  });

  const handleRequestUrl = () => {
    sendMessage({
      type: "ShareUrlRequest",
    });
    setDoingSomething(true);
  };

  const handleCopyUrl = () => {
    navigator.clipboard.writeText(shareUrl()!);
    setCopied(true);
    copiedTimeoutId = scheduleResetTimeout(
      copiedTimeoutId,
      2000,
      window,
      () => {
        copiedTimeoutId = undefined;
        setCopied(false);
      },
    );
  };

  const handleToggleQrCode = () => {
    setShowQrCode(!showQrCode());
  };

  const handleDisconnect = () => {
    sendMessage({
      type: "ShareUrlDisconnect",
      label: null,
    });
    setShareUrl(null);
    setShowQrCode(false);
  };

  const styles = {
    description: {
      color: "var(--vscode-foreground)",
      "font-size": "var(--viser-typography-fontSize-sm)",
      "line-height": "1.5",
    },
    loadingContainer: {
      display: "flex",
      "flex-direction": "column" as const,
      "align-items": "center",
      "justify-content": "center",
      gap: "var(--viser-spacing-md)",
      padding: "var(--viser-spacing-xl) 0",
    },
    loadingSpinner: {
      width: "24px",
      height: "24px",
      border: "2px solid var(--vscode-editorWidget-border)",
      "border-top-color": "var(--vscode-button-background)",
      "border-radius": "50%",
      animation: "spin 0.8s linear infinite",
    },
    loadingText: {
      color: "var(--vscode-descriptionForeground)",
      "font-size": "var(--viser-typography-fontSize-sm)",
    },
    contentContainer: {
      display: "flex",
      "flex-direction": "column" as const,
      gap: "var(--viser-spacing-md)",
    },
    statusRow: {
      display: "flex",
      "align-items": "center",
      gap: "var(--viser-spacing-sm)",
    },
    statusDot: {
      width: "8px",
      height: "8px",
      "border-radius": "50%",
      background: "var(--vscode-testing-iconPassed, #73c991)",
    },
    statusText: {
      color: "var(--vscode-foreground)",
      "font-size": "var(--viser-typography-fontSize-sm)",
    },
    urlInput: {
      width: "100%",
      height: "var(--viser-component-input-height)",
      padding: "var(--viser-component-input-padding)",
      "border-radius": "var(--viser-radius-sm)",
      border: "1px solid var(--vscode-input-border)",
      "background-color": "var(--vscode-input-background)",
      color: "var(--vscode-input-foreground)",
      "font-size": "var(--viser-component-input-fontSize)",
      "font-family": "var(--viser-typography-fontFamily-mono)",
    },
    buttonRow: {
      display: "flex",
      gap: "var(--viser-spacing-sm)",
    },
    button: {
      height: "var(--viser-component-button-height)",
      padding: "var(--viser-component-button-padding)",
      display: "flex",
      "align-items": "center",
      "justify-content": "center",
      gap: "var(--viser-spacing-sm)",
      "border-radius": "var(--viser-radius-sm)",
      "font-size": "var(--viser-component-button-fontSize)",
      cursor: "pointer",
      transition: "background-color 0.15s ease",
    },
    primaryButton: {
      width: "100%",
      "background-color": "var(--vscode-button-background)",
      color: "var(--vscode-button-foreground)",
      border: "none",
    },
    secondaryButton: {
      flex: "1",
      "background-color": "var(--vscode-button-secondaryBackground)",
      color: "var(--vscode-button-secondaryForeground)",
      border: "1px solid var(--vscode-editorWidget-border)",
    },
    dangerButton: {
      "background-color":
        "var(--vscode-inputValidation-errorBackground, #5a1d1d)",
      color: "var(--vscode-errorForeground)",
      border: "1px solid var(--vscode-inputValidation-errorBorder, #be1100)",
    },
    qrContainer: {
      display: "flex",
      "flex-direction": "column" as const,
      "align-items": "center",
      gap: "var(--viser-spacing-sm)",
      padding: "var(--viser-spacing-md)",
      "background-color": "var(--vscode-editor-background)",
      "border-radius": "var(--viser-radius-sm)",
      border: "1px solid var(--vscode-editorWidget-border)",
    },
    qrLabel: {
      color: "var(--vscode-descriptionForeground)",
      "font-size": "var(--viser-typography-fontSize-sm)",
    },
  };

  onCleanup(() => {
    clearResetTimeout(copiedTimeoutId, window);
  });

  return (
    <ViserDialog
      open={props.open}
      onOpenChange={props.onOpenChange}
      size="sm"
    >
      <ViserDialog.Header>
        <ViserDialog.Title>Share</ViserDialog.Title>
        <ViserDialog.CloseButton />
      </ViserDialog.Header>
      <ViserDialog.Body>
        <Show
          when={shareUrl() !== null}
          fallback={
            <Show
              when={!doingSomething()}
              fallback={
                <div style={styles.loadingContainer}>
                  <div style={styles.loadingSpinner} />
                  <div style={styles.loadingText}>
                    Creating share tunnel...
                  </div>
                </div>
              }
            >
              <div style={styles.contentContainer}>
                <div style={styles.description}>
                  Create a public, shareable URL to this Viser instance. Anyone
                  with the link can view and interact with the 3D scene.
                </div>
                <button
                  type="button"
                  class={buttonBase}
                  style={{ ...styles.button, ...styles.primaryButton }}
                  onClick={handleRequestUrl}
                >
                  Request Share URL
                </button>
              </div>
            </Show>
          }
        >
          <div style={styles.contentContainer}>
            <div style={styles.statusRow}>
              <div style={styles.statusDot} />
              <div style={styles.statusText}>Share tunnel connected</div>
            </div>
            <input
              type="text"
              class={inputBase}
              value={shareUrl()!}
              readonly
              style={styles.urlInput}
              onClick={(e) => e.currentTarget.select()}
            />
            <div style={styles.buttonRow}>
              <button
                type="button"
                class={buttonBase}
                style={{ ...styles.button, ...styles.secondaryButton }}
                onClick={handleCopyUrl}
              >
                <LucideIcon name="copy" size={16} stroke-width={2} />
                {copied() ? "Copied!" : "Copy URL"}
              </button>
              <button
                type="button"
                class={buttonBase}
                style={{ ...styles.button, ...styles.secondaryButton }}
                onClick={handleToggleQrCode}
              >
                <Show
                  when={!showQrCode()}
                  fallback={
                    <LucideIcon name="scan-line" size={16} stroke-width={2} />
                  }
                >
                  <LucideIcon name="qr-code" size={16} stroke-width={2} />
                </Show>
                QR Code
              </button>
              <HoverTooltip text="Disconnect" popup>
                <button
                  type="button"
                  class={buttonBase}
                  style={{ ...styles.button, ...styles.dangerButton }}
                  onClick={handleDisconnect}
                >
                  <LucideIcon name="unplug" size={16} stroke-width={2} />
                </button>
              </HoverTooltip>
            </div>
            <Show when={showQrCode()}>
              <div style={styles.qrContainer}>
                <QRCode
                  value={shareUrl()!}
                  fgColor="#000000"
                  bgColor="#ffffff"
                  level="M"
                  style={{
                    width: "160px",
                    height: "160px",
                  }}
                />
                <div style={styles.qrLabel}>Scan to open on mobile</div>
              </div>
            </Show>
          </div>
        </Show>
      </ViserDialog.Body>
      <ViserDialog.Hint>
        Share links use Cloudflare Tunnels.{" "}
        <a
          href="https://github.com/nerfstudio-project/viser/issues"
          target="_blank"
        >
          Report issues on GitHub
        </a>
        .
      </ViserDialog.Hint>
    </ViserDialog>
  );
};

export default ShareModal;
