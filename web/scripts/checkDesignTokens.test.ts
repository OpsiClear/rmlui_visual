import { lintDesignTokenSource } from "./checkDesignTokens.ts";

function check(
  source: string,
  expected: number,
  checkLengths = true,
): string[] {
  const errors = lintDesignTokenSource(source, "fixture.css", { checkLengths });
  if (errors.length !== expected) {
    throw new Error(
      `Expected ${expected} errors, got ${errors.length}: ${errors}`,
    );
  }
  if (errors.some((error) => !error.startsWith("fixture.css:"))) {
    throw new Error("Diagnostics must identify their source file");
  }
  return errors;
}

Deno.test("accepts theme tokens, zero lengths and percentages", () => {
  check(
    `.row {
    color: var(--vscode-editor-foreground);
    height: var(--size-row);
    padding: 0 0px 0rem 0em 0dp;
    margin: -0px +0.0rem .0em 00dp;
    width: 100%;
    gap: var(--space-12px);
  }`,
    0,
  );
});

Deno.test("strips multiline CSS comments and preserves diagnostic lines", () => {
  const errors = check(
    "/* #abc\n.light { width: 12px; } */\na { color: #fff; }",
    1,
  );
  if (!errors[0].startsWith("fixture.css:3:")) {
    throw new Error(`Incorrect line number: ${errors[0]}`);
  }
});

for (const color of ["#abc", "#abcd", "#ABCDEF", "#12345678"]) {
  Deno.test(`rejects hex color ${color}`, () => {
    check(`a { color: ${color}; }`, 1);
  });
}

for (const fn of ["rgb", "rgba", "hsl", "hsla", "RGBA"]) {
  Deno.test(`rejects color function ${fn}`, () => {
    check(`a { color: ${fn}(0, 0, 0); }`, 1);
  });
}

Deno.test("rejects .light selectors at supported boundaries", () => {
  for (
    const selector of [
      ".light",
      "a, .light",
      ".host .light",
      "\n.light:hover",
      ":root.light",
      ":is(.light, .contrast)",
    ]
  ) {
    check(`${selector} { color: var(--vscode-foreground); }`, 1);
  }
  check(".lightbox, .light-theme, .light_foo, .light2 {}", 0);
});

Deno.test("rejects legacy role tokens including fallbacks and whitespace", () => {
  check("a { color: var(--color-primary); }", 1);
  check("a { color: var( --color-primary, var(--vscode-foreground)); }", 1);
});

for (
  const length of [
    "12px",
    "1rem",
    "2em",
    "4dp",
    ".5em",
    "-0.5rem",
    "+2px",
    "1e2px",
  ]
) {
  Deno.test(`rejects non-zero length ${length} only in strict mode`, () => {
    check(`a { margin: ${length}; }`, 1);
    check(`a { margin: ${length}; }`, 0, false);
  });
}

Deno.test("length checking defaults off", () => {
  const errors = lintDesignTokenSource("a { width: 12px; }", "fixture.css");
  if (errors.length) throw new Error(errors.join("\n"));
});

Deno.test("does not mistake identifiers or hex values for lengths", () => {
  check(".icon12px, #abc12px { --name2em: var(--space-12px); }", 0);
  check("a { color: #123abc; }", 1);
});

Deno.test("allows font-face and nested keyframes metadata lengths", () => {
  check(
    `@font-face {
    font-family: "Example } font";
    src: url("/font.woff2");
    size-adjust: 100%;
    font-size: 12px;
  }
  @keyframes slide { from { left: 1rem; } to { left: 4dp; } }
  @-webkit-keyframes slide { 0% { top: 2em; } }
  .row { width: var(--size-row); }`,
    0,
  );
  check("@keyframes slide { to { left: 2px; } } a { width: 12px; }", 1);
});

Deno.test("metadata exemption only applies to length policy", () => {
  check("@keyframes fade { to { color: #fff; } }", 1);
});

Deno.test("reports all independent violations", () => {
  check(
    ".light { color: rgba(0,0,0,1); border: 12px solid #abc; gap: var(--color-gap); }",
    5,
  );
});
