import { assertAlmostEquals, assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { Window as BrowserWindow } from "npm:happy-dom@20.8.9";
import * as THREE from "three";

import { createDocumentStore } from "../../protocol/documentStore.ts";
import {
  createLayer1BridgeState,
  createLayer1Sender,
} from "../../protocol/layer1Handler.ts";
import { bindLayer1Shortcuts } from "../../protocol/layer1Shortcuts.ts";
import { createWorkbenchStore } from "../../workbench/workbenchStore.ts";
import { moveEditorRoot } from "../../workbench/editorDocuments.ts";
import { bindTimelineKeyboard } from "../timeline/TimelineKeyboard.ts";
import { createViewportCamera } from "./viewportCamera.ts";

import {
  applyPressedCameraKeys,
  bindCameraKeyboard,
  type CameraKeyboardCode,
  clearPressedCameraKeys,
  releasePressedCameraKey,
  trackPressedCameraKey,
} from "./keyboardControlUtils.ts";

Deno.test("focused camera yields to a later-mounted live gizmo and timeline", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const doc = win.document;
  const surface = doc.createElement("div");
  surface.className = "rvis-viewport3d";
  surface.tabIndex = 0;
  doc.body.append(surface);
  surface.focus();
  const press = (key: string, code: string, options?: KeyboardEventInit) => {
    const event = new win.KeyboardEvent("keydown", {
      key,
      code,
      bubbles: true,
      cancelable: true,
      ...options,
    });
    surface.dispatchEvent(event);
    return event.defaultPrevented;
  };
  const pressed = new Set<CameraKeyboardCode>();
  const counts: number[] = [];
  const unbindCamera = bindCameraKeyboard(surface, pressed, (count) =>
    counts.push(count)
  );
  const layer1State = createLayer1BridgeState();
  const modes: string[] = [];
  const commands: unknown[] = [];
  const unbindScene = bindLayer1Shortcuts({
    layer1State,
    workbenchStore: createWorkbenchStore(),
    documentStore: createDocumentStore(),
    layer1Sender: createLayer1Sender((message) => commands.push(message)),
    connected: () => true,
    setGizmoMode: (mode) => modes.push(mode),
  }, doc);

  try {
    assertEquals(press("w", "KeyW"), true);
    assertEquals([...pressed], ["KeyW"]);
    surface.dispatchEvent(
      new win.KeyboardEvent("keyup", { code: "KeyW", bubbles: true }),
    );
    layer1State.setLayer1Active(true);
    assertEquals(press("w", "KeyW"), true);
    assertEquals(press("e", "KeyE"), true);
    assertEquals(modes, ["translate", "rotate"]);
    assertEquals([...pressed], []);

    const steps: number[] = [];
    const playback: boolean[] = [];
    const editor = doc.createElement("div");
    const timeline = doc.createElement("div");
    editor.append(timeline);
    doc.body.append(editor);
    const unbindTimeline = bindTimelineKeyboard({
      props: { visible: () => true, duration: () => 1 },
      timelineRootElement: () => timeline,
      selectedLaneSegment: () => null,
      displayPlaying: () => false,
      requestPlayback: (playing) => playback.push(playing),
      stepByFrames: (direction, count) => steps.push(direction * count),
    }, doc)!;

    press("ArrowLeft", "ArrowLeft");
    press("ArrowRight", "ArrowRight", { shiftKey: true });
    press(" ", "Space");
    press(" ", "Space", { repeat: true });
    assertEquals(press("ArrowRight", "ArrowRight", { ctrlKey: true }), false);
    assertEquals(press("a", "KeyA", { altKey: true }), false);
    assertEquals(press("s", "KeyS", { metaKey: true }), false);
    assertEquals(press("D", "KeyD", { shiftKey: true }), false);
    const consume = (event: KeyboardEvent) => event.preventDefault();
    surface.addEventListener("keydown", consume);
    press("q", "KeyQ");
    press("e", "KeyE");
    press("ArrowLeft", "ArrowLeft");
    surface.removeEventListener("keydown", consume);

    // Opening a portal can leave focus on the viewport until the next tick.
    const modal = doc.createElement("div");
    modal.className = "rvis-dialog-overlay";
    doc.body.append(modal);
    press("e", "KeyE");
    press("a", "KeyA");
    press("ArrowLeft", "ArrowLeft");
    press("z", "KeyZ", { ctrlKey: true });
    modal.remove();

    assertEquals(steps, [-1, 10]);
    assertEquals(playback, [true]);
    assertEquals(modes, ["translate", "rotate"]);
    assertEquals(commands, []);
    assertEquals(counts, [1, 0]);
    assertEquals([...pressed], []);

    for (const attribute of ["hidden", "inert"]) {
      editor.setAttribute(attribute, "");
      press("ArrowLeft", "ArrowLeft");
      assertEquals([...pressed], ["ArrowLeft"]);
      assertEquals(press(" ", "Space"), false);
      assertEquals(steps, [-1, 10]);
      assertEquals(playback, [true]);
      surface.dispatchEvent(
        new win.KeyboardEvent("keyup", { code: "ArrowLeft", bubbles: true }),
      );
      editor.removeAttribute(attribute);
    }
    press("ArrowRight", "ArrowRight");
    assertEquals(steps, [-1, 10, 1]);
    press("ArrowUp", "ArrowUp");
    assertEquals([...pressed], ["ArrowUp"]);
    unbindTimeline();
    press("ArrowRight", "ArrowRight");
    assertEquals([...pressed], ["ArrowUp", "ArrowRight"]);
    surface.blur();
    assertEquals([...pressed], []);
  } finally {
    unbindScene();
    unbindCamera();
    await browser.happyDOM.close();
  }
});

Deno.test("camera keyboard focus and held keys transfer between editor windows", async () => {
  const opener = new BrowserWindow();
  const popup = new BrowserWindow();
  const main = opener as unknown as Window & typeof globalThis;
  const other = popup as unknown as Window & typeof globalThis;
  const root = main.document.createElement("div");
  const surface = main.document.createElement("div");
  surface.tabIndex = 0;
  root.append(surface);
  main.document.body.append(root);
  const pressed = new Set<CameraKeyboardCode>();
  const counts: number[] = [];
  const detach = bindCameraKeyboard(surface, pressed, (n) => counts.push(n));
  const press = (code: string) => {
    const win = surface.ownerDocument.defaultView!;
    const event = new win.KeyboardEvent("keydown", { code, bubbles: true, cancelable: true });
    surface.dispatchEvent(event);
    assertEquals(event.defaultPrevented, true);
  };
  try {
    surface.focus();
    press("KeyA");
    moveEditorRoot(root, other.document.body);
    assertEquals([...pressed], []);
    surface.focus();
    press("ArrowLeft");
    main.dispatchEvent(new main.Event("blur"));
    assertEquals([...pressed], ["ArrowLeft"]);
    surface.dispatchEvent(new other.KeyboardEvent("keyup", { code: "ArrowLeft", bubbles: true }));
    assertEquals([...pressed], []);
    moveEditorRoot(root, main.document.body);
    surface.focus();
    press("KeyD");
    other.dispatchEvent(new other.Event("blur"));
    assertEquals([...pressed], ["KeyD"]);
    assertEquals(counts, [1, 0, 1, 0, 1]);
  } finally {
    detach();
    await Promise.all([opener.happyDOM.close(), popup.happyDOM.close()]);
  }
});

Deno.test("trackPressedCameraKey only tracks recognized non-editable keys once", () => {
  const pressedKeys = new Set<CameraKeyboardCode>();

  assertEquals(
    trackPressedCameraKey({
      code: "KeyW",
      pressedKeys,
      target: { tagName: "div" },
    }),
    true,
  );
  assertEquals(
    trackPressedCameraKey({
      code: "KeyW",
      pressedKeys,
      repeat: true,
      target: { tagName: "div" },
    }),
    false,
  );
  assertEquals(
    trackPressedCameraKey({
      code: "KeyA",
      pressedKeys,
      target: { tagName: "input" },
    }),
    false,
  );
  assertEquals(Array.from(pressedKeys), ["KeyW"]);
});

Deno.test("trackPressedCameraKey ignores shortcuts when the active element is editable", () => {
  const pressedKeys = new Set<CameraKeyboardCode>();

  assertEquals(
    trackPressedCameraKey({
      activeElement: { tagName: "textarea" },
      code: "KeyS",
      pressedKeys,
      target: { tagName: "div" },
    }),
    false,
  );
  assertEquals(Array.from(pressedKeys), []);
});

Deno.test("releasePressedCameraKey and clearPressedCameraKeys update tracked keys", () => {
  const pressedKeys = new Set<CameraKeyboardCode>(["KeyW", "ArrowLeft"]);

  assertEquals(
    releasePressedCameraKey({
      code: "KeyW",
      pressedKeys,
    }),
    true,
  );
  assertEquals(Array.from(pressedKeys), ["ArrowLeft"]);
  assertEquals(clearPressedCameraKeys(pressedKeys), true);
  assertEquals(Array.from(pressedKeys), []);
});

Deno.test("camera steps orbit and zoom on keydown while held movement stays frame based", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const surface = win.document.createElement("div");
  surface.tabIndex = 0;
  win.document.body.append(surface);
  surface.focus();
  const camera = new THREE.PerspectiveCamera();
  camera.position.set(0, 0, 8);
  const needsRect = typeof DOMRect === "undefined";
  if (needsRect) Reflect.set(globalThis, "DOMRect", win.DOMRect);
  const { controls } = createViewportCamera(camera);
  const pressedKeys = new Set<CameraKeyboardCode>();
  const counts: number[] = [];
  const unbind = bindCameraKeyboard(surface, pressedKeys, (n) => counts.push(n), () => controls);
  const key = (code: string, options?: KeyboardEventInit) => {
    const event = new win.KeyboardEvent("keydown", {
      key: code, code, bubbles: true, cancelable: true, ...options,
    });
    surface.dispatchEvent(event);
    return event.defaultPrevented;
  };
  try {
    key("KeyW");
    key("KeyD");
    assertEquals(key("ArrowLeft"), true);
    assertEquals(key("ArrowUp"), true);
    applyPressedCameraKeys({ control: controls, deltaSeconds: 0.5, pressedKeys });
    const target = controls.getTarget(new THREE.Vector3());
    assertAlmostEquals(target.x, 1);
    assertAlmostEquals(target.z, -1);
    assertAlmostEquals(THREE.MathUtils.radToDeg(controls.azimuthAngle), -15);
    assertAlmostEquals(THREE.MathUtils.radToDeg(controls.polarAngle), 75);
    key("ArrowUp", { repeat: true });
    assertAlmostEquals(THREE.MathUtils.radToDeg(controls.polarAngle), 60);
    assertEquals(counts, [1, 2, 3, 4]);
    assertEquals(key("Equal", { key: "+", shiftKey: true }), true);
    assertAlmostEquals(controls.distance, 7.2);
    assertEquals(key("NumpadSubtract", { key: "-" }), true);
    assertAlmostEquals(controls.distance, 8);
    assertEquals(key("Minus", { key: "-", ctrlKey: true }), false);
    assertAlmostEquals(controls.distance, 8);
    assertEquals(key("ArrowDown", { shiftKey: true }), false);
    assertAlmostEquals(THREE.MathUtils.radToDeg(controls.polarAngle), 60);
  } finally {
    unbind();
    controls.dispose();
    if (needsRect) Reflect.deleteProperty(globalThis, "DOMRect");
    await browser.happyDOM.close();
  }
});
