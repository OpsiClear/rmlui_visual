import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { restoreWorkbenchFocus } from "./focusRecovery.ts";

class StubElement {
  isConnected = true;
  ownerDocument!: StubDocument;
  focused = false;
  constructor(private readonly tag: string, public attrs = new Map<string, string>()) {}
  hasAttribute(name: string): boolean {
    return this.attrs.has(name);
  }
  getAttribute(name: string): string | null {
    return this.attrs.get(name) ?? null;
  }
  closest(_selector: string): StubElement | null {
    return null;
  }
  focus(_options?: FocusOptions): void {
    this.focused = true;
    this.ownerDocument.activeElement = this;
  }
  toString(): string {
    return this.tag;
  }
}

class StubDocument {
  activeElement: StubElement | null = null;
  body = new StubElement("body");
  documentElement = new StubElement("html");
  defaultView = {
    getComputedStyle: () => ({ display: "block", visibility: "visible" }),
  };
  private selectors = new Map<string, StubElement>();
  constructor() {
    this.body.ownerDocument = this;
    this.documentElement.ownerDocument = this;
  }
  register(selector: string, el: StubElement): StubElement {
    el.ownerDocument = this;
    this.selectors.set(selector, el);
    return el;
  }
  querySelector(selector: string): StubElement | null {
    return this.selectors.get(selector) ?? null;
  }
}

Deno.test("restoreWorkbenchFocus ignores body and documentElement and focuses fallback", () => {
  const previousCtor = (globalThis as { HTMLElement?: unknown }).HTMLElement;
  (globalThis as { HTMLElement?: unknown }).HTMLElement = StubElement;
  try {
    const doc = new StubDocument();
    const fallback = doc.register(
      ".workbench-activity-item[aria-current]",
      new StubElement("button"),
    );

    doc.activeElement = doc.body;
    const recoveredFromBody = restoreWorkbenchFocus(
      doc.body as unknown as Element,
      doc as unknown as Document,
    );
    assertEquals(recoveredFromBody, true);
    assertEquals(doc.activeElement, fallback);
    assertEquals(doc.body.focused, false);

    doc.activeElement = doc.documentElement;
    fallback.focused = false;
    const recoveredFromRoot = restoreWorkbenchFocus(
      doc.documentElement as unknown as Element,
      doc as unknown as Document,
    );
    assertEquals(recoveredFromRoot, true);
    assertEquals(doc.activeElement, fallback);
    assertEquals(doc.documentElement.focused, false);
  } finally {
    (globalThis as { HTMLElement?: unknown }).HTMLElement = previousCtor;
  }
});
