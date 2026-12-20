import paths from "../src/icons/symbolPaths.generated.json" with { type: "json" };
import { rasterizeSymbol } from "../src/icons/symbolPaths.ts";

if (Deno.args.length !== 1) {
  throw new Error(
    "Usage: deno run --allow-run scripts/checkSymbolParity.ts <icons_test>",
  );
}

const names = Object.keys(paths) as (keyof typeof paths)[];
if (!names.length) throw new Error("No symbol paths to compare");

// Compare each physical mask once, including rounded fractional zoom sizes.
const sizes = new Set<number>();
for (const logical of [12, 14, 16, 18, 20, 24, 32, 48]) {
  for (const zoom of [1, 1.25, 1.5, 2]) sizes.add(Math.round(logical * zoom));
}

const { success, code, stdout } = await new Deno.Command(Deno.args[0], {
  args: ["--alpha", ...Array.from(sizes, String), "--", ...names],
  stderr: "inherit",
}).output();
if (!success) throw new Error(`icons_test exited with code ${code}`);

let offset = 0;
for (const size of sizes) {
  const pixels = new Uint8ClampedArray(size * size * 4);
  for (const name of names) {
    pixels.fill(0);
    rasterizeSymbol(name, size, pixels);
    for (let i = 0; i < size * size; ++i) {
      const native = stdout[offset++];
      const web = pixels[i * 4 + 3];
      if (native !== web) {
        throw new Error(
          `${name} at ${size}px (${i % size}, ${Math.floor(i / size)}): ` +
            `native alpha ${native}, web alpha ${web}`,
        );
      }
    }
  }
}
if (offset !== stdout.length) {
  throw new Error(`Expected ${offset} native alpha bytes, got ${stdout.length}`);
}
console.log(
  `Exact alpha match: ${names.length} symbols, ${sizes.size} sizes, ${offset} pixels`,
);
