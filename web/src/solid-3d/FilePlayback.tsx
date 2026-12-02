/**
 * File playback component for playing back recorded viser sessions.
 */

import { decode, decodeAsync } from "@msgpack/msgpack";
import { decompress, decompressSync } from "fflate";
import {
  type Component,
  createEffect,
  createSignal,
  onCleanup,
  Show,
  untrack,
} from "solid-js";

import {
  useViewer,
  useViewerTransportRuntimeMutable,
} from "../context/ViewerContext.tsx";
import { useTheme } from "../theme/ThemeProvider.tsx";
import type { Message } from "../WebsocketMessages.ts";
import { COLORS } from "../solid-components/StyleConstants.ts";
import { type TimelineController } from "./timeline/index.ts";
import {
  clampTimelineTime,
  startTimelineClockLoop,
} from "./timeline/timelineClock.ts";
import {
  collectTimelineMarkers,
  findNextTimelineMarker,
  findPreviousTimelineMarker,
} from "./timeline/timelineMarkers.ts";
import { getPlaybackSceneNodeNamesToHide } from "./filePlaybackUtils.ts";

interface SerializedMessages {
  durationSeconds: number;
  messages: [number, Message][]; // (time in seconds, message)
  viserVersion: string;
}

function decodeBase64ToUint8Array(base64: string): Uint8Array {
  const binary = globalThis.atob(base64);
  const bytes = new Uint8Array(binary.length);
  for (let i = 0; i < binary.length; i++) {
    bytes[i] = binary.charCodeAt(i);
  }
  return bytes;
}

/**
 * Download, decompress, and deserialize a file, which should be serialized
 * via msgpack and compressed via gzip. Also takes a hook for status updates.
 */
async function deserializeGzippedMsgpackFile<T>(
  fileUrl: string,
  setStatus: (status: { downloaded: number; total: number }) => void,
  signal?: AbortSignal,
): Promise<T> {
  const response = await fetch(fileUrl, signal ? { signal } : undefined);
  if (!response.ok) {
    throw new Error(`Failed to fetch the file: ${response.statusText}`);
  }

  const updateStatus = (status: { downloaded: number; total: number }) => {
    if (!signal?.aborted) {
      setStatus(status);
    }
  };

  return new Promise<T>((resolve, reject) => {
    const gzipTotalLength =
      parseInt(response.headers.get("Content-Length") ?? "0", 10) || 0;

    const resolveResult = (value: T) => {
      if (signal?.aborted) {
        reject(new DOMException("The operation was aborted.", "AbortError"));
        return;
      }

      resolve(value);
    };

    const rejectResult = (error: unknown) => {
      if (signal?.aborted) {
        reject(new DOMException("The operation was aborted.", "AbortError"));
        return;
      }

      reject(error);
    };

    if (typeof DecompressionStream === "undefined") {
      // Implementation without DecompressionStream (fallback)
      console.log("DecompressionStream is unavailable. Using fallback.");
      updateStatus({
        downloaded: 0.1 * gzipTotalLength,
        total: gzipTotalLength,
      });

      response.arrayBuffer().then((buffer) => {
        if (signal?.aborted) {
          rejectResult(
            new DOMException("The operation was aborted.", "AbortError"),
          );
          return;
        }

        updateStatus({
          downloaded: 0.8 * gzipTotalLength,
          total: gzipTotalLength,
        });

        decompress(new Uint8Array(buffer), (error, result) => {
          if (error) {
            rejectResult(error);
            return;
          }

          updateStatus({
            downloaded: 1.0 * gzipTotalLength,
            total: gzipTotalLength,
          });
          try {
            resolveResult(decode(result) as T);
          } catch (decodeError) {
            rejectResult(decodeError);
          }
        });
      }).catch(rejectResult);
    } else {
      // Stream: fetch -> gzip -> msgpack
      let gzipReceived = 0;
      const progressStream = new TransformStream({
        transform(chunk, controller) {
          gzipReceived += chunk.length;
          updateStatus({ downloaded: gzipReceived, total: gzipTotalLength });
          controller.enqueue(chunk);
        },
      });

      decodeAsync(
        response
          .body!.pipeThrough(progressStream)
          .pipeThrough(new DecompressionStream("gzip")),
      ).then((val) => resolveResult(val as T)).catch(rejectResult);
    }
  });
}

// deno-lint-ignore require-await
async function deserializeEmbeddedGzippedMsgpackData<T>(
  embeddedData: string,
  setStatus: (status: { downloaded: number; total: number }) => void,
  signal?: AbortSignal,
): Promise<T> {
  const compressed = decodeBase64ToUint8Array(embeddedData);

  const updateStatus = (status: { downloaded: number; total: number }) => {
    if (!signal?.aborted) {
      setStatus(status);
    }
  };

  updateStatus({ downloaded: 0.0, total: compressed.length });

  if (signal?.aborted) {
    throw new DOMException("The operation was aborted.", "AbortError");
  }

  const result = decompressSync(compressed);

  if (signal?.aborted) {
    throw new DOMException("The operation was aborted.", "AbortError");
  }

  updateStatus({ downloaded: compressed.length, total: compressed.length });
  return decode(result) as T;
}

function isAbortError(error: unknown) {
  return error instanceof DOMException && error.name === "AbortError";
}

export const PlaybackFromFile: Component<
  {
    fileUrl?: string | null;
    embeddedData?: string | null;
  }
> = (props) => {
  const viewer = useViewer();
  const transport = useViewerTransportRuntimeMutable();
  const theme = useTheme();

  const darkMode = () => theme.resolvedMode() === "dark";
  const [status, setStatus] = createSignal({ downloaded: 0.0, total: 0.0 });
  const [playbackSpeed, setPlaybackSpeed] = createSignal(1.0);
  const [playbackFps, setPlaybackFps] = createSignal(24.0);
  const [paused, setPaused] = createSignal(false);
  const [playbackClockVersion, setPlaybackClockVersion] = createSignal(0);
  const [recording, setRecording] = createSignal<SerializedMessages | null>(
    null,
  );
  const [currentTime, setCurrentTime] = createSignal(0.0);

  // Playback cursor for replaying queued messages.
  let playbackCursorIndex = 0;
  let lastAppliedTime = 0.0;

  /**
   * Hide all existing scene nodes (don't delete to prevent remounting on loop).
   */
  function resetScene() {
    for (
      const name of getPlaybackSceneNodeNamesToHide(
        viewer.sceneTreeStore.domainState,
      )
    ) {
      viewer.sceneTreeStore.actions.updateNodeDomainState(name, {
        visibility: false,
      });
    }
  }

  /**
   * Update playback: push messages to queue based on current time.
   */
  function applyPlaybackAtTime(time: number) {
    const rec = recording();
    if (rec === null) {
      return;
    }
    const nextTime = clampTimelineTime(time, rec.durationSeconds, true);

    // Reset scene if sending first message
    if (playbackCursorIndex === 0 || nextTime < lastAppliedTime) {
      resetScene();
      playbackCursorIndex = 0;
    }

    // Push all messages up to current time
    for (
      ;
      playbackCursorIndex < rec.messages.length &&
      rec.messages[playbackCursorIndex][0] <= nextTime;
      playbackCursorIndex++
    ) {
      const message = rec.messages[playbackCursorIndex][1];
      transport.messageQueue.push(message);
    }
    lastAppliedTime = nextTime;
  }

  /**
   * Jump to specific time (manual seeking).
   */
  function updateCurrentTime(value: number, restartClock = true) {
    const rec = recording();
    const nextValue = rec === null
      ? Math.max(0, value)
      : clampTimelineTime(value, rec.durationSeconds, true);
    setCurrentTime(nextValue);
    if (restartClock) {
      setPlaybackClockVersion((version) => version + 1);
    }
  }

  const timelineController: TimelineController = {
    duration: () => recording()?.durationSeconds ?? 0.0,
    fps: () => playbackFps(),
    loop: () => true,
    speed: () => playbackSpeed(),
    visible: () => recording() !== null && recording()!.durationSeconds > 0.0,
    time: () => currentTime(),
    playing: () => !paused(),
    extrapolateTime: () => false,
    markers: () =>
      collectTimelineMarkers(
        viewer.animationStore.state.documentsBySceneId[
          viewer.sceneManager.activeSceneId()
        ],
      ),
    jumpToPreviousMarker: () => {
      const marker = findPreviousTimelineMarker(
        collectTimelineMarkers(
          viewer.animationStore.state.documentsBySceneId[
            viewer.sceneManager.activeSceneId()
          ],
        ),
        currentTime(),
      );
      if (marker !== null) {
        updateCurrentTime(marker);
      }
    },
    jumpToNextMarker: () => {
      const marker = findNextTimelineMarker(
        collectTimelineMarkers(
          viewer.animationStore.state.documentsBySceneId[
            viewer.sceneManager.activeSceneId()
          ],
        ),
        currentTime(),
      );
      if (marker !== null) {
        updateCurrentTime(marker);
      }
    },
    play: () => setPaused(false),
    pause: () => setPaused(true),
    seek: (time) => updateCurrentTime(time),
    stepForward: () =>
      updateCurrentTime(
        currentTime() + 1.0 / Math.max(playbackFps(), 1),
      ),
    stepBackward: () =>
      updateCurrentTime(
        currentTime() - 1.0 / Math.max(playbackFps(), 1),
      ),
    setFps: (fps) => setPlaybackFps(Math.max(fps, 0.001)),
    setSpeed: (speed) => setPlaybackSpeed(speed),
  };
  const fileTimelineController = () =>
    recording() !== null && recording()!.durationSeconds > 0.0
      ? timelineController
      : null;

  viewer.setTimelineOverlayControllerSource(fileTimelineController);
  onCleanup(() => viewer.setTimelineOverlayControllerSource(null));

  // Load file on mount
  createEffect(() => {
    const abortController = new AbortController();
    playbackCursorIndex = 0;
    lastAppliedTime = 0.0;
    setCurrentTime(0.0);
    setPaused(false);
    setRecording(null);
    setStatus({ downloaded: 0.0, total: 0.0 });
    setPlaybackClockVersion(0);

    const recordingPromise = props.embeddedData
      ? deserializeEmbeddedGzippedMsgpackData<SerializedMessages>(
        props.embeddedData,
        setStatus,
        abortController.signal,
      )
      : deserializeGzippedMsgpackFile<SerializedMessages>(
        props.fileUrl!,
        setStatus,
        abortController.signal,
      );

    recordingPromise.then((data) => {
      console.log(
        "[FilePlayback] File loaded! Saved with Viser version:",
        data.viserVersion,
      );
      setRecording(data);
    }).catch((error) => {
      if (!isAbortError(error)) {
        console.error("[FilePlayback] Failed to load playback file:", error);
      }
    });

    onCleanup(() => abortController.abort());
  });

  createEffect(() => {
    const rec = recording();
    if (rec === null) {
      return;
    }

    playbackCursorIndex = 0;
    lastAppliedTime = 0.0;
    updateCurrentTime(rec.messages[0]?.[0] ?? 0.0);
  });

  createEffect(() => {
    const rec = recording();
    const nextTime = currentTime();
    if (rec === null) {
      return;
    }
    applyPlaybackAtTime(nextTime);
  });

  createEffect(() => {
    const rec = recording();
    if (rec === null) {
      return;
    }
    const clockVersion = playbackClockVersion();
    void clockVersion;

    const stopClock = startTimelineClockLoop({
      time: untrack(() => currentTime()),
      playing: !paused(),
      speed: playbackSpeed(),
      duration: rec.durationSeconds,
      loop: true,
      onTick: (time) => setCurrentTime(time),
    });

    onCleanup(stopClock);
  });

  return (
    <Show when={recording() === null}>
      <div
        style={{
          position: "fixed",
          "z-index": "1",
          top: "0",
          bottom: "0",
          left: "0",
          right: "0",
          "background-color": darkMode() ? COLORS.dark6 : COLORS.white,
        }}
      >
        {/* Progress bar */}
        <div
          style={{
            height: "4px",
            "background-color": COLORS.primary,
            width: `${
              status().total > 0
                ? (status().downloaded / status().total) * 100
                : 0
            }%`,
            transition: "width 0.1s",
          }}
        />
      </div>
    </Show>
  );
};
