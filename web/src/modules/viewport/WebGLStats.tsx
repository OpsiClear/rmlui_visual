/**
 * WebGLStats - Performance statistics overlay for Three.js rendering.
 *
 * Shows FPS, memory usage, and draw calls when enabled via Dev Settings.
 */
import { type Component, createSignal, Show } from "solid-js";
import { useFrame } from "./three/useFrame.ts";

interface StatsData {
  fps: number;
  ms: number;
  geometries: number;
  textures: number;
  calls: number;
  triangles: number;
  points: number;
  lines: number;
}

export const WebGLStats: Component = () => {
  const [stats, setStats] = createSignal<StatsData>();
  let frames = 0;
  let elapsed = 0;
  useFrame(({ gl }, delta) => {
    elapsed += delta;
    frames++;
    if (elapsed < 1) return;

    const { memory, render } = gl.info;
    setStats({
      fps: Math.round(frames / elapsed),
      ms: elapsed * 1000 / frames,
      geometries: memory.geometries,
      textures: memory.textures,
      calls: render.calls,
      triangles: render.triangles,
      points: render.points,
      lines: render.lines,
    });
    frames = 0;
    elapsed = 0;
  });

  return (
    <section class="rvis-viewport3d-stats" aria-label="Rendering statistics">
      <Show when={stats()} fallback="Sampling frames…">
        {(sample) => (
          <>
            <header>
              <strong>{sample().fps} FPS</strong>
              <span>{sample().ms.toFixed(2)} ms</span>
            </header>
            <dl>
              <div><dt>Draw calls</dt><dd>{sample().calls.toLocaleString()}</dd></div>
              <div><dt>Triangles</dt><dd>{sample().triangles.toLocaleString()}</dd></div>
              <div><dt>Points</dt><dd>{sample().points.toLocaleString()}</dd></div>
              <div><dt>Lines</dt><dd>{sample().lines.toLocaleString()}</dd></div>
            </dl>
            <dl>
              <div><dt>Geometries</dt><dd>{sample().geometries.toLocaleString()}</dd></div>
              <div><dt>Textures</dt><dd>{sample().textures.toLocaleString()}</dd></div>
            </dl>
          </>
        )}
      </Show>
    </section>
  );
};

export default WebGLStats;
