import {
  Component,
  createEffect,
  createSignal,
  on,
  onCleanup,
  Show,
} from "solid-js";
import { GuiImageMessage } from "../WebsocketMessages.ts";
import { ViserDisplayComponent } from "./common.tsx";
import { useGuiConfig } from "./hooks/index.ts";

/**
 * Image component for SolidJS.
 * Handles blob URL lifecycle properly to avoid ERR_FILE_NOT_FOUND errors.
 *
 * Key insight: When images are updated rapidly (e.g., 50fps streaming), we can't
 * revoke old blob URLs immediately because the browser may still be loading them.
 * Additionally, when SolidJS re-renders components, the old component unmounts
 * before the new one has finished loading, causing race conditions.
 *
 * Solution: Only revoke URLs after the NEW image has successfully loaded.
 * Never revoke URLs on unmount - let the browser garbage collect them naturally.
 */
const ImageComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible } = useGuiConfig<GuiImageMessage>(props.uuid);

  const [imageUrl, setImageUrl] = createSignal<string | null>(null);
  const [isLoaded, setIsLoaded] = createSignal(false);

  // Track URLs pending revocation - these will be revoked when a newer image loads
  const urlsPendingRevocation = new Set<string>();
  // Track the current URL that's set as the src
  let currentUrl: string | null = null;

  // Use `on` to explicitly track _data changes
  // Note: { defer: false } ensures the effect runs immediately on mount
  createEffect(
    on(
      () => [config()?.props?._data, config()?.props?._format] as const,
      ([data, format]) => {
        // Reset loaded state when data changes
        setIsLoaded(false);

        if (data === null || data === undefined) {
          // No data - clear everything
          if (currentUrl) {
            urlsPendingRevocation.add(currentUrl);
          }
          currentUrl = null;
          setImageUrl(null);
          // Revoke all pending URLs since there's no new image
          for (const url of urlsPendingRevocation) {
            URL.revokeObjectURL(url);
          }
          urlsPendingRevocation.clear();
        } else {
          // New data - create new URL
          if (currentUrl) {
            urlsPendingRevocation.add(currentUrl);
          }
          const url = URL.createObjectURL(
            new Blob([data], { type: "image/" + format }),
          );
          currentUrl = url;
          setImageUrl(url);
          // URLs will be revoked when onload fires
        }
      },
      { defer: false },
    ),
  );

  // Handler for when the image finishes loading
  const handleImageLoad = () => {
    setIsLoaded(true);
    // Now that the new image has loaded, we can safely revoke all old URLs
    for (const url of urlsPendingRevocation) {
      URL.revokeObjectURL(url);
    }
    urlsPendingRevocation.clear();
  };

  // Handler for image load errors
  const handleImageError = () => {
    // On error, still revoke old URLs to prevent memory leaks
    // The current URL might be invalid, but we keep it to avoid double-revocation
    for (const url of urlsPendingRevocation) {
      URL.revokeObjectURL(url);
    }
    urlsPendingRevocation.clear();
  };

  // On unmount: Only revoke URLs that are NOT currently being loaded
  // If the image hasn't loaded yet, DON'T revoke currentUrl - it might still be loading
  // This prevents ERR_FILE_NOT_FOUND when component is rapidly recreated
  onCleanup(() => {
    // Only revoke the current URL if the image has finished loading
    // Otherwise, let it leak - the browser will GC it eventually
    if (currentUrl && isLoaded()) {
      URL.revokeObjectURL(currentUrl);
    }
    // Always revoke pending URLs (old URLs that were replaced)
    for (const url of urlsPendingRevocation) {
      URL.revokeObjectURL(url);
    }
    urlsPendingRevocation.clear();
  });

  return (
    <Show when={visible()}>
      <Show when={imageUrl() !== null}>
        <ViserDisplayComponent>
          <Show when={config()?.props?.label !== null}>
            <span
              style={{
                "font-size": "var(--viser-typography-fontSize-sm)",
                display: "block",
              }}
            >
              {config()?.props?.label}
            </span>
          </Show>
          <img
            src={imageUrl()!}
            onLoad={handleImageLoad}
            onError={handleImageError}
            style={{
              "max-width": "100%",
              height: "auto",
            }}
          />
        </ViserDisplayComponent>
      </Show>
    </Show>
  );
};

export default ImageComponent;
