/**
 * WebGLStats - Performance statistics overlay for Three.js rendering.
 *
 * Shows FPS, memory usage, and draw calls when enabled via Dev Settings.
 */
import { type Component, createSignal, Show } from "solid-js";
import { useFrame } from "./three/useFrame.ts";
import { t } from "../../workbench/locale.ts";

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
    <section class="rvis-viewport3d-stats" aria-label={t("Rendering statistics")}>
      <Show when={stats()} fallback={t("Sampling frames…")}>
        {(sample) => (
          <>
            <header>
              <strong>{t("{count} FPS", { count: sample().fps })}</strong>
              <span>{t("{value} ms", { value: sample().ms.toFixed(2) })}</span>
            </header>
            <dl>
              <div><dt>{t("Draw calls")}</dt><dd>{sample().calls.toLocaleString()}</dd></div>
              <div><dt>{t("Triangles")}</dt><dd>{sample().triangles.toLocaleString()}</dd></div>
              <div><dt>{t("Points")}</dt><dd>{sample().points.toLocaleString()}</dd></div>
              <div><dt>{t("Lines")}</dt><dd>{sample().lines.toLocaleString()}</dd></div>
            </dl>
            <dl>
              <div><dt>{t("Geometries")}</dt><dd>{sample().geometries.toLocaleString()}</dd></div>
              <div><dt>{t("Textures")}</dt><dd>{sample().textures.toLocaleString()}</dd></div>
            </dl>
          </>
        )}
      </Show>
    </section>
  );
};

export default WebGLStats;
