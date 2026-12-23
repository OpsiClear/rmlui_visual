// Installed on this tab by Runtime.addBinding in checkWorkbenchUi.ts.
declare function workbenchDriver(payload: string): void;
let sequence = 0;

function request<T = void>(
  method: string,
  params: Record<string, unknown> = {},
): Promise<T> {
  const id = ++sequence;
  const { promise, resolve, reject } = Promise.withResolvers<T>();
  globalThis.addEventListener(`workbench-response-${id}`, (event) => {
    const { detail } = event as CustomEvent<{ result: T; error?: string }>;
    if (detail.error) reject(new Error(`${method}: ${detail.error}`));
    else resolve(detail.result);
  }, { once: true });
  workbenchDriver(JSON.stringify({ id, method, params }));
  return promise;
}

export function painted() {
  const { promise, resolve } = Promise.withResolvers<void>();
  requestAnimationFrame(() => requestAnimationFrame(() => resolve()));
  return promise;
}

export async function viewport(
  width: number,
  height: number,
  deviceScaleFactor = 1,
) {
  await request("Emulation.setDeviceMetricsOverride", {
    width,
    height,
    deviceScaleFactor,
    mobile: false,
  });
  await painted();
  // Unlike a real display, emulation changes the scale without an event, and the text would keep its old widths.
  dispatchEvent(new Event("resize"));
  await painted();
}

async function media(name: string, value?: string) {
  await request("Emulation.setEmulatedMedia", {
    features: value === undefined ? [] : [{ name, value }],
  });
  await painted();
}

export function reducedMotion(enabled: boolean | undefined) {
  return media(
    "prefers-reduced-motion",
    enabled === undefined ? undefined : enabled ? "reduce" : "no-preference",
  );
}

export function forcedColors(enabled: boolean | undefined) {
  return media(
    "forced-colors",
    enabled === undefined ? undefined : enabled ? "active" : "none",
  );
}

let pressed: "left" | "right" | undefined;
export function mouse(
  x: number,
  y: number,
  type: "mouseMoved" | "mousePressed" | "mouseReleased" = "mouseMoved",
  button: "left" | "right" = "left",
) {
  const move = type === "mouseMoved";
  if (!move) pressed = type === "mousePressed" ? button : undefined;
  return request("Input.dispatchMouseEvent", {
    type,
    x,
    y,
    button: move ? pressed ?? "none" : button,
    buttons: pressed === "right" ? 2 : pressed ? 1 : 0,
    clickCount: move ? 0 : 1,
  });
}

export async function click(x: number, y: number) {
  await mouse(x, y);
  await mouse(x, y, "mousePressed");
  await mouse(x, y, "mouseReleased");
}

const keyCodes: Record<string, number> = {
  Backspace: 8,
  Tab: 9,
  Enter: 13,
  Escape: 27,
  " ": 32,
  PageUp: 33,
  PageDown: 34,
  End: 35,
  Home: 36,
  ArrowLeft: 37,
  ArrowUp: 38,
  ArrowRight: 39,
  ArrowDown: 40,
  Delete: 46,
};

export async function key(
  key: string,
  { alt = false, ctrl = false, meta = false, shift = false } = {},
) {
  const code = key === " " ? "Space" : /^[a-z]$/i.test(key)
    ? `Key${key.toUpperCase()}`
    : /^\d$/.test(key)
    ? `Digit${key}`
    : key;
  const windowsVirtualKeyCode = keyCodes[key] ??
    (/^F\d+$/.test(key) ? 111 + Number(key.slice(1)) :
      key.length === 1 ? key.toUpperCase().charCodeAt(0) : undefined);
  if (!windowsVirtualKeyCode) throw new Error(`Unknown driver key: ${key}`);
  const modifiers = +alt | (+ctrl << 1) | (+meta << 2) | (+shift << 3);
  const text = alt || ctrl || meta ? undefined :
    key === "Enter" ? "\r" : key.length === 1 ? key : undefined;
  const event = { key, code, windowsVirtualKeyCode, modifiers };
  await request("Input.dispatchKeyEvent", {
    ...event,
    type: text ? "keyDown" : "rawKeyDown",
    text,
  });
  await request("Input.dispatchKeyEvent", { ...event, type: "keyUp" });
}

export interface AXNode {
  nodeId: string;
  ignored: boolean;
  backendDOMNodeId?: number;
  parentId?: string;
  childIds?: string[];
  role?: { value?: string };
  name?: { value?: string };
  description?: { value?: string };
  value?: { value?: string | number | boolean };
  properties?: {
    name: string;
    value: {
      value?: unknown;
      relatedNodes?: { backendDOMNodeId: number; idref?: string; text?: string }[];
    };
  }[];
}

export async function accessibilityNodes(): Promise<AXNode[]> {
  const { nodes } = await request<{ nodes: AXNode[] }>(
    "Accessibility.getFullAXTree",
  );
  return nodes;
}

function canvas(width: number, height: number) {
  const surface = document.createElement("canvas");
  surface.width = width;
  surface.height = height;
  return surface.getContext("2d")!;
}

async function decode(png: string) {
  const image = new Image();
  image.src = `data:image/png;base64,${png}`;
  await image.decode();
  const context = canvas(image.naturalWidth, image.naturalHeight);
  context.drawImage(image, 0, 0);
  return context.getImageData(0, 0, image.naturalWidth, image.naturalHeight);
}

export async function screenshot(
  rect?: Pick<DOMRect, "x" | "y" | "width" | "height">,
): Promise<ImageData> {
  const { data } = await request<{ data: string }>("Page.captureScreenshot", {
    format: "png",
    captureBeyondViewport: false,
    clip: rect && {
      x: rect.x,
      y: rect.y,
      width: rect.width,
      height: rect.height,
      scale: 1,
    },
  });
  return decode(data);
}

export async function visualBaseline(renderer: "web" | "native") {
  const { path, png, exportImages } = await request<{
    path: string;
    png: string | null;
    exportImages: boolean;
  }>("baseline", { renderer });
  if (png === null) return { path, exportImages, error: "missing PNG" };
  try {
    return { path, exportImages, image: await decode(png) };
  } catch (error) {
    if (!(error instanceof DOMException && error.name === "EncodingError")) {
      throw error;
    }
    return { path, exportImages, error: "invalid PNG" };
  }
}

function encode(image: ImageData) {
  const context = canvas(image.width, image.height);
  context.putImageData(image, 0, 0);
  return context.canvas.toDataURL().split(",")[1];
}

export function saveVisualDiff(
  report: string,
  actual?: ImageData,
  diff?: ImageData,
  cross?: ImageData,
) {
  return request<string>("saveDiff", {
    report,
    "web.actual": actual && encode(actual),
    "web.diff": diff && encode(diff),
    "web-vs-native.diff": cross && encode(cross),
  });
}
