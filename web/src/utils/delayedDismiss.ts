export interface DelayedDismissDocumentApi {
  addEventListener: (
    type: "keydown" | "mousedown",
    listener: (event: Event) => void,
  ) => void;
  removeEventListener: (
    type: "keydown" | "mousedown",
    listener: (event: Event) => void,
  ) => void;
}

export interface DelayedDismissTimerApi {
  clearTimeout: (timeoutId: number) => void;
  setTimeout: (callback: () => void, delayMs: number) => number;
}

interface AttachDelayedDismissListenersParams {
  documentApi: DelayedDismissDocumentApi;
  timerApi: DelayedDismissTimerApi;
  onClose: () => void;
  isTargetInside: (target: EventTarget | null) => boolean;
  delayMs?: number;
}

export function attachDelayedDismissListeners(
  params: AttachDelayedDismissListenersParams,
) {
  let listenerAttached = false;
  let handleClickOutside: ((event: Event) => void) | null = null;

  const handleKeyDown = (event: Event) => {
    if ((event as KeyboardEvent).key === "Escape") {
      params.onClose();
    }
  };

  params.documentApi.addEventListener("keydown", handleKeyDown);

  const timeoutId = params.timerApi.setTimeout(() => {
    handleClickOutside = (event: Event) => {
      if (!params.isTargetInside(event.target)) {
        params.onClose();
      }
    };
    params.documentApi.addEventListener("mousedown", handleClickOutside);
    listenerAttached = true;
  }, params.delayMs ?? 100);

  return () => {
    params.timerApi.clearTimeout(timeoutId);
    if (listenerAttached && handleClickOutside) {
      params.documentApi.removeEventListener("mousedown", handleClickOutside);
    }
    params.documentApi.removeEventListener("keydown", handleKeyDown);
  };
}
