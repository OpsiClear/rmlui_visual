import { parse } from "@babel/parser";
import type { CallExpression, Expression, Node, Statement } from "@babel/types";
import {
  discoverStrictSheets,
  GENERATED_DESIGN_TOKEN_SHEET,
  STRICT_WORKBENCH_SHEETS,
} from "./checkDesignTokens.ts";
type StringMap = Readonly<Record<string, string>>;

export function checkManifestParity(
  imports: StringMap,
  dependencies: StringMap,
): string[] {
  const errors: string[] = [];
  for (const [alias, specifier] of Object.entries(imports)) {
    if (!specifier.startsWith("npm:")) continue;
    const match = /^npm:((?:@[^/@]+\/)?[^/@]+)@([^/]+)(?:\/.*)?$/.exec(
      specifier,
    );
    if (!match) {
      errors.push(`deno.json: ${alias} needs a versioned npm specifier`);
      continue;
    }
    const [, name, version] = match;
    if (!Object.hasOwn(dependencies, name)) {
      errors.push(`package.json: dependencies is missing ${name}`);
    } else if (dependencies[name] !== version) {
      errors.push(
        `package.json: ${name} is ${
          dependencies[name]
        }, expected ${version} from deno.json`,
      );
    }
  }
  return errors;
}

function parseSource(filename: string, source: string) {
  return parse(source, {
    plugins: /\.[cm]?[jt]sx$/i.test(filename) ? ["typescript", "jsx"] : ["typescript"],
    sourceType: "unambiguous",
  }).program;
}

function isNode(value: unknown): value is Node {
  return value !== null && typeof value === "object" &&
    "type" in value && typeof value.type === "string";
}

function* nodes(node: Node): Generator<Node> {
  yield node;
  for (const value of Object.values(node)) {
    if (isNode(value)) yield* nodes(value);
    if (Array.isArray(value)) {
      for (const child of value) {
        if (isNode(child)) yield* nodes(child);
      }
    }
  }
}
const bannedPackages = new Set([
  "react",
  "react-dom",
  "@react-three/fiber",
  "@react-three/drei",
  "zustand",
  "immer",
  "uuid",
]);

function isImportMetaUrl(node: Node | null | undefined): boolean {
  return node?.type === "MemberExpression" &&
    node.object.type === "MetaProperty" &&
    named(node.object.meta, "import") &&
    named(node.object.property, "meta") &&
    named(node.property, "url");
}

interface ModuleSpecifier {
  text: string;
  line: number | undefined;
  typeOnly: boolean;
}

type ModuleSource = string | readonly ModuleSpecifier[];
type ReadModule = (path: string) => ModuleSource | undefined;

function extractModuleSpecifiers(
  filename: string,
  source: ModuleSource,
): readonly ModuleSpecifier[] {
  if (typeof source !== "string") return source;
  const result: ModuleSpecifier[] = [];
  for (const node of nodes(parseSource(filename, source))) {
    let specifier: Node | null | undefined;
    let typeOnly = false;
    switch (node.type) {
      case "ImportDeclaration":
        specifier = node.source;
        typeOnly = node.importKind === "type" ||
          (node.specifiers.length > 0 && node.specifiers.every((s) =>
            s.type === "ImportSpecifier" && s.importKind === "type"
          ));
        break;
      case "ExportAllDeclaration":
        specifier = node.source;
        typeOnly = node.exportKind === "type";
        break;
      case "ExportNamedDeclaration":
        specifier = node.source;
        typeOnly = node.exportKind === "type" ||
          (node.specifiers.length > 0 && node.specifiers.every((s) =>
            s.type === "ExportSpecifier" && s.exportKind === "type"
          ));
        break;
      case "TSImportEqualsDeclaration":
        if (node.moduleReference.type === "TSExternalModuleReference") {
          specifier = node.moduleReference.expression;
          typeOnly = node.importKind === "type";
        }
        break;
      case "TSImportType":
        specifier = node.argument;
        typeOnly = true;
        break;
      case "ImportExpression":
        specifier = node.source;
        break;
      case "CallExpression":
        if (node.callee.type === "Import") specifier = node.arguments[0];
        break;
      case "NewExpression":
        if (named(node.callee, "URL") && isImportMetaUrl(node.arguments[1])) {
          specifier = node.arguments[0];
        }
        break;
    }
    const text = specifier?.type === "StringLiteral"
      ? specifier.value
      : specifier?.type === "TemplateLiteral" &&
          specifier.expressions.length === 0
      ? specifier.quasis[0].value.cooked
      : undefined;
    if (text) {
      result.push({ text, line: specifier?.loc?.start.line, typeOnly });
    }
  }
  return result;
}

export function checkLegacyImports(
  filename: string,
  source: ModuleSource,
): string[] {
  const errors: string[] = [];
  for (const { text, line } of extractModuleSpecifiers(filename, source)) {
    const name = /^(?:npm:)?((?:@[^/@]+\/)?[^/@]+)/.exec(text)?.[1];
    if (name && bannedPackages.has(name)) {
      errors.push(
        `${filename}:${line}: banned import ${text}`,
      );
    }
  }
  return errors;
}

export const WEB_LAYER_ALLOWED: Readonly<Record<string, readonly string[]>> = {
  contracts: ["contracts"],
  utils: ["utils"],
  icons: ["icons", "utils"],
  theme: ["theme", "icons", "utils"],
  workbench: ["workbench", "contracts", "icons", "theme", "utils"],
  protocol: ["protocol", "contracts", "icons", "theme", "utils", "workbench"],
  sdk: ["sdk", "protocol", "contracts"],
  session: [
    "session",
    "contracts",
    "icons",
    "theme",
    "utils",
    "workbench",
    "protocol",
  ],
  "modules/scene": [
    "modules/scene",
    "contracts",
    "icons",
    "theme",
    "utils",
    "workbench",
    "protocol",
    "session",
  ],
  "modules/inspector": [
    "modules/inspector",
    "modules/scene",
    "contracts",
    "icons",
    "theme",
    "utils",
    "workbench",
    "protocol",
    "session",
  ],
  "modules/timeline": [
    "modules/timeline",
    "contracts",
    "icons",
    "theme",
    "utils",
    "workbench",
    "protocol",
    "session",
  ],
  "modules/viewport": [
    "modules/viewport",
    "modules/scene",
    "modules/timeline",
    "contracts",
    "icons",
    "theme",
    "utils",
    "workbench",
    "protocol",
    "session",
  ],
  "modules/viewport2d": [
    "modules/viewport2d",
    "contracts",
    "icons",
    "theme",
    "utils",
    "workbench",
    "protocol",
    "session",
  ],
  "modules/node_graph": ["modules/node_graph", "contracts", "theme", "utils"],
  visual: [
    "visual",
    "modules/node_graph",
    "contracts",
    "icons",
    "theme",
    "utils",
    "workbench",
    "protocol",
    "session",
  ],
  app: [
    "app",
    "visual",
    "modules/node_graph",
    "modules/scene",
    "modules/inspector",
    "modules/timeline",
    "modules/viewport",
    "modules/viewport2d",
    "session",
    "sdk",
    "protocol",
    "workbench",
    "theme",
    "icons",
    "utils",
    "contracts",
  ],
};

export function classifyWebLayer(path: string): string | null {
  const normalized = path.replace(/\\/g, "/").replace(/^(?:\.\/|\/)+/, "");
  if (
    /\.test\.[cm]?[jt]sx?$/.test(normalized) ||
    normalized.endsWith(".d.ts")
  ) {
    return null;
  }
  if (!normalized.startsWith("src/")) return null;
  const rel = normalized.slice("src/".length);
  if (rel === "protocol/generated/contracts.ts") return "contracts";
  if (rel.startsWith("modules/")) {
    const parts = rel.split("/");
    return parts.length >= 2 && parts[1] ? `modules/${parts[1]}` : null;
  }
  if (!rel.includes("/")) {
    if (rel === "index.tsx") return "app";
    return Object.hasOwn(WEB_LAYER_ALLOWED, rel) ? rel : null;
  }
  const top = rel.slice(0, rel.indexOf("/"));
  return Object.hasOwn(WEB_LAYER_ALLOWED, top) ? top : null;
}

function forbiddenSdkImport(text: string): boolean {
  return /^(?:npm:)?(?:solid-js|three|three-stdlib|camera-controls|@kobalte\/core)(?:$|\/|@)/
    .test(text) || text.includes("node_modules/");
}

const assetSpecifierPattern =
  /\.(?:css|svg|png|jpe?g|gif|webp|woff2?|ttf|otf|json|hdr)$/i;

export function checkWebLayerBoundaries(
  filename: string,
  source: ModuleSource,
): string[] {
  const fromLayer = classifyWebLayer(filename);
  if (!fromLayer) return [];
  const allowed = new Set(WEB_LAYER_ALLOWED[fromLayer] ?? []);
  const normalizedBase = filename.replace(/\\/g, "/").replace(
    /^(?:\.\/|\/)+/,
    "",
  );
  const errors: string[] = [];
  for (const { text, line } of extractModuleSpecifiers(filename, source)) {
    const loc = line !== undefined ? `:${line}` : "";
    if (fromLayer === "sdk" && forbiddenSdkImport(text)) {
      errors.push(`${filename}${loc}: sdk must not import ${text}`);
      continue;
    }
    if (!text.startsWith(".")) continue;
    const pathPart = text.split(/[?#]/)[0];
    if (assetSpecifierPattern.test(pathPart)) continue;
    const resolved = new URL(pathPart, `file:///repo/${normalizedBase}`)
      .pathname;
    if (!resolved.startsWith("/repo/src/")) {
      errors.push(
        `${filename}${loc}: relative import escapes src/ (${text})`,
      );
      continue;
    }
    const relPath = resolved.slice("/repo/".length);
    if (/\.test\.[cm]?[jt]sx?$/.test(relPath)) {
      errors.push(
        `${filename}${loc}: production code must not import test file (${text})`,
      );
      continue;
    }
    const targetLayer = classifyWebLayer(relPath);
    if (!targetLayer) {
      errors.push(
        `${filename}${loc}: ${fromLayer} imports unclassified target (${text})`,
      );
      continue;
    }
    if (!allowed.has(targetLayer)) {
      errors.push(
        `${filename}${loc}: ${fromLayer} must not import ${targetLayer} (${text})`,
      );
    }
  }
  return errors;
}

const moduleSuffixes = [
  "", ".ts", ".tsx", ".js", ".jsx",
  "/index.ts", "/index.tsx", "/index.js", "/index.jsx",
];

function checkImportGraph(
  graph: "sdk" | "headless workbench",
  entries: readonly string[],
  readFile: ReadModule,
): string[] {
  const errors: string[] = [];
  const resolveModule = (fromFile: string, path: string): string | undefined => {
    if (!path.startsWith(".") || assetSpecifierPattern.test(path)) return;
    const resolved = new URL(path, `file:///repo/${fromFile}`).pathname;
    if (!resolved.startsWith("/repo/")) return;
    const base = resolved.slice("/repo/".length).replace(/\/$/, "");
    for (const suffix of moduleSuffixes) {
      const candidate = base + suffix;
      if (readFile(candidate) !== undefined) return candidate;
    }
  };

  // Set iteration visits newly added targets once, including cycles and shared helpers.
  const files = new Set(entries);
  for (const file of files) {
    const source = readFile(file);
    if (source === undefined) {
      errors.push(`${graph} purity check missing file ${file}`);
      continue;
    }
    for (const { text, line, typeOnly } of extractModuleSpecifiers(file, source)) {
      if (graph === "headless workbench" && typeOnly) continue;
      const path = text.split(/[?#]/, 1)[0];
      const next = resolveModule(file, path);
      const forbidden = graph === "sdk"
        ? forbiddenSdkImport(text)
        : /\.(?:[cm]?[jt]sx|css)$/i.test(next ?? path) ||
          /^(?:npm:)?solid-js(?:@[^/]+)?\/web(?:$|\/)/.test(path);
      if (forbidden) {
        const loc = line !== undefined ? `:${line}` : "";
        errors.push(
          `${file}${loc}: ${graph} graph must not transitively import ${text}`,
        );
      } else if (next) {
        files.add(next);
      }
    }
  }
  return errors;
}

export function checkSdkPurity(
  entryFile: string,
  readFile: ReadModule,
): string[] {
  const entry = entryFile.replace(/\\/g, "/").replace(/^(?:\.\/|\/)+/, "");
  return checkImportGraph("sdk", [entry], readFile);
}

export function checkHeadlessWorkbench(readFile: ReadModule): string[] {
  return checkImportGraph("headless workbench", [
    "src/workbench/index.ts",
    "src/workbench/ui/helpDialog.ts",
  ], readFile);
}

function named(node: Node | null | undefined, name: string): boolean {
  return (node?.type === "Identifier" || node?.type === "JSXIdentifier")
    ? node.name === name
    : node?.type === "StringLiteral" && node.value === name;
}

function isPointerDownListener(node: Node): node is CallExpression {
  return node.type === "CallExpression" &&
    node.callee.type === "MemberExpression" &&
    named(node.callee.property, "addEventListener") &&
    node.arguments[0]?.type === "StringLiteral" &&
    node.arguments[0].value === "pointerdown";
}

function* guardTerms(condition: Expression): Generator<Expression> {
  if (condition.type === "LogicalExpression" && condition.operator === "||") {
    yield* guardTerms(condition.left);
    yield* guardTerms(condition.right);
  } else {
    yield condition;
  }
}

function returnsImmediately(statement: Statement): boolean {
  return statement.type === "ReturnStatement" ||
    (statement.type === "BlockStatement" && statement.body.length === 1 &&
      statement.body[0].type === "ReturnStatement");
}

function dragGuardNames(
  statements: readonly Statement[],
): Set<string> | undefined {
  const scenePointerAliases = new Set<string>();
  const guards = new Set<string>();
  for (const statement of statements) {
    if (
      statement.type === "ExpressionStatement" &&
      statement.expression.type === "AssignmentExpression" &&
      statement.expression.operator === "=" &&
      named(statement.expression.left, "drag")
    ) return guards;

    if (
      statement.type === "VariableDeclaration" && statement.kind === "const"
    ) {
      for (const { id, init } of statement.declarations) {
        if (
          id.type === "Identifier" && init?.type === "MemberExpression" &&
          named(init.property, "scenePointerInfo")
        ) {
          scenePointerAliases.add(id.name);
        }
      }
    }
    if (
      statement.type !== "IfStatement" ||
      !returnsImmediately(statement.consequent)
    ) continue;
    for (const term of guardTerms(statement.test)) {
      if (
        term.type !== "MemberExpression" &&
        term.type !== "OptionalMemberExpression"
      ) continue;
      if (named(term.property, "transformControlsHovered")) {
        guards.add("transformControlsHovered");
      }
      const target = term.object;
      if (
        named(term.property, "enabled") &&
        ((target.type === "MemberExpression" &&
          named(target.property, "scenePointerInfo")) ||
          (target.type === "Identifier" &&
            scenePointerAliases.has(target.name)))
      ) {
        guards.add("scenePointerInfo");
      }
    }
  }
}

export function checkCameraGuards(source: string): string[] {
  const filename = "src/modules/viewport/CameraControls.tsx";
  for (const scope of nodes(parseSource(filename, source))) {
    if (scope.type !== "BlockStatement" && scope.type !== "Program") continue;
    for (const statement of scope.body) {
      if (
        statement.type !== "ExpressionStatement" ||
        !isPointerDownListener(statement.expression)
      ) continue;
      let handler: Node | null | undefined = statement.expression.arguments[1];
      if (handler?.type === "Identifier") {
        const name = handler.name;
        handler = scope.body.flatMap((candidate) =>
          candidate.type === "VariableDeclaration" ? candidate.declarations : []
        ).find((declaration) => named(declaration.id, name))?.init;
      }
      if (
        (handler?.type !== "ArrowFunctionExpression" &&
          handler?.type !== "FunctionExpression") ||
        handler.body.type !== "BlockStatement"
      ) continue;
      const guards = dragGuardNames(handler.body.body);
      if (guards) {
        return ["scenePointerInfo", "transformControlsHovered"]
          .filter((guard) => !guards.has(guard))
          .map((guard) =>
            `${filename}: pointerdown must check ${guard} before starting drag`
          );
      }
    }
  }
  return [`${filename}: cannot find the pointerdown handler that starts drag`];
}

function hasCaptureListener(source: Node): boolean {
  for (const node of nodes(source)) {
    if (!isPointerDownListener(node)) continue;
    const options = node.arguments[2];
    if (options?.type === "BooleanLiteral" && options.value) return true;
    if (options?.type === "ObjectExpression") {
      const capture = options.properties.findLast((item) =>
        item.type === "SpreadElement" || named(item.key, "capture")
      );
      if (
        capture?.type === "ObjectProperty" &&
        capture.value.type === "BooleanLiteral" &&
        capture.value.value
      ) return true;
    }
  }
  return false;
}

export function checkGizmoArbitration(
  utils: string,
  layer: string,
): string[] {
  const utilsPath = "src/modules/viewport/gizmoUtils.ts";
  const layerPath = "src/modules/viewport/DocumentSceneLayer.tsx";
  const utilsProgram = parseSource(utilsPath, utils);
  const layerProgram = parseSource(layerPath, layer);
  const errors: string[] = [];
  for (
    const [filename, program] of [[utilsPath, utilsProgram], [
      layerPath,
      layerProgram,
    ]] as const
  ) {
    for (const node of nodes(program)) {
      if (
        (node.type === "JSXAttribute" && named(node.name, "onPointerDown")) ||
        ((node.type === "ObjectProperty" || node.type === "ObjectMethod") &&
          named(node.key, "onPointerDown"))
      ) {
        errors.push(
          `${filename}: synthetic onPointerDown is forbidden for gizmo arbitration`,
        );
        break;
      }
    }
  }

  const usesHoverBridge = [...nodes(layerProgram)].some((node) =>
    node.type === "CallExpression" &&
    named(node.callee, "installTransformControlsHoverBridge")
  );
  const hoverBridge = utilsProgram.body.map((statement) =>
    statement.type === "ExportNamedDeclaration"
      ? statement.declaration
      : statement
  ).find((statement) =>
    statement?.type === "FunctionDeclaration" &&
    named(statement.id, "installTransformControlsHoverBridge")
  );
  if (
    !hasCaptureListener(layerProgram) &&
    !(usesHoverBridge && hoverBridge && hasCaptureListener(hoverBridge))
  ) {
    errors.push(
      `${layerPath}: gizmo arbitration needs a capture-phase pointerdown listener`,
    );
  }
  return errors;
}
export function checkTypeDocEntries(
  entryPoints: readonly string[],
  exists: (entry: string) => boolean,
): string[] {
  return entryPoints.filter((path) => !exists(path)).map((path) =>
    `typedoc.json: missing entry point ${path}`
  );
}

export function checkStrictSheets(
  sheets: readonly string[],
  stylesheets: readonly string[],
): string[] {
  // Check coverage against the independent source walk, not the token gate's roots.
  const required = new Set(STRICT_WORKBENCH_SHEETS);
  for (const path of stylesheets) {
    if (path !== GENERATED_DESIGN_TOKEN_SHEET) required.add(path);
  }
  const errors: string[] = [];
  for (const sheet of required) {
    if (!sheets.includes(sheet)) {
      errors.push(`scripts/checkDesignTokens.ts: missing strict sheet ${sheet}`);
    }
  }
  return errors;
}

export function checkStudioWorkbenchConfigParity(
  exampleJson: string,
  publicJson: string,
): string[] {
  const norm = (text: string) => text.replace(/\r\n/g, "\n").trimEnd();
  if (norm(exampleJson) === norm(publicJson)) return [];
  return [
    "examples/ui_config/studio_workbench.json and web/public/configs/studio_workbench.json must stay byte-identical (modulo LF/CRLF)",
  ];
}

export function checkSdkPackageVersion(
  webVersion: string,
  sdkName: string,
  sdkVersion: string,
): string[] {
  const errors: string[] = [];
  if (sdkName !== "@rmlui/visual") {
    errors.push(`sdk/package.json: expected name "@rmlui/visual", got ${JSON.stringify(sdkName)}`);
  }
  if (sdkVersion !== webVersion) {
    errors.push(`sdk/package.json: version ${sdkVersion} does not match package.json version ${webVersion}`);
  }
  return errors;
}

async function* sourceFiles(root: URL, dir: string): AsyncGenerator<string> {
  const entries = [];
  for await (const entry of Deno.readDir(new URL(`${dir}/`, root))) {
    entries.push(entry);
  }
  entries.sort((a, b) => a.name.localeCompare(b.name));
  for (const entry of entries) {
    const path = `${dir}/${encodeURIComponent(entry.name)}`;
    if (entry.isDirectory) yield* sourceFiles(root, path);
    else if (entry.isFile && /\.(?:[cm]?[jt]sx?|css)$/i.test(entry.name)) {
      yield path;
    }
  }
}

if (import.meta.main) {
  const root = new URL("../", import.meta.url);
  const read = (path: string) => Deno.readTextFile(new URL(path, root));
  const { imports } = JSON.parse(await read("deno.json"));
  const { version: webVersion, dependencies } = JSON.parse(await read("package.json"));
  const { name: sdkName, version: sdkVersion } = JSON.parse(await read("sdk/package.json"));
  const { entryPoints } = JSON.parse(await read("typedoc.json")) as {
    entryPoints: string[];
  };
  const errors = checkManifestParity(imports, dependencies);
  const files = new Map<string, readonly ModuleSpecifier[]>();
  const stylesheets: string[] = [];
  for await (const path of sourceFiles(root, "src")) {
    if (/\.css$/i.test(path)) {
      stylesheets.push(path);
      continue;
    }
    const specifiers = extractModuleSpecifiers(path, await read(path));
    files.set(path, specifiers);
    errors.push(
      ...checkLegacyImports(path, specifiers),
      ...checkWebLayerBoundaries(path, specifiers),
    );
  }
  const readModule = (path: string) => files.get(path);
  errors.push(
    ...checkSdkPurity("src/sdk/index.ts", readModule),
    ...checkHeadlessWorkbench(readModule),
    ...checkCameraGuards(await read("src/modules/viewport/CameraControls.tsx")),
    ...checkGizmoArbitration(
      await read("src/modules/viewport/gizmoUtils.ts"),
      await read("src/modules/viewport/DocumentSceneLayer.tsx"),
    ),
    ...checkStrictSheets(await discoverStrictSheets(root), stylesheets),
  );
  const existingEntries = new Set<string>();
  for (const entry of entryPoints) {
    try {
      await Deno.stat(new URL(entry, root));
      existingEntries.add(entry);
    } catch (error) {
      if (!(error instanceof Deno.errors.NotFound)) throw error;
    }
  }
  errors.push(
    ...checkTypeDocEntries(entryPoints, (entry) => existingEntries.has(entry)),
    ...checkStudioWorkbenchConfigParity(
      await read("../examples/ui_config/studio_workbench.json"),
      await read("public/configs/studio_workbench.json"),
    ),
    ...checkSdkPackageVersion(webVersion, sdkName, sdkVersion),
  );
  if (errors.length) {
    console.error(errors.join("\n"));
    Deno.exit(1);
  }
}
