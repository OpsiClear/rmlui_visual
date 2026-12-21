import { deepStrictEqual } from "node:assert/strict";
import cases from "../../tests/parity/interaction_policy.json" with { type: "json" };
import {
  activate_row,
  dialog_can_retry,
  dialog_can_submit,
  dock_layout,
  route_update,
  side_panel_width,
} from "../src/theme/generated/workbenchPolicy.ts";
import { resolveShellLayoutState } from "../src/workbench/layout/shellLayoutState.ts";
import { nativeCapture } from "./interactionCapture.ts";

function replay<A extends unknown[], R>(
  policy: (...args: A) => R,
  rows: { args: unknown[] }[],
) {
  return rows.map(({ args }) => policy(...args as A));
}

const native = await nativeCapture("interaction_policy_test");
deepStrictEqual(replay(activate_row, cases.activate), native.activate);
deepStrictEqual(replay(route_update, cases.route), native.route);
deepStrictEqual(replay(dialog_can_retry, cases.retry), native.retry);
deepStrictEqual(replay(dialog_can_submit, cases.submit), native.submit);

for (const item of cases.docks) {
  const { name, viewport, rail, scale, primary, secondary, swapped } = item;
  const work = viewport - rail;
  const panel = item.panel
    ? side_panel_width(work, work * item.panel, scale, false)
    : 0;
  const policy = dock_layout(
    viewport, work - panel, scale, 0, primary !== null, secondary !== null,
    (primary ?? 0) * work, (secondary ?? 0) * work, swapped,
  );
  const expected = native.docks[name];
  deepStrictEqual(
    [policy.mobile, policy.can_dock, policy.minimum_canvas, policy.budget,
      policy.primary_width, policy.secondary_width, panel],
    expected.policy,
    `${name}: generated dock layout`,
  );
  const shell = resolveShellLayoutState({
    viewportMetrics: { width: viewport, rootFontSizePx: 14 },
    hasActivityBar: rail > 0,
    zoom: scale,
    messageSource: "standalone",
    sideBarPosition: swapped ? "Right" : "Left",
    leftPanelVisibleFromTheme: primary !== null,
    leftPanelExpanded: true,
    leftPanelWidth: primary ?? 0,
    rightPanelVisibleFromTheme: secondary !== null,
    rightPanelOpenPreference: "open",
    rightPanelWidth: secondary ?? 0,
    rightPanelLayout: "collapsible",
    sidePanel: item.panel ? { fraction: item.panel, maximized: false } : undefined,
  });
  const layout = shell.presentation;
  deepStrictEqual(
    [layout.leftPanelMode === "docked", layout.rightPanelMode === "docked"],
    expected.visible,
    `${name}: docked panels`,
  );
  // Native rectangles use floats; web tracks are rounded to a thousandth of a CSS pixel.
  const widths = [
    layout.leftPanelWidthPx, layout.rightPanelWidthPx, shell.sidePanelWidthPx, shell.railWidthPx,
  ];
  widths.forEach((width, i) => {
    if (!(Math.abs(width - expected.widths[i]) <= 0.001)) {
      throw new Error(`${name}: web widths ${widths}, native ${expected.widths}`);
    }
  });
}
console.log("Interaction policies and dock layout parity passed");
