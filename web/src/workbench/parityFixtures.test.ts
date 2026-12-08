import {
  assert,
  assertAlmostEquals,
  assertEquals,
  assertFalse,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { parseUiConfig } from "../protocol/config/uiConfigSchema.ts";
import { createDocumentStore } from "../protocol/documentStore.ts";
import {
  INBOUND_MESSAGE_TYPES,
  OUTBOUND_MESSAGE_TYPES,
} from "../protocol/generated/contracts.ts";
import {
  type Layer1InboundMessage,
  isLayer1Message,
} from "../protocol/layer1Messages.ts";
import type {
  ActivityBarPosition,
  ContainerContribution,
  PanelAlignment,
  PanelPosition,
  SideBarPosition,
  ViewArea,
  ViewContribution,
} from "./types.ts";
import { ViewLayout } from "./viewLayout.ts";
import { evaluateWhenClause, parseWhenClause } from "./whenClause.ts";

function readFixture(name: string) {
  return JSON.parse(
    Deno.readTextFileSync(
      new URL(`../../../tests/parity/${name}`, import.meta.url),
    ),
  );
}

Deno.test("shared parity: when_clause_cases.json", () => {
  const { cases } = readFixture("when_clause_cases.json") as {
    cases: Array<{
      name: string;
      expression: string;
      context: Record<string, unknown>;
      valid: boolean;
      expected: boolean;
    }>;
  };
  assert(cases.length >= 25);
  for (const entry of cases) {
    const parsed = parseWhenClause(entry.expression);
    assertEquals(
      parsed !== null,
      entry.valid,
      `Parse mismatch in ${entry.name}`,
    );
    if (!entry.valid) continue;
    assertEquals(
      evaluateWhenClause(entry.expression, entry.context),
      entry.expected,
      `Eval mismatch in ${entry.name}`,
    );
  }
});

Deno.test("shared parity: view_layout_cases.json", () => {
  const doc = readFixture("view_layout_cases.json");
  const views: ViewContribution[] = doc.views;
  const containers: ContainerContribution[] = doc.containers;
  const layout = new ViewLayout(views, containers);
  for (const container of doc.containers as Array<{ id: string; stacked?: boolean }>) {
    layout.setStacked(container.id, Boolean(container.stacked));
  }
  for (const step of doc.operations as Array<Record<string, unknown>>) {
    switch (step.op) {
      case "setActivityBarPosition":
        layout.setActivityBarPosition(step.value as ActivityBarPosition);
        break;
      case "setSideBarPosition":
        layout.setSideBarPosition(step.value as SideBarPosition);
        break;
      case "setPanelPosition":
        layout.setPanelPosition(step.value as PanelPosition);
        break;
      case "setPanelAlignment":
        layout.setPanelAlignment(step.value as PanelAlignment);
        break;
      case "resizePanel":
        layout.setExtent("Panel", {
          ...layout.extent("Panel"),
          fraction: (step.height as number) / (step.available as number),
        });
        break;
      case "setPanelMaximized":
        layout.setExtent("Panel", {
          ...layout.extent("Panel"),
          maximized: Boolean(step.value),
        });
        break;
      case "revealView":
        layout.reveal(step.id as string);
        break;
      case "setViewCollapsed":
        layout.setViewCollapsed(step.id as string, Boolean(step.value));
        break;
      case "setAreaCollapsed":
        layout.setCollapsed(step.area as ViewArea, Boolean(step.value));
        break;
    }
  }
  const serialized = layout.serialize();
  assert(serialized.startsWith("rmlui-visual-layout/4 "));
  assertEquals(serialized, doc.expectedSnapshot);
  const restored = new ViewLayout(views, containers);
  assert(restored.restore(serialized));
  assertEquals(restored.serialize(), serialized);

  const exp = doc.expectedChecks;
  assertEquals(restored.activityBarPosition(), exp.activityBarPosition);
  assertEquals(restored.sideBarPosition(), exp.sideBarPosition);
  assertEquals(restored.panelPosition(), exp.panelPosition);
  assertEquals(restored.panelAlignment(), exp.panelAlignment);
  assertEquals(restored.extent("Panel").maximized, exp.panelMaximized);
  assertAlmostEquals(
    restored.extent("Panel").fraction,
    exp.panelFractionApprox,
    1e-5,
  );
  assertEquals(restored.collapsed("PrimarySideBar"), exp.primarySideBarCollapsed);
  assertEquals(restored.preferredView("output"), exp.preferredOutputView);
  assertEquals(restored.viewCollapsed("console"), exp.consoleCollapsed);
  assertEquals(restored.visible("inspector"), exp.inspectorVisible);

  for (const bad of doc.invalidSnapshots as string[]) {
    assertFalse(restored.restore(bad));
    assertEquals(restored.serialize(), serialized);
  }
});

Deno.test("shared parity: ui_config_cases.json", () => {
  const doc = readFixture("ui_config_cases.json");
  for (
    const entry of doc.valid as Array<{
      name: string;
      input: unknown;
      expectTitle: string;
      expectMode: string;
      expectRowColor?: string;
    }>
  ) {
    const res = parseUiConfig(entry.input);
    assert(res.config, `Valid ui_config failed: ${entry.name}: ${res.error}`);
    assertEquals(res.config.title, entry.expectTitle);
    assertEquals(res.config.mode, entry.expectMode);
    if (entry.expectRowColor) {
      const binding = res.config.views?.["scene.tree"];
      assert(binding?.kind === "collection" && binding.collection?.rows.length);
      assertEquals(binding.collection.rows[0].color, entry.expectRowColor);
    }
  }
  for (const entry of doc.diagnosticCases as Array<{ input: unknown }>) {
    const res = parseUiConfig(entry.input);
    assert(res.config && res.diagnostics.length > 0);
  }
  for (const entry of doc.invalidCases as Array<{ name: string; input: unknown }>) {
    const res = parseUiConfig(entry.input);
    assertFalse(Boolean(res.config), `Expected failure for ${entry.name}`);
  }
});

Deno.test("shared parity: protocol_cases.json covers all Layer 1 messages and DocumentStore applies them", () => {
  const doc = readFixture("protocol_cases.json") as {
    inbound: Array<Record<string, unknown>>;
    outbound: Array<Record<string, unknown>>;
  };
  const store = createDocumentStore();
  const seenInbound = new Set<string>();
  for (const msg of doc.inbound) {
    const type = String(msg.type);
    seenInbound.add(type);
    assert(isLayer1Message(msg), `isLayer1Message rejected ${type}`);
    const typed = msg as unknown as Layer1InboundMessage;
    if (typed.type === "DocumentSnapshotMessage") store.applySnapshot(typed);
    else if (typed.type === "DocumentPatchMessage") store.applyPatch(typed);
    else if (typed.type === "SelectionSnapshotMessage") store.applySelection(typed);
    else if (typed.type === "TimelineStateMessage") store.applyTimelineState(typed);
    else if (typed.type === "EvaluatedValuesMessage") store.applyEvaluated(typed);
    else if (typed.type === "StreamFrameMessage") store.applyStreamFrame(typed);
  }
  assertEquals(seenInbound.size, INBOUND_MESSAGE_TYPES.length);
  for (const expected of INBOUND_MESSAGE_TYPES) {
    assert(seenInbound.has(expected), `Missing inbound fixture ${expected}`);
  }
  assertEquals(store.revision(), 2);
  assertEquals(store.selectedObjectId(), "cube-1");

  const seenOutbound = new Set(doc.outbound.map((m) => String(m.type)));
  assertEquals(seenOutbound.size, OUTBOUND_MESSAGE_TYPES.length);
  for (const expected of OUTBOUND_MESSAGE_TYPES) {
    assert(seenOutbound.has(expected), `Missing outbound fixture ${expected}`);
  }
});
