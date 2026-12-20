import type { CdpClient } from "./chromium.ts";

export interface Screenshot {
  format: "bmp" | "png";
  data: string; // base64
}

export interface PixelRect {
  x: number;
  y: number;
  width: number;
  height: number;
}

export interface RegionMetrics {
  pixels: number;
  different: number;
  strong: number;
  mae: number;
  blockMae: number;
  referenceDetail: number;
  actualDetail: number;
}

export interface ScreenshotComparison {
  metrics: Record<string, RegionMetrics>;
  diff: string | null;
}

// Executed by Chromium for its codecs. Compare opaque, composited captures on
// detached surfaces, never changing the page or resampling either renderer.
async function measure(
  reference: Screenshot,
  actual: Screenshot,
  width: number,
  height: number,
  regions: Record<string, PixelRect>,
  heatmap: boolean,
): Promise<ScreenshotComparison> {
  const canvas = document.createElement("canvas");
  canvas.width = width;
  canvas.height = height;
  const context = canvas.getContext("2d", { willReadFrequently: true })!;
  context.globalCompositeOperation = "copy";
  async function decode(name: string, frame: Screenshot) {
    const image = new Image();
    image.src = `data:image/${frame.format};base64,${frame.data}`;
    await image.decode();
    if (image.naturalWidth !== width || image.naturalHeight !== height) {
      throw new Error(
        `${name}: expected ${width}x${height}, got ${image.naturalWidth}x${image.naturalHeight}`,
      );
    }
    context.drawImage(image, 0, 0);
    return context.getImageData(0, 0, width, height);
  }
  const a = (await decode("reference", reference)).data;
  const image = await decode("actual", actual);
  const b = image.data;
  function contrast(p: Uint8ClampedArray, i: number, j: number) {
    return Math.abs(p[i] - p[j]) > 32 ||
      Math.abs(p[i + 1] - p[j + 1]) > 32 ||
      Math.abs(p[i + 2] - p[j + 2]) > 32;
  }

  function region(name: string, rect: PixelRect) {
    const left = rect.x, top = rect.y;
    const right = left + rect.width, bottom = top + rect.height;
    if (
      ![left, top, right, bottom].every(Number.isInteger) ||
      left < 0 || top < 0 || right > width || bottom > height ||
      left >= right || top >= bottom
    ) throw new Error(`${name}: invalid region ${JSON.stringify(rect)}`);

    let error = 0, blockError = 0, different = 0, strong = 0;
    let referenceDetail = 0, actualDetail = 0;
    // Signed error within each 8px square cancels small differences in glyph
    // coverage. Also retain raw error and count high-contrast detail in each
    // renderer: a blank view must not pass just because its background matches.
    for (let oy = top; oy < bottom; oy += 8) {
      const endY = Math.min(oy + 8, bottom);
      for (let ox = left; ox < right; ox += 8) {
        const endX = Math.min(ox + 8, right);
        let r = 0, g = 0, blue = 0;
        for (let y = oy; y < endY; ++y) {
          let i = (y * width + ox) * 4;
          for (let x = ox; x < endX; ++x, i += 4) {
            const dr = a[i] - b[i];
            const dg = a[i + 1] - b[i + 1];
            const db = a[i + 2] - b[i + 2];
            r += dr;
            g += dg;
            blue += db;
            const delta = Math.abs(dr) + Math.abs(dg) + Math.abs(db);
            error += delta;
            if (delta) different++;
            if (Math.max(Math.abs(dr), Math.abs(dg), Math.abs(db)) > 32) {
              strong++;
            }
            if (
              (x > left && contrast(a, i, i - 4)) ||
              (y > top && contrast(a, i, i - 4 * width))
            ) referenceDetail++;
            if (
              (x > left && contrast(b, i, i - 4)) ||
              (y > top && contrast(b, i, i - 4 * width))
            ) actualDetail++;
          }
        }
        blockError += Math.abs(r) + Math.abs(g) + Math.abs(blue);
      }
    }
    const pixels = rect.width * rect.height;
    return {
      pixels,
      different,
      strong,
      mae: error / (3 * pixels),
      blockMae: blockError / (3 * pixels),
      referenceDetail,
      actualDetail,
    };
  }

  const metrics = Object.fromEntries(
    Object.entries(regions).map(([name, rect]) => [name, region(name, rect)]),
  );
  for (let i = 0; i < a.length; i += 4) {
    if (a[i + 3] !== 255 || b[i + 3] !== 255) {
      throw new Error(`Non-opaque capture at pixel ${i / 4}`);
    }
    if (!heatmap) continue;
    const error = Math.abs(a[i] - b[i]) + Math.abs(a[i + 1] - b[i + 1]) +
      Math.abs(a[i + 2] - b[i + 2]);
    if (error) {
      b[i] = error + 48;
      b[i + 1] = error - 207;
      b[i + 2] = 0;
    } else {
      b[i] /= 3;
      b[i + 1] /= 3;
      b[i + 2] /= 3;
    }
  }
  if (heatmap) context.putImageData(image, 0, 0);
  return {
    metrics,
    diff: heatmap ? canvas.toDataURL().split(",")[1] : null,
  };
}

export function compareScreenshots(
  cdp: CdpClient,
  reference: Screenshot,
  actual: Screenshot,
  size: { width: number; height: number },
  regions: Record<string, PixelRect>,
  heatmap = true,
) {
  return cdp.evalValue<ScreenshotComparison>(
    `(${measure})(${JSON.stringify(reference)}, ${JSON.stringify(actual)},
      ${size.width}, ${size.height}, ${JSON.stringify(regions)}, ${heatmap})`,
  );
}
