import { onMount } from "solid-js";
import { detect } from "detect-browser";
import { useNotifications } from "../stores/NotificationProvider.tsx";
import { LogCategory, logger } from "../utils/logger.ts";

export function BrowserWarning() {
  const notifications = useNotifications();

  // Show browser warning using the notification context
  function showBrowserWarning(title: string, message: string, id: string) {
    logger.error(LogCategory.GENERAL, `[${title}] ${message}`);
    notifications.show({
      id,
      title,
      message,
      color: "red",
      withCloseButton: true,
      loading: false,
      autoClose: false,
    });
  }

  onMount(() => {
    const browser = detect();

    // Browser version are based loosely on support for SIMD, OffscreenCanvas.
    //
    // https://caniuse.com/?search=simd
    // https://caniuse.com/?search=OffscreenCanvas
    if (browser === null || browser.version === null) {
      logger.info(LogCategory.GENERAL, "Failed to detect browser");
      showBrowserWarning(
        "Could not detect browser version",
        "Your browser version could not be detected. It may not be supported.",
        "browser-detect-failed",
      );
    } else {
      const version = parseFloat(browser.version);
      logger.info(
        LogCategory.GENERAL,
        `Detected ${browser.name} version ${version}`,
      );
      if (
        (browser.name === "chrome" && version < 91) ||
        (browser.name === "edge" && version < 91) ||
        (browser.name === "firefox" && version < 89) ||
        (browser.name === "opera" && version < 77) ||
        (browser.name === "safari" && version < 16.4)
      ) {
        showBrowserWarning(
          "Unsupported browser",
          `Your browser (${
            browser.name.slice(0, 1).toUpperCase() + browser.name.slice(1)
          }/${browser.version}) is outdated, which may cause problems. Consider updating.`,
          "browser-outdated",
        );
      }
    }
  });

  return null;
}
