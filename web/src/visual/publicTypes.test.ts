function assertEqual(actual: unknown, expected: unknown, label: string) {
  const a = JSON.stringify(actual);
  const b = JSON.stringify(expected);
  if (a !== b) throw new Error(`${label}: expected ${b}, got ${a}`);
}

Deno.test("web/sdk exports match feature_ownership.json publicWeb", async () => {
  const ownershipUrl = new URL("../../../specs/feature_ownership.json", import.meta.url);
  const ownership = JSON.parse(await Deno.readTextFile(ownershipUrl)) as {
    features: Record<string, { publicWeb?: string[] }>;
  };
  const expected = Object.values(ownership.features)
    .flatMap((feature) => feature.publicWeb ?? [])
    .sort();
  const source = await Deno.readTextFile(new URL("./visual.ts", import.meta.url));
  const actual: string[] = [];
  for (const match of source.matchAll(/export\s+\{([^}]*)\}\s+from\s+"[^"]+";/g)) {
    for (const part of match[1].split(",")) {
      const cleaned = part.trim();
      if (!cleaned || cleaned.startsWith("type ")) continue;
      actual.push(cleaned.split(/\s+as\s+/).pop()!.trim());
    }
  }
  assertEqual(actual.sort(), expected, "publicWeb exports");
});

Deno.test("web/sdk/package.json version matches web/package.json", async () => {
  const webPkg = JSON.parse(
    await Deno.readTextFile(new URL("../../package.json", import.meta.url)),
  ) as { version: string };
  const sdkPkg = JSON.parse(
    await Deno.readTextFile(new URL("../../sdk/package.json", import.meta.url)),
  ) as { name: string; version: string };
  assertEqual(sdkPkg.name, "@rmlui/visual", "sdk package name");
  assertEqual(sdkPkg.version, webPkg.version, "sdk package version");
});
