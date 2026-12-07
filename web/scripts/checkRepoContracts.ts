import { parse } from "@babel/parser";
import type { CallExpression, Expression, Node, Statement } from "@babel/types";
import { STRICT_WORKBENCH_SHEETS } from "./checkDesignTokens.ts";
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
    plugins: filename.endsWith(".tsx") ? ["typescript", "jsx"] : ["typescript"],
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

export function checkLegacyImports(filename: string, source: string): string[] {
  const errors: string[] = [];
  for (const node of nodes(parseSource(filename, source))) {
    let specifier: Node | null | undefined;
    switch (node.type) {
      case "ImportDeclaration":
      case "ExportAllDeclaration":
      case "ExportNamedDeclaration":
        specifier = node.source;
        break;
      case "TSExternalModuleReference":
        specifier = node.expression;
        break;
      case "TSImportType":
        specifier = node.argument;
        break;
      case "ImportExpression":
        specifier = node.source;
        break;
      case "CallExpression":
        if (node.callee.type === "Import") specifier = node.arguments[0];
        break;
    }
    const text = specifier?.type === "StringLiteral"
      ? specifier.value
      : specifier?.type === "TemplateLiteral" &&
          specifier.expressions.length === 0
      ? specifier.quasis[0].value.cooked
      : undefined;
    if (!text) continue;
    const name = /^(?:npm:)?((?:@[^/@]+\/)?[^/@]+)/.exec(text)?.[1];
    if (name && bannedPackages.has(name)) {
      errors.push(
        `${filename}:${specifier?.loc?.start.line}: banned import ${text}`,
      );
    }
  }
  return errors;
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
      named(statement.expression.left, "dragStart")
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
  const filename = "src/solid-3d/CameraControls.tsx";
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
  lifecycle: string,
): string[] {
  const utilsPath = "src/solid-3d/gizmoUtils.ts";
  const lifecyclePath = "src/solid-3d/sceneNodeGizmoLifecycle.ts";
  const utilsProgram = parseSource(utilsPath, utils);
  const lifecycleProgram = parseSource(lifecyclePath, lifecycle);
  const errors: string[] = [];
  for (
    const [filename, program] of [[utilsPath, utilsProgram], [
      lifecyclePath,
      lifecycleProgram,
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

  const usesHoverBridge = [...nodes(lifecycleProgram)].some((node) =>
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
    !hasCaptureListener(lifecycleProgram) &&
    !(usesHoverBridge && hoverBridge && hasCaptureListener(hoverBridge))
  ) {
    errors.push(
      `${lifecyclePath}: gizmo arbitration needs a capture-phase pointerdown listener`,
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

export function checkStrictSheets(sheets: readonly string[]): string[] {
  return [
    "src/workbench/workbenchChrome.css",
    "src/workbench/workbenchContrast.css",
    "src/icons/workbenchIcon.css",
  ].filter((sheet) => !sheets.includes(sheet)).map((sheet) =>
    `scripts/checkDesignTokens.ts: STRICT_WORKBENCH_SHEETS is missing ${sheet}`
  );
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
    else if (entry.isFile && /\.tsx?$/.test(entry.name)) yield path;
  }
}

if (import.meta.main) {
  const root = new URL("../", import.meta.url);
  const read = (path: string) => Deno.readTextFile(new URL(path, root));
  const { imports } = JSON.parse(await read("deno.json"));
  const { dependencies } = JSON.parse(await read("package.json"));
  const { entryPoints } = JSON.parse(await read("typedoc.json")) as {
    entryPoints: string[];
  };
  const errors = checkManifestParity(imports, dependencies);
  for await (const path of sourceFiles(root, "src")) {
    errors.push(...checkLegacyImports(path, await read(path)));
  }
  errors.push(
    ...checkCameraGuards(await read("src/solid-3d/CameraControls.tsx")),
    ...checkGizmoArbitration(
      await read("src/solid-3d/gizmoUtils.ts"),
      await read("src/solid-3d/sceneNodeGizmoLifecycle.ts"),
    ),
    ...checkStrictSheets(STRICT_WORKBENCH_SHEETS),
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
  );
  if (errors.length) {
    console.error(errors.join("\n"));
    Deno.exit(1);
  }
}
