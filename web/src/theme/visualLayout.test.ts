import { strict as assert } from "node:assert";
import {
  body, card_max_width, gap, inset, leading, pointer_target, radius, slots, stroke, title, touch_target,
} from "./generated/designScale.ts";
import {
  anchor, badge_width, type CardPlan, card_size, flow, inset_span, metric, metric_width,
  plan_card, project_dash, project_radius, project_stroke, projection, surface, text, track_grid,
} from "./generated/visualLayout.ts";

function near(actual: number, expected: number) {
  assert.ok(Math.abs(actual - expected) < 1e-8, `${actual} != ${expected}`);
}

// Reconstruct the painter's cursor independently from the emitted plan.
function bottom(plan: CardPlan, split: number) {
  let y = plan.top;
  if (plan.show_tag) y += plan.line_height;
  y += plan.title_height + plan.section_gap;
  if (plan.show_subtitle) y += plan.line_height;
  for (let row = 0; row < plan.capacity; ++row) {
    if (split > 0 && row === split) y += plan.section_gap;
    y += plan.line_height;
  }
  return y;
}

Deno.test("intrinsic cards keep measured badges, rows and balanced insets across font slots", () => {
  const name = 75.5, badge = 52, support = metric_width(73, 41);
  const plain = card_size(name, 0, 0, false, false, false);
  assert.deepEqual(card_size(name, card_max_width, 0, false, false, true), plain);
  assert.equal(card_size(card_max_width * 2, 0, 0, false, false, false).width, card_max_width);
  for (const split of [0, 2]) {
    const box = card_size(name, support, 3, true, true, true, split, badge);
    const inner = inset_span(box.width);
    assert.ok(inner >= Math.max(name + badge_width(badge), support));
    const original = plan_card(1, inner, box.height, 3, true, true, true, split);
    for (const zoom of [1, 1.5, 2, 3]) {
      const plan = plan_card(zoom, inner, box.height, 3, true, true, true, split);
      assert.ok(plan.show_title && plan.show_tag && plan.show_subtitle);
      assert.equal(plan.capacity, 3);
      near(plan.top, inset);
      near(box.height - bottom(plan, split), inset);
      near(plan.title_height, original.title_height);
      near(plan.line_height, original.line_height);
      near(plan.section_gap, original.section_gap);
    }
  }
});

Deno.test("an authored frame spends its budget on the summary before fields, then the tag", () => {
  const head = title + leading, line = body + leading;
  const height = head + line + 2 * gap;
  const summary = plan_card(1, 120, height, 3, true, true, true);
  assert.ok(summary.show_subtitle && !summary.show_tag);
  assert.equal(summary.capacity, 0);
  const first = plan_card(1, 120, height, 3, true, false, true);
  assert.equal(first.capacity, 1);
  const name = plan_card(1, 120, height - 1, 3, true, true, true);
  assert.ok(name.show_title && !name.show_subtitle);
  assert.equal(name.section_gap, 0);
  const unsplit = plan_card(1, 120, height + line, 2, true, false, true);
  const split = plan_card(1, 120, height + line, 2, true, false, true, 1);
  assert.equal(unsplit.capacity, 2);
  assert.equal(split.capacity, 1);
  assert.equal(plan_card(1, 120, height + line + gap, 2, true, false, true, 1).capacity, 2);
  const capped = plan_card(1, 120, 300, 3, true, true, true, 0, 2);
  assert.ok(capped.show_subtitle && !capped.show_tag && capped.capacity === 0);
});

Deno.test("every admitted line stays inside the frame and survives increasing zoom", () => {
  const zooms = Array.from({ length: 256 }, (_, i) => (i + 1) / 64);
  const sizes = new Set<number>(slots);
  for (const role of [title, body]) {
    for (const slot of slots) {
      const zoom = slot / role;
      zooms.push(zoom - 1e-8, zoom, zoom + 1e-8);
    }
  }
  zooms.sort((a, b) => a - b);
  for (const [width, height, rows, subtitle, sections, split] of [
    [130, 12, 2, true, false, 0],
    [body / 2, 150, 3, true, true, 0],
    [120, 56, 0, true, true, 0],
    [120, 70, 2, false, true, 1],
    [220, 107.5, 4, true, true, 2],
    [250, 132, 7, false, false, 0],
    [220, 195, 5, true, true, 1],
  ] as const) {
    let previous: CardPlan | undefined;
    for (const zoom of zooms) {
      const projected = projection(zoom);
      const plan = plan_card(zoom, width, height, rows, true, subtitle, sections, split);
      assert.ok(sizes.has(projected.title) && sizes.has(projected.micro));
      assert.ok(projected.title >= title && projected.micro >= body);
      assert.ok(plan.capacity >= (previous?.capacity ?? 0) && plan.capacity <= rows);
      assert.ok(!previous?.show_title || plan.show_title);
      assert.ok(!previous?.show_subtitle || plan.show_subtitle);
      assert.ok(!previous?.show_tag || plan.show_tag);
      previous = plan;
      if (!plan.show_title) {
        assert.ok(!plan.show_tag && !plan.show_subtitle && plan.capacity === 0);
        continue;
      }
      assert.ok(plan.top >= 0);
      near(bottom(plan, split) + plan.top, height);
      assert.ok(plan.title_height * zoom + 1e-8 >= projected.title + leading);
      if (plan.show_tag || plan.show_subtitle || plan.capacity > 0) {
        assert.ok(plan.line_height * zoom + 1e-8 >= projected.micro + leading);
      }
      assert.ok(!plan.show_tag || (plan.capacity === rows && (!subtitle || plan.show_subtitle)));
      assert.equal(plan.section_gap > 0, sections && (plan.capacity > 0 || plan.show_subtitle));
    }
  }
});

Deno.test("constrained tracks, measured metrics and wrapping never overlap their siblings", () => {
  for (const width of [3, 25, 87.25, 198]) {
    let edge = 0;
    for (let index = 0; index < 3; ++index) {
      const track = track_grid(width, 3, index);
      assert.ok(track.start >= edge && track.extent >= 0);
      edge = track.start + track.extent;
    }
    near(edge, width);
    const cells = metric(width, 110, 36);
    assert.ok(cells.label_width > 0 && cells.value_width > 0);
    assert.ok(cells.label_width <= cells.value_left);
    near(cells.value_left + cells.value_width, width);
    if (width >= metric_width(110, 36)) {
      assert.ok(!text(110, body, cells.label_width).overflow);
      assert.ok(!text(36, body, cells.value_width).overflow);
    }
  }
  const item = flow(80, 0, 0, 0, 39, 28);
  flow(80, item.next_x, item.y, item.line_height, 26, 16, gap, item);
  assert.equal(item.y, 0);
  flow(80, item.next_x, item.y, item.line_height, 30, 20, gap, item);
  assert.equal(item.x, 0);
  assert.equal(item.y, 28 + gap);
});

Deno.test("zoom preserves absent decorations and bounds visible marks in screen space", () => {
  for (const project of [project_radius, project_stroke, project_dash]) {
    for (const zoom of [0.01, 1, 10]) assert.equal(project(0, zoom), 0);
    near(project(radius, 1), radius);
    assert.ok(project(radius, 0.01) > radius * 0.01);
    assert.ok(project(radius, 10) < radius * 10);
  }
  assert.ok(project_dash(stroke, 0.01) > project_stroke(stroke, 0.01));
});

Deno.test("hit expansion preserves visual bounds and anchors meet the painted perimeter", () => {
  const small = surface(8, 4);
  assert.ok(small.radius <= 2 && small.stroke <= 2);
  assert.ok(small.hit_width >= pointer_target && small.hit_height >= pointer_target);
  assert.ok(surface(8, 4, true).hit_width >= touch_target);
  const rectangle = anchor(120, 60, 1, -1);
  near(rectangle.x, 90);
  near(rectangle.y, 0);
  const ellipse = anchor(120, 60, -2, 1, true);
  near(((ellipse.x - 60) / 60) ** 2 + ((ellipse.y - 30) / 30) ** 2, 1);
  assert.ok(ellipse.x < 60 && ellipse.y > 30);
});
