#include "node_graph_renderer.hpp"

#include <rmlui_visual/detail/text_layout.hpp>
#include <rmlui_visual/font_advances.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/visual_layout.hpp>

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FontEngineInterface.h>
#include <RmlUi/Core/StringUtilities.h>
#include <utf8proc.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>

namespace rmlui_visual {
namespace {

constexpr double kTwoPi = 6.28318530717958647692;
constexpr std::size_t kNoItem = std::numeric_limits<std::size_t>::max();

struct GraphFont {
  double line;
  double pixels_per_unit;
  float size;
  bool bold;
  mutable Rml::FontFaceHandle face = 0;
};

struct GraphHeading {
  const GraphFont *font;
  std::string_view text;
  double advance;
};

struct GraphRowInk {
  const GraphRow *row;
  design::Metric cells;
  double pad;
};

struct GraphDetail {
  GraphZoomLod lod;
  double scale;
  double dp;
  design::Projection layout;
  Rml::Element *element;
  double ratio;
  GraphFont small;
  GraphFont detail_floor;
  GraphFont body;
  GraphFont title;
  mutable Rml::String family;

  // Reuse measured cells across cards in this scene. Canvas caches the
  // projected font slots.
  std::vector<GraphRowInk> rows;
  bool identity_visible = false;
  std::size_t title_item = kNoItem;
  std::size_t tag_item = kNoItem;

  GraphDetail(const Canvas &canvas, GraphZoomLod level, double zoom)
      : lod(level), scale(zoom), dp(1.0 / zoom),
        layout(design::projection(zoom)), element(canvas.element()),
        ratio(element && element->GetContext()
                  ? element->GetContext()->GetDensityIndependentPixelRatio()
                  : 1.0),
        small(font(design::body, false)),
        detail_floor(font(design::title, true)),
        body(font(layout.micro, false)), title(font(layout.title, true)) {}

  GraphFont font(double size, bool bold) const {
    return {(size + design::leading) * dp, scale * ratio,
            static_cast<float>(size), bold};
  }
  bool compact() const { return lod >= GraphZoomLod::Overview; }
  bool summary() const { return lod >= GraphZoomLod::Standard; }
  bool full() const { return lod == GraphZoomLod::Detail; }
  // A reserved band needs room for the ink and its two strokes, not leading.
  double band_line() const { return (small.size + 2 * design::stroke) * dp; }

  // Only shape when a decision depends on the exact ink width. Canvas handles
  // normal elision.
  double width(std::string_view text, const GraphFont &f) const {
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
      const auto weight = f.bold ? Rml::Style::FontWeight::Bold
                                 : Rml::Style::FontWeight::Normal;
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

  bool readable(std::string_view text, double w, const GraphFont &f,
                int minimum = 3, double measured = -1) const {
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

  GraphHeading fit_title(std::string_view text, double w, double h, bool group,
                         std::string_view alternative = {},
                         double compact_width = 0) const {
    const double available = group ? h : h - design::gap * dp;
    compact_width = std::max(w, compact_width);
    if (text.empty() || compact_width <= 0 ||
        available < (group ? band_line() : small.line))
      return {};
    // Below natural scale every title shares the body slot. Otherwise the
    // names that happen to be short would look more important than their peers.
    const GraphFont *slots[] = {
        full() && available >= title.line ? &title : nullptr,
        full() && title.size > detail_floor.size &&
                available >= detail_floor.line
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
};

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

float scale_stroke(double dp, double scale) {
  return static_cast<float>(design::project_stroke(dp, scale));
}

float outline_stroke(bool selected, bool hovered, double scale) {
  const float weight = (selected  ? 2.0f
                        : hovered ? 1.5f
                                  : 1.0f) *
                       static_cast<float>(design::stroke);
  return std::max(weight, scale_stroke(weight, scale));
}

float scale_radius(double dp, double scale) {
  return static_cast<float>(design::project_radius(dp, scale));
}

float scale_dash(double dp, double scale) {
  return static_cast<float>(design::project_dash(dp, scale));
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

class LayerEmit {
public:
  LayerEmit(std::vector<CanvasItem> &out, std::size_t &seq, char tag)
      : out_(out), seq_(seq), tag_(tag) {}

  // Canvas compares press IDs across frames to recognize a double-click. The
  // interactive surface must survive hover, selection and a change of paint
  // layer.
  void next_hit(char kind, const std::string &id) {
    hit_id_ = kind;
    hit_id_ += ':';
    hit_id_ += id;
  }

  std::string add_rect(double x, double y, double w, double h,
                       std::optional<Color> fill, std::optional<Color> stroke,
                       float stroke_dp = 1.4f, float radius_dp = 0.0f,
                       bool hit = false, std::string accessible = {},
                       std::optional<Color> sel_fill = std::nullopt,
                       std::optional<Color> sel_stroke = std::nullopt) {
    CanvasItem item;
    item.id = next_id(hit);
    item.shape =
        (radius_dp > 0.0f) ? CanvasShape::RoundedRect : CanvasShape::Rect;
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
  void add_block(CanvasPoint low, CanvasPoint high, Color color,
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

  std::string add_poly(std::vector<CanvasPoint> pts, std::optional<Color> fill,
                       std::optional<Color> stroke, float stroke_dp = 1.5f,
                       bool hit = false, std::string accessible = {},
                       std::optional<Color> sel_fill = std::nullopt,
                       std::optional<Color> sel_stroke = std::nullopt) {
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

  std::string add_line(std::vector<CanvasPoint> pts, Color stroke,
                       float stroke_dp = 1.5f, bool hit = false,
                       std::optional<Color> sel_stroke = std::nullopt,
                       float dash_dp = 0.0f, float gap_dp = 0.0f) {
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

  std::string add_bezier(CanvasPoint p0, CanvasPoint p1, CanvasPoint p2,
                         CanvasPoint p3, Color stroke, float stroke_dp = 1.6f,
                         bool hit = false,
                         std::optional<Color> sel_stroke = std::nullopt,
                         float dash_dp = 0.0f, float gap_dp = 0.0f) {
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

  std::string add_marker(CanvasPoint center, float size_dp,
                         std::optional<Color> fill, std::optional<Color> stroke,
                         float stroke_dp = 1.3f, bool hit = false,
                         std::string accessible = {},
                         std::optional<Color> sel_fill = std::nullopt,
                         std::optional<Color> sel_stroke = std::nullopt) {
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

  std::size_t add_text(double x, double cy, double w, std::string_view text,
                       Color color, const GraphFont &font,
                       CanvasTextAlign align = CanvasTextAlign::Left) {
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

  std::string add_ellipse_poly(double cx, double cy, double rx, double ry,
                               std::size_t segments, std::optional<Color> fill,
                               std::optional<Color> stroke, float stroke_dp,
                               bool hit = false, std::string accessible = {},
                               std::optional<Color> sel_fill = std::nullopt,
                               std::optional<Color> sel_stroke = std::nullopt) {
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

private:
  std::string next_id(bool hit = false) {
    if (hit && !hit_id_.empty())
      return std::exchange(hit_id_, {});
    ++seq_;
    return std::string(1, tag_) + ":" + std::to_string(seq_);
  }

  std::vector<CanvasItem> &out_;
  std::size_t &seq_;
  char tag_;
  std::string hit_id_;
};

void emit_end_marker(LayerEmit &lb, CanvasPoint from, CanvasPoint to,
                     GraphMarker kind, Color color, Color bg, float size,
                     float pen = 1.6f, double wing = 0.5, bool cased = false) {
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

// Route against the live geometry, not copies of every card, port, row and
// authored path on each preview. Only folded proxies and aggregates need
// owners.
struct RoutingScene {
  using Nodes = std::vector<std::reference_wrapper<const GraphNode>>;
  struct Entry {
    const GraphEdge &edge;
    bool raw_src_in_focus_grp = false;
    bool raw_dst_in_focus_grp = false;
  };

  Nodes nodes;
  std::unordered_map<std::string_view, const GraphNode *> by_id;
  std::vector<Entry> edges;

  explicit RoutingScene(const GraphScene &scene, bool raw_endpoints = false) {
    nodes.reserve(scene.nodes.size());
    by_id.reserve(scene.nodes.size());
    edges.reserve(scene.edges.size());
    for (const auto &n : scene.nodes) {
      if (!is_node_hidden_by_collapsed_group(scene, n))
        add_node(n);
      else if (raw_endpoints)
        by_id.emplace(n.id, &n);
    }
  }

  void add_node(const GraphNode &node) {
    nodes.emplace_back(node);
    by_id.emplace(node.id, &node);
  }

  const GraphNode *find(std::string_view id) const {
    const auto it = by_id.find(id);
    return it == by_id.end() ? nullptr : it->second;
  }
};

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

struct EdgeCaption {
  std::string_view id;
  std::string_view text;
  std::vector<GraphPoint> automatic;
  const std::vector<GraphPoint> *authored;
  bool bezier;
  bool abbreviate;
};

struct EdgeCaptionLayout {
  const GraphDetail &d;
  const RoutingScene::Nodes &nodes;
  const std::vector<std::array<double, 4>> &headers;
  std::vector<GraphBox> &occupied;

  // An obstacle expanded by the half-label excludes an open interval of
  // segment parameters. Walk out of overlapping intervals in both directions
  // from the midpoint; even a narrow off-centre opening is a valid slot.
  bool place(GraphPoint a, GraphPoint b, GraphBox &box,
             double clearance) const {
    const double dx = b.x - a.x, dy = b.y - a.y;
    double before = 0.5, after = 0.5;
    auto block = [&](double x, double y, double w, double h, double pad) {
      const double left = x - pad - box.w / 2, right = x + w + pad + box.w / 2;
      const double top = y - pad - box.h / 2, bottom = y + h + pad + box.h / 2;
      if (std::max(a.x, b.x) <= left || std::min(a.x, b.x) >= right ||
          std::max(a.y, b.y) <= top || std::min(a.y, b.y) >= bottom)
        return;
      double enter = -std::numeric_limits<double>::infinity();
      double leave = std::numeric_limits<double>::infinity();
      if (dx != 0) {
        enter = ((dx > 0 ? left : right) - a.x) / dx;
        leave = ((dx > 0 ? right : left) - a.x) / dx;
      }
      if (dy != 0) {
        enter = std::max(enter, ((dy > 0 ? top : bottom) - a.y) / dy);
        leave = std::min(leave, ((dy > 0 ? bottom : top) - a.y) / dy);
      }
      if (enter < before && before < leave)
        before = enter;
      if (enter < after && after < leave)
        after = leave;
    };
    for (;;) {
      const double prev = before, next = after;
      for (const GraphNode &n : nodes)
        block(n.x, n.y, n.width, n.height, clearance);
      for (const auto &h : headers)
        block(h[0], h[1], h[2], h[3], design::inset * d.dp / 2);
      for (const auto &r : occupied)
        block(r.x, r.y, r.w, r.h, design::gap * d.dp);
      if (before < 0 && after > 1)
        return false;
      if (before == prev && after == next)
        break;
    }
    const double t = before >= 0 && (after > 1 || 0.5 - before <= after - 0.5)
                         ? before
                         : after;
    box.x = a.x + t * dx - box.w / 2;
    box.y = a.y + t * dy - box.h / 2;
    return true;
  }

  // Returns the text item, or kNoItem without room for the caption.
  std::size_t paint(const EdgeCaption &label, LayerEmit &layer,
                    const NodeGraphPalette &pal) {
    const auto &pts = label.authored ? *label.authored : label.automatic;
    std::size_t longest = 0;
    if (!label.bezier) {
      const auto segment = longest_edge_segment(pts);
      if (!segment)
        return kNoItem;
      longest = *segment;
    }
    const double pad = design::gap * d.dp;
    const GraphFont *font = &d.body;
    GraphBox box{};
    // A nonzero side sets the box beside the run, clear of its arrowheads.
    auto fit = [&](double width, int side = 0) {
      box.w = width + 2 * pad;
      box.h = font->line + pad;
      auto slot = [&](GraphPoint a, GraphPoint b, GraphPoint along) {
        if (side) {
          const double length = std::hypot(along.x, along.y);
          if (length <= 0)
            return false;
          const double nx = -along.y / length, ny = along.x / length;
          const double reach =
              side * ((std::abs(nx) * box.w + std::abs(ny) * box.h) / 2 +
                      design::inset * d.dp);
          a = {a.x + nx * reach, a.y + ny * reach};
          b = {b.x + nx * reach, b.y + ny * reach};
        }
        return place(a, b, box, side ? pad : 2 * pad);
      };
      if (label.bezier) {
        const std::array<GraphPoint, 4> curve{pts[0], pts[1], pts[2], pts[3]};
        for (double t : {0.50, 0.36, 0.64, 0.26, 0.74, 0.18, 0.82}) {
          const auto p = cubic_bezier_point(curve, t);
          if (slot(p, p, cubic_bezier_tangent(curve, t)))
            return true;
        }
        return false;
      }
      auto run = [&](std::size_t i) {
        const auto a = pts[i], b = pts[i + 1];
        return slot(a, b, {b.x - a.x, b.y - a.y});
      };
      if (run(longest))
        return true;
      for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        if (i != longest &&
            (pts[i].x != pts[i + 1].x || pts[i].y != pts[i + 1].y) && run(i))
          return true;
      }
      return false;
    };

    // Prefer the whole projected run, then the whole body-floor run, then a
    // whole quantity. Only an explicitly requested caption without one is
    // shortened to the free span, since a cut could lose or alter a number.
    std::string_view text = label.text;
    double inner = d.width(text, *font);
    if (!std::isfinite(inner))
      return kNoItem;
    bool placed = fit(inner);
    if (!placed && font->size > d.small.size) {
      font = &d.small;
      inner = d.width(text, *font);
      if (!std::isfinite(inner))
        return kNoItem;
      placed = fit(inner);
    }
    if (!placed) {
      const auto quantity = caption_quantity(text);
      if (!quantity.empty()) {
        text = quantity;
        inner = d.width(text, *font);
        if (!fit(inner) && !fit(inner, 1) && !fit(inner, -1))
          return kNoItem;
      } else {
        if (!label.abbreviate)
          return kNoItem;
        double low = 0, high = std::ceil(inner * d.scale);
        while (high - low > 1) {
          const double mid = std::floor((low + high) / 2);
          if (fit(mid * d.dp))
            low = mid;
          else
            high = mid;
        }
        if (!d.readable(text, low * d.dp, *font, 3, inner))
          return kNoItem;
        inner = low * d.dp;
        box.w = inner + 2 * pad;
      }
    }
    layer.add_rect(box.x, box.y, box.w, box.h,
                   alpha_color(pal.edge_badge_bg, 255), pal.edge_badge_border,
                   scale_stroke(design::stroke, d.scale),
                   scale_radius(design::radius, d.scale));
    occupied.push_back(box);
    return layer.add_text(box.x + pad, box.y + box.h / 2, inner, text,
                          pal.text_primary, *font, CanvasTextAlign::Center);
  }
};

// At overview scale many routes use the very same straight corridor. Paint its
// union once, with one dash phase, rather than filling the gaps with other
// wires. Keep bends, terminal segments and the original hit paths per edge.
struct EdgeLane {
  bool vertical;
  double axis;
  Color ink;
  float dash, gap;
  double begin, end;

  bool operator<(const EdgeLane &other) const {
    if (vertical != other.vertical)
      return vertical < other.vertical;
    if (axis != other.axis)
      return axis < other.axis;
    if (ink != other.ink)
      return ink < other.ink;
    if (dash != other.dash)
      return dash < other.dash;
    if (gap != other.gap)
      return gap < other.gap;
    return begin < other.begin;
  }

  CanvasPoint at(double t) const {
    return vertical ? CanvasPoint{axis, t} : CanvasPoint{t, axis};
  }
};

// Tile translation is already integral. Centre each one-dp straight
// stroke between grid lines just as on the browser canvas.
double lane_axis(double value, double scale) {
  return (std::floor(value * scale) + 0.5) / scale;
}

void emit_edge_lanes(Canvas &canvas, std::vector<EdgeLane> &lanes,
                     std::size_t &seq, const GraphDetail &d) {
  if (lanes.empty()) {
    canvas.remove_layer("edge_lanes");
    return;
  }
  std::sort(lanes.begin(), lanes.end());
  std::vector<CanvasItem> items;
  LayerEmit lb(items, seq, 'l');
  for (std::size_t i = 0; i < lanes.size();) {
    auto &run = lanes[i++];
    while (i < lanes.size()) {
      const auto &next = lanes[i];
      if (next.vertical != run.vertical || next.axis != run.axis ||
          next.ink != run.ink || next.dash != run.dash || next.gap != run.gap ||
          next.begin > run.end)
        break;
      run.end = std::max(run.end, next.end);
      ++i;
    }
    run.axis = lane_axis(run.axis, d.scale);
    const double begin = std::floor(run.begin * d.scale + 0.5);
    const double end = std::floor(run.end * d.scale + 0.5);
    // Preserve subpixel runs that would collapse onto one grid line.
    if (begin != end) {
      // The dash length already excludes both feathered caps. Inset
      // equally so the visible dash begins at the snapped grid line.
      const double inset = run.dash > 0 ? 0.25 / d.ratio : 0.0;
      run.begin = (begin + inset) * d.dp;
      run.end = (end - inset) * d.dp;
    }
    lb.add_line({run.at(run.begin), run.at(run.end)}, run.ink, 1.0f, false,
                std::nullopt, run.dash, run.gap);
  }
  canvas.set_layer(
      "edge_lanes", 19,
      std::make_shared<const std::vector<CanvasItem>>(std::move(items)));
}

GraphPortSide opposite_side(GraphPortSide s) {
  switch (s) {
  case GraphPortSide::Left:
    return GraphPortSide::Right;
  case GraphPortSide::Right:
    return GraphPortSide::Left;
  case GraphPortSide::Top:
    return GraphPortSide::Bottom;
  case GraphPortSide::Bottom:
    return GraphPortSide::Top;
  }
  return GraphPortSide::Left;
}

void resolve_edge_anchors(const RoutingScene &scene, const GraphEdge &edge,
                          GraphPoint &out_a, GraphPortSide &out_sa,
                          GraphPoint &out_b, GraphPortSide &out_sb) {
  const GraphNode *src = scene.find(edge.src_node);
  const GraphNode *dst = scene.find(edge.dst_node);
  const GraphPort *sp = (src && !edge.src_port.empty())
                            ? find_graph_port(*src, edge.src_port)
                            : nullptr;
  const GraphPort *dp = (dst && !edge.dst_port.empty())
                            ? find_graph_port(*dst, edge.dst_port)
                            : nullptr;

  out_sa = GraphPortSide::Right;
  out_sb = GraphPortSide::Left;
  const bool actor = (src && src->style == NodeCardStyle::ActorFigure) ||
                     (dst && dst->style == NodeCardStyle::ActorFigure);
  if (src && dst && (actor || (!sp && !dp))) {
    const double scx = src->x + src->width * 0.5;
    const double scy = src->y + src->height * 0.5;
    const double dcx = dst->x + dst->width * 0.5;
    const double dcy = dst->y + dst->height * 0.5;
    const double dx = dcx - scx;
    const double dy = dcy - scy;
    if (actor || std::abs(dy) < 0.55 * (src->height + dst->height)) {
      out_sa = (dx >= 0.0) ? GraphPortSide::Right : GraphPortSide::Left;
      out_sb = opposite_side(out_sa);
    } else if (dy >= 0.0) {
      out_sa = GraphPortSide::Bottom;
      out_sb = GraphPortSide::Top;
    } else if (std::abs(dy) > 1.8 * (src->height + dst->height)) {
      double min_x = src->x, max_x = src->x + src->width;
      for (const GraphNode &n : scene.nodes) {
        min_x = std::min(min_x, n.x);
        max_x = std::max(max_x, n.x + n.width);
      }
      const double scene_mid_x = 0.5 * (min_x + max_x);
      const bool route_right =
          (scx >= scene_mid_x) && (dcx >= scene_mid_x - 80.0);
      out_sa = route_right ? GraphPortSide::Right : GraphPortSide::Left;
      out_sb = out_sa;
    } else {
      out_sa = GraphPortSide::Top;
      out_sb = GraphPortSide::Bottom;
    }
  }
  if (sp)
    out_sa = sp->side;
  if (dp)
    out_sb = dp->side;
  if (src)
    out_a = sp ? port_world_position(*src, *sp)
               : node_anchor_position(*src, out_sa);
  if (dst)
    out_b = dp ? port_world_position(*dst, *dp)
               : node_anchor_position(*dst, out_sb);
}

std::vector<GraphPoint>
round_corridor_polyline(const std::vector<GraphPoint> &corners, double radius) {
  if (corners.size() <= 2u)
    return corners;
  std::vector<GraphPoint> dedup;
  dedup.reserve(corners.size());
  for (const GraphPoint &p : corners) {
    if (dedup.empty() ||
        std::hypot(p.x - dedup.back().x, p.y - dedup.back().y) > 1.0) {
      dedup.push_back(p);
    }
  }
  if (dedup.size() <= 2u)
    return dedup;
  std::vector<GraphPoint> out;
  out.push_back(dedup.front());
  for (std::size_t i = 1u; i + 1u < dedup.size(); ++i) {
    const GraphPoint prev = dedup[i - 1u];
    const GraphPoint curr = dedup[i];
    const GraphPoint next = dedup[i + 1u];
    const double l1 = std::hypot(curr.x - prev.x, curr.y - prev.y);
    const double l2 = std::hypot(next.x - curr.x, next.y - curr.y);
    if (l1 < 2.0 || l2 < 2.0) {
      out.push_back(curr);
      continue;
    }
    const double r = std::min({radius, l1 * 0.45, l2 * 0.45});
    const GraphPoint q0{curr.x + (prev.x - curr.x) * (r / l1),
                        curr.y + (prev.y - curr.y) * (r / l1)};
    const GraphPoint q2{curr.x + (next.x - curr.x) * (r / l2),
                        curr.y + (next.y - curr.y) * (r / l2)};
    out.push_back(q0);
    for (int s = 1; s <= 4; ++s) {
      const double t = static_cast<double>(s) / 4.0;
      const double u = 1.0 - t;
      out.push_back({
          u * u * q0.x + 2.0 * u * t * curr.x + t * t * q2.x,
          u * u * q0.y + 2.0 * u * t * curr.y + t * t * q2.y,
      });
    }
  }
  out.push_back(dedup.back());
  return out;
}

// A step can cross a narrow card between any two curve samples. Its
// axis-aligned segment bounds are exact, including for a reversed or
// zero-length leg.
template <std::size_t N>
bool step_hits_node(const std::array<GraphPoint, N> &points,
                    const GraphNode &node) {
  const GraphBox box{node.x, node.y, node.width, node.height};
  for (std::size_t i = 1; i < points.size(); ++i) {
    const auto &p = points[i - 1];
    const auto &q = points[i];
    if (box.overlaps(std::min(p.x, q.x), std::min(p.y, q.y),
                     std::abs(q.x - p.x), std::abs(q.y - p.y)))
      return true;
  }
  return false;
}

std::vector<GraphPoint> route_edge_from_anchors(
    const RoutingScene &scene, const GraphEdge &edge, GraphPoint a,
    GraphPortSide sa, GraphPoint b, GraphPortSide sb, bool *out_bezier,
    std::size_t lane_idx = 0u, double bidir_bend = 0.0,
    const std::vector<std::array<double, 4>> *group_hdr_boxes = nullptr) {
  if (out_bezier)
    *out_bezier = false;
  if (edge.style == GraphEdgeStyle::Straight) {
    return {a, b};
  }
  if (edge.style == GraphEdgeStyle::TimelineStep) {
    const double mid_x = 0.5 * (a.x + b.x);
    return {a, {mid_x, a.y}, {mid_x, b.y}, b};
  }
  const bool step = edge.style == GraphEdgeStyle::OrthogonalStep;
  const bool vertical = sa == GraphPortSide::Top || sa == GraphPortSide::Bottom;
  const double lane_off =
      static_cast<double>(lane_idx % 5u) * 9.0 + (bidir_bend > 0.0 ? 8.0 : 0.0);
  const double gutter = design::outer_gap + lane_off;
  auto through = [&](double axis) {
    if (vertical)
      return std::array<GraphPoint, 4>{a, GraphPoint{a.x, axis},
                                       GraphPoint{b.x, axis}, b};
    return std::array<GraphPoint, 4>{a, GraphPoint{axis, a.y},
                                     GraphPoint{axis, b.y}, b};
  };
  auto outside = [&](double lo, double hi) {
    return through(sa == GraphPortSide::Right || sa == GraphPortSide::Bottom
                       ? hi + gutter
                       : lo - gutter);
  };
  auto step_points = [](const auto &route) {
    std::vector<GraphPoint> points;
    points.reserve(route.size());
    for (const auto &p : route) {
      if (points.empty() || p.x != points.back().x || p.y != points.back().y)
        points.push_back(p);
    }
    return points;
  };
  bool bypass_ends = false;
  std::array<GraphPoint, 4> curve;
  if (step) {
    const double from = vertical ? a.y : a.x;
    const double to = vertical ? b.y : b.x;
    if (sa == sb) {
      curve = outside(std::min(from, to), std::max(from, to));
      bypass_ends = vertical ? a.x == b.x : a.y == b.y;
    } else if (sb == opposite_side(sa)) {
      curve = through((from + to) * 0.5);
      bypass_ends = sa == GraphPortSide::Right || sa == GraphPortSide::Bottom
                        ? from >= to
                        : from <= to;
    } else {
      const GraphPoint elbow =
          vertical ? GraphPoint{a.x, b.y} : GraphPoint{b.x, a.y};
      curve = {a, elbow, elbow, b};
      const bool forward =
          sa == GraphPortSide::Right || sa == GraphPortSide::Bottom;
      const bool backward =
          sb == GraphPortSide::Right || sb == GraphPortSide::Bottom;
      const double across = vertical ? a.x - b.x : a.y - b.y;
      bypass_ends = (forward ? from >= to : from <= to) ||
                    (backward ? across <= 0 : across >= 0);
    }
  } else {
    curve = route_smooth_bezier(a, sa, b, sb);
  }
  if (!step && std::abs(bidir_bend) > 0.5) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len = std::hypot(dx, dy);
    if (len > 12.0) {
      const double nx = -dy / len;
      const double ny = dx / len;
      curve[1].x += nx * bidir_bend;
      curve[1].y += ny * bidir_bend;
      curve[2].x += nx * bidir_bend;
      curve[2].y += ny * bidir_bend;
    }
  }
  bool hit_obstacle = false;
  double obs_x0 = 1e18;
  double obs_y0 = 1e18;
  double obs_x1 = -1e18;
  double obs_y1 = -1e18;
  auto obstacle = [&](const GraphNode &node) {
    return node.id != edge.src_node && node.id != edge.dst_node;
  };
  auto include = [&](const GraphNode &node) {
    hit_obstacle = true;
    obs_x0 = std::min(obs_x0, node.x);
    obs_y0 = std::min(obs_y0, node.y);
    obs_x1 = std::max(obs_x1, node.x + node.width);
    obs_y1 = std::max(obs_y1, node.y + node.height);
  };
  auto clear_step = [&](const auto &route) {
    bool clear = true;
    for (const GraphNode &node : scene.nodes) {
      if (step_hits_node(route, node) && obstacle(node)) {
        include(node);
        clear = false;
      }
    }
    return clear;
  };
  if (bypass_ends) {
    // Back-facing ports need a corridor outside both terminals, even without a
    // third card.
    include(*scene.find(edge.src_node));
    include(*scene.find(edge.dst_node));
  } else if (step) {
    clear_step(curve);
  } else {
    constexpr double kPad = 14.0;
    for (int ti = 1; ti <= 9; ++ti) {
      const GraphPoint pt =
          cubic_bezier_point(curve, static_cast<double>(ti) * 0.1);
      for (const GraphNode &node : scene.nodes) {
        if (pt.x >= node.x - kPad && pt.x <= node.x + node.width + kPad &&
            pt.y >= node.y - kPad && pt.y <= node.y + node.height + kPad &&
            obstacle(node))
          include(node);
      }
    }
  }
  if (!hit_obstacle) {
    if (step)
      return step_points(curve);
    if (out_bezier)
      *out_bezier = true;
    return {curve.begin(), curve.end()};
  }
  auto hits_group_hdr = [&](double y, double x0, double x1) -> bool {
    if (!group_hdr_boxes)
      return false;
    const double lo = std::min(x0, x1);
    const double hi = std::max(x0, x1);
    for (const auto &hb : *group_hdr_boxes) {
      if (y >= hb[1] - 6.0 && y <= hb[1] + hb[3] + 6.0 && hi >= hb[0] &&
          lo <= hb[0] + hb[2]) {
        return true;
      }
    }
    return false;
  };
  if (!bypass_ends && sa == sb && (step || !vertical)) {
    const auto route = vertical ? outside(std::min({a.y, b.y, obs_y0}),
                                          std::max({a.y, b.y, obs_y1}))
                                : outside(std::min({a.x, b.x, obs_x0}),
                                          std::max({a.x, b.x, obs_x1}));
    if (!step)
      return round_corridor_polyline({route.begin(), route.end()}, 14.0);
    if (clear_step(route))
      return step_points(route);
  }
  std::vector<GraphPoint> corners;
  if (step || sb == opposite_side(sa)) {
    const double clearance = gutter + (step ? 0.0 : 2 * design::stroke);
    auto exit_point = [&](GraphPoint p, GraphPortSide side) {
      const bool along_y =
          side == GraphPortSide::Top || side == GraphPortSide::Bottom;
      const bool forward =
          side == GraphPortSide::Bottom || side == GraphPortSide::Right;
      double reach =
          along_y && !step ? design::outer_gap + lane_off : clearance;
      // Leave room to turn before a card dragged close to a terminal.
      if (step) {
        for (const GraphNode &n : scene.nodes) {
          if (along_y ? (p.x <= n.x || p.x >= n.x + n.width)
                      : (p.y <= n.y || p.y >= n.y + n.height))
            continue;
          const double gap = along_y
                                 ? (forward ? n.y - p.y : p.y - n.y - n.height)
                                 : (forward ? n.x - p.x : p.x - n.x - n.width);
          if (gap >= 0 && gap < 2 * reach && (bypass_ends || obstacle(n)))
            reach = gap / 2;
        }
      }
      (along_y ? p.y : p.x) += forward ? reach : -reach;
      return p;
    };
    const GraphPoint first = exit_point(a, sa);
    const GraphPoint last = exit_point(b, sb);
    auto corridor = [&](double axis) {
      const GraphPoint p =
          vertical ? GraphPoint{axis, first.y} : GraphPoint{first.x, axis};
      const GraphPoint q =
          vertical ? GraphPoint{axis, last.y} : GraphPoint{last.x, axis};
      return std::array<GraphPoint, 6>{a, first, p, q, last, b};
    };
    auto cost = [&](double axis) {
      if (vertical)
        return std::abs(first.x - axis) + std::abs(last.x - axis);
      return std::abs(first.y - axis) + std::abs(last.y - axis) +
             (hits_group_hdr(axis, first.x, last.x) ? 260.0 : 0.0);
    };
    // If both lanes run through more cards, widen to include those cards.
    // Only repeat when a new obstacle extends the corridor envelope.
    const double &lower = vertical ? obs_x0 : obs_y0;
    const double &upper = vertical ? obs_x1 : obs_y1;
    for (;;) {
      const double lo = lower, hi = upper;
      double near_axis = lo - clearance, far_axis = hi + clearance;
      if (cost(far_axis) < cost(near_axis))
        std::swap(near_axis, far_axis);
      const auto route = corridor(near_axis);
      if (!step) {
        corners.assign(route.begin(), route.end());
        break;
      }
      if (clear_step(route))
        return step_points(route);
      const auto other = corridor(far_axis);
      if (clear_step(other))
        return step_points(other);
      if (lo == lower && hi == upper)
        return step_points(route);
    }
  } else {
    const double mid_x = 0.5 * (a.x + b.x);
    const double top_y = obs_y0 - 22.0;
    const double bot_y = obs_y1 + 22.0;
    const double top_cost = std::abs(a.y - top_y) + std::abs(b.y - top_y) +
                            (hits_group_hdr(top_y, a.x, b.x) ? 260.0 : 0.0);
    const double bot_cost = std::abs(a.y - bot_y) + std::abs(b.y - bot_y) +
                            (hits_group_hdr(bot_y, a.x, b.x) ? 260.0 : 0.0);
    const double cy = (top_cost <= bot_cost) ? top_y : bot_y;
    corners = {a, {mid_x, cy}, b};
  }
  return round_corridor_polyline(corners, 14.0);
}

struct SpreadEdgeAnchors {
  GraphPoint a{};
  GraphPortSide sa = GraphPortSide::Right;
  GraphPoint b{};
  GraphPortSide sb = GraphPortSide::Left;
  bool valid = false;
};

std::vector<SpreadEdgeAnchors>
compute_spread_anchors(const RoutingScene &scene) {
  std::vector<SpreadEdgeAnchors> out(scene.edges.size());
  struct SlotRef {
    std::size_t edge_idx = 0;
    bool is_src = true;
    double other_coord = 0.0;
    std::string_view edge_id;
  };
  std::unordered_map<std::string_view, std::vector<SlotRef>> buckets[4];

  for (std::size_t ei = 0u; ei < scene.edges.size(); ++ei) {
    const GraphEdge &e = scene.edges[ei].edge;
    if (e.waypoints.size() >= 2u || e.src_node == e.dst_node)
      continue;
    const GraphNode *src = scene.find(e.src_node);
    const GraphNode *dst = scene.find(e.dst_node);
    if (!src || !dst)
      continue;
    SpreadEdgeAnchors &ea = out[ei];
    resolve_edge_anchors(scene, e, ea.a, ea.sa, ea.b, ea.sb);
    ea.valid = true;

    const bool explicit_src =
        !e.src_port.empty() && find_graph_port(*src, e.src_port) != nullptr;
    const bool explicit_dst =
        !e.dst_port.empty() && find_graph_port(*dst, e.dst_port) != nullptr;
    const double scx = src->x + src->width * 0.5;
    const double scy = src->y + src->height * 0.5;
    const double dcx = dst->x + dst->width * 0.5;
    const double dcy = dst->y + dst->height * 0.5;

    if (!explicit_src) {
      const bool horiz =
          (ea.sa == GraphPortSide::Left || ea.sa == GraphPortSide::Right);
      buckets[static_cast<int>(ea.sa)][e.src_node].push_back(
          SlotRef{ei, true, horiz ? dcy : dcx, e.id});
    }
    if (!explicit_dst) {
      const bool horiz =
          (ea.sb == GraphPortSide::Left || ea.sb == GraphPortSide::Right);
      buckets[static_cast<int>(ea.sb)][e.dst_node].push_back(
          SlotRef{ei, false, horiz ? scy : scx, e.id});
    }
  }

  for (int side_i = 0; side_i < 4; ++side_i) {
    const GraphPortSide side = static_cast<GraphPortSide>(side_i);
    for (auto &[nid, list] : buckets[side_i]) {
      const GraphNode *node = scene.find(nid);
      if (!node || list.empty())
        continue;
      std::sort(list.begin(), list.end(),
                [](const SlotRef &lhs, const SlotRef &rhs) {
                  if (std::abs(lhs.other_coord - rhs.other_coord) > 1e-4) {
                    return lhs.other_coord < rhs.other_coord;
                  }
                  if (lhs.is_src != rhs.is_src)
                    return lhs.is_src;
                  return lhs.edge_id < rhs.edge_id;
                });
      const std::size_t k = list.size();
      for (std::size_t idx = 0u; idx < k; ++idx) {
        const double t = (k == 1u)
                             ? 0.5
                             : (0.10 + 0.80 * (static_cast<double>(idx) /
                                               static_cast<double>(k - 1u)));
        const GraphPoint pt = node_anchor_position(*node, side, t);
        if (list[idx].is_src)
          out[list[idx].edge_idx].a = pt;
        else
          out[list[idx].edge_idx].b = pt;
      }
    }
  }
  return out;
}

std::vector<GraphPoint> self_loop(const GraphNode &node) {
  const double rx = node.x + node.width;
  const double cy = node.y + node.height * 0.5;
  const double delta = std::min(0.25, design::line_box(design::body) /
                                          (2 * std::max(1.0, node.height)));
  return {
      node_anchor_position(node, GraphPortSide::Right, 0.5 - delta),
      {rx + 56.0, cy - 42.0},
      {rx + 56.0, cy + 42.0},
      node_anchor_position(node, GraphPortSide::Right, 0.5 + delta),
  };
}

CanvasPoint to_cp(GraphPoint p) { return {p.x, p.y}; }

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
      pal.card_selected_bg,
      pal.card_selected_border);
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
                  double right, double cy, double available,
                  bool dimmed = false) {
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

GraphSeverity diagnostic_level(std::string_view severity) {
  if (severity == "error")
    return GraphSeverity::Error;
  if (severity == "warning")
    return GraphSeverity::Warning;
  return GraphSeverity::Info;
}

std::optional<GraphPoint>
diagnostic_anchor(const std::vector<GraphPoint> &points, bool bezier,
                  double dp) {
  const double minimum = 10 * design::unit * dp;
  if (bezier) {
    const auto a = points.front(), b = points.back();
    if (std::hypot(b.x - a.x, b.y - a.y) < minimum)
      return std::nullopt;
    return cubic_bezier_point({points[0], points[1], points[2], points[3]},
                              0.5);
  }
  const auto segment = longest_edge_segment(points, minimum);
  if (!segment)
    return std::nullopt;
  const auto a = points[*segment], b = points[*segment + 1];
  return GraphPoint{(a.x + b.x) / 2, (a.y + b.y) / 2};
}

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

bool has_top_port(const GraphNode &n, const NodeGraphOptions &opts) {
  return opts.show_ports &&
         std::any_of(n.ports.begin(), n.ports.end(), [](const GraphPort &p) {
           return p.side == GraphPortSide::Top;
         });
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
  const double u = d.dp;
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

  // 1. Groups layer (order 0): full-width draggable title bars, collapse
  // chevrons & count badges.
  const auto lane = std::find_if(
      scene.guides.begin(), scene.guides.end(), [](const GraphGuide &guide) {
        return guide.kind == GraphGuideKind::StateGuide;
      });
  constexpr double pen = design::stroke;
  constexpr double group_radius = 2 * design::radius + design::unit / 2;
  const double toggle_width = (design::pointer_target + design::gap) * u;
  std::vector<GraphBox> placed_edge_labels;
  std::vector<std::array<double, 4>> group_hdr_boxes;
  group_hdr_boxes.reserve(scene.groups.size());
  std::vector<CanvasItem> group_items;
  LayerEmit g_lb(group_items, seq, 'g');
  auto own_label = [&](std::string_view id, LabelLayer layer, std::size_t item,
                       GraphLabelKind kind = GraphLabelKind::Title) {
    if (item != kNoItem)
      out.label_runs.push_back({std::string(id), layer, item, kind});
  };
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
      group_hdr_boxes.push_back(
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
            placed_edge_labels.emplace_back(GraphBox{g.x, g.y, w, tab_h}));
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
      own_label(g.id, LabelLayer::Groups,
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
        out.labels.push_back(placed_edge_labels.emplace_back(
            GraphBox{g.x, g.y, column, g.height}));
        if (d.compact()) {
          g_lb.add_line(
              {{g.x + column, g.y + rim}, {g.x + column, g.y + g.height - rim}},
              pal.card_rule, scale_stroke(1.1f, scale));
        }
        own_label(g.id, LabelLayer::Groups,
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
        out.labels.push_back(placed_edge_labels.emplace_back(
            GraphBox{g.x, g.y, g.width, hdr_h}));
      const double mid = g.y + hdr_h / 2;
      // A boundary that offers no interaction is plain notation, as on the web.
      if (font && g.kind == GraphGroupKind::Boundary && !g.draggable &&
          !g.collapsible && !g.collapsed) {
        own_label(g.id, LabelLayer::Groups,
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
          own_label(g.id, LabelLayer::Groups,
                    g_lb.add_text(left, mid, right - left, tagged,
                                  pal.text_primary, *font));
          continue;
        }
      }
      own_label(g.id, LabelLayer::Groups,
                g_lb.add_text(left, mid, right - left, g.title,
                              pal.text_primary, *font));
    }
  }
  const auto retain = [&](LabelLayer layer, std::vector<CanvasItem> &&items) {
    return out.label_layers[static_cast<std::size_t>(layer)] =
               std::make_shared<const std::vector<CanvasItem>>(
                   std::move(items));
  };
  canvas.set_layer("groups", 0,
                   retain(LabelLayer::Groups, std::move(group_items)));

  // 2. Guides layer (order 10)
  RoutingScene vis_scene(scene);
  const auto &node_id_set = vis_scene.by_id;
  std::vector<CanvasItem> guide_items;
  LayerEmit u_lb(guide_items, seq, 'u');
  std::vector<GraphBox> tick_labels;
  if (!scene.guides.empty()) {
    std::sort(group_hdr_boxes.begin(), group_hdr_boxes.end(),
              [](const auto &a, const auto &b) { return a[1] < b[1]; });
  }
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
      if (std::any_of(tick_labels.begin(), tick_labels.end(),
                      [&](const GraphBox &placed) {
                        return placed.overlaps(tick.x, tick.y, tick.w, tick.h,
                                               design::gap * u);
                      }))
        continue;
      u_lb.add_text(tick.x, tick.y + tick.h * 0.5, tick.w, gd.label,
                    pal.text_secondary, d.body, CanvasTextAlign::Center);
      tick_labels.push_back(tick);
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
  canvas.set_layer(
      "guides", 10,
      std::make_shared<const std::vector<CanvasItem>>(std::move(guide_items)));

  // 3. Edges layer (order 20): collapsed-group aggregation, weight filter,
  // group boundary highlight & bidir arcs.
  std::unordered_map<std::string_view, std::string_view> parents;
  if (!focus_groups.empty()) {
    parents.reserve(scene.nodes.size() + scene.groups.size());
    for (const auto &n : scene.nodes) {
      if (!n.parent_group_id.empty())
        parents.emplace(n.id, n.parent_group_id);
    }
    for (const auto &g : scene.groups) {
      if (!g.parent_group_id.empty())
        parents.emplace(g.id, g.parent_group_id);
    }
  }

  bool reserve_diagnostics =
      d.summary() && std::any_of(vis_scene.nodes.begin(), vis_scene.nodes.end(),
                                 [](const GraphNode &n) {
                                   return !n.diagnostic_severity.empty();
                                 });
  std::vector<GraphNode> proxies;
  for (const GraphGroup &g : scene.groups) {
    if (g.collapsed && !is_group_hidden_by_ancestor(scene, g.id)) {
      GraphNode proxy;
      proxy.id = g.id;
      proxy.style = NodeCardStyle::SystemBox;
      proxy.x = g.x;
      proxy.y = g.y;
      proxy.width = g.width;
      proxy.height = g.height;
      proxies.push_back(std::move(proxy));
    }
  }
  for (const auto &proxy : proxies)
    vis_scene.add_node(proxy);
  auto in_focus_group = [&](std::string_view id) {
    if (focus_groups.empty())
      return false;
    for (std::size_t depth = 0; depth <= scene.groups.size(); ++depth) {
      if (focus_groups.count(id))
        return true;
      const auto parent = parents.find(id);
      if (parent == parents.end())
        break;
      id = parent->second;
    }
    return false;
  };

  std::unordered_set<std::string> dir_pair_set;
  const auto add_edge = [&](const GraphEdge &edge) {
    vis_scene.edges.push_back(
        {edge, in_focus_group(edge.src_node), in_focus_group(edge.dst_node)});
    dir_pair_set.insert(edge.src_node + "\n" + edge.dst_node);
  };
  // References to unordered_map elements survive rehashing.
  std::unordered_map<std::string, GraphEdge> aggregates;
  for (const GraphEdge &e : scene.edges) {
    if (proxies.empty() ||
        (node_id_set.count(e.src_node) && node_id_set.count(e.dst_node))) {
      add_edge(e);
      continue;
    }
    const std::string vs = visible_endpoint_for_node(scene, e.src_node);
    const std::string vd = visible_endpoint_for_node(scene, e.dst_node);
    if (vs == e.src_node && vd == e.dst_node) {
      add_edge(e);
      continue;
    }
    if (vs == vd)
      continue;
    auto [entry, inserted] = aggregates.try_emplace(vs + "\n" + vd, e);
    auto &ge = entry->second;
    if (inserted) {
      ge.id = "agg:" + vs + "->" + vd;
      ge.src_node = vs;
      ge.dst_node = vd;
      if (vs != e.src_node)
        ge.src_port.clear();
      if (vd != e.dst_node)
        ge.dst_port.clear();
      ge.waypoints.clear();
      ge.show_label = false;
      if (ge.label.empty())
        ge.label = std::to_string(ge.weight);
      add_edge(ge);
    } else {
      ge.weight += std::max(1u, e.weight);
      ge.highlighted = ge.highlighted || e.highlighted;
      if (diagnostic_level(e.diagnostic_severity) >
          diagnostic_level(ge.diagnostic_severity))
        ge.diagnostic_severity = e.diagnostic_severity;
      ge.label = localize("{count} deps",
                          {{"count", std::to_string(ge.weight)}});
    }
  }

  std::unordered_set<std::string_view> focus_nodes;
  for (const std::string &sid : selected_ids) {
    if (node_id_set.count(sid) > 0u || (group_id_set.count(sid) > 0u)) {
      focus_nodes.insert(sid);
    }
  }
  if (!hovered_id.empty() && (node_id_set.count(hovered_id) > 0u ||
                              group_id_set.count(hovered_id) > 0u)) {
    focus_nodes.insert(hovered_id);
  }
  const bool has_node_focus = !focus_nodes.empty() || !focus_groups.empty();
  const bool dense_graph = vis_scene.edges.size() > 24u;
  std::unordered_set<std::string_view> focus_neighbors;
  if (has_node_focus) {
    for (const auto &entry : vis_scene.edges) {
      const auto &e = entry.edge;
      if (focus_nodes.count(e.src_node) > 0u)
        focus_neighbors.insert(e.dst_node);
      if (focus_nodes.count(e.dst_node) > 0u)
        focus_neighbors.insert(e.src_node);
    }
  }

  std::size_t active_edge_count = 0u;
  bool reserve_tips = false;
  for (std::size_t ei = 0u; ei < vis_scene.edges.size(); ++ei) {
    const auto &ent = vis_scene.edges[ei];
    const auto &e = ent.edge;
    const bool is_sel = selected_ids.count(e.id) > 0u;
    const bool is_hov = (!hovered_id.empty() && hovered_id == e.id);
    const bool incident =
        (focus_nodes.count(e.src_node) > 0u) ||
        (focus_nodes.count(e.dst_node) > 0u) ||
        (ent.raw_src_in_focus_grp != ent.raw_dst_in_focus_grp &&
         (ent.raw_src_in_focus_grp || ent.raw_dst_in_focus_grp));
    const bool active = is_sel || is_hov || e.highlighted || incident;
    if (active)
      ++active_edge_count;
    if (d.summary() && !e.diagnostic_severity.empty())
      reserve_diagnostics = true;
    if (d.compact() && !e.label.empty() &&
        (active || (!dense_graph && d.summary()) ||
         (e.show_label && e.waypoints.size() >= 2u)))
      reserve_tips = true;
  }

  const auto spread_anchors = compute_spread_anchors(vis_scene);
  std::vector<CanvasItem> edge_items, active_edge_items;
  std::vector<EdgeLane> lanes;
  std::array<std::vector<EdgeCaption>, 3> captions;
  LayerEmit base_edges(edge_items, seq, 'e');
  LayerEmit active_edges(active_edge_items, seq, 'f');
  for (std::size_t ei = 0u; ei < vis_scene.edges.size(); ++ei) {
    const auto &ent = vis_scene.edges[ei];
    const auto &e = ent.edge;
    const bool is_sel = selected_ids.count(e.id) > 0u;
    const bool is_hov = (!hovered_id.empty() && hovered_id == e.id);
    const bool is_out = (focus_nodes.count(e.src_node) > 0u) ||
                        (ent.raw_src_in_focus_grp && !ent.raw_dst_in_focus_grp);
    const bool is_in = (focus_nodes.count(e.dst_node) > 0u) ||
                       (ent.raw_dst_in_focus_grp && !ent.raw_src_in_focus_grp);
    const bool incident = is_out || is_in;
    const bool active_edge = is_sel || is_hov || e.highlighted || incident;

    if (opts.min_edge_weight > 1u && !active_edge &&
        e.weight < opts.min_edge_weight) {
      continue;
    }

    const bool has_reverse =
        (e.src_node != e.dst_node) &&
        (dir_pair_set.count(e.dst_node + "\n" + e.src_node) > 0u);
    const double bidir_bend =
        has_reverse ? ((e.src_node < e.dst_node) ? 20.0 : -20.0) : 0.0;

    const auto *authored_path =
        e.waypoints.size() >= 2u ? &e.waypoints : nullptr;
    bool is_bezier =
        e.waypoints.size() == 4u && e.style == GraphEdgeStyle::SmoothBezier;
    std::vector<GraphPoint> automatic;
    if (!authored_path) {
      const auto &anchors = spread_anchors[ei];
      if (anchors.valid) {
        automatic = route_edge_from_anchors(vis_scene, e, anchors.a, anchors.sa,
                                            anchors.b, anchors.sb, &is_bezier,
                                            ei, bidir_bend, &group_hdr_boxes);
      } else if (e.src_node == e.dst_node) {
        if (const auto *node = vis_scene.find(e.src_node)) {
          automatic = self_loop(*node);
          is_bezier = true;
        }
      }
    }
    const auto &pts = authored_path ? *authored_path : automatic;
    if (pts.size() < 2u)
      continue;

    const bool dim = !active_edge && (e.dimmed || has_node_focus);
    const float base_w = active_edge   ? (is_sel   ? 2.5f
                                          : is_out ? 2.25f
                                                   : 2.05f)
                         : dim         ? 1.1f
                         : dense_graph ? 1.25f
                                       : 1.75f;
    Color base_stroke =
        e.custom_color.value_or((e.color_role == GraphColorRole::Neutral)
                                    ? pal.edge_default
                                    : role_color(pal, e.color_role));
    if (is_sel) {
      base_stroke = pal.card_selected_border;
    } else if (is_hov) {
      base_stroke = mix_color(base_stroke, pal.text_primary, 0.35);
    } else if (e.highlighted) {
      base_stroke = pal.accent;
    } else if (incident) {
      if (e.color_role == GraphColorRole::Neutral) {
        base_stroke = is_out ? pal.blue : pal.amber;
      } else {
        base_stroke = mix_color(base_stroke, pal.text_primary, 0.2);
      }
    } else if (!dim) {
      const auto diagnostic = diagnostic_level(e.diagnostic_severity);
      if (diagnostic != GraphSeverity::Info) {
        base_stroke = severity_color(pal, diagnostic);
        if (d.summary()) {
          if (const auto center = diagnostic_anchor(pts, is_bezier, u))
            out.diagnostic_edges.emplace_back(*center, diagnostic);
        }
      }
    }
    const Color stroke = graph_ink_color(pal, base_stroke);
    const float weight =
        static_cast<float>(std::min(e.weight > 0u ? e.weight - 1u : 0u, 5u));
    const float floor = active_edge ? 2.0f : dim ? 1.0f : 1.25f;
    const float sw = std::max(
        floor, scale_stroke(std::min(base_w + 0.12f * weight, 2.9f), scale));
    const bool overview = dense_graph && !d.summary() && !active_edge;
    const bool dotted = e.stroke == GraphEdgeStroke::Dotted;
    const bool patterned = e.stroke != GraphEdgeStroke::Solid;
    // Canvas feathers both ends over half a device pixel. Transfer the
    // extra coverage to the gap without changing the browser's pitch.
    const float caps = static_cast<float>(0.5 / d.ratio);
    const float dash_dp =
        patterned ? std::max(dotted ? 1.5f : 3.0f,
                             scale_dash(dotted ? 2.0f : 6.0f, scale)) -
                        caps
                  : 0.0f;
    const float gap_dp =
        patterned ? std::max(overview ? (dotted ? 3.5f : 4.0f) : 2.0f,
                             scale_dash(dotted ? 3.4f : 4.2f, scale)) +
                        caps
                  : 0.0f;

    // Lift only the paint. Keep crossing hit priority in the original scene
    // order.
    LayerEmit &e_lb = active_edge ? active_edges : base_edges;
    auto path = [&](LayerEmit &layer, Color color, float width, bool hit,
                    bool dashed) {
      const float dash = dashed ? dash_dp : 0.0f;
      const float gap = dashed ? gap_dp : 0.0f;
      if (is_bezier && pts.size() == 4u) {
        return layer.add_bezier(to_cp(pts[0]), to_cp(pts[1]), to_cp(pts[2]),
                                to_cp(pts[3]), color, width, hit, std::nullopt,
                                dash, gap);
      }
      auto section = [&](std::size_t first, std::size_t last) {
        std::vector<CanvasPoint> points;
        points.reserve(last - first + 1);
        for (std::size_t i = first; i <= last; ++i) {
          auto p = to_cp(pts[i]);
          if (overview && !hit) {
            if ((i && pts[i - 1].x == p.x) ||
                (i + 1 < pts.size() && pts[i + 1].x == p.x))
              p.x = lane_axis(p.x, scale);
            if ((i && pts[i - 1].y == p.y) ||
                (i + 1 < pts.size() && pts[i + 1].y == p.y))
              p.y = lane_axis(p.y, scale);
          }
          points.push_back(p);
        }
        return layer.add_line(std::move(points), color, width, hit,
                              std::nullopt, dash, gap);
      };
      std::size_t first = 0;
      if (overview && !hit) {
        for (std::size_t i = 2; i + 1 < pts.size(); ++i) {
          const auto a = pts[i - 1], b = pts[i];
          const bool vertical = a.x == b.x;
          if (vertical == (a.y == b.y))
            continue; // diagonal or zero length
          const double x = vertical ? a.y : a.x, y = vertical ? b.y : b.x;
          lanes.push_back({vertical, vertical ? a.x : a.y, color, dash, gap,
                           std::min(x, y), std::max(x, y)});
          if (i - 1 > first)
            section(first, i - 1);
          first = i;
        }
      }
      return section(first, pts.size() - 1);
    };
    if (opts.show_edge_casing && active_edge) {
      path(e_lb, pal.edge_casing,
           sw + std::max(2.0f, scale_stroke(2.4f, scale)), false, false);
    }
    const bool separate_ink = active_edge || overview;
    if (out.edge_primary_item.emplace(e.id, edge_items.size()).second)
      base_edges.next_hit('E', e.id);
    const std::string eid =
        path(base_edges, separate_ink ? alpha_color(stroke, 0) : stroke, sw,
             true, true);
    if (separate_ink)
      path(e_lb, stroke, overview ? 1.0f : sw, false, true);
    out.item_to_target.emplace(eid, HitTarget{HitTarget::Kind::Edge, e.id, {}});
    if (is_sel)
      out.selected_canvas_items.push_back(eid);

    const bool crowded =
        overview || (dense_graph && !d.summary() && active_edge_count > 10u &&
                     !is_sel && !is_hov && !e.highlighted);
    const double size =
        crowded       ? std::clamp(8.5 * scale, active_edge ? 4.5 : 3.75, 5.5)
        : is_sel      ? 8.5
        : active_edge ? 7.5
        : dense_graph ? 5.5
                      : 6.5;
    const float arrow = static_cast<float>(size / std::min(scale, 1.15));
    auto marker = [&](GraphMarker kind, bool tail, bool socket) {
      const GraphPoint tip = tail ? pts.front() : pts.back();
      if (kind == GraphMarker::None) {
        if (reserve_tips || reserve_diagnostics)
          placed_edge_labels.push_back({tip.x, tip.y, 0, 0});
        return;
      }
      GraphPoint tangent{};
      double length = 0;
      // A cubic's first distinct control point gives its endpoint tangent too.
      for (std::size_t i = 1; i < pts.size(); ++i) {
        const auto &from = pts[tail ? i : pts.size() - 1 - i];
        tangent = {tip.x - from.x, tip.y - from.y};
        length = std::hypot(tangent.x, tangent.y);
        if (length >= 1e-4)
          break;
      }
      if (length < 1e-4)
        return;
      const double pull = socket && opts.show_ports && d.compact()
                              ? (d.summary() ? 8.0 : 4.0)
                              : 1.5;
      const double offset = pull * u / length;
      const CanvasPoint to{tip.x - tangent.x * offset,
                           tip.y - tangent.y * offset};
      if (reserve_tips || reserve_diagnostics) {
        const double r =
            kind == GraphMarker::OpenArrow || kind == GraphMarker::FilledArrow
                ? arrow
                : 2 * arrow;
        placed_edge_labels.push_back({to.x - r, to.y - r, 2 * r, 2 * r});
      }
      const CanvasPoint from{to.x - tangent.x, to.y - tangent.y};
      float pen = scale_stroke(1.6f, scale);
      if (kind == GraphMarker::OpenArrow)
        pen = std::max(pen, !active_edge ? 1.0f : crowded ? 1.25f : 1.6f);
      emit_end_marker(e_lb, from, to, kind, stroke, pal.canvas_bg, arrow, pen,
                      crowded ? 0.4 : 0.5,
                      opts.show_edge_casing && active_edge && !crowded);
    };
    marker(e.head_marker, false, !e.dst_port.empty());
    marker(e.tail_marker, true, !e.src_port.empty());

    if (!reserve_tips || e.label.empty() ||
        (e.style == GraphEdgeStyle::TimelineStep && !e.show_label))
      continue;
    const bool focused =
        is_sel || is_hov || (active_edge && active_edge_count <= 10u);
    const bool authored = e.show_label && e.waypoints.size() >= 2u;
    if (authored || focused ||
        (!dense_graph && ((e.show_label && d.summary()) || d.full()))) {
      const auto priority = is_sel || is_hov ? 0 : active_edge ? 1 : 2;
      captions[priority].push_back({e.id, e.label, std::move(automatic),
                                    authored_path, is_bezier,
                                    focused || (e.show_label && !dense_graph)});
    }
  }
  // Resolve all terminal marks first. A later wire must not run over text,
  // and the focused caption gets first choice of shared space.
  EdgeCaptionLayout layout{d, vis_scene.nodes, group_hdr_boxes,
                           placed_edge_labels};
  for (const auto &queue : captions) {
    for (const auto &label : queue) {
      const auto item = layout.paint(label, active_edges, pal);
      if (item == kNoItem)
        continue;
      own_label(label.id, LabelLayer::Edges, item, GraphLabelKind::Caption);
      out.labels.push_back(placed_edge_labels.back());
    }
  }
  emit_edge_lanes(canvas, lanes, seq, d);
  out.edges =
      std::make_shared<const std::vector<CanvasItem>>(std::move(edge_items));
  canvas.set_layer("edges", 20, out.edges);
  canvas.set_layer("edges_active", 25,
                   retain(LabelLayer::Edges, std::move(active_edge_items)));

  // 4. Nodes + Ports layer (order 30 background, order 35 selected/active cards
  // so text never bleeds through)
  std::vector<CanvasItem> node_items;
  std::vector<CanvasItem> active_node_items;
  LayerEmit n_lb(node_items, seq, 'n');
  LayerEmit a_lb(active_node_items, seq, 'a');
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
        (n.dimmed || (dense_graph && has_node_focus &&
                      !focus_neighbors.count(n.id) && !in_focus_group(n.id)));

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
    own_label(n.id, layer, d.title_item);
    own_label(n.id, layer, d.tag_item, GraphLabelKind::Tag);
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
  if (!out.diagnostic_nodes.empty() || !out.diagnostic_edges.empty()) {
    out.diagnostic_obstacles = std::move(placed_edge_labels);
    out.diagnostic_obstacles.insert(out.diagnostic_obstacles.end(),
                                    tick_labels.begin(), tick_labels.end());
    for (const auto &[x, y, w, h] : group_hdr_boxes)
      out.diagnostic_obstacles.push_back({x, y, w, h});
  }
  // Retire the old raised layer before its stable IDs can return to the base
  // layer.
  canvas.remove_layer("nodes_active");
  canvas.set_layer("nodes", 30,
                   retain(LabelLayer::Nodes, std::move(node_items)));
  canvas.set_layer(
      "nodes_active", 35,
      retain(LabelLayer::ActiveNodes, std::move(active_node_items)));

  return out;
}

void render_decorations_layer(
    Canvas &canvas, const GraphScene &scene, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, const CanvasView &view, CanvasPoint view_size,
    const WirePreviewState &wire, const MarqueeState &marquee,
    const std::vector<AlignmentGuideLine> &guides,
    const std::unordered_set<std::string> &selected_ids, RenderOutput &out,
    std::size_t &seq) {
  const double scale = view.scale_x;
  const GraphDetail d(canvas, lod_for_scale(scale, opts.forced_lod), scale);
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
  if (opts.show_minimap && scene.nodes.size() >= 6u && view_size.x >= 440.0 &&
      view_size.y >= 260.0) {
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
  canvas.set_layer(
      "decorations", 40,
      std::make_shared<const std::vector<CanvasItem>>(std::move(dec_items)));
}

} // namespace rmlui_visual
