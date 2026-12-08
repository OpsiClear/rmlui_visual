/**
 * WebGLStats - Performance statistics overlay for Three.js rendering.
 *
 * Shows FPS, memory usage, and draw calls when enabled via Dev Settings.
 */
import {
  Component,
  createEffect,
  createSignal,
  onCleanup,
  Show,
} from "solid-js";
import {
  useViewer,
  useViewerViewportMutable,
} from "../../session/ViewerContext.tsx";

interface StatsData {
  fps: number;
  ms: number;
  memory: {
    geometries: number;
    textures: number;
  };
  render: {
    calls: number;
    triangles: number;
    points: number;
    lines: number;
  };
}

export const WebGLStats: Component = () => {
  const viewer = useViewer();
  const viewport = useViewerViewportMutable();

  const showStats = () => viewer.devSettingsStore.state.showStats;

  const [stats, setStats] = createSignal<StatsData>({
    fps: 0,
    ms: 0,
    memory: { geometries: 0, textures: 0 },
    render: { calls: 0, triangles: 0, points: 0, lines: 0 },
  });

  // FPS calculation
  let frameCount = 0;
  let lastTime = performance.now();
  let lastFrameTime = performance.now();
  let animationFrameId: number | undefined;

  const stopLoop = () => {
    if (animationFrameId !== undefined) {
      cancelAnimationFrame(animationFrameId);
      animationFrameId = undefined;
    }
  };

  const updateStats = () => {
    if (!showStats()) {
      return;
    }

    const gl = viewport.gl;
    if (!gl) {
      animationFrameId = requestAnimationFrame(updateStats);
      return;
    }

    const now = performance.now();
    frameCount++;

    // Update stats every second
    if (now - lastTime >= 1000) {
      const fps = Math.round(frameCount * 1000 / (now - lastTime));
      const ms = Math.round((now - lastFrameTime) * 100) / 100;

      const info = gl.info;

      setStats({
        fps,
        ms,
        memory: {
          geometries: info.memory.geometries,
          textures: info.memory.textures,
        },
        render: {
          calls: info.render.calls,
          triangles: info.render.triangles,
          points: info.render.points,
          lines: info.render.lines,
        },
      });

      frameCount = 0;
      lastTime = now;
    }

    lastFrameTime = now;
    animationFrameId = requestAnimationFrame(updateStats);
  };

  createEffect(() => {
    if (!showStats()) {
      stopLoop();
      return;
    }

    if (animationFrameId === undefined) {
      animationFrameId = requestAnimationFrame(updateStats);
    }

    onCleanup(stopLoop);
  });

  return (
    <Show when={showStats()}>
      <div
        style={{
          position: "absolute",
          top: "8px",
          left: "8px",
          "z-index": "100",
          "font-family": "monospace",
          "font-size": "11px",
          "line-height": "1.4",
          "background-color": "rgba(0, 0, 0, 0.7)",
          color: "#fff",
          padding: "8px 12px",
          "border-radius": "4px",
          "pointer-events": "none",
          "user-select": "none",
        }}
      >
        <div
          style={{
            "margin-bottom": "4px",
            "font-weight": "bold",
            color: "#7cb342",
          }}
        >
          {stats().fps} FPS
        </div>
        <div style={{ color: "#aaa" }}>
          <div>Frame: {stats().ms.toFixed(2)} ms</div>
          <div
            style={{
              "margin-top": "4px",
              "border-top": "1px solid #444",
              "padding-top": "4px",
            }}
          >
            <div>Geometries: {stats().memory.geometries}</div>
            <div>Textures: {stats().memory.textures}</div>
          </div>
          <div
            style={{
              "margin-top": "4px",
              "border-top": "1px solid #444",
              "padding-top": "4px",
            }}
          >
            <div>Draw Calls: {stats().render.calls}</div>
            <div>Triangles: {stats().render.triangles.toLocaleString()}</div>
            <div>Points: {stats().render.points.toLocaleString()}</div>
          </div>
        </div>
      </div>
    </Show>
  );
};

export default WebGLStats;
