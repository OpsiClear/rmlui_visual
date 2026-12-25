#include "node_graph_emit.hpp"

#include <rmlui_visual/font_advances.hpp>
#include <rmlui_visual/locale.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace rmlui_visual {
namespace {

void draw_node_ports(LayerEmit &lb, const GraphNode &n, const GraphScene &scene,
                     const NodeGraphPalette &pal, const NodeGraphOptions &opts,
                     const GraphDetail &d, std::string_view hovered_port_node,
                     std::string_view hovered_port_id, bool dimmed,
                     RenderOutput &out) {
  if (!opts.show_ports)
    return;
  const double u = d.dp;
  double last_button_y = -std::numeric_limits<double>::infinity();
  for (const GraphPort &port : n.ports) {
    const GraphPoint p = port_world_position(n, port);
    const bool hovered =
        hovered_port_node == n.id && hovered_port_id == port.id;
    const Color ink = graph_ink_color(
        pal, port.custom_color.value_or(role_color(pal, port.color_role)));
    const Color ring = pal.port_ring;
    const Color fill = port.connected ? ink : pal.card_bg;
    const double radius = (hovered ? 7.2 : d.summary() ? 5.4 : 3.0) * u;
    const bool visible = d.compact() || hovered;
    if (hovered) {
      lb.add_ellipse_poly(p.x, p.y, radius + 3.6 * u, radius + 3.6 * u, 16u,
                          alpha_color(ink, 255 / 4), ink, 1.4f);
    }
    if (visible && d.summary()) {
      lb.add_ellipse_poly(p.x, p.y, radius + 1.6 * u, radius + 1.6 * u, 16u,
                          ring, std::nullopt, 0.0f);
    }
    const auto &name = port.name.empty() ? port.id : port.name;
    const std::string pid = lb.add_ellipse_poly(
        p.x, p.y, radius, radius, 16u, visible ? fill : alpha_color(fill, 0),
        visible ? ink : alpha_color(ink, 0), hovered ? 2.1f : 1.5f, true,
        n.title + " · " + name);
    out.item_to_target.emplace(pid,
                               HitTarget{HitTarget::Kind::Port, n.id, port.id});
    if (!opts.show_port_add_cue || port.kind == GraphPortKind::Input)
      continue;
    if (hovered) {
      const Color cue = port.connected ? ring : ink;
      lb.add_line({{p.x - 2.6 * u, p.y}, {p.x + 2.6 * u, p.y}}, cue, 1.4f);
      lb.add_line({{p.x, p.y - 2.6 * u}, {p.x, p.y + 2.6 * u}}, cue, 1.4f);
    } else if (d.full() && !port.connected &&
               port.kind == GraphPortKind::Output &&
               n.style == NodeCardStyle::WorkflowCard &&
               port.side == GraphPortSide::Right && !dimmed &&
               std::abs(p.y - last_button_y) >= design::pointer_target * u) {
      const double x = p.x + (design::inset + 1.5 * design::gap) * u;
      const double target = design::pointer_target * u;
      const GraphBox button{x, p.y - target / 2, target, target};
      if (std::any_of(scene.nodes.begin(), scene.nodes.end(),
                      [&](const GraphNode &other) {
                        return button.overlaps(other.x, other.y, other.width,
                                               other.height, design::gap * u) &&
                               !is_node_hidden_by_collapsed_group(scene, other);
                      }))
        continue;
      const Color stub =
          graph_ink_color(pal, mix_color(pal.text_muted, ink, 0.40));
      lb.add_line({{p.x + radius + u, p.y}, {x, p.y}}, stub, 1.2f);
      const std::string add_id = lb.add_rect(
          button.x, button.y, button.w, button.h, pal.card_bg, stub, 1.1f,
          design::radius, true,
          localize("{node} · add connection from {port}",
                   {{"node", n.title}, {"port", name}}),
          pal.card_selected_bg, pal.card_selected_border);
      out.item_to_target.emplace(
          add_id, HitTarget{HitTarget::Kind::Port, n.id, port.id});
      const double cx = x + target / 2;
      lb.add_line({{cx - 4.0 * u, p.y}, {cx + 4.0 * u, p.y}}, stub, 1.4f);
      lb.add_line({{cx, p.y - 4.0 * u}, {cx, p.y + 4.0 * u}}, stub, 1.4f);
      last_button_y = p.y;
    }
  }
}

// Socket labels can use vacant space but must never displace planned rows or
// move anchors.
void draw_port_labels(LayerEmit &lb, const GraphDetail &d, const GraphNode &n,
                      const GraphBox &band, Color ink) {
  if (band.h < d.body.line)
    return;
  double left_bottom = band.y, right_bottom = band.y;
  const double width =
      design::track_grid(band.w, 2, 0, design::gap * d.dp).extent;
  for (const GraphPort &port : n.ports) {
    const bool left = port.side == GraphPortSide::Left;
    if ((!left && port.side != GraphPortSide::Right) || port.name.empty())
      continue;
    const double cy = port_world_position(n, port).y;
    double &bottom = left ? left_bottom : right_bottom;
    if (cy - d.body.line * 0.5 < bottom ||
        cy + d.body.line * 0.5 > band.y + band.h ||
        !d.readable(port.name, width, d.body))
      continue;
    lb.add_text(left ? band.x : band.x + band.w - width, cy, width, port.name,
                ink, d.body,
                left ? CanvasTextAlign::Left : CanvasTextAlign::Right);
    bottom = cy + d.body.line * 0.5;
  }
}

bool prepare_row(GraphDetail &d, const GraphRow &row, double width, bool pill) {
  if (row.key.empty() && row.value.empty())
    return false;
  const double key = d.width(row.key, d.body);
  const double value = d.width(row.value, d.body);
  const double pad =
      pill && value > 0 &&
              design::metric_width(key, value) + 2 * design::gap <= width
          ? design::gap
          : 0.0;
  const auto cells = design::metric(width - 2 * pad, key, value);
  // A metric is atomic; only ordinary single-column prose may elide.
  if (!row.value.empty()) {
    if (key > cells.label_width || value > cells.value_width)
      return false;
  } else if (!d.readable(row.key, cells.label_width, d.body, 3, key)) {
    return false;
  }
  d.rows.push_back({&row, cells, pad});
  return true;
}

void draw_row(LayerEmit &lb, const GraphDetail &d, const NodeGraphPalette &pal,
              const GraphRowInk &ink, const GraphBox &box,
              CanvasTextAlign align, bool dimmed) {
  const auto &row = *ink.row;
  const double cy = box.y + box.h / 2;
  const Color text = dimmed ? pal.text_quiet : pal.text_primary;
  const Color value =
      dimmed || row.color_role == GraphColorRole::Neutral
          ? text
          : graph_text_color(
                pal, mix_color(text, role_color(pal, row.color_role), 0.22));
  if (ink.pad > 0) {
    const double border = design::stroke * d.dp;
    lb.add_rect(box.x, box.y + border, box.w, box.h - 2 * border,
                pal.card_alt_bg, pal.card_rule, design::stroke,
                scale_radius(design::radius, d.scale));
  }
  const double left = box.x + ink.pad;
  const Color label = dimmed               ? pal.text_quiet
                      : !row.value.empty() ? pal.text_secondary
                      : row.color_role != GraphColorRole::Neutral ? value
                      : row.section == 2 ? pal.text_link
                                         : pal.text_secondary;
  lb.add_text(left, cy, ink.cells.label_width, row.key, label, d.body,
              row.value.empty() ? align : CanvasTextAlign::Left);
  lb.add_text(left + ink.cells.value_left, cy, ink.cells.value_width, row.value,
              value, d.body, CanvasTextAlign::Right);
}

enum class CardLayout { Title, Flat, Sections };

// Return whether the full heading is visible, so a tab cannot outlive its
// owner's identity.
bool draw_card_content(LayerEmit &lb, GraphDetail &d, const GraphNode &n,
                       const NodeGraphPalette &pal,
                       const NodeGraphOptions &opts, GraphBox box,
                       CardLayout layout, CanvasTextAlign align, double rim,
                       Color accent, bool dimmed, std::string &toggle_id) {
  const double u = d.dp;
  const bool workflow = n.style == NodeCardStyle::WorkflowCard;
  const bool rail = n.style == NodeCardStyle::SystemBox && n.rows.empty() &&
                    d.compact() && box.w >= design::inset + design::unit &&
                    box.h >= design::inset * u;
  double inset_top = 0.0, inset_bottom = 0.0;
  bool side_ports = false;
  if (opts.show_ports && d.compact()) {
    const double inset = (d.summary() ? design::inset : design::gap) * u / 2;
    for (const auto &port : n.ports) {
      if (port.side == GraphPortSide::Top)
        inset_top = inset;
      else if (port.side == GraphPortSide::Bottom)
        inset_bottom = inset;
      else
        side_ports = true;
    }
  }
  const double pad_x =
      side_ports ? std::max(d.layout.padding,
                            design::inset * u * (d.summary() ? 1 : 0.5))
                 : d.layout.padding;
  const double rail_width = rail ? design::unit : 0;
  double left = box.x + pad_x + rail_width;
  double width = box.w - 2 * pad_x - rail_width;
  const double height = box.h - inset_top - inset_bottom;
  const double bottom = box.y + box.h - inset_bottom;
  // At summary zoom the compact name can borrow the card inset, but never
  // socket clearance.
  const bool sections = layout == CardLayout::Sections;
  const bool summary_card =
      sections && d.summary() && !d.full() && n.style != NodeCardStyle::PartBox;
  const bool flexible =
      !side_ports && (rail || summary_card ||
                      (d.compact() && n.style == NodeCardStyle::LifelineBox));
  const double tight_pad = std::max(design::gap, 2 * design::stroke * u);
  const double tight_width = flexible ? box.w - 2 * tight_pad : width;
  auto heading =
      d.fit_title(n.title, width, height, false, n.compact_title, tight_width);
  const bool tighten = heading.font == &d.small && tight_width > width &&
                       heading.advance > width;
  if (tighten) {
    left = box.x + tight_pad;
    width = tight_width;
  }
  const double target = design::pointer_target * u;
  const double toggle_width = target + design::gap * u;
  const double beside_width = width - toggle_width;
  bool toggle = layout != CardLayout::Title && n.collapsible &&
                !n.rows.empty() && d.summary() && beside_width > 0;
  if (toggle && heading.advance > beside_width) {
    // An optional collapse control must not demote a complete title. Keep the
    // way back out when collapsed.
    toggle = n.collapsed || heading.advance > width;
    if (toggle) {
      const auto beside =
          d.fit_title(n.title, beside_width, height, false, n.compact_title);
      toggle = beside.font != nullptr;
      if (toggle)
        heading = beside;
    }
  }
  const auto *title = heading.font;
  const double title_width = heading.advance;
  if (rail && !tighten) {
    const double pad = std::min(design::inset - design::unit / 2, box.h * 0.16);
    lb.add_rect(box.x + std::max(design::gap, rim), box.y + pad,
                design::unit - design::stroke, box.h - 2 * pad, accent,
                std::nullopt, 0.0f, scale_radius(design::unit / 2, d.scale));
  }
  if (!title)
    return false;

  // A readable prefix can own a summary, but not a competing tag or badge.
  const bool complete = title_width <= width;
  const bool support = layout != CardLayout::Title && (complete || d.summary());
  const bool metadata = support && complete && d.summary() &&
                        title == (d.full() ? &d.title : &d.small) &&
                        heading.text == n.title;
  std::string_view subtitle;
  if (support && !n.subtitle.empty()) {
    for (const auto *candidate : {&n.subtitle, &n.compact_subtitle}) {
      if (candidate->empty())
        continue;
      const double advance = d.width(*candidate, d.body);
      if (advance <= width &&
          d.readable(*candidate, width, d.body, 3, advance)) {
        subtitle = *candidate;
        break;
      }
    }
  }
  const int total =
      support && !n.collapsed ? static_cast<int>(n.rows.size()) : 0;
  const int cap =
      static_cast<int>(opts.forced_lod.value_or(GraphZoomLod::Detail));
  const bool can_tag = metadata && n.style != NodeCardStyle::PackageFolder &&
                       n.style != NodeCardStyle::Frame && !n.header_tag.empty();
  double spare_width = width - title_width;
  std::string tag;
  double tag_width = 0;
  if (can_tag && (!toggle || spare_width >= toggle_width)) {
    tag = format_eyebrow_label(n.header_tag);
    tag_width = d.width(tag, d.body);
    if (tag_width > (toggle ? beside_width : width))
      tag.clear();
  }

  const double fallback = title == &d.title ? 0 : title->line;
  auto plan = design::plan_card(d.scale, width, height, total, !tag.empty(),
                                !subtitle.empty(), sections, 0, cap, fallback);
  if (!plan.show_title) {
    // A tight authored box may fit the chosen ink but not the continuous line
    // envelope.
    plan = design::plan_card(d.scale, width, height, 0, false, false, false, 0,
                             1, title->line);
    if (!plan.show_title)
      return false;
  }
  d.rows.clear();
  int split_after = 0;
  for (const auto &row : n.rows) {
    const int count = static_cast<int>(d.rows.size());
    if (count >= plan.capacity)
      break;
    if (!prepare_row(d, row, width, workflow && d.full()))
      continue;
    if (sections && count && !split_after &&
        row.section != d.rows[count - 1].row->section)
      split_after = count;
  }
  const int count = static_cast<int>(d.rows.size());
  if (count < plan.capacity || split_after) {
    plan = design::plan_card(d.scale, width, height, count, !tag.empty(),
                             !subtitle.empty(), sections, split_after, cap,
                             fallback);
  }

  const double line = plan.line_height;
  const double gap = plan.section_gap;
  const double top = box.y + inset_top + plan.top;
  const double head_h = plan.title_height + (plan.show_tag ? line : 0);
  const double title_cy = top + head_h - plan.title_height / 2;
  const double head_cy = top + head_h / 2;
  const Color primary = dimmed ? pal.text_quiet : pal.text_primary;
  const Color secondary = dimmed ? pal.text_quiet : pal.text_secondary;
  const double rule_y = top + head_h + gap * 0.5;

  const double pen = design::stroke;
  auto divider = [&](double y) {
    lb.add_line({{box.x + rim, y}, {box.x + box.w - rim, y}}, pal.card_rule,
                scale_stroke(pen, d.scale));
  };
  if (gap > 0) {
    if (!n.tint_surface && (workflow || n.style == NodeCardStyle::SystemBox ||
                            n.style == NodeCardStyle::LifelineBox)) {
      const Color tint = pal.card_header_tint;
      const double h = rule_y - box.y;
      const double radius =
          2 * design::radius + (workflow ? design::unit / 2 : 0);
      lb.add_rect(box.x + rim, box.y + rim, box.w - 2 * rim, h - rim, tint,
                  std::nullopt, 0.0f,
                  std::max(0.0f, scale_radius(radius, d.scale) -
                                     static_cast<float>(rim * d.scale)));
      lb.add_rect(box.x + rim, box.y + h / 2, box.w - 2 * rim, h / 2, tint,
                  std::nullopt);
    }
    divider(rule_y);
  }

  double right = left + width;
  const double half = target / 2 + pen * u;
  const double toggle_top = box.y + inset_top + half;
  const double toggle_bottom = (gap > 0 ? rule_y : bottom) - half;
  if (toggle && toggle_top <= toggle_bottom) {
    lb.next_hit('C', n.id);
    toggle_id = draw_toggle(lb, d, pal, right,
                            std::clamp(head_cy, toggle_top, toggle_bottom),
                            n.collapsed, n.title);
    right -= toggle_width;
    spare_width -= toggle_width;
  }
  const double tag_right = right;
  double tx = left;
  const double icon_size = design::line_box(design::title) * u;
  const double icon_width = icon_size + 2 * design::gap * u;
  if (workflow && d.full() && head_h >= icon_size && d.body.line <= icon_size &&
      spare_width >= icon_width &&
      (!plan.show_tag || tag_width <= right - left - icon_width)) {
    const auto mono = make_node_monogram(n.header_tag, n.title);
    if (d.width(mono, d.body) <= icon_size - 2 * pen * u) {
      lb.add_rect(left, head_cy - icon_size / 2, icon_size, icon_size,
                  dimmed ? pal.card_alt_bg : tint_surface_color(pal, accent),
                  std::nullopt, 0.0f, design::inset / 2);
      lb.add_text(left, head_cy, icon_size, mono, primary, d.body,
                  CanvasTextAlign::Center);
      tx += icon_width;
      spare_width -= icon_width;
    }
  }
  if (d.full() && n.execution_state != NodeExecutionState::Idle &&
      spare_width >= design::body * u) {
    lb.add_ellipse_poly(
        right - design::gap * u, title_cy, 3.6 * u, 3.6 * u, 12u,
        graph_ink_color(pal, execution_color(pal, n.execution_state)),
        pal.card_bg, design::stroke);
    right -= design::body * u;
    spare_width -= design::body * u;
  }
  const bool centered = align == CanvasTextAlign::Center;
  const double trailing = centered ? spare_width / 2 : spare_width;
  if (metadata && d.full() && !n.badge.empty() &&
      plan.title_height >= d.body.line + 2 * pen * u) {
    const double used =
        draw_badge(lb, d, pal, n.badge, right, title_cy, trailing, dimmed);
    if (!centered)
      right -= used;
  } else if (metadata && n.stacked && n.badge.empty() && d.summary() &&
             (n.style != NodeCardStyle::PackageFolder ||
              design::folder_tab_height * d.scale >= design::body) &&
             trailing >= (design::inset + design::gap) * u) {
    // Explicit stacks use only spare header ink, never a second card outside
    // the hit box.
    const double r = design::inset * u / 2, x = right - r, y = title_cy;
    const float weight = scale_stroke(pen, d.scale);
    lb.add_line({{x - r, y - r / 2},
                 {x, y - r},
                 {x + r, y - r / 2},
                 {x, y},
                 {x - r, y - r / 2}},
                secondary, weight);
    lb.add_line({{x - r, y + r / 2}, {x, y + r}, {x + r, y + r / 2}}, secondary,
                weight);
  }
  if (n.style == NodeCardStyle::PackageFolder && d.compact() && complete &&
      heading.text == n.title &&
      design::folder_tab_height * d.scale < design::body) {
    // The tab is too shallow for its caption. Keep the count beside the name.
    const auto quantity = caption_quantity(n.header_tag);
    const double advance = d.width(quantity, d.body);
    if (!quantity.empty() && advance + 2 * design::gap * u <= spare_width) {
      d.tag_item = lb.add_text(right - advance, title_cy, advance, quantity,
                               secondary, d.body);
      right -= advance + 2 * design::gap * u;
    }
  }
  if (plan.show_tag)
    d.tag_item = lb.add_text(tx, top + line / 2, tag_right - tx, tag, secondary,
                             d.body, align);
  d.title_item = lb.add_text(tx, title_cy, right - tx, heading.text, primary,
                             *title, align);
  d.identity_visible =
      d.full() && heading.text == n.title && heading.advance <= right - tx &&
      (n.subtitle.empty() || (plan.show_subtitle && subtitle == n.subtitle));

  double y = top + head_h + gap;
  if (plan.show_subtitle) {
    lb.add_text(left, y + line / 2, width, subtitle, secondary, d.body, align);
    y += line;
  }
  for (int i = 0; i < plan.capacity; ++i) {
    if (split_after && i == split_after) {
      divider(y + gap / 2);
      y += gap;
    }
    draw_row(lb, d, pal, d.rows[i], {left, y, width, line}, align, dimmed);
    y += line;
  }
  if (side_ports && d.full() && sections && !n.collapsed) {
    draw_port_labels(lb, d, n,
                     {left, y, width, bottom - design::gap * u / 2 - y},
                     secondary);
  }
  return metadata;
}

std::string draw_node_card(LayerEmit &lb, const GraphNode &n,
                           const NodeGraphPalette &pal,
                           const NodeGraphOptions &opts, GraphDetail &d,
                           bool is_selected, bool is_hovered, bool dimmed,
                           GraphSeverity diagnostic, std::string &toggle_id) {
  const double scale = d.scale;
  const Color accent_base =
      n.custom_accent.value_or(role_color(pal, n.color_role));
  const bool tinted = !is_selected && !dimmed && n.tint_surface;
  const Color accent =
      dimmed ? pal.card_border : graph_ink_color(pal, accent_base, tinted);
  const bool flow = n.style == NodeCardStyle::FlowProcess ||
                    n.style == NodeCardStyle::FlowIO ||
                    n.style == NodeCardStyle::FlowSubprocess ||
                    n.style == NodeCardStyle::FlowStore;
  const bool alert = d.summary() && !n.callout_badge.empty() &&
                     n.callout_severity != GraphSeverity::Info;
  const Color normal =
      !d.compact() || flow || n.style == NodeCardStyle::TimingBand ? accent
      : tinted ? graph_ink_color(pal, pal.card_border, true)
               : pal.card_border;
  const Color border =
      is_selected  ? pal.card_selected_border
      : is_hovered ? pal.card_hover_border
      : alert ? graph_ink_color(pal, severity_color(pal, n.callout_severity),
                                tinted)
      : n.highlighted ? graph_ink_color(pal, pal.accent, tinted)
      : diagnostic != GraphSeverity::Info
          ? graph_ink_color(pal, severity_color(pal, diagnostic), tinted)
          : normal;
  constexpr float line = static_cast<float>(design::stroke);
  const float sw =
      outline_stroke(is_selected, is_hovered || n.highlighted || alert, scale);
  const Color body_fill = is_selected ? pal.card_selected_bg
                          : dimmed    ? pal.card_alt_bg
                          : tinted    ? tint_surface_color(pal, accent_base)
                          : n.style == NodeCardStyle::TimingBand
                              ? pal.card_alt_bg
                              : pal.card_bg;
  const Color hdr_fill = pal.card_header_tint;
  const Color secondary = dimmed ? pal.text_quiet : pal.text_secondary;
  const auto &name = !n.accessible_name.empty() ? n.accessible_name
                     : n.title.empty() && (opts.show_node_details ||
                                           opts.show_node_context_menu)
                         ? n.id
                         : n.title;
  const double cx = n.x + n.width * 0.5;
  const double cy = n.y + n.height * 0.5;
  const double right = n.x + n.width;
  const double bottom = n.y + n.height;
  GraphBox box{n.x, n.y, n.width, n.height};
  CardLayout layout = CardLayout::Sections;
  CanvasTextAlign align = CanvasTextAlign::Left;
  std::string id;
  auto rect = [&](const GraphBox &b, float radius) {
    return lb.add_rect(b.x, b.y, b.w, b.h, body_fill, border, sw,
                       scale_radius(radius, scale), true, name,
                       pal.card_selected_bg, pal.card_selected_border);
  };
  auto poly = [&](std::vector<CanvasPoint> points) {
    return lb.add_poly(std::move(points), body_fill, border, sw, true, name,
                       pal.card_selected_bg, pal.card_selected_border);
  };
  double rim = sw * d.dp;
  double folder_tab = 0;

  if (flow) {
    double inset = 0;
    if (n.style == NodeCardStyle::FlowIO) {
      inset = std::min(design::inset, n.width / 2);
      id = poly({{n.x + inset, n.y},
                 {right, n.y},
                 {right - inset, bottom},
                 {n.x, bottom}});
    } else if (n.style == NodeCardStyle::FlowStore) {
      // A filled Canvas rectangle acquires side borders in high contrast. Keep
      // the sides open.
      id = lb.add_poly(
          {{n.x, n.y}, {right, n.y}, {right, bottom}, {n.x, bottom}}, body_fill,
          std::nullopt, 0, true, name, pal.card_selected_bg);
      lb.add_line({{n.x, n.y}, {right, n.y}}, border, sw);
      lb.add_line({{n.x, bottom}, {right, bottom}}, border, sw);
    } else {
      id = rect(box, 0);
      if (n.style == NodeCardStyle::FlowSubprocess) {
        inset = std::min(design::inset, n.width / 4);
        lb.add_line({{n.x + inset, n.y}, {n.x + inset, bottom}}, border, sw);
        lb.add_line({{right - inset, n.y}, {right - inset, bottom}}, border,
                    sw);
      }
    }
    box.x += inset;
    box.w -= 2 * inset;
    draw_card_content(lb, d, n, pal, opts, box, CardLayout::Title,
                      CanvasTextAlign::Center, rim, accent, dimmed, toggle_id);
    return id;
  }

  switch (n.style) {
  case NodeCardStyle::TimingBand:
    id = rect(box, design::radius);
    layout = CardLayout::Title;
    break;
  case NodeCardStyle::ActorFigure:
  case NodeCardStyle::Lollipop: {
    id = lb.add_rect(n.x, n.y, n.width, n.height, alpha_color(pal.group_bg, 24),
                     is_selected ? std::optional<Color>{border} : std::nullopt,
                     sw, scale_radius(6.0f, scale), true, name,
                     pal.card_selected_bg, pal.card_selected_border);
    const bool actor = n.style == NodeCardStyle::ActorFigure;
    const double head = n.y + (actor ? 16.0 : 18.0);
    const double radius = actor ? 10.0 : 11.0;
    const Color ink = is_selected || is_hovered || alert || n.highlighted ||
                              diagnostic != GraphSeverity::Info
                          ? border
                          : accent;
    const float lw = std::max(sw, scale_stroke(1.8f, scale));
    lb.add_ellipse_poly(cx, head, radius, radius, 16u, body_fill, ink, lw);
    if (actor) {
      lb.add_line({{cx, head + 10.0}, {cx, head + 34.0}}, ink, lw);
      lb.add_line({to_cp(node_anchor_position(n, GraphPortSide::Left)),
                   to_cp(node_anchor_position(n, GraphPortSide::Right))},
                  ink, lw);
      lb.add_line({{cx - 13.0, head + 52.0},
                   {cx, head + 34.0},
                   {cx + 13.0, head + 52.0}},
                  ink, lw);
    }
    box.y = n.y + (actor ? design::actor_height : design::lollipop_height);
    box.h = bottom - box.y;
    layout = CardLayout::Title;
    align = CanvasTextAlign::Center;
    break;
  }
  case NodeCardStyle::UseCaseOval:
  case NodeCardStyle::Diamond: {
    const bool diamond = n.style == NodeCardStyle::Diamond;
    if (diamond) {
      id = poly({{cx, n.y}, {right, cy}, {cx, bottom}, {n.x, cy}});
    } else {
      // Keep the chords within a tenth of a device pixel of the curve that the
      // web strokes.
      const double r =
          std::max(1.0, std::max(n.width, n.height) * 0.5 * d.scale * d.ratio);
      const auto segments = static_cast<std::size_t>(std::clamp(
          std::ceil(kTwoPi / 8 / std::acos(1 - 0.1 / r)) * 4, 24.0, 256.0));
      id = lb.add_ellipse_poly(cx, cy, n.width * 0.5, n.height * 0.5, segments,
                               body_fill, border, sw, true, name,
                               pal.card_selected_bg, pal.card_selected_border);
    }
    const double t =
        std::min(1.0, d.layout.title_height / std::max(1.0, n.height));
    box.w *= diamond ? 1.0 - t : std::sqrt(1.0 - t * t);
    box.x = cx - box.w * 0.5;
    layout = CardLayout::Title;
    align = CanvasTextAlign::Center;
    break;
  }
  case NodeCardStyle::Hexagon: {
    const double inset = std::min(design::body, n.width * 0.5);
    id = poly({{n.x + inset, n.y},
               {right - inset, n.y},
               {right, cy},
               {right - inset, bottom},
               {n.x + inset, bottom},
               {n.x, cy}});
    box.x += inset;
    box.w -= inset * 2.0;
    layout = CardLayout::Flat;
    align = CanvasTextAlign::Center;
    break;
  }
  case NodeCardStyle::Node3D: {
    const double depth = std::min(
        {design::inset - design::unit / 2, n.width * 0.5, n.height * 0.5});
    box.y += depth;
    box.w -= depth;
    box.h -= depth;
    lb.add_poly({{n.x, box.y},
                 {n.x + depth, n.y},
                 {right, n.y},
                 {right - depth, box.y}},
                alpha_color(pal.group_tab_bg, 255), border, sw);
    lb.add_poly({{right - depth, box.y},
                 {right, n.y},
                 {right, bottom - depth},
                 {right - depth, bottom}},
                pal.card_alt_bg, border, sw);
    id = rect(box, design::radius);
    layout = CardLayout::Flat;
    break;
  }
  case NodeCardStyle::ArtifactDoc: {
    const double fold =
        std::min({design::inset, n.width * 0.5, n.height * 0.5});
    id = poly({{n.x, n.y},
               {right - fold, n.y},
               {right, n.y + fold},
               {right, bottom},
               {n.x, bottom}});
    lb.add_line(
        {{right - fold, n.y}, {right - fold, n.y + fold}, {right, n.y + fold}},
        border, scale_stroke(1.1f, scale));
    box.w -= fold;
    layout = CardLayout::Flat;
    break;
  }
  case NodeCardStyle::PackageFolder: {
    folder_tab = design::folder_tab_width(
        n.width, design::text_width(n.header_tag, design::body));
    const double tab_h = design::folder_tab_height;
    if (n.height <= tab_h)
      return rect({n.x, n.y, folder_tab, n.height}, 0);
    box.y += tab_h;
    box.h -= tab_h;
    // One selectable silhouette including the tab. The body and tab share one
    // seam.
    const double end = n.x + folder_tab;
    id = poly({{n.x, n.y},
               {end, n.y},
               {end, box.y},
               {right, box.y},
               {right, bottom},
               {n.x, bottom}});
    rim /=
        2; // Polygon strokes straddle their path; rectangle strokes are inside.
    if (folder_tab > 2 * rim && tab_h > 2 * rim)
      lb.add_rect(n.x + rim, n.y + rim, folder_tab - 2 * rim, tab_h - 2 * rim,
                  hdr_fill, std::nullopt);
    lb.add_line({{n.x, box.y}, {end, box.y}}, border, sw);
    break;
  }
  case NodeCardStyle::Frame: {
    id = rect(box, 0);
    const double tab_h = design::title + design::leading;
    const double tab_w = 2 * design::pointer_target;
    const std::string_view label =
        n.header_tag.empty() ? std::string_view{"ref"} : n.header_tag;
    const double content =
        d.title.line + (n.subtitle.empty() ? 0.0 : d.layout.line_height);
    if (d.full() && tab_h >= d.body.line &&
        n.height >= tab_h + content + design::gap * d.dp &&
        n.width >= tab_w + design::inset &&
        d.width(n.title, d.title) <= n.width - 2 * d.layout.padding &&
        d.readable(label, tab_w - design::inset, d.body)) {
      const double tx = n.x + tab_w, ty = n.y + tab_h, fold = 2 * design::gap;
      lb.add_poly({{n.x + rim, n.y + rim},
                   {tx, n.y + rim},
                   {tx, ty - fold},
                   {tx - fold, ty},
                   {n.x + rim, ty}},
                  hdr_fill, std::nullopt);
      lb.add_line(
          {{tx, n.y + rim}, {tx, ty - fold}, {tx - fold, ty}, {n.x + rim, ty}},
          border, scale_stroke(line, scale));
      lb.add_text(n.x + design::inset / 2, n.y + tab_h / 2,
                  tab_w - design::inset, label, secondary, d.body);
      box.y += tab_h;
      box.h -= tab_h;
    }
    layout = CardLayout::Flat;
    break;
  }
  default: {
    const float radius = static_cast<float>(
        n.style == NodeCardStyle::CompactPill
            ? std::min(n.height * 0.45, design::inset + 2 * design::gap)
        : n.style == NodeCardStyle::StateBox
            ? 2 * design::radius + 2 * design::unit
        : n.style == NodeCardStyle::DocumentCard ||
                n.style == NodeCardStyle::PartBox
            ? 0
        : n.style == NodeCardStyle::WorkflowCard
            ? 2 * design::radius + design::unit / 2
            : 2 * design::radius);
    emit_node_shadow(lb, n.x, n.y, n.width, n.height, radius, pal, scale,
                     opts.show_shadows && d.summary() && !dimmed);
    id = rect(box, radius);
    if (n.style == NodeCardStyle::PartBox) {
      const float pw = scale_stroke(1.2f, scale);
      lb.add_rect(n.x - 5.0, cy - 5.0, 10.0, 10.0, body_fill, border, pw);
      lb.add_rect(right - 5.0, cy - 5.0, 10.0, 10.0, body_fill, border, pw);
    }
    if (n.style == NodeCardStyle::CompactPill) {
      layout = CardLayout::Flat;
      align = CanvasTextAlign::Center;
    } else if (n.style == NodeCardStyle::SystemBox && n.rows.empty()) {
      layout = CardLayout::Flat;
    }
    break;
  }
  }
  const bool metadata = draw_card_content(
      lb, d, n, pal, opts, box, layout, align, rim, accent, dimmed, toggle_id);
  if (folder_tab > 0 && metadata &&
      design::folder_tab_height * d.scale >= d.body.size) {
    // The tab narrows with the zoom, but its text stops at the body slot. Give
    // up the inset first, then the words around the count.
    std::string_view label =
        n.header_tag.empty() ? std::string_view{"PACKAGE"} : n.header_tag;
    double pad = d.layout.padding;
    double width = folder_tab - pad - design::gap;
    double advance = d.width(label, d.body);
    if (advance > width) {
      const double tight = design::gap * d.dp;
      if (advance <= folder_tab - 2 * tight) {
        pad = tight;
        width = folder_tab - 2 * tight;
      } else {
        label = caption_quantity(label);
        advance = d.width(label, d.body);
      }
    }
    if (advance <= width)
      d.tag_item =
          lb.add_text(n.x + pad, n.y + design::folder_tab_height / 2, width,
                      label, secondary, d.body);
  }
  return id;
}

} // namespace

CardsLayerResult build_cards_layer(
    const GraphScene &scene,
    const std::unordered_map<std::string_view, const GraphNode *> &node_id_set,
    const GroupFocus &focus, const EdgesLayerResult &edges,
    const NodeGraphPalette &pal, const NodeGraphOptions &opts, GraphDetail &d,
    const std::unordered_set<std::string> &selected_ids,
    std::string_view hovered_id, std::string_view hovered_port_node,
    std::string_view hovered_port_id, RenderOutput &out, std::size_t &seq) {
  CardsLayerResult res;
  const double u = d.dp;

  // 4. Nodes + Ports layer (order 30 background, order 35 selected/active cards
  // so text never bleeds through)
  LayerEmit n_lb(res.node_items, seq, 'n');
  LayerEmit a_lb(res.active_node_items, seq, 'a');
  for (std::size_t i = 0; i < scene.nodes.size(); ++i) {
    const GraphNode &n = scene.nodes[i];
    if (!node_id_set.count(n.id))
      continue;

    const bool is_sel = selected_ids.count(n.id) > 0u;
    const bool is_hov = (!hovered_id.empty() && hovered_id == n.id);
    // Keep the context legible, with opaque cards blocking any wires behind
    // them.
    const bool dimmed =
        !is_sel && !is_hov && !n.highlighted &&
        (n.dimmed || (edges.dense_graph && edges.has_node_focus &&
                      !edges.focus_neighbors.count(n.id) &&
                      !focus.contains(n.id)));

    LayerEmit &target_lb = (is_sel || is_hov) ? a_lb : n_lb;
    std::string toggle_id;
    const auto diagnostic =
        dimmed ? GraphSeverity::Info : diagnostic_level(n.diagnostic_severity);
    if (diagnostic != GraphSeverity::Info && d.summary() &&
        n.width >= 10 * design::unit * u && n.height >= design::outer_gap * u &&
        !has_top_port(n, opts))
      out.diagnostic_nodes.push_back(i);
    if (!out.node_primary_item.count(n.id))
      target_lb.next_hit('N', n.id);
    d.identity_visible = false;
    d.title_item = d.tag_item = kNoItem;
    const std::string nid =
        draw_node_card(target_lb, n, pal, opts, d, is_sel, is_hov, dimmed,
                       diagnostic, toggle_id);
    const auto layer =
        is_sel || is_hov ? LabelLayer::ActiveNodes : LabelLayer::Nodes;
    own_label(out, n.id, layer, d.title_item);
    own_label(out, n.id, layer, d.tag_item, GraphLabelKind::Tag);
    if (is_hov && d.identity_visible && n.header_tag.empty() &&
        n.badge.empty() && n.callout_badge.empty() && n.rows.empty() &&
        n.full_description.empty())
      out.hover_needs_details = false;
    if (!nid.empty()) {
      out.item_to_target.emplace(nid,
                                 HitTarget{HitTarget::Kind::Node, n.id, {}});
      out.node_primary_item.emplace(n.id, nid);
      if (is_sel)
        out.selected_canvas_items.push_back(nid);
    }
    if (!toggle_id.empty()) {
      out.item_to_target.emplace(
          toggle_id, HitTarget{HitTarget::Kind::NodeToggle, n.id, {}});
    }
    draw_node_ports(target_lb, n, scene, pal, opts, d, hovered_port_node,
                    hovered_port_id, dimmed, out);
  }
  return res;
}

} // namespace rmlui_visual
