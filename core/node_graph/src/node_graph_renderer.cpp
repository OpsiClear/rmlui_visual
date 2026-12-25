#include "node_graph_emit.hpp"

#include <rmlui_visual/detail/text_layout.hpp>
#include <rmlui_visual/font_advances.hpp>
#include <rmlui_visual/locale.hpp>

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/StringUtilities.h>
#include <utf8proc.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
#include <limits>

namespace rmlui_visual {

GraphDetail::GraphDetail(const Canvas &canvas, GraphZoomLod level, double zoom)
    : lod(level), scale(zoom), dp(1.0 / zoom), layout(design::projection(zoom)),
      element(canvas.element()),
      ratio(element && element->GetContext()
                ? element->GetContext()->GetDensityIndependentPixelRatio()
                : 1.0),
      small(font(design::body, false)), detail_floor(font(design::title, true)),
      body(font(layout.micro, false)), title(font(layout.title, true)) {}

// Only shape when a decision depends on the exact ink width. Canvas handles
// normal elision.
double GraphDetail::width(std::string_view text, const GraphFont &f) const {
  if (text.empty())
    return 0.0;
  if (!element)
    return std::numeric_limits<double>::infinity();
  auto *engine = Rml::GetFontEngineInterface();
  const auto &values = element->GetComputedValues();
  if (!f.face) {
    if (family.empty())
      family = Rml::StringUtilities::ToLower(values.font_family());
    if (family.empty())
      return std::numeric_limits<double>::infinity();
    const int px =
        static_cast<int>(std::lround(std::clamp(f.size * ratio, 6.0, 96.0)));
    const auto weight =
        f.bold ? Rml::Style::FontWeight::Bold : Rml::Style::FontWeight::Normal;
    f.face = engine->GetFontFaceHandle(family, Rml::Style::FontStyle::Normal,
                                       weight, px);
    if (!f.face)
      return std::numeric_limits<double>::infinity();
  }
  const int pixels =
      engine->GetStringWidth(f.face, {text.data(), text.data() + text.size()},
                             Rml::TextShapingContext{values.language()});
  return pixels / f.pixels_per_unit;
}

bool GraphDetail::readable(std::string_view text, double w, const GraphFont &f,
                           int minimum, double measured) const {
  if (text.empty() || w <= 0)
    return false;
  const bool fits = (measured < 0 ? width(text, f) : measured) <= w;
  std::optional<std::string> fitted;
  if (!fits) {
    if (!f.face)
      return false;
    // Judge the same shaped cut as Canvas: kerning at the cut can cost a
    // whole grapheme.
    fitted = text_detail::elide(
        f.face, element->GetComputedValues().language().c_str(), text,
        static_cast<int>(w * f.pixels_per_unit));
    if (fitted)
      text = *fitted;
  }
  if (fits || fitted) {
    const auto tail =
        text.size() < 3 ? std::string_view{} : text.substr(text.size() - 3);
    if (tail == "…" || tail == "...")
      text.remove_suffix(3);
    else if (fits)
      return true; // Whole short names are valid at any readable slot.
  }
  utf8proc_int32_t previous = 0, state = 0;
  int visible = 0;
  for (std::size_t at = 0; at < text.size();) {
    utf8proc_int32_t code;
    const auto bytes = utf8proc_iterate(
        reinterpret_cast<const utf8proc_uint8_t *>(text.data() + at),
        static_cast<utf8proc_ssize_t>(
            std::min<std::size_t>(4, text.size() - at)),
        &code);
    if (bytes < 0)
      return false;
    if (utf8proc_grapheme_break_stateful(previous, code, &state)) {
      if (visible == minimum) {
        // A host font engine may own its own fitting policy.
        std::string prefix(text.substr(0, at));
        prefix +=
            Rml::GetFontEngineInterface()->GetFontMetrics(f.face).has_ellipsis
                ? "…"
                : "...";
        return width(prefix, f) <= w;
      }
      if (code > ' ' && utf8proc_category(code) != UTF8PROC_CATEGORY_ZS)
        ++visible;
      if (visible == minimum && (fits || fitted))
        return true;
    }
    previous = code;
    at += static_cast<std::size_t>(bytes);
  }
  return false;
}

GraphHeading GraphDetail::fit_title(std::string_view text, double w, double h,
                                    bool group, std::string_view alternative,
                                    double compact_width) const {
  const double available = group ? h : h - design::gap * dp;
  compact_width = std::max(w, compact_width);
  if (text.empty() || compact_width <= 0 ||
      available < (group ? band_line() : small.line))
    return {};
  // Below natural scale every title shares the body slot. Otherwise the
  // names that happen to be short would look more important than their peers.
  const GraphFont *slots[] = {
      full() && available >= title.line ? &title : nullptr,
      full() && title.size > detail_floor.size && available >= detail_floor.line
          ? &detail_floor
          : nullptr,
      &small};
  double advances[3]{};
  const int minimum = full() ? 3 : 4;
  // Prefer a complete identity at every readable size before using a host
  // abbreviation.
  for (bool alternate : {false, true}) {
    const auto label = alternate ? alternative : text;
    if (label.empty())
      break;
    for (std::size_t i = 0; i < std::size(slots); ++i) {
      const auto *font = slots[i];
      if (!font)
        continue;
      const double advance = width(label, *font);
      const double span = font == &small ? compact_width : w;
      if (advance <= span && readable(label, span, *font, minimum, advance))
        return {font, label, advance};
      if (!alternate)
        advances[i] = advance;
    }
  }
  // Retain heading emphasis when a name must be shortened in detail.
  for (std::size_t i = 0; i < std::size(slots); ++i) {
    const auto *font = slots[i];
    if (font && readable(text, font == &small ? compact_width : w, *font,
                         minimum, advances[i]))
      return {font, text, advances[i]};
  }
  return {};
}

std::string format_eyebrow_label(std::string_view tag) {
  std::string out;
  out.reserve(tag.size());
  for (const char ch : tag) {
    if (ch == '_') {
      out.push_back(' ');
      continue;
    }
    const unsigned char uch = static_cast<unsigned char>(ch);
    if (uch >= 'a' && uch <= 'z') {
      out.push_back(static_cast<char>(uch - 'a' + 'A'));
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

std::string make_node_monogram(std::string_view tag, std::string_view title) {
  auto extract = [](std::string_view src) -> std::string {
    std::string letters;
    bool word_start = true;
    for (const char ch : src) {
      const unsigned char uch = static_cast<unsigned char>(ch);
      if ((uch >= 'a' && uch <= 'z') || (uch >= 'A' && uch <= 'Z') ||
          (uch >= '0' && uch <= '9')) {
        const char up = (uch >= 'a' && uch <= 'z')
                            ? static_cast<char>(uch - 'a' + 'A')
                            : ch;
        if (word_start && letters.size() < 2u) {
          letters.push_back(up);
        }
        word_start = false;
      } else {
        word_start = true;
      }
    }
    if (letters.size() < 2u) {
      letters.clear();
      for (const char ch : src) {
        const unsigned char uch = static_cast<unsigned char>(ch);
        if ((uch >= 'a' && uch <= 'z') || (uch >= 'A' && uch <= 'Z') ||
            (uch >= '0' && uch <= '9')) {
          letters.push_back((uch >= 'a' && uch <= 'z')
                                ? static_cast<char>(uch - 'a' + 'A')
                                : ch);
          if (letters.size() == 2u)
            break;
        }
      }
    }
    return letters;
  };
  std::string mono = extract(tag);
  if (mono.empty())
    mono = extract(title);
  if (mono.empty())
    mono = "ND";
  return mono;
}

std::string single_line(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (const char ch : sv) {
    if (ch == '\r' || ch == '\n' || ch == '\t')
      out.push_back(' ');
    else
      out.push_back(ch);
  }
  return out;
}

// The quantity in a caption or tag, with its marker or unit. Empty without
// exactly one number or when the format is unclear. A whole number before a
// word is a count of it, while anything shorter may be a unit.
std::string_view caption_quantity(std::string_view text) {
  constexpr std::string_view digits = "0123456789", times = "\xC3\x97";
  const auto ascii = [](std::string_view word, auto test) {
    return std::all_of(word.begin(), word.end(), [&](char ch) {
      const auto code = static_cast<unsigned char>(ch);
      return code < 0x80 && test(code);
    });
  };
  std::size_t start = std::string_view::npos, end = 0;
  bool bare = false, whole = false;
  for (std::size_t at = 0; at < text.size();) {
    const auto first = text.find_first_not_of(' ', at);
    if (first == std::string_view::npos)
      break;
    at = std::min(text.find(' ', first), text.size());
    const auto word = text.substr(first, at - first);
    const std::size_t marker = word.substr(0, times.size()) == times ? 2
                               : word[0] == '+' || word[0] == '-'    ? 1
                                                                     : 0;
    const auto number = word.substr(marker);
    if (!number.empty() && digits.find(number[0]) != std::string_view::npos) {
      const auto tail = number.find_first_not_of("0123456789.,");
      if (start != std::string_view::npos ||
          (tail != std::string_view::npos && number.substr(tail) != "%"))
        return {};
      start = first;
      end = at;
      bare = marker != times.size() && tail == std::string_view::npos;
      whole = number.find_first_not_of(digits) == std::string_view::npos;
    } else if (bare) {
      bare = false;
      const bool separator =
          word == "\xC2\xB7" ||
          (word[0] != '%' && ascii(word.substr(0, 1), [](unsigned char ch) {
             return std::ispunct(ch) != 0;
           }));
      const bool counted =
          whole && word.size() >= 4 &&
          ascii(word, [](unsigned char ch) { return std::isalpha(ch) != 0; });
      if (!separator && !counted)
        end = at;
    }
  }
  if (start == std::string_view::npos)
    return {};
  return text.substr(start, end - start);
}

std::string LayerEmit::add_rect(double x, double y, double w, double h,
                                std::optional<Color> fill,
                                std::optional<Color> stroke, float stroke_dp,
                                float radius_dp, bool hit,
                                std::string accessible,
                                std::optional<Color> sel_fill,
                                std::optional<Color> sel_stroke) {
  CanvasItem item;
  item.id = next_id(hit);
  item.shape = (radius_dp > 0.0f) ? CanvasShape::RoundedRect : CanvasShape::Rect;
  item.points = {{x, y}, {x + std::max(1.0, w), y + std::max(1.0, h)}};
  item.radius_dp = radius_dp;
  item.hit_testable = hit;
  item.accessible_name = single_line(accessible);
  item.style.fill_rgba = fill;
  item.style.stroke_rgba = stroke;
  item.style.stroke_dp = stroke ? stroke_dp : 0.0f;
  item.style.selected_fill_rgba = sel_fill;
  item.style.selected_stroke_rgba = sel_stroke;
  std::string id = item.id;
  out_.push_back(std::move(item));
  return id;
}

// One color on whole device pixels. High contrast themes outline a filled
// shape, so a stroke covers the box instead.
void LayerEmit::add_block(CanvasPoint low, CanvasPoint high, Color color,
                          double stroke_dp) {
  CanvasItem item;
  item.id = next_id();
  item.points = {low, high};
  item.hit_testable = false;
  item.pixel_snap = true;
  item.style.stroke_rgba = color;
  item.style.stroke_dp = static_cast<float>(stroke_dp);
  out_.push_back(std::move(item));
}

std::string LayerEmit::add_poly(std::vector<CanvasPoint> pts,
                                std::optional<Color> fill,
                                std::optional<Color> stroke, float stroke_dp,
                                bool hit, std::string accessible,
                                std::optional<Color> sel_fill,
                                std::optional<Color> sel_stroke) {
  if (pts.size() < 3u)
    return {};
  CanvasItem item;
  item.id = next_id(hit);
  item.shape = CanvasShape::Polygon;
  item.points = std::move(pts);
  item.hit_testable = hit;
  item.accessible_name = single_line(accessible);
  item.style.fill_rgba = fill;
  item.style.stroke_rgba = stroke;
  item.style.stroke_dp = stroke ? stroke_dp : 0.0f;
  item.style.selected_fill_rgba = sel_fill;
  item.style.selected_stroke_rgba = sel_stroke;
  std::string id = item.id;
  out_.push_back(std::move(item));
  return id;
}

std::string LayerEmit::add_line(std::vector<CanvasPoint> pts, Color stroke,
                                float stroke_dp, bool hit,
                                std::optional<Color> sel_stroke, float dash_dp,
                                float gap_dp) {
  if (pts.size() < 2u)
    return {};
  CanvasItem item;
  item.id = next_id(hit);
  item.shape = CanvasShape::Polyline;
  item.points = std::move(pts);
  item.hit_testable = hit;
  item.style.stroke_rgba = stroke;
  item.style.stroke_dp = stroke_dp;
  item.style.selected_stroke_rgba = sel_stroke;
  item.style.dash_dp = dash_dp;
  item.style.gap_dp = gap_dp;
  std::string id = item.id;
  out_.push_back(std::move(item));
  return id;
}

std::string LayerEmit::add_bezier(CanvasPoint p0, CanvasPoint p1,
                                  CanvasPoint p2, CanvasPoint p3, Color stroke,
                                  float stroke_dp, bool hit,
                                  std::optional<Color> sel_stroke,
                                  float dash_dp, float gap_dp) {
  CanvasItem item;
  item.id = next_id(hit);
  item.shape = CanvasShape::Bezier;
  item.points = {p0, p1, p2, p3};
  item.hit_testable = hit;
  item.style.stroke_rgba = stroke;
  item.style.stroke_dp = stroke_dp;
  item.style.selected_stroke_rgba = sel_stroke;
  item.style.dash_dp = dash_dp;
  item.style.gap_dp = gap_dp;
  std::string id = item.id;
  out_.push_back(std::move(item));
  return id;
}

std::string LayerEmit::add_marker(CanvasPoint center, float size_dp,
                                  std::optional<Color> fill,
                                  std::optional<Color> stroke, float stroke_dp,
                                  bool hit, std::string accessible,
                                  std::optional<Color> sel_fill,
                                  std::optional<Color> sel_stroke) {
  CanvasItem item;
  item.id = next_id();
  item.shape = CanvasShape::Marker;
  item.points = {center};
  item.size_dp = std::max(4.0f, size_dp);
  item.hit_testable = hit;
  item.accessible_name = single_line(accessible);
  item.style.fill_rgba = fill;
  item.style.stroke_rgba = stroke;
  item.style.stroke_dp = stroke ? stroke_dp : 0.0f;
  item.style.selected_fill_rgba = sel_fill;
  item.style.selected_stroke_rgba = sel_stroke;
  std::string id = item.id;
  out_.push_back(std::move(item));
  return id;
}

std::size_t LayerEmit::add_text(double x, double cy, double w,
                                std::string_view text, Color color,
                                const GraphFont &font, CanvasTextAlign align) {
  if (text.empty() || w <= 0.0)
    return kNoItem;
  CanvasItem item;
  item.id = next_id();
  item.shape = CanvasShape::Text;
  // Canvas rounds only the left edge. Snap before adding the fitted span so
  // a fractional origin cannot cost an exact-fit run its last pixel.
  x = std::floor(x * font.pixels_per_unit + 0.5) / font.pixels_per_unit;
  item.points = {{x, cy - font.line * 0.5}, {x + w, cy + font.line * 0.5}};
  item.size_dp = font.size;
  item.text = single_line(text);
  item.text_align = align;
  item.text_bold = font.bold;
  item.hit_testable = false;
  item.style.fill_rgba = color;
  out_.push_back(std::move(item));
  return out_.size() - 1;
}

std::string LayerEmit::add_ellipse_poly(double cx, double cy, double rx,
                                        double ry, std::size_t segments,
                                        std::optional<Color> fill,
                                        std::optional<Color> stroke,
                                        float stroke_dp, bool hit,
                                        std::string accessible,
                                        std::optional<Color> sel_fill,
                                        std::optional<Color> sel_stroke) {
  std::vector<CanvasPoint> pts;
  pts.reserve(segments);
  for (std::size_t i = 0; i < segments; ++i) {
    const double a =
        kTwoPi * static_cast<double>(i) / static_cast<double>(segments);
    pts.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
  }
  return add_poly(std::move(pts), fill, stroke, stroke_dp, hit,
                  std::move(accessible), sel_fill, sel_stroke);
}

void emit_end_marker(LayerEmit &lb, CanvasPoint from, CanvasPoint to,
                     GraphMarker kind, Color color, Color bg, float size,
                     float pen, double wing, bool cased) {
  if (kind == GraphMarker::None)
    return;
  const double dx = to.x - from.x;
  const double dy = to.y - from.y;
  const double len = std::hypot(dx, dy);
  if (len < 1e-4)
    return;
  const double ux = dx / len;
  const double uy = dy / len;
  const double px = -uy;
  const double py = ux;
  const CanvasPoint tip = to;
  auto pt = [&](double back, double side) {
    return CanvasPoint{tip.x - ux * back + px * side,
                       tip.y - uy * back + py * side};
  };

  switch (kind) {
  case GraphMarker::FilledArrow:
    lb.add_poly({tip, pt(size, -size * 0.48), pt(size, size * 0.48)}, color,
                std::nullopt);
    break;
  case GraphMarker::OpenArrow: {
    const auto a = pt(size, -size * wing);
    const auto b = pt(size, size * wing);
    if (cased)
      lb.add_line({a, tip, b}, bg, pen + 2.0f);
    lb.add_line({a, tip, b}, color, pen);
    break;
  }
  case GraphMarker::HollowTriangle: {
    const double s = size * 1.25;
    lb.add_poly({tip, pt(s, -s * 0.52), pt(s, s * 0.52)}, bg, color, pen);
    break;
  }
  case GraphMarker::FilledDiamond:
  case GraphMarker::HollowDiamond: {
    const double d = size * 1.35;
    const Color f = (kind == GraphMarker::HollowDiamond) ? bg : color;
    lb.add_poly(
        {tip, pt(d * 0.5, -d * 0.34), pt(d, 0.0), pt(d * 0.5, d * 0.34)}, f,
        color, pen);
    break;
  }
  case GraphMarker::CirclePlus: {
    const double r = size * 0.78;
    const CanvasPoint c = pt(size, 0.0);
    lb.add_ellipse_poly(c.x, c.y, r, r, 12u, bg, color, 1.3f);
    lb.add_line({{c.x - r * 0.6, c.y}, {c.x + r * 0.6, c.y}}, color, 1.2f);
    lb.add_line({{c.x, c.y - r * 0.6}, {c.x, c.y + r * 0.6}}, color, 1.2f);
    break;
  }
  case GraphMarker::Socket: {
    std::vector<CanvasPoint> arc;
    const double base_ang = std::atan2(uy, ux);
    for (int i = -4; i <= 4; ++i) {
      const double a =
          base_ang + 1.5707963267948966 * (static_cast<double>(i) / 4.0);
      arc.push_back({tip.x - size * 0.92 * std::cos(a),
                     tip.y - size * 0.92 * std::sin(a)});
    }
    lb.add_line(std::move(arc), color, 1.7f);
    break;
  }
  case GraphMarker::Dot:
    lb.add_ellipse_poly(tip.x, tip.y, size * 0.5, size * 0.5, 12u, color, bg,
                        1.1f);
    break;
  case GraphMarker::None:
    break;
  }
}

void emit_node_shadow(LayerEmit &lb, double x, double y, double w, double h,
                      float rad, const NodeGraphPalette &pal, double scale,
                      bool enabled) {
  if (!enabled)
    return;
  lb.add_rect(x, y + design::gap + design::stroke, w, h, pal.shadow_far,
              std::nullopt, 0.0f, scale_radius(rad + 1.5f, scale));
  lb.add_rect(x, y + design::gap / 2, w, h, pal.shadow_near, std::nullopt, 0.0f,
              scale_radius(rad + 0.5f, scale));
}

std::string draw_toggle(LayerEmit &lb, const GraphDetail &d,
                        const NodeGraphPalette &pal, double right, double cy,
                        bool collapsed, const std::string &title) {
  const double u = d.dp;
  const double target = design::pointer_target * u;
  const double cx = right - target / 2;
  const std::string id = lb.add_rect(
      right - target, cy - target / 2, target, target, pal.card_alt_bg,
      pal.card_border, design::stroke, design::radius, true,
      localize(collapsed ? message("Expand {label}")
                         : message("Collapse {label}"),
               {{"label", title}}),
      pal.card_selected_bg, pal.card_selected_border);
  if (collapsed) {
    lb.add_line(
        {{cx - 2 * u, cy - 4 * u}, {cx + 3 * u, cy}, {cx - 2 * u, cy + 4 * u}},
        pal.text_primary, 1.5f);
  } else {
    lb.add_line(
        {{cx - 4 * u, cy - 2 * u}, {cx, cy + 3 * u}, {cx + 4 * u, cy - 2 * u}},
        pal.text_primary, 1.5f);
  }
  return id;
}

double draw_badge(LayerEmit &lb, const GraphDetail &d,
                  const NodeGraphPalette &pal, std::string_view label,
                  double right, double cy, double available, bool dimmed) {
  if (available <= 0 || label.empty())
    return 0;
  const double advance = d.width(label, d.body);
  const double used = design::badge_width(advance * d.scale) * d.dp;
  if (used > available || !d.readable(label, advance, d.body, 3, advance))
    return 0;
  const double w = used - design::gap * d.dp;
  const double h = d.body.line + 2 * design::stroke * d.dp;
  lb.add_rect(right - w, cy - h / 2, w, h, pal.card_alt_bg, pal.card_rule,
              design::stroke, scale_radius(design::radius, d.scale));
  lb.add_text(right - w, cy, w, label,
              dimmed ? pal.text_quiet : pal.text_secondary, d.body,
              CanvasTextAlign::Center);
  return used;
}

bool GroupFocus::contains(std::string_view id) const {
  if (focus_groups.empty())
    return false;
  for (std::size_t depth = 0; depth <= max_depth; ++depth) {
    if (focus_groups.count(id))
      return true;
    const auto parent = parents.find(id);
    if (parent == parents.end())
      break;
    id = parent->second;
  }
  return false;
}

std::vector<GraphLabel> drawn_labels(const Canvas &canvas,
                                     const RenderOutput &out) {
  std::vector<GraphLabel> labels;
  const auto size = canvas.view_size();
  const GraphDetail d(canvas, GraphZoomLod::Detail, canvas.view().scale_x);
  for (const auto &run : out.label_runs) {
    const auto &item =
        (*out.label_layers[static_cast<std::size_t>(run.layer)])[run.item];
    // The canvas snaps text to device pixels, so take the placed rectangle.
    const auto box = canvas.item_bounds(item.id);
    if (!box || box->x + box->width <= 0 || box->y + box->height <= 0 ||
        box->x >= size.x || box->y >= size.y)
      continue;
    const auto font = d.font(item.size_dp, item.text_bold);
    auto text = item.text;
    double advance = d.width(text, font);
    if (!std::isfinite(advance))
      continue;
    // Canvas compares in single precision, so an exact fit stays whole.
    const auto available = static_cast<float>(
        (item.points[1].x - item.points[0].x) * font.pixels_per_unit);
    if (static_cast<float>(advance * font.pixels_per_unit) > available) {
      auto fitted = text_detail::elide(
          font.face, d.element->GetComputedValues().language().c_str(), text,
          static_cast<int>(available));
      if (!fitted || fitted->empty())
        continue;
      text = std::move(*fitted);
      advance = d.width(text, font);
    }
    const double run_px = advance * font.pixels_per_unit;
    const double slack = std::max(0.0, available - run_px);
    const double offset =
        item.text_align == CanvasTextAlign::Center  ? std::round(slack / 2)
        : item.text_align == CanvasTextAlign::Right ? std::round(slack)
                                                    : 0.0;
    const double x = box->x + offset / d.ratio, w = run_px / d.ratio;
    if (x >= size.x || x + w <= 0)
      continue;
    labels.push_back({run.id, std::move(text),
                      Rect{static_cast<float>(x), box->y,
                           static_cast<float>(w), box->height},
                      item.size_dp, item.text_bold, run.kind});
  }
  return labels;
}

GraphZoomLod lod_for_scale(double scale, std::optional<GraphZoomLod> forced) {
  if (forced)
    return *forced;
  return static_cast<GraphZoomLod>(design::projection(scale).level);
}

std::vector<GraphPoint> resolve_edge_polyline(const GraphScene &scene,
                                              const GraphEdge &edge,
                                              bool *out_bezier) {
  if (out_bezier)
    *out_bezier = false;
  if (edge.waypoints.size() >= 2u) {
    if (out_bezier) {
      *out_bezier = (edge.waypoints.size() == 4u &&
                     edge.style == GraphEdgeStyle::SmoothBezier);
    }
    return edge.waypoints;
  }
  const GraphNode *src = find_graph_node(scene, edge.src_node);
  const GraphNode *dst = find_graph_node(scene, edge.dst_node);
  if (!src || !dst) {
    return {};
  }
  if (src == dst) {
    if (out_bezier)
      *out_bezier = true;
    return self_loop(*src);
  }
  RoutingScene routing(scene, true);
  for (const auto &e : scene.edges)
    routing.edges.push_back({e});
  const auto spread = compute_spread_anchors(routing);
  for (std::size_t ei = 0u; ei < scene.edges.size() && ei < spread.size();
       ++ei) {
    if (scene.edges[ei].id == edge.id && spread[ei].valid) {
      return route_edge_from_anchors(routing, edge, spread[ei].a, spread[ei].sa,
                                     spread[ei].b, spread[ei].sb, out_bezier,
                                     ei);
    }
  }
  GraphPoint a{}, b{};
  GraphPortSide sa = GraphPortSide::Right;
  GraphPortSide sb = GraphPortSide::Left;
  resolve_edge_anchors(routing, edge, a, sa, b, sb);
  return route_edge_from_anchors(routing, edge, a, sa, b, sb, out_bezier);
}

std::vector<GraphPoint>
RenderOutput::resolved_edge_points(const GraphScene &scene,
                                   const GraphEdge &edge) const {
  return resolve_edge_polyline(scene, edge, nullptr);
}

void render_grid_layer(Canvas &canvas, const NodeGraphPalette &pal,
                       GraphGridStyle style, double base_step,
                       CanvasPoint view_origin, double scale,
                       CanvasPoint view_size, std::size_t &seq) {
  std::vector<CanvasItem> items;
  if (scale > 1e-4 && view_size.x > 1.0 && view_size.y > 1.0) {
    LayerEmit lb(items, seq, 'd');
    const double step = design::grid_pitch(base_step, scale);
    const double margin = step * 3.0;
    const double min_x = view_origin.x - margin;
    const double min_y = view_origin.y - margin;
    const double max_x = view_origin.x + view_size.x / scale + margin;
    const double max_y = view_origin.y + view_size.y / scale + margin;

    // Paint the recessed Light/Dark canvas backdrop so elevated cards always
    // pop from the canvas surface.
    const double pad = std::max(64.0, step * 4.0);
    lb.add_rect(min_x - pad, min_y - pad, (max_x - min_x) + 2.0 * pad,
                (max_y - min_y) + 2.0 * pad, pal.canvas_bg, std::nullopt, 0.0f,
                0.0f);

    if (style != GraphGridStyle::None) {
      const double ratio =
          canvas.element()->GetContext()->GetDensityIndependentPixelRatio();
      // Lay the pattern out in device pixels from the graph origin.
      const double px = scale * ratio, pitch = step * px;
      const double left = min_x * px, top = min_y * px;
      const double width = (max_x - min_x) * px, height = (max_y - min_y) * px;
      const auto block = [&](double x, double y, double w, double h, Color c) {
        lb.add_block({x / px, y / px}, {(x + w) / px, (y + h) / px}, c,
                     std::min(w, h) / ratio);
      };
      // Where the visible marks start along an axis, counting every so many.
      const auto marks = [pitch](double origin, double length, double mark,
                                 int every) {
        const double stride = pitch * every;
        const auto last =
            static_cast<long long>(std::ceil((origin + length) / stride));
        std::vector<double> edges;
        for (auto i = static_cast<long long>(std::floor(origin / stride));
             i <= last; ++i)
          edges.push_back(design::grid_edge(static_cast<double>(i * every),
                                            pitch, mark));
        return edges;
      };
      constexpr int major = design::grid_major_every;
      if (style == GraphGridStyle::Lines) {
        const double line = design::grid_mark(design::stroke, ratio);
        for (const int every : {1, major}) {
          const Color color = every == 1 ? pal.grid_line : pal.grid_major_line;
          for (const double x : marks(left, width, line, every))
            block(x, top, line, height, color);
          for (const double y : marks(top, height, line, every))
            block(left, y, width, line, color);
        }
      } else {
        // Full columns, then the canvas between the rows, leave dots where they
        // cross. A large canvas has hundreds of either, but tens of thousands
        // of dots.
        const double dot = design::grid_mark(design::grid_dot, ratio);
        for (const double x : marks(left, width, dot, 1))
          block(x, top, dot, height, pal.grid_dot);
        const auto rows = marks(top, height, dot, 1);
        for (std::size_t i = 1; i < rows.size(); ++i) {
          const double gap = rows[i - 1] + dot;
          block(left, gap, width, rows[i] - gap, pal.canvas_bg);
        }
        const bool cross = style == GraphGridStyle::Cross;
        const double large = design::grid_mark(design::grid_major_dot, ratio);
        const double pen = design::grid_mark(design::stroke, ratio);
        const double arm = std::floor((large - pen) / 2) - large;
        const double span = 2 * large + pen;
        const auto majors = marks(top, height, large, major);
        for (const double x : marks(left, width, large, major)) {
          for (const double y : majors) {
            block(x, y, large, large,
                  cross ? pal.canvas_bg : pal.grid_major_dot);
            if (!cross)
              continue;
            block(x + arm, y + arm + large, span, pen, pal.grid_major_dot);
            block(x + arm + large, y + arm, pen, span, pal.grid_major_dot);
          }
        }
      }
    }
  }
  canvas.set_layer(
      "grid", -10,
      std::make_shared<const std::vector<CanvasItem>>(std::move(items)));
}

RenderOutput render_scene_layers(
    Canvas &canvas, const GraphScene &scene, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, GraphZoomLod lod, double scale,
    const std::unordered_set<std::string> &selected_ids,
    std::string_view hovered_id, std::string_view hovered_port_node,
    std::string_view hovered_port_id, std::size_t &seq) {
  RenderOutput out;
  GraphDetail d(canvas, lod, scale);
  std::unordered_set<std::string_view> group_id_set;
  group_id_set.reserve(scene.groups.size());
  for (const GraphGroup &g : scene.groups)
    group_id_set.insert(g.id);

  std::unordered_set<std::string_view> focus_groups;
  for (const std::string &sid : selected_ids) {
    if (group_id_set.count(sid) > 0u)
      focus_groups.insert(sid);
  }
  if (!hovered_id.empty() && group_id_set.count(hovered_id) > 0u) {
    focus_groups.insert(hovered_id);
  }

  GroupsLayerResult groups = build_groups_layer(scene, pal, opts, d, scale,
                                                selected_ids, hovered_id, out,
                                                seq);
  const auto retain = [&](LabelLayer layer, std::vector<CanvasItem> &&items) {
    return out.label_layers[static_cast<std::size_t>(layer)] =
               std::make_shared<const std::vector<CanvasItem>>(
                   std::move(items));
  };
  canvas.set_layer("groups", 0,
                   retain(LabelLayer::Groups, std::move(groups.items)));

  RoutingScene vis_scene(scene);
  if (!scene.guides.empty()) {
    std::sort(groups.header_boxes.begin(), groups.header_boxes.end(),
              [](const auto &a, const auto &b) { return a[1] < b[1]; });
  }
  GuidesLayerResult guides = build_guides_layer(
      scene, vis_scene.by_id, pal, d, scale, groups.header_boxes, out, seq);
  canvas.set_layer(
      "guides", 10,
      std::make_shared<const std::vector<CanvasItem>>(std::move(guides.items)));

  GroupFocus focus{group_id_set, focus_groups, {}, scene.groups.size()};
  if (!focus_groups.empty()) {
    focus.parents.reserve(scene.nodes.size() + scene.groups.size());
    for (const auto &n : scene.nodes) {
      if (!n.parent_group_id.empty())
        focus.parents.emplace(n.id, n.parent_group_id);
    }
    for (const auto &g : scene.groups) {
      if (!g.parent_group_id.empty())
        focus.parents.emplace(g.id, g.parent_group_id);
    }
  }

  EdgesLayerResult edges = build_edges_layer(
      scene, vis_scene, focus, groups.header_boxes, groups.placed_edge_labels,
      pal, opts, d, scale, selected_ids, hovered_id, out, seq);
  if (edges.lane_items.empty()) {
    canvas.remove_layer("edge_lanes");
  } else {
    canvas.set_layer(
        "edge_lanes", 19,
        std::make_shared<const std::vector<CanvasItem>>(
            std::move(edges.lane_items)));
  }
  out.edges = std::make_shared<const std::vector<CanvasItem>>(
      std::move(edges.edge_items));
  canvas.set_layer("edges", 20, out.edges);
  canvas.set_layer(
      "edges_active", 25,
      retain(LabelLayer::Edges, std::move(edges.active_edge_items)));

  CardsLayerResult cards = build_cards_layer(
      scene, vis_scene.by_id, focus, edges, pal, opts, d, selected_ids,
      hovered_id, hovered_port_node, hovered_port_id, out, seq);
  if (!out.diagnostic_nodes.empty() || !out.diagnostic_edges.empty()) {
    out.diagnostic_obstacles = std::move(groups.placed_edge_labels);
    out.diagnostic_obstacles.insert(out.diagnostic_obstacles.end(),
                                    guides.tick_labels.begin(),
                                    guides.tick_labels.end());
    for (const auto &[x, y, w, h] : groups.header_boxes)
      out.diagnostic_obstacles.push_back({x, y, w, h});
  }
  // Retire the old raised layer before its stable IDs can return to the base
  // layer.
  canvas.remove_layer("nodes_active");
  canvas.set_layer("nodes", 30,
                   retain(LabelLayer::Nodes, std::move(cards.node_items)));
  canvas.set_layer(
      "nodes_active", 35,
      retain(LabelLayer::ActiveNodes, std::move(cards.active_node_items)));

  return out;
}

void render_decorations_layer(
    Canvas &canvas, const GraphScene &scene, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, const CanvasView &view, CanvasPoint view_size,
    const WirePreviewState &wire, const MarqueeState &marquee,
    const std::vector<AlignmentGuideLine> &guides,
    const std::unordered_set<std::string> &selected_ids, RenderOutput &out,
    std::size_t &seq) {
  const GraphDetail d(canvas, lod_for_scale(view.scale_x, opts.forced_lod),
                      view.scale_x);
  const bool allow_minimap = opts.show_minimap && scene.nodes.size() >= 6u;
  auto dec_items = build_decorations_layer(
      canvas, scene, pal, opts, d, view, view_size, wire, marquee, guides,
      selected_ids, allow_minimap, out, seq);
  canvas.set_layer(
      "decorations", 40,
      std::make_shared<const std::vector<CanvasItem>>(std::move(dec_items)));
}

} // namespace rmlui_visual
