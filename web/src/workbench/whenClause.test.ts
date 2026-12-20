import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { evaluateWhenClause, parseWhenClause, whenClausesOverlap } from "./whenClause.ts";

Deno.test("shortcut overlap uses possible contexts, not only the currently focused view", () => {
  for (const [left, right] of [
    ["view == 'jobs'", "view in 'scene,log'"],
    ["active && (pinned || dirty)", "!active || (!pinned && !dirty)"],
    ["count >= 2", "count < 2"],
    ["name == 'abc'", "name =~ /^x/"],
    ["name =~ /^a/", "!(name =~ /^a/)"],
    ["false", ""],
  ]) assertEquals(whenClausesOverlap(left, right), false, left);
  assertEquals(whenClausesOverlap("active && !locked", "ready || locked"), true);
  assertEquals(whenClausesOverlap("count > 2", "count < 2.1"), true);
  assertEquals(whenClausesOverlap("!pinned", "view == 'tree'", "pinned"), false);
  assertEquals(whenClausesOverlap("name =~ /^x/", "name != 'xyz'"), true);
});

Deno.test("when clauses honor native precedence, grouping and short-circuit evaluation", () => {
  const context = { ready: true, count: 2, name: "scene" };
  assertEquals(evaluateWhenClause("ready || false && missing", context), true);
  assertEquals(
    evaluateWhenClause("(ready || false) && missing", context),
    false,
  );
  assertEquals(
    evaluateWhenClause("!(missing || !ready) && !!name", context),
    true,
  );
  assertEquals(
    evaluateWhenClause("false && bad", {
      get bad() {
        throw new Error("unreachable");
      },
    }),
    false,
  );
  assertEquals(evaluateWhenClause(undefined, {}), true);
  assertEquals(evaluateWhenClause(" \t", {}), true);
});

Deno.test("when clauses handle native scalar coercions and absent keys", () => {
  const ctx = {
    count: -1.25,
    ready: true,
    name: "true",
    label: "a'b",
    empty: "",
    object: [],
  };
  assertEquals(
    evaluateWhenClause("count >= -1.25 && count < -.5 && ready > false", ctx),
    true,
  );
  assertEquals(
    evaluateWhenClause("count <= -125e-2 && ready == 1 && name == true", ctx),
    true,
  );
  assertEquals(
    evaluateWhenClause(
      String.raw`label == 'a\'b' && label == "a'b" && ready == "true"`,
      ctx,
    ),
    true,
  );
  assertEquals(
    evaluateWhenClause(
      "missing == false && missing != 0 && !empty && !object",
      ctx,
    ),
    true,
  );
  assertEquals(evaluateWhenClause("name > 0 || count == '-1.25'", ctx), false);
  assertEquals(evaluateWhenClause("constructor || toString", ctx), false);
});

Deno.test("when clauses support quoted membership lists and escaped case-insensitive regexes", () => {
  const ctx = {
    mode: "tree",
    path: "Assets/scene.RML",
    extension: "rml",
    count: 1,
  };
  const parsed = parseWhenClause(
    String
      .raw`mode in 'list, tree, ' && mode not in "none, hidden" && path =~ /assets\/.*\.rml$/i`,
  );
  assertEquals(parsed?.(ctx), true);
  assertEquals(parsed?.({ ...ctx, mode: "none" }), false);
  assertEquals(
    evaluateWhenClause("count in '1' || extension not in 'rml'", ctx),
    false,
  );
});

Deno.test("malformed when clauses fail closed", () => {
  for (
    const input of [
      "!",
      "a &&",
      "a b",
      "(a || b",
      "a === b",
      "a == 'bad",
      "a in list",
      "a not tree",
      "x =~ /bad",
      "x =~ /[/",
      "x =~ /abc/g",
      "x =~ x",
      ")",
    ]
  ) {
    assertEquals(parseWhenClause(input), null, input);
    assertEquals(evaluateWhenClause(input, {}), false, input);
  }
});
