#include "node_graph_emit.hpp"

#include <rmlui_visual/locale.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace rmlui_visual {
namespace {

void draw_diagnostics(LayerEmit &layer, const GraphScene &scene,
                      const NodeGraphPalette &pal, const CanvasView &view,
                      CanvasPoint size, const RenderOutput &out,
                      const std::vector<GraphBox> &labels) {
  constexpr double radius = design::base_length("--line-badge-s") / 2;
  constexpr double pitch = design::unit;
  if ((out.diagnostic_nodes.empty() && out.diagnostic_edges.empty()) ||
      size.x < 2 * radius || size.y < 2 * radius)
    return;

  // Rasterize clearance once per viewport, not one scene scan per symbol.
  // A node symbol can overlap its own rim, never a second card or other ink.
  const auto cols = static_cast<std::size_t>(std::ceil(size.x / pitch));
  const auto rows = static_cast<std::size_t>(std::ceil(size.y / pitch));
  std::vector<std::uint8_t> occupied(cols * rows);
  const double scale = view.scale_x;
  const double r = radius / scale;
  const double pad = radius + design::gap / 2;
  auto block = [&](const GraphBox &box, bool card = false) {
    const auto p = view.to_view({box.x, box.y});
    if (p.x - pad >= size.x || p.y - pad >= size.y ||
        p.x + box.w * scale + pad <= 0 || p.y + box.h * scale + pad <= 0)
      return;
    const auto x0 = static_cast<std::size_t>(std::max(0.0, p.x - pad) / pitch);
    const auto y0 = static_cast<std::size_t>(std::max(0.0, p.y - pad) / pitch);
    const auto x1 = static_cast<std::size_t>(
        std::ceil(std::min(size.x, p.x + box.w * scale + pad) / pitch));
    const auto y1 = static_cast<std::size_t>(
        std::ceil(std::min(size.y, p.y + box.h * scale + pad) / pitch));
    for (auto y = y0; y < y1; ++y) {
      for (auto x = x0; x < x1; ++x) {
        auto &cell = occupied[y * cols + x];
        cell = card && !cell ? 1 : 2;
      }
    }
  };
  for (const auto &n : scene.nodes) {
    if (out.node_primary_item.count(n.id))
      block({n.x, n.y, n.width, n.height}, true);
  }
  for (const auto &box : out.diagnostic_obstacles)
    block(box);
  for (const auto &box : labels)
    block(box);
  const auto &map = out.minimap;
  if (map.valid)
    block({view.origin.x + map.screen_x / scale,
           view.origin.y + map.screen_y / scale, map.screen_w / scale,
           map.screen_h / scale});

  auto paint = [&](double x, double y, GraphSeverity severity, bool node) {
    const auto p = view.to_view({x, y});
    if (p.x < radius || p.y < radius || p.x + radius > size.x ||
        p.y + radius > size.y)
      return;
    const auto col = static_cast<std::size_t>(p.x / pitch);
    const auto row = static_cast<std::size_t>(p.y / pitch);
    if (occupied[row * cols + col] != (node ? 1 : 0))
      return;
    const auto ink = graph_ink_color(pal, severity_color(pal, severity));
    constexpr float pen = static_cast<float>(design::stroke);
    if (severity == GraphSeverity::Error)
      layer.add_poly({{x, y - r}, {x + r, y}, {x, y + r}, {x - r, y}}, ink,
                     pal.canvas_bg, pen);
    else
      layer.add_poly({{x, y - r}, {x + r, y + r}, {x - r, y + r}}, ink,
                     pal.canvas_bg, pen);
    block({x - r, y - r, 2 * r, 2 * r});
  };
  for (const auto index : out.diagnostic_nodes) {
    const auto &n = scene.nodes[index];
    paint(n.x + n.width * 0.75, n.y - r + design::gap / (2 * scale),
          diagnostic_level(n.diagnostic_severity), true);
  }
  for (const auto &[p, severity] : out.diagnostic_edges)
    paint(p.x, p.y, severity, false);
}

} // namespace

std::vector<CanvasItem> build_decorations_layer(
    const Canvas &canvas, const GraphScene &scene, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, const GraphDetail &d, const CanvasView &view,
    CanvasPoint view_size, const WirePreviewState &wire,
    const MarqueeState &marquee, const std::vector<AlignmentGuideLine> &guides,
    const std::unordered_set<std::string> &selected_ids, bool allow_minimap,
    RenderOutput &out, std::size_t &seq) {
  const double scale = view.scale_x;
  const double u = d.dp;
  std::vector<CanvasItem> dec_items;
  LayerEmit d_lb(dec_items, seq, 'o');
  std::vector<GraphBox> labels;
  auto label_fits = [&](const GraphBox &box) {
    for (const GraphNode &node : scene.nodes) {
      if (box.overlaps(node.x, node.y, node.width, node.height, 2.0 * u) &&
          !is_node_hidden_by_collapsed_group(scene, node))
        return false;
    }
    for (const GraphGroup &group : scene.groups) {
      if (box.overlaps(group.x, group.y, group.width, group.header_height,
                       2.0 * u) &&
          !is_group_hidden_by_ancestor(scene, group.id))
        return false;
    }
    for (const GraphBox &other : labels) {
      if (box.overlaps(other.x, other.y, other.w, other.h, 2.0 * u))
        return false;
    }
    return true;
  };

  for (const GraphGuide &gd : scene.guides) {
    if (gd.kind == GraphGuideKind::ActivationBar ||
        is_guide_hidden_by_collapsed_group(scene, gd))
      continue;
    if (gd.kind == GraphGuideKind::InitialNode ||
        gd.kind == GraphGuideKind::FinalNode) {
      const bool initial = gd.kind == GraphGuideKind::InitialNode;
      const double radius = initial ? 8.0 : 10.0;
      const double trim = initial ? radius : radius + design::stroke;
      const double dx = gd.x2 - gd.x, dy = gd.y2 - gd.y;
      const double length = std::hypot(dx, dy);
      if (length > trim) {
        CanvasPoint from{gd.x, gd.y}, tip{gd.x2, gd.y2};
        CanvasPoint &end = initial ? from : tip;
        const double offset = (initial ? trim : -trim) / length;
        end.x += dx * offset;
        end.y += dy * offset;
        d_lb.add_line({from, tip}, pal.edge_default, scale_stroke(1.5f, scale));
        emit_end_marker(d_lb, from, tip, GraphMarker::OpenArrow,
                        pal.edge_default, pal.canvas_bg,
                        static_cast<float>(std::min(8.0 * u, length - trim)),
                        scale_stroke(1.6f, scale));
      }
      if (initial) {
        d_lb.add_ellipse_poly(gd.x, gd.y, radius, radius, 16u, pal.text_primary,
                              std::nullopt, 0.0f);
      } else {
        d_lb.add_ellipse_poly(gd.x2, gd.y2, radius, radius, 20u, pal.canvas_bg,
                              pal.text_primary, scale_stroke(1.6f, scale));
        d_lb.add_ellipse_poly(gd.x2, gd.y2, 5.5, 5.5, 16u, pal.text_primary,
                              std::nullopt, 0.0f);
      }
    } else if (gd.kind == GraphGuideKind::CommArrow) {
      const Color arrow = graph_ink_color(pal, pal.accent);
      d_lb.add_line({{gd.x, gd.y}, {gd.x2, gd.y2}}, arrow,
                    scale_stroke(1.5f, scale));
      emit_end_marker(d_lb, {gd.x, gd.y}, {gd.x2, gd.y2},
                      GraphMarker::FilledArrow, arrow, pal.canvas_bg,
                      static_cast<float>(7.0 * u));
      if (d.summary() && !gd.label.empty()) {
        const double mx = 0.5 * (gd.x + gd.x2);
        const double my = 0.5 * (gd.y + gd.y2);
        const double text = d.width(gd.label, d.body);
        const double w =
            std::min(design::card_max_width * u / 2, text + design::inset * u);
        const double h = d.body.line + design::gap * u;
        const double inner = w - 2 * design::gap * u;
        const GraphBox box{mx - w / 2, my - h - design::gap * u, w, h};
        if (!label_fits(box) || !d.readable(gd.label, inner, d.body, 3, text))
          continue;
        d_lb.add_rect(box.x, box.y, w, h, pal.edge_badge_bg,
                      pal.edge_badge_border,
                      scale_stroke(design::stroke, scale),
                      scale_radius(design::radius, scale));
        d_lb.add_text(box.x + design::gap * u, box.y + h / 2, inner, gd.label,
                      pal.text_primary, d.body, CanvasTextAlign::Center);
        labels.push_back(box);
      }
    }
  }

  for (const AlignmentGuideLine &ag : guides) {
    if (ag.vertical) {
      d_lb.add_line({{ag.coord, ag.span_a}, {ag.coord, ag.span_b}},
                    pal.alignment_guide, scale_stroke(1.2f, scale), false,
                    std::nullopt, scale_dash(4.0f, scale),
                    scale_dash(3.0f, scale));
    } else {
      d_lb.add_line({{ag.span_a, ag.coord}, {ag.span_b, ag.coord}},
                    pal.alignment_guide, scale_stroke(1.2f, scale), false,
                    std::nullopt, scale_dash(4.0f, scale),
                    scale_dash(3.0f, scale));
    }
  }

  for (const GraphNode &n : scene.nodes) {
    if (!d.summary())
      break;
    if (n.callout_badge.empty() || is_node_hidden_by_collapsed_group(scene, n))
      continue;
    const bool is_sel = selected_ids.count(n.id) > 0u;
    const bool is_alert = (n.callout_severity != GraphSeverity::Info);
    if (!is_alert && !is_sel)
      continue;
    if (!d.full() || n.width < 48.0 * u)
      continue;
    const Color sc =
        graph_ink_color(pal, severity_color(pal, n.callout_severity));
    const double h = d.body.line + 4.0 * u;
    const double w = std::min({n.width - 8.0 * u, 240.0 * u,
                               d.width(n.callout_badge, d.body) + 24.0 * u});
    if (!d.readable(n.callout_badge, w - 20.0 * u, d.body))
      continue;
    const bool top_port = has_top_port(n, opts);
    const GraphBox chip{n.x + n.width - w - 4.0 * u,
                        n.y - h - (top_port ? 12.0 : 4.0) * u, w, h};
    if (!label_fits(chip))
      continue;
    d_lb.add_rect(chip.x, chip.y, w, h, pal.edge_badge_bg, sc, 1.1f,
                  scale_radius(6.0f, scale));
    d_lb.add_ellipse_poly(chip.x + 9.0 * u, chip.y + h * 0.5, 2.8 * u, 2.8 * u,
                          10u, sc, std::nullopt, 0.0f);
    d_lb.add_text(chip.x + 15.0 * u, chip.y + h * 0.5, w - 20.0 * u,
                  n.callout_badge, pal.text_primary, d.body);
    labels.push_back(chip);
  }

  if (wire.active) {
    const auto curve = route_smooth_bezier(wire.start, wire.start_side,
                                           wire.end, wire.end_side);
    const Color wire_col = graph_ink_color(
        pal, wire.snap_invalid ? pal.red
                               : (wire.snap_valid ? pal.green : wire.color));
    const float dash = scale_dash(wire.snap_valid ? 0.0f : 6.0f, scale);
    const float gap = scale_dash(wire.snap_valid ? 0.0f : 3.5f, scale);
    d_lb.add_bezier(to_cp(curve[0]), to_cp(curve[1]), to_cp(curve[2]),
                    to_cp(curve[3]), pal.edge_casing, scale_stroke(4.6f, scale),
                    false);
    d_lb.add_bezier(to_cp(curve[0]), to_cp(curve[1]), to_cp(curve[2]),
                    to_cp(curve[3]), wire_col, scale_stroke(2.4f, scale), false,
                    std::nullopt, dash, gap);
    if (wire.snap_valid || wire.snap_invalid) {
      (void)d_lb.add_ellipse_poly(wire.end.x, wire.end.y, 10.5, 10.5, 18u,
                                  alpha_color(wire_col, 55), wire_col,
                                  scale_stroke(2.0f, scale));
    } else {
      (void)d_lb.add_ellipse_poly(wire.end.x, wire.end.y, 5.0, 5.0, 12u,
                                  wire_col, pal.edge_badge_bg,
                                  scale_stroke(1.5f, scale));
    }
  }

  if (marquee.active) {
    const double mx = std::min(marquee.a.x, marquee.b.x);
    const double my = std::min(marquee.a.y, marquee.b.y);
    const double mw = std::abs(marquee.b.x - marquee.a.x);
    const double mh = std::abs(marquee.b.y - marquee.a.y);
    if (mw > 2.0 && mh > 2.0) {
      d_lb.add_rect(mx, my, mw, mh, pal.marquee_fill, pal.marquee_border,
                    scale_stroke(1.3f, scale), scale_radius(3.0f, scale));
    }
  }

  // The same visibility decision owns the overlay, accessibility control, and
  // hit target.
  constexpr auto minimap_id = "o:minimap";
  out.item_to_target.erase(minimap_id);
  out.minimap = {};
  if (allow_minimap && view_size.x >= 440.0 && view_size.y >= 260.0) {
    const Rect wb = compute_graph_bounds(scene);
    const CanvasPoint start = view.to_view({wb.x, wb.y});
    const bool fits = start.x >= -0.5 && start.y >= -0.5 &&
                      start.x + wb.width * scale <= view_size.x + 0.5 &&
                      start.y + wb.height * scale <= view_size.y + 0.5;
    constexpr double mm_w = 144.0;
    constexpr double mm_h = 90.0;
    constexpr double margin = 12.0;
    const double right = view_size.x - mm_w - margin;
    const double bottom = view_size.y - mm_h - 48.0;
    const GraphBox corners[] = {{right, bottom, mm_w, mm_h},
                                {margin, bottom, mm_w, mm_h},
                                {right, margin, mm_w, mm_h},
                                {margin, margin, mm_w, mm_h}};
    const auto clear = [&](const GraphBox &overlay) {
      const auto covers = [&](double x, double y, double w, double h) {
        const auto p = view.to_view({x, y});
        return overlay.overlaps(p.x, p.y, w * scale, h * scale, design::gap);
      };
      for (const auto &id : out.selected_canvas_items) {
        const auto b = canvas.item_bounds(id);
        if (b && overlay.overlaps(b->x, b->y, b->width, b->height, design::gap))
          return false;
      }
      for (const auto &n : scene.nodes) {
        if (covers(n.x, n.y, n.width, n.height) &&
            !is_node_hidden_by_collapsed_group(scene, n))
          return false;
      }
      for (const auto &g : scene.groups) {
        // A timing lane reserves its label column, not a band.
        if (g.kind == GraphGroupKind::TimingLane)
          continue;
        const auto header = group_header_bounds(g);
        if (covers(g.x, g.y, header.width,
                   g.collapsed ? g.height : header.height) &&
            !is_group_hidden_by_ancestor(scene, g.id))
          return false;
      }
      for (const auto &guide : scene.guides) {
        if (guide.kind == GraphGuideKind::ActivationBar &&
            covers(guide.x, guide.y, guide.width, guide.height) &&
            !is_guide_hidden_by_collapsed_group(scene, guide))
          return false;
      }
      for (const auto *boxes : {&out.labels, &labels}) {
        for (const auto &label : *boxes) {
          if (covers(label.x, label.y, label.w, label.h))
            return false;
        }
      }
      return true;
    };
    const auto *corner =
        fits ? std::end(corners)
             : std::find_if(std::begin(corners), std::end(corners), clear);
    if (corner != std::end(corners)) {
      const double sx = corner->x, sy = corner->y;
      const double wx = view.origin.x + sx / scale;
      const double wy = view.origin.y + sy / scale;
      const double ww = mm_w / scale;
      const double wh = mm_h / scale;

      out.minimap = MinimapRect{true, sx, sy, mm_w, mm_h, wb};
      d_lb.add_rect(wx, wy, ww, wh, alpha_color(pal.card_alt_bg, 224),
                    alpha_color(pal.card_border, 235),
                    scale_stroke(1.1f, scale), scale_radius(7.0f, scale), true,
                    std::string(localize("Diagram Minimap")));
      dec_items.back().id = minimap_id;
      out.item_to_target.emplace(
          minimap_id, HitTarget{HitTarget::Kind::Minimap, "minimap", {}});

      const double pad_mm = 7.0 / scale;
      const double inner_w = std::max(1.0, ww - 2.0 * pad_mm);
      const double inner_h = std::max(1.0, wh - 2.0 * pad_mm);
      const double fit_s = std::min(inner_w / static_cast<double>(wb.width),
                                    inner_h / static_cast<double>(wb.height));
      const double ox =
          wx + pad_mm + 0.5 * (inner_w - static_cast<double>(wb.width) * fit_s);
      const double oy =
          wy + pad_mm +
          0.5 * (inner_h - static_cast<double>(wb.height) * fit_s);
      auto map_x = [&](double gx) {
        return ox + (gx - static_cast<double>(wb.x)) * fit_s;
      };
      auto map_y = [&](double gy) {
        return oy + (gy - static_cast<double>(wb.y)) * fit_s;
      };

      for (const GraphGroup &g : scene.groups) {
        if (is_group_hidden_by_ancestor(scene, g.id))
          continue;
        const Color rc = role_color(pal, g.color_role);
        d_lb.add_rect(
            map_x(g.x), map_y(g.y), std::max(2.0 / scale, g.width * fit_s),
            std::max(2.0 / scale, g.height * fit_s),
            alpha_color(rc, g.collapsed ? 140 : 34), alpha_color(rc, 95), 0.7f);
      }
      for (const GraphNode &n : scene.nodes) {
        if (is_node_hidden_by_collapsed_group(scene, n))
          continue;
        const Color rc = role_color(pal, n.color_role);
        const bool sel = selected_ids.count(n.id) > 0u;
        d_lb.add_rect(
            map_x(n.x), map_y(n.y), std::max(2.5 / scale, n.width * fit_s),
            std::max(2.0 / scale, n.height * fit_s),
            alpha_color(sel ? pal.card_selected_border : rc, sel ? 245 : 190),
            std::nullopt);
      }
      // Current viewport lens rectangle clamped inside minimap bounds.
      const double vw_world = view_size.x / scale;
      const double vh_world = view_size.y / scale;
      const double vx0 = std::clamp(map_x(view.origin.x), wx + 2.0 / scale,
                                    wx + ww - 6.0 / scale);
      const double vy0 = std::clamp(map_y(view.origin.y), wy + 2.0 / scale,
                                    wy + wh - 6.0 / scale);
      const double vx1 = std::clamp(map_x(view.origin.x + vw_world),
                                    vx0 + 4.0 / scale, wx + ww - 2.0 / scale);
      const double vy1 = std::clamp(map_y(view.origin.y + vh_world),
                                    vy0 + 4.0 / scale, wy + wh - 2.0 / scale);
      d_lb.add_rect(vx0, vy0, vx1 - vx0, vy1 - vy0, alpha_color(pal.accent, 34),
                    alpha_color(pal.accent, 215), 1.2f);
    }
  }

  draw_diagnostics(d_lb, scene, pal, view, view_size, out, labels);
  return dec_items;
}

} // namespace rmlui_visual
