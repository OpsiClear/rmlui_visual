#include "node_graph_emit.hpp"

#include <rmlui_visual/locale.hpp>

#include <algorithm>
#include <cmath>

namespace rmlui_visual {

GroupsLayerResult build_groups_layer(
    const GraphScene &scene, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, const GraphDetail &d, double scale,
    const std::unordered_set<std::string> &selected_ids,
    std::string_view hovered_id, RenderOutput &out, std::size_t &seq) {
  GroupsLayerResult res;
  const double u = d.dp;

  // 1. Groups layer (order 0): full-width draggable title bars, collapse
  // chevrons & count badges.
  const auto lane = std::find_if(
      scene.guides.begin(), scene.guides.end(), [](const GraphGuide &guide) {
        return guide.kind == GraphGuideKind::StateGuide;
      });
  constexpr double pen = design::stroke;
  constexpr double group_radius = 2 * design::radius + design::unit / 2;
  const double toggle_width = (design::pointer_target + design::gap) * u;
  res.header_boxes.reserve(scene.groups.size());
  LayerEmit g_lb(res.items, seq, 'g');

  // Below the header's own floor, a title may use the empty strip above the
  // members. It never covers a card or a nested group.
  auto title_band = [&](const GraphGroup &g, double header) {
    const double line = d.band_line(), room = line + design::stroke * u;
    if (header >= line || g.height < room)
      return header;
    const GraphBox band{g.x, g.y, g.width, room};
    if (!g.collapsed) {
      for (const auto &n : scene.nodes) {
        if (band.overlaps(n.x, n.y, n.width, n.height))
          return header;
      }
    }
    for (const auto &other : scene.groups) {
      if (other.y > g.y &&
          band.overlaps(other.x, other.y, other.width, other.height) &&
          !is_group_hidden_by_ancestor(scene, other.id))
        return header;
    }
    return line;
  };

  for (const GraphGroup &g : scene.groups) {
    if (is_group_hidden_by_ancestor(scene, g.id))
      continue;

    const bool is_grp_sel = selected_ids.count(g.id) > 0u;
    const bool is_grp_hov = (!hovered_id.empty() && hovered_id == g.id);
    const Color role_col = role_color(pal, g.color_role);
    const Color bg = g.collapsed
                         ? (is_grp_sel ? pal.card_selected_bg : pal.card_bg)
                         : alpha_color(mix_color(pal.group_bg, role_col,
                                                 pal.light ? 0.05 : 0.08),
                                       pal.light ? 172 : 185);
    const Color border =
        is_grp_sel ? pal.card_selected_border
        : is_grp_hov
            ? pal.card_hover_border
            : graph_ink_color(pal, mix_color(pal.group_border, role_col,
                                             g.collapsed ? 0.48 : 0.30));
    const Color header_fill =
        is_grp_sel ? pal.card_selected_bg : pal.group_header_bg;
    const float gsw = outline_stroke(is_grp_sel, is_grp_hov, scale);
    const double rim = gsw * u;

    // Routing obstacles are in model units; text fitting must never move a
    // route.
    const auto header = group_header_bounds(g);
    if (g.kind != GraphGroupKind::TimingLane)
      res.header_boxes.push_back(
          {header.x, header.y, header.width, header.height});
    if (g.kind == GraphGroupKind::Frame) {
      if (g.draggable)
        g_lb.next_hit('G', g.id);
      const std::string gid = g_lb.add_rect(
          g.x, g.y, g.width, g.height, bg, border, gsw, 0.0f, g.draggable,
          g.title, pal.card_selected_bg, pal.card_selected_border);
      if (!gid.empty() && g.draggable) {
        out.item_to_target.emplace(gid,
                                   HitTarget{HitTarget::Kind::Group, g.id, {}});
      }
      const double required = d.body.line + 2 * pen * u;
      const double tab_h =
          std::min(g.height, std::clamp(required, double(header.height),
                                        header.height + design::gap));
      const double pad = d.layout.padding;
      if (tab_h < d.band_line() || g.width <= 2 * pad || g.title.empty())
        continue;
      const GraphFont &font = tab_h >= required ? d.body : d.small;
      std::string tagged;
      if (d.full() && !g.tag.empty())
        tagged = g.tag + " " + g.title;
      const auto &label = tagged.empty() ? g.title : tagged;
      const double label_w = d.width(label, font);
      const double w =
          std::min(g.width, std::max(double(header.width), label_w + 2 * pad));
      const double tw = w - 2 * pad;
      const int minimum = tab_h < required && !d.full() ? 4 : 3;
      if (!d.readable(g.title, tw, font, minimum,
                      tagged.empty() ? label_w : -1))
        continue;
      if (w > header.width || tab_h > header.height)
        out.labels.push_back(
            res.placed_edge_labels.emplace_back(GraphBox{g.x, g.y, w, tab_h}));
      if (d.compact()) {
        // The frame owns the perimeter, including any sides reached by a
        // full-width or shallow tab.
        const float rule = scale_stroke(pen, scale);
        const bool side = g.width - w > rim + rule * u / 2;
        const bool base = g.height - tab_h > rim + rule * u / 2;
        const double left = g.x + rim, top = g.y + rim;
        const double right = g.x + (side ? w : g.width - rim);
        const double bottom = g.y + (base ? tab_h : g.height - rim);
        const CanvasPoint a{
            right, bottom - std::min(2 * design::gap, (bottom - top) / 2)};
        const CanvasPoint b{right - design::inset, bottom};
        g_lb.add_poly({{left, top}, {right, top}, a, b, {left, bottom}},
                      header_fill, std::nullopt);
        std::vector<CanvasPoint> seam;
        seam.reserve(4);
        if (side)
          seam.push_back({right, top});
        seam.push_back(a);
        seam.push_back(b);
        if (base)
          seam.push_back({left, bottom});
        g_lb.add_line(std::move(seam), border, rule);
      }
      const auto &caption = label_w <= tw ? label : g.title;
      own_label(out, g.id, LabelLayer::Groups,
                g_lb.add_text(g.x + pad, g.y + tab_h * 0.5, tw, caption,
                              pal.text_primary, font));
    } else if (g.kind == GraphGroupKind::TimingLane) {
      g_lb.add_rect(g.x, g.y, g.width, g.height, bg, border, gsw,
                    scale_radius(design::inset / 2, scale));
      const double column =
          lane == scene.guides.end()
              ? g.width * 0.28
              : std::clamp(lane->x - lane->width - g.x, 0.0, g.width);
      const double pad = d.layout.padding;
      if (const auto *font =
              d.fit_title(g.title, column - 2 * pad, g.height, true).font) {
        out.labels.push_back(res.placed_edge_labels.emplace_back(
            GraphBox{g.x, g.y, column, g.height}));
        if (d.compact()) {
          g_lb.add_line(
              {{g.x + column, g.y + rim}, {g.x + column, g.y + g.height - rim}},
              pal.card_rule, scale_stroke(1.1f, scale));
        }
        own_label(out, g.id, LabelLayer::Groups,
                  g_lb.add_text(g.x + pad, g.y + g.height * 0.5,
                                column - 2.0 * pad, g.title, pal.text_primary,
                                *font));
      }
    } else {
      const float rad_dp = scale_radius(group_radius, scale);
      if (g.collapsed && d.summary()) {
        const double deck_inset = std::min(design::inset, g.width * 0.06);
        g_lb.add_rect(g.x + deck_inset, g.y + g.height - design::gap / 2,
                      g.width - 2 * deck_inset, 1.5 * design::gap,
                      pal.card_alt_bg, pal.card_border,
                      scale_stroke(pen, scale),
                      scale_radius(design::radius, scale));
        emit_node_shadow(g_lb, g.x, g.y, g.width, g.height, group_radius, pal,
                         scale, opts.show_shadows);
      }
      if (g.collapsed && g.draggable)
        g_lb.next_hit('B', g.id);
      const std::string body_id = g_lb.add_rect(
          g.x, g.y, g.width, g.height, bg,
          g.dashed_border ? std::nullopt : std::optional<Color>{border}, gsw,
          rad_dp, g.collapsed && g.draggable, g.title, pal.card_selected_bg,
          pal.card_selected_border);
      if (g.collapsed && g.draggable && !body_id.empty()) {
        out.item_to_target.emplace(body_id,
                                   HitTarget{HitTarget::Kind::Group, g.id, {}});
        if (is_grp_sel)
          out.selected_canvas_items.push_back(body_id);
      }
      if (g.dashed_border) {
        const double corner =
            std::min({2 * design::radius, g.width / 2, g.height / 2});
        g_lb.add_line({{g.x + corner, g.y},
                       {g.x + g.width - corner, g.y},
                       {g.x + g.width, g.y + corner},
                       {g.x + g.width, g.y + g.height - corner},
                       {g.x + g.width - corner, g.y + g.height},
                       {g.x + corner, g.y + g.height},
                       {g.x, g.y + g.height - corner},
                       {g.x, g.y + corner},
                       {g.x + corner, g.y}},
                      border, gsw, false, std::nullopt, scale_dash(5.0f, scale),
                      scale_dash(4.0f, scale));
      }

      if (g.draggable && header.height > 0.0f) {
        g_lb.next_hit('G', g.id);
        const std::string hit = g_lb.add_rect(
            g.x, g.y, g.width, header.height, std::nullopt, std::nullopt, 0.0f,
            0.0f, true,
            localize("{group} group header", {{"group", g.title}}));
        out.item_to_target.emplace(hit,
                                   HitTarget{HitTarget::Kind::Group, g.id, {}});
      }
      const double hdr_h = title_band(g, header.height);
      double left = g.x + d.layout.padding;
      double right = g.x + g.width - d.layout.padding;
      const auto heading = d.fit_title(g.title, right - left, hdr_h, true);
      const auto *font = heading.font;
      const double title_w = heading.advance;
      const bool toggle =
          d.summary() && g.collapsible &&
          hdr_h >= (design::pointer_target + 2 * pen) * u &&
          right - left >= toggle_width &&
          (!font || d.readable(g.title, right - left - toggle_width, *font,
                               d.full() ? 3 : 4, title_w));
      if (!font && !toggle)
        continue;
      if (font && hdr_h > header.height)
        out.labels.push_back(res.placed_edge_labels.emplace_back(
            GraphBox{g.x, g.y, g.width, hdr_h}));
      const double mid = g.y + hdr_h / 2;
      // A boundary that offers no interaction is plain notation, as on the web.
      if (font && g.kind == GraphGroupKind::Boundary && !g.draggable &&
          !g.collapsible && !g.collapsed) {
        own_label(out, g.id, LabelLayer::Groups,
                  g_lb.add_text(left, mid, right - left, g.title,
                                pal.text_primary, *font,
                                CanvasTextAlign::Center));
        continue;
      }
      const double sub_h = g.height - hdr_h;
      const bool sub = font && g.collapsed && d.summary() &&
                       sub_h >= d.body.line + design::gap * u;
      if (d.compact()) {
        if (!g.collapsed || sub) {
          const float rule = scale_stroke(pen, scale);
          const bool seam = g.height - hdr_h > rim + rule * u / 2;
          const double bottom = seam ? hdr_h : g.height - rim;
          g_lb.add_rect(
              g.x + rim, g.y + rim, g.width - 2 * rim, bottom - rim,
              header_fill, std::nullopt, 0.0f,
              std::max(0.0f, scale_radius(2 * design::radius, scale) - gsw));
          if (seam) {
            g_lb.add_rect(g.x + rim, mid, g.width - 2 * rim, hdr_h / 2,
                          header_fill, std::nullopt);
            g_lb.add_line(
                {{g.x + rim, g.y + hdr_h}, {g.x + g.width - rim, g.y + hdr_h}},
                pal.card_rule, rule);
          }
        }
        g_lb.add_rect(g.x + std::max(design::gap, rim), g.y + hdr_h * 0.2,
                      design::unit - pen, hdr_h * 0.6,
                      graph_ink_color(pal, role_col), std::nullopt, 0.0f,
                      scale_radius(design::unit / 2, scale));
      }
      if (toggle) {
        g_lb.next_hit('T', g.id);
        const std::string id =
            draw_toggle(g_lb, d, pal, right, mid, g.collapsed, g.title);
        out.item_to_target.emplace(
            id, HitTarget{HitTarget::Kind::GroupToggle, g.id, {}});
        right -= toggle_width;
      }
      if (!font)
        continue;
      if (d.full() || sub) {
        const double grip_width = (design::inset + design::gap / 2) * u;
        if (d.full() && opts.allow_group_drag && g.draggable &&
            right - left - title_w >= grip_width) {
          const Color grip =
              is_grp_hov || is_grp_sel ? pal.text_primary : pal.text_muted;
          for (int col = 0; col < 2; ++col) {
            for (int row = -1; row <= 1; ++row) {
              g_lb.add_rect(left + col * design::unit * u,
                            mid + (row * design::unit - pen) * u, 2 * pen * u,
                            2 * pen * u, grip, std::nullopt);
            }
          }
          left += grip_width;
        }
        const double spare = right - left - title_w;
        const bool count = d.full() && hdr_h >= d.body.line + design::gap * u &&
                           spare > 3 * design::gap * u;
        if (count || sub) {
          const auto members = group_descendant_nodes(scene, g.id).size();
          auto text = members || sub ? std::to_string(members) : std::string{};
          if (count && members > 0)
            right -= draw_badge(g_lb, d, pal, text, right, mid, spare);
          if (sub) {
            text = localize(members == 1 ? message("{count} item collapsed")
                                         : message("{count} items collapsed"),
                            {{"count", text}});
            const double width = g.width - 2 * d.layout.padding;
            if (d.readable(text, width, d.body))
              g_lb.add_text(g.x + d.layout.padding, g.y + hdr_h + sub_h / 2,
                            width, text, pal.text_secondary, d.body);
          }
        }
      }
      if (d.full() && !g.tag.empty()) {
        const auto tagged = format_eyebrow_label(g.tag) + " · " + g.title;
        if (d.width(tagged, *font) <= right - left) {
          own_label(out, g.id, LabelLayer::Groups,
                    g_lb.add_text(left, mid, right - left, tagged,
                                  pal.text_primary, *font));
          continue;
        }
      }
      own_label(out, g.id, LabelLayer::Groups,
                g_lb.add_text(left, mid, right - left, g.title,
                              pal.text_primary, *font));
    }
  }
  return res;
}

GuidesLayerResult build_guides_layer(
    const GraphScene &scene,
    const std::unordered_map<std::string_view, const GraphNode *> &node_id_set,
    const NodeGraphPalette &pal, const GraphDetail &d, double scale,
    const std::vector<std::array<double, 4>> &group_hdr_boxes,
    RenderOutput &out, std::size_t &seq) {
  GuidesLayerResult res;
  const double u = d.dp;

  // 2. Guides layer (order 10)
  LayerEmit u_lb(res.items, seq, 'u');
  for (std::size_t i = 0; i < scene.guides.size(); ++i) {
    const auto &gd = scene.guides[i];
    const bool attached = !gd.node_id.empty() && node_id_set.count(gd.node_id);
    if (!attached && is_guide_hidden_by_collapsed_group(scene, gd))
      continue;
    if (gd.kind == GraphGuideKind::Lifeline) {
      u_lb.add_line({{gd.x, gd.y}, {gd.x2, gd.y2}}, pal.guide_line,
                    scale_stroke(1.3f, scale), false, std::nullopt,
                    scale_dash(5.0f, scale), scale_dash(4.0f, scale));
    } else if (gd.kind == GraphGuideKind::StateGuide) {
      u_lb.add_line({{gd.x, gd.y}, {gd.x2, gd.y2}}, pal.guide_line,
                    scale_stroke(1.0f, scale));
      const double width = (gd.width > 0.0 ? gd.width : 148.0) - 14.0;
      if (d.compact() && (gd.height <= 0.0 || gd.height >= d.body.line) &&
          d.readable(gd.label, width, d.body)) {
        u_lb.add_text(gd.x - width - 10.0, gd.y, width, gd.label,
                      pal.text_secondary, d.body, CanvasTextAlign::Right);
        const double ink = std::min(width, d.width(gd.label, d.body));
        out.labels.push_back({gd.x - 10.0 - ink, gd.y - d.body.line / 2, ink,
                              d.body.line});
      }
    } else if (gd.kind == GraphGuideKind::TimeTick) {
      // Grid lines continue between panels, never through their headings.
      const float stroke = scale_stroke(1.0f, scale);
      if (gd.x == gd.x2 && !group_hdr_boxes.empty()) {
        double y = std::min(gd.y, gd.y2);
        const double end = std::max(gd.y, gd.y2);
        for (const auto &[x, top, w, h] : group_hdr_boxes) {
          if (top >= end)
            break;
          if (gd.x < x || gd.x > x + w || top + h <= y || h <= 0)
            continue;
          if (y < top)
            u_lb.add_line({{gd.x, y}, {gd.x, top}}, pal.guide_line, stroke);
          y = top + h;
        }
        if (y < end)
          u_lb.add_line({{gd.x, y}, {gd.x, end}}, pal.guide_line, stroke);
      } else {
        u_lb.add_line({{gd.x, gd.y}, {gd.x2, gd.y2}}, pal.guide_line, stroke);
      }
      if (!d.compact() || gd.label.empty())
        continue;
      const double width = d.width(gd.label, d.body);
      if (width > 148.0)
        continue;
      const GraphBox tick{gd.x2 - width * 0.5,
                          gd.y2 + d.layout.line_height * 0.5, width,
                          d.layout.line_height};
      if (std::any_of(res.tick_labels.begin(), res.tick_labels.end(),
                      [&](const GraphBox &placed) {
                        return placed.overlaps(tick.x, tick.y, tick.w, tick.h,
                                               design::gap * u);
                      }))
        continue;
      u_lb.add_text(tick.x, tick.y + tick.h * 0.5, tick.w, gd.label,
                    pal.text_secondary, d.body, CanvasTextAlign::Center);
      res.tick_labels.push_back(tick);
      out.labels.push_back(tick);
    } else if (gd.kind == GraphGuideKind::TimeAxis) {
      u_lb.add_line({{gd.x, gd.y}, {gd.x2, gd.y2}}, pal.edge_default,
                    scale_stroke(1.5f, scale));
      emit_end_marker(u_lb, {gd.x, gd.y}, {gd.x2, gd.y2},
                      GraphMarker::OpenArrow, pal.edge_default, pal.canvas_bg,
                      static_cast<float>(8.0 * u));
      if (d.compact() && d.readable(gd.label, 148.0, d.body)) {
        u_lb.add_text(gd.x2 + 8.0, gd.y2, 148.0, gd.label, pal.text_secondary,
                      d.body);
        out.labels.push_back({gd.x2 + 8.0, gd.y2 - d.body.line / 2,
                              std::min(148.0, d.width(gd.label, d.body)),
                              d.body.line});
      }
    } else if (gd.kind == GraphGuideKind::ActivationBar) {
      const bool chart = gd.color_role != GraphColorRole::Neutral;
      const Color fill =
          chart ? graph_ink_color(pal, role_color(pal, gd.color_role))
                : pal.card_header_tint;
      const Color stroke =
          chart ? mix_color(fill, pal.text_primary, 0.20) : pal.edge_default;
      if (attached)
        u_lb.next_hit('I', std::to_string(i) + ":" + gd.node_id);
      const double pixel = attached ? u / d.ratio : 0.0;
      const auto id = u_lb.add_rect(gd.x, gd.y, std::max(gd.width, pixel),
                                    std::max(gd.height, pixel), fill, stroke,
                                    scale_stroke(1.2f, scale),
                                    scale_radius(2.0f, scale), attached);
      if (attached)
        out.item_to_target.emplace(
            id, HitTarget{HitTarget::Kind::Guide, gd.node_id, {}, i});
    }
  }
  return res;
}

} // namespace rmlui_visual
