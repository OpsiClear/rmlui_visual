type Context = Record<string, unknown>;
type Predicate = (ctx: Context) => boolean;
type Literal = boolean | number | string;

const identifier = /[a-zA-Z0-9_.:/-]/;
const comparisons = ["==", "!=", "<=", ">=", "<", ">"] as const;

function lookup(context: Context, key: string): unknown {
  return Object.hasOwn(context, key) ? context[key] : undefined;
}

function numeric(value: unknown): number {
  return typeof value === "number" || typeof value === "boolean"
    ? Number(value)
    : NaN;
}

function equal(actual: unknown, expected: Literal): boolean {
  if (actual === undefined) return expected === false;
  if (typeof actual === typeof expected) return actual === expected;
  if (typeof actual === "boolean") {
    return typeof expected === "number"
      ? Number(actual) === expected
      : String(actual) === expected;
  }
  if (typeof expected === "boolean") {
    return typeof actual === "number"
      ? actual === Number(expected)
      : actual === String(expected);
  }
  return false;
}

// A value outside all named string literals. During overlap analysis a regex
// can match or reject it, but repeated tests of that regex must agree.
const otherString = Symbol();
type Domains = Map<string, Set<unknown>>;

class Parser {
  private index = 0;

  constructor(private text: string, private domains?: Domains) {}

  private collect(key: string, values?: Iterable<Literal>) {
    if (!this.domains) return;
    let domain = this.domains.get(key);
    if (!domain) {
      domain = new Set([false, true]);
      this.domains.set(key, domain);
    }
    if (values) {
      for (const value of [undefined, null, "", "false", "true", otherString, 0, 1]) {
        domain.add(value);
      }
      for (const value of values) domain.add(value);
    }
  }

  private skipWhitespace(): void {
    while (/[ \t\r\n\f\v]/.test(this.text[this.index] ?? "")) this.index++;
  }

  private consume(token: string, word = false): boolean {
    this.skipWhitespace();
    const end = this.index + token.length;
    if (
      !this.text.startsWith(token, this.index) ||
      (word && identifier.test(this.text[end] ?? ""))
    ) return false;
    this.index = end;
    return true;
  }

  private readIdentifier(): string {
    this.skipWhitespace();
    const start = this.index;
    while (identifier.test(this.text[this.index] ?? "")) this.index++;
    if (this.index === start) {
      throw new SyntaxError("Expected context key or value");
    }
    return this.text.slice(start, this.index);
  }

  private readQuoted(): string {
    this.skipWhitespace();
    const quote = this.text[this.index++];
    if (quote !== "'" && quote !== '"') {
      throw new SyntaxError("Expected quoted value");
    }
    let result = "";
    while (this.index < this.text.length) {
      const char = this.text[this.index++];
      if (char === quote) return result;
      result += char === "\\" ? this.text[this.index++] ?? "" : char;
    }
    throw new SyntaxError("Unterminated string");
  }

  private readValue(): Literal {
    this.skipWhitespace();
    if (this.text[this.index] === "'" || this.text[this.index] === '"') {
      return this.readQuoted();
    }
    const token = this.readIdentifier();
    if (token === "true" || token === "false") return token === "true";
    if (/^-?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?$/i.test(token)) {
      const value = Number(token);
      if (
        Number.isFinite(value) &&
        (value !== 0 || !/[1-9]/.test(token.split(/e/i)[0]))
      ) return value;
    }
    return token;
  }

  private readRegex(): RegExp {
    this.skipWhitespace();
    if (this.text[this.index++] !== "/") {
      throw new SyntaxError("Expected regex literal");
    }
    let pattern = "";
    while (this.index < this.text.length) {
      const char = this.text[this.index++];
      if (char === "/") {
        let ignoreCase = false;
        while (/[a-z]/i.test(this.text[this.index] ?? "")) {
          if (this.text[this.index++] !== "i") {
            throw new SyntaxError("Unsupported regex flag");
          }
          ignoreCase = true;
        }
        return new RegExp(pattern, ignoreCase ? "i" : "");
      }
      pattern += char === "\\" ? char + (this.text[this.index++] ?? "") : char;
    }
    throw new SyntaxError("Unterminated regex");
  }

  private primary(): Predicate {
    if (this.consume("(")) {
      const inner = this.or();
      if (!this.consume(")")) {
        throw new SyntaxError("Expected closing parenthesis");
      }
      return inner;
    }
    const key = this.readIdentifier();
    for (const op of comparisons) {
      if (!this.consume(op)) continue;
      const expected = this.readValue();
      if (this.domains) this.collect(key, [expected]);
      return (ctx) => {
        const actual = lookup(ctx, key);
        if (op === "==") return equal(actual, expected);
        if (op === "!=") return !equal(actual, expected);
        const left = numeric(actual);
        const right = numeric(expected);
        switch (op) {
          case "<":
            return left < right;
          case "<=":
            return left <= right;
          case ">":
            return left > right;
          case ">=":
            return left >= right;
        }
      };
    }
    if (this.consume("=~")) {
      const regex = this.readRegex();
      const unknown = this.domains && `${key}\0${regex}`;
      if (unknown) {
        this.collect(key, []);
        this.collect(unknown);
      }
      return (ctx) => {
        const value = lookup(ctx, key);
        if (value === otherString && unknown) return Boolean(ctx[unknown]);
        return typeof value === "string" && regex.test(value);
      };
    }
    const negate = this.consume("not", true);
    if (this.consume("in", true)) {
      const members = new Set(
        this.readQuoted().split(",").map((part) =>
          part.replace(/^[ \t]+|[ \t]+$/g, "")
        ).filter(Boolean),
      );
      if (this.domains) this.collect(key, members);
      return (ctx) => {
        const value = lookup(ctx, key);
        return (typeof value === "string" && members.has(value)) !== negate;
      };
    }
    if (negate) throw new SyntaxError("Expected 'in' after 'not'");
    if (key === "true" || key === "false") return () => key === "true";
    if (this.domains) this.collect(key);
    return (ctx) => {
      const value = lookup(ctx, key);
      switch (typeof value) {
        case "boolean":
        case "number":
        case "string":
          return Boolean(value);
        default:
          return value === otherString;
      }
    };
  }

  private unary(): Predicate {
    let negated = false;
    while (this.consume("!")) negated = !negated;
    const predicate = this.primary();
    return negated ? (ctx) => !predicate(ctx) : predicate;
  }

  private and(): Predicate {
    const predicates = [this.unary()];
    while (this.consume("&&")) predicates.push(this.unary());
    return (ctx) => predicates.every((predicate) => predicate(ctx));
  }

  private or(): Predicate {
    const predicates = [this.and()];
    while (this.consume("||")) predicates.push(this.and());
    return (ctx) => predicates.some((predicate) => predicate(ctx));
  }

  parse(): Predicate {
    this.skipWhitespace();
    if (this.index === this.text.length) return () => true;
    const predicate = this.or();
    if (this.index !== this.text.length) {
      throw new SyntaxError("Unexpected trailing token");
    }
    return predicate;
  }
}

export function parseWhenClause(expr: string): Predicate | null {
  try {
    return new Parser(expr).parse();
  } catch (error) {
    if (error instanceof SyntaxError || error instanceof RangeError) {
      return null;
    }
    throw error;
  }
}

/** Test the same predicates as dispatch, including negation, grouping and coercions. */
export function whenClausesOverlap(...expressions: (string | undefined)[]): boolean {
  const terms = expressions.filter((term) => term?.trim());
  if (!terms.length) return true;
  const domains: Domains = new Map();
  const matches = new Parser(terms.map((term) => `(${term})`).join(" && "), domains).parse();
  const keys = [...domains];
  let combinations = 1;
  for (const [, values] of keys) {
    const numbers = [...values].filter((v): v is number => typeof v === "number")
      .sort((a, b) => a - b);
    // Comparisons can change only at a literal or between adjacent literals.
    if (numbers.length) {
      values.add(-Number.MAX_VALUE);
      values.add(Number.MAX_VALUE);
      for (let i = 1; i < numbers.length; ++i) {
        values.add(numbers[i - 1] / 2 + numbers[i] / 2);
      }
    }
    combinations *= values.size;
    // Avoid exponential work on a host-supplied expression. Warn conservatively.
    if (combinations > 65536) return true;
  }
  const context: Context = Object.create(null);
  function search(index: number): boolean {
    if (index === keys.length) return matches(context);
    const [key, values] = keys[index];
    for (const value of values) {
      context[key] = value;
      if (search(index + 1)) return true;
    }
    return false;
  }
  return search(0);
}

export function evaluateWhenClause(
  expr: string | undefined,
  ctx: Context,
): boolean {
  return parseWhenClause(expr ?? "")?.(ctx) ?? false;
}
