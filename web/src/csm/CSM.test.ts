import {
  assert,
  assertEquals,
  assertNotEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  Object3D,
  PerspectiveCamera,
  ShaderChunk,
  Vector3,
} from "three";

import { CSM } from "./CSM.js";

// H-6 regression: CSM._injectInclude() captures the original ShaderChunk values
// so CSM.dispose() can restore them. Without the fix, CSM permanently pollutes
// two global Three.js shader chunks (lights_fragment_begin, lights_pars_begin)
// for every material created afterwards in the page.
Deno.test("CSM.dispose() restores ShaderChunk entries mutated by _injectInclude()", () => {
  const originalLightsFragmentBegin = ShaderChunk.lights_fragment_begin;
  const originalLightsParsBegin = ShaderChunk.lights_pars_begin;

  // Sanity check: the originals are non-empty so substitution is observable.
  assert(originalLightsFragmentBegin.length > 0);
  assert(originalLightsParsBegin.length > 0);

  const camera = new PerspectiveCamera(45, 1, 0.1, 100);
  const parent = new Object3D();

  const csm = new CSM({
    camera,
    parent,
    cascades: 2,
    lightDirection: new Vector3(0, -1, 0).normalize(),
  });

  // CSM constructor calls _injectInclude(); the shader chunks should now hold
  // CSM-specific GLSL, not the originals.
  assertNotEquals(
    ShaderChunk.lights_fragment_begin,
    originalLightsFragmentBegin,
    "expected _injectInclude() to overwrite lights_fragment_begin",
  );
  assertNotEquals(
    ShaderChunk.lights_pars_begin,
    originalLightsParsBegin,
    "expected _injectInclude() to overwrite lights_pars_begin",
  );

  csm.dispose();

  assertEquals(
    ShaderChunk.lights_fragment_begin,
    originalLightsFragmentBegin,
    "expected dispose() to restore lights_fragment_begin",
  );
  assertEquals(
    ShaderChunk.lights_pars_begin,
    originalLightsParsBegin,
    "expected dispose() to restore lights_pars_begin",
  );
});

// Double-call resilience: a second _injectInclude() on the same instance must
// not overwrite the originally-captured values (otherwise dispose() would
// "restore" the CSM-modified chunks back into ShaderChunk forever).
Deno.test("CSM.dispose() restores originals even after _injectInclude() runs twice", () => {
  const originalLightsFragmentBegin = ShaderChunk.lights_fragment_begin;
  const originalLightsParsBegin = ShaderChunk.lights_pars_begin;

  const camera = new PerspectiveCamera(45, 1, 0.1, 100);
  const parent = new Object3D();

  const csm = new CSM({
    camera,
    parent,
    cascades: 2,
    lightDirection: new Vector3(0, -1, 0).normalize(),
  });

  // Manually invoke _injectInclude() again. The "undefined" guard should keep
  // the originally-captured chunks intact (i.e. the second call must not
  // re-capture the CSM-overwritten values).
  (csm as unknown as { _injectInclude(): void })._injectInclude();

  csm.dispose();

  assertEquals(ShaderChunk.lights_fragment_begin, originalLightsFragmentBegin);
  assertEquals(ShaderChunk.lights_pars_begin, originalLightsParsBegin);
});

// H-7 regression: when mode === "custom" with no customSplitsCallback defined,
// _getBreaks() must log an error and break out of the switch rather than
// invoking the undefined callback (TypeError).
Deno.test("CSM with mode='custom' and no callback logs and skips, does not throw", () => {
  const originalLightsFragmentBegin = ShaderChunk.lights_fragment_begin;
  const originalLightsParsBegin = ShaderChunk.lights_pars_begin;
  const originalConsoleError = console.error;
  const errorMessages: string[] = [];
  console.error = (...args: unknown[]) => {
    errorMessages.push(args.map((a) => String(a)).join(" "));
  };

  try {
    const camera = new PerspectiveCamera(45, 1, 0.1, 100);
    const parent = new Object3D();

    // The CSM constructor calls updateFrustums() → _getBreaks() which hits
    // the "custom" branch. Pre-fix this would throw TypeError; post-fix it
    // logs the error and breaks.
    const csm = new CSM({
      camera,
      parent,
      cascades: 2,
      mode: "custom",
      lightDirection: new Vector3(0, -1, 0).normalize(),
    });

    assert(
      errorMessages.some((m) =>
        m.includes("CSM: Custom split scheme callback not defined.")
      ),
      "expected console.error to be called with the missing-callback message",
    );

    csm.dispose();
  } finally {
    console.error = originalConsoleError;
    // Defensive: even if assertions failed, leave globals clean for the next test.
    ShaderChunk.lights_fragment_begin = originalLightsFragmentBegin;
    ShaderChunk.lights_pars_begin = originalLightsParsBegin;
  }
});
