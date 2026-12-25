#include <rmlui_visual/context_menu.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/node_graph.hpp>
#include <rmlui_visual/visual_layout.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>

#include "../core/node_graph/src/node_graph_renderer.hpp"
#include "canvas_harness.hpp"
#include "check.hpp"

#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <type_traits>

namespace {

using namespace rmlui_visual;

void prepare_body(CanvasHarness &h, NodeGraphView &view) {
  h.body().SetProperty("display", "block");
  h.body().SetProperty("width", "100%");
  h.body().SetProperty("height", "100%");
  view.canvas().element()->SetProperty("width", "100%");
  view.canvas().element()->SetProperty("height", "100%");
}

void render_workflow_dark_and_light_zero_drops() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphView view(h.body(), "workflow");
  prepare_body(h, view);

  GraphScene scene = make_sample_workflow_graph();
  GraphNode actor;
  actor.id = "uml:actor";
  actor.title = "Reviewer";
  actor.style = NodeCardStyle::ActorFigure;
  actor.color_role = GraphColorRole::Teal;
  actor.x = 76;
  actor.y = 430;
  actor.width = 110;
  actor.height = 100;
  scene.nodes.push_back(std::move(actor));

  GraphNode state;
  state.id = "uml:state";
  state.title = "Ready";
  state.style = NodeCardStyle::StateBox;
  state.color_role = GraphColorRole::Amber;
  state.x = 240;
  state.y = 430;
  state.width = 140;
  state.height = 76;
  scene.nodes.push_back(std::move(state));

  view.set_scene(std::move(scene));
  view.set_theme(h.workbench(), false);
  h.frame();
  view.fit_view();
  view.update();
  h.frame();

  const CanvasStats st_dark = view.stats();
  check(st_dark.items_built > 0u && st_dark.dropped_items == 0u &&
            st_dark.visible_tiles > 0u,
        "Dark workflow scene rendered items cleanly");

  h.set_theme(BuiltinTheme::Light2026);
  view.set_theme(h.workbench(), true);
  h.frame();
  view.update();
  h.frame();
  check(view.stats().dropped_items == 0u,
        "Light workflow scene rendered without dropped items");
  check(h.log.empty(),
        "NodeGraphView logged no RmlUi errors across Dark and Light themes");
}

void uniform_zoom_lod_transitions_and_selection() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphView view(h.body(), "zoom_lod");
  prepare_body(h, view);

  view.set_scene(make_sample_workflow_graph());
  view.set_theme(h.workbench(), false);
  h.frame();

  view.set_selection({"node:ksampler"});
  GraphZoomLod previous = GraphZoomLod::Micro;
  std::array<bool, 4> seen{};
  for (const double scale : {0.2, 0.5, 0.75, 1.0, 1.5, 2.0}) {
    view.reset_zoom();
    view.zoom_by(scale);
    const auto level = view.zoom_lod();
    check(level >= previous, "Zooming in never removes a reference level");
    seen[static_cast<std::size_t>(level)] = true;
    previous = level;
    check(std::abs(view.view().scale_x - view.view().scale_y) < 1e-6,
          "2D zoom keeps uniform X/Y scale");
    check(view.selection().size() == 1u &&
              view.selection().front() == "node:ksampler",
          "Changing detail preserves the selected stage");
  }
  check(std::all_of(seen.begin(), seen.end(),
                    [](bool visible) { return visible; }),
        "The zoom range exposes silhouette, identity, summary and detail");
  check(view.focus_edge("edge:model"),
        "Focusing an edge moves viewport cleanly");
  check(h.log.empty(), "Zoom/LOD transitions logged no RmlUi errors");
}

void sequence_disclosure_uses_projected_height() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphOptions options;
  options.grid_style = GraphGridStyle::None;
  options.show_shadows = false;
  NodeGraphView view(h.body(), "lifeline", options);
  prepare_body(h, view);
  h.frame();

  GraphScene scene;
  GraphNode n;
  n.id = "stage";
  n.style = NodeCardStyle::LifelineBox;
  n.title = "decode_png";
  n.subtitle = "CPU: 2 ms";
  n.header_tag = "stage";
  n.x = 8;
  n.y = 48;
  n.width = 240;
  n.height = 56;
  scene.nodes.push_back(n);
  view.set_scene(scene);
  view.set_theme(h.workbench());
  view.set_selection({n.id});
  const auto project = [&](double scale) {
    view.canvas().set_view({{0, 0}, scale, scale});
    view.update();
    h.frame();
  };

  // Keep the header in one tile so a generated run is a single visible line.
  project(0.55);
  check(view.stats().strings_generated == 1,
        "Compact lifeline should show only its name");
  const auto p = view.view().to_view({n.x + n.width - 24.0, n.y});
  const int x = static_cast<int>(p.x);
  const int y = static_cast<int>(p.y);
  const auto fill = h.pixel(x, y + 5);
  for (int row = 5; row < static_cast<int>(n.height * 0.55) - 5; ++row) {
    check(h.pixel(x, y + row) == fill,
          "An interior rule or empty band crosses the compact lifeline title");
  }
  const auto selected = h.pixels();
  scene.nodes.front().dimmed = true;
  view.set_scene(scene);
  view.set_selection({n.id});
  h.frame();
  check(selected == h.pixels(),
        "A dimmed stage must regain full title contrast when selected");

  const double required =
      2 * design::body + 2 * design::leading + 2 * design::gap;
  project((required - 1) / n.height);
  check(view.stats().strings_generated == 1,
        "Summary does not squeeze two lines into a short header");
  const auto level = view.zoom_lod();
  view.zoom_by((required + 1) / (required - 1));
  h.frame();
  check(view.zoom_lod() == level && view.stats().strings_generated == 2,
        "A subtitle becomes visible inside the same zoom tier when it fits");
  project(1.0);
  check(view.stats().strings_generated == 2,
        "The subtitle takes priority over the stage tag");
  project(2.0);
  check(view.stats().strings_generated == 3,
        "Zooming in restores the tag once three lines fit");
  check(view.scene().nodes.front().height == n.height &&
            view.selection().size() == 1 && view.selection().front() == n.id,
        "Disclosure neither relayouts nor deselects the lifeline");

  scene.nodes.front().title = "decode_png_with_alpha";
  scene.nodes.front().subtitle.clear();
  scene.nodes.front().badge = "42";
  scene.nodes.front().width = 130;
  scene.nodes.front().height = 120;
  view.set_scene(scene);
  project(1.0);
  check(view.stats().strings_generated == 1,
        "An elided name takes priority over both tag and badge");
}

void silhouette_hides_unreadable_labels_and_chrome() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphView view(h.body(), "small_cards");
  prepare_body(h, view);
  h.frame();
  GraphScene scene;
  GraphGroup group;
  group.id = "batch";
  group.title = "Batch";
  group.x = 48;
  group.y = 48;
  group.width = 360;
  group.height = 240;
  group.auto_fit = false;
  scene.groups.push_back(group);
  GraphNode n;
  n.id = "layer";
  n.parent_group_id = group.id;
  n.style = NodeCardStyle::SystemBox;
  n.x = 100;
  n.y = 124;
  n.width = 148;
  n.height = 96;
  n.title = "decode_png";
  n.subtitle = "Throughput";
  n.header_tag = "process";
  n.badge = "cached";
  n.callout_badge = "warning";
  n.callout_severity = GraphSeverity::Warning;
  n.execution_state = NodeExecutionState::Warning;
  scene.nodes.push_back(n);
  view.canvas().set_view({{0, 0}, 0.26, 0.26});
  view.set_scene(scene);
  h.frame();
  const auto only_group = [&] {
    const auto labels = view.visible_labels();
    return view.stats().strings_generated == 1 && labels.size() == 1 &&
           labels[0].id == group.id && labels[0].text == group.title;
  };
  check(only_group(), "Tiny cards show no fragments or badges, while their "
                      "group keeps its name in the empty strip above them");
  check(view.canvas().hit(view.view().to_view({174, 172})).has_value(),
        "A silhouette remains selectable");
  scene.nodes.front().title = "i\xCC\x81i\xCC\x81i\xCC\x81WWWWWWWW";
  view.set_scene(scene);
  h.frame();
  check(only_group(), "Combining marks do not count toward a readable prefix");
  // New glyphs replace the font atlas, and the group's tile is then generated
  // twice in one frame. Count the runs of a second build with a warm atlas.
  const auto repaint = [&] {
    for (int pass = 0; pass < 2; ++pass) {
      view.set_scene(scene);
      h.frame();
    }
  };
  scene.nodes.front().title = "decode_png_with_alpha";
  scene.nodes.front().width = 300;
  repaint();
  check(view.stats().strings_generated == 2,
        "A wide silhouette keeps an elided name without any metadata");
  const auto elided = view.visible_labels();
  check(std::any_of(elided.begin(), elided.end(),
                    [&](const GraphLabel &label) {
                      const auto &full = scene.nodes.front().title;
                      return label.id == n.id && label.text != full &&
                             label.text.compare(0, 4, full, 0, 4) == 0 &&
                             label.bounds.width > 0;
                    }),
        "The reported label is the shortened run, not the source title");
  scene.nodes.front().width = n.width;
  scene.nodes.front().title = "OK";
  repaint();
  check(view.stats().strings_generated == 2,
        "A short unelided title can remain on a large enough silhouette");
  scene.nodes.front().height = design::line_box(design::title) * 2;
  view.set_scene(scene);
  view.canvas().set_view({{0, 0}, 0.55, 0.55});
  view.update();
  h.frame();
  check(view.stats().strings_generated == 2,
        "At compact zoom only the card and group titles are visible");
}

void measured_titles_and_complete_metrics_at_fit() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphOptions options;
  options.grid_style = GraphGridStyle::None;
  options.show_shadows = false;
  options.show_minimap = false;
  NodeGraphView view(h.body(), "fitted_labels", options);
  prepare_body(h, view);
  h.frame();

  GraphScene scene;
  auto &n = scene.nodes.emplace_back();
  n.id = "cache";
  n.style = NodeCardStyle::SystemBox;
  n.title = "service::decode_cache_with_alpha";
  n.compact_title = "Cache";
  n.subtitle = "Busy 12.3 ms across 42 calls";
  n.compact_subtitle = "Busy 12.3 ms";
  n.rows = {{1, "Processing time", "3.2 ms"}};
  n.x = n.y = 16;
  n.width = 204;
  n.height = 140;
  const auto project = [&](double zoom) {
    view.set_scene(scene);
    view.canvas().set_view({{0, 0}, zoom, zoom});
    view.update();
    h.frame();
  };
  project(0.5);
  check(view.stats().strings_generated == 2,
        "A compact name and a complete busy time fit, but an abbreviated key "
        "does not");
  AccessibilityFrame frame;
  view.canvas().describe_accessibility(frame, "graph", 1.0f);
  check(std::any_of(frame.controls.begin(), frame.controls.end(),
                    [&](const auto &c) { return c.name == n.title; }),
        "The compact label never replaces the accessible name");
  const auto fitted = h.pixels();
  n.title = n.compact_title;
  n.subtitle = n.compact_subtitle;
  n.compact_title.clear();
  n.compact_subtitle.clear();
  project(0.5);
  check(fitted == h.pixels(), "The chosen runs match the authored short name "
                              "and time including the unit");

  n.subtitle = "Busy 1234567890.123456 milliseconds";
  project(0.5);
  check(view.stats().strings_generated == 1,
        "Unfittable time and metric are omitted as whole runs");
  n.rows.clear();
  n.subtitle.clear();
  n.height = 48;
  n.width = 80;
  n.title = "slimcv";
  project(0.625);
  check(view.stats().strings_generated == 1,
        "A 50px card yields its rail to a compact name");
  n.width = 52;
  n.title = "src";
  project(0.625);
  check(view.stats().strings_generated == 1,
        "Short whole names need no minimum prefix");
  n.style = NodeCardStyle::LifelineBox;
  n.width = 68;
  n.title = "input";
  project(0.625);
  check(view.stats().strings_generated == 1,
        "The lifeline uses spare inset for its stage identity");

  scene.nodes.clear();
  auto &group = scene.groups.emplace_back();
  group.id = "throughput";
  group.title = "Output throughput (frames/s)";
  group.x = group.y = 12;
  group.width = 480;
  group.height = 200;
  group.auto_fit = false;
  group.collapsible = false;
  group.header_height = 40;
  project(0.46);
  // A single caption may be emitted by several canvas tiles. Changing just the
  // final unit must change the visible header, not merely schedule a text run.
  const auto per_second = h.pixels();
  group.title = "Output throughput (frames/h)";
  project(0.46);
  check(
      per_second != h.pixels(),
      "A reserved header with room for body plus leading shows the chart unit");
}

void folded_card_and_package_ink_follow_their_hit_shape() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphOptions options;
  options.grid_style = GraphGridStyle::None;
  options.show_shadows = false;
  options.show_minimap = false;
  NodeGraphView view(h.body(), "folded_cards", options);
  prepare_body(h, view);
  h.frame();

  GraphScene scene;
  auto &n = scene.nodes.emplace_back();
  n.id = "mode";
  n.title = "CudaDispatchMode";
  n.header_tag = "Group · 4";
  n.style = NodeCardStyle::StateBox;
  n.stacked = true;
  n.rows = {{1, "CPU"}, {1, "GPU"}, {1, "Auto"}, {1, "Off"}};
  n.x = n.y = 2 * design::inset;
  n.width = 232;
  n.height = design::card_size(0, 0, 4, true, false, true).height;
  const auto paint = [&](double zoom = 1.0) {
    view.set_scene(scene);
    view.canvas().set_view({{0, 0}, zoom, zoom});
    view.update();
    h.frame();
  };
  paint();
  const int mid = static_cast<int>(n.x + n.width / 2),
            bottom = static_cast<int>(n.y + n.height);
  check(h.pixel(mid, bottom + design::gap / 2) ==
            h.pixel(mid, bottom + design::inset),
        "A folded card leaves no partial box below its lower edge");
  check(view.stats().strings_generated == 6,
        "The group label, title and four previews are visible");
  n.badge = "OK";
  paint();
  check(view.stats().strings_generated == 7,
        "An explicit badge still fits beside a complete title");

  n.width = 188;
  n.subtitle = "9 internal links";
  n.height = design::card_size(0, 0, 4, true, true, true).height;
  paint(0.76);
  check(view.stats().strings_generated == 6,
        "At fit the compact name keeps its summary and four previews");
  const auto fitted = h.pixels();
  n.title.back() = 'a';
  paint(0.76);
  check(fitted != h.pixels(),
        "Yielding the inset reveals the last letter of the name at fit");
  n.title = "QualifiedName::CudaDispatchMode";
  paint(0.76);
  check(
      view.stats().strings_generated == 6,
      "An elided summary title still owns the readable body, without metadata");

  n.subtitle.clear();
  n.badge.clear();
  n.rows.clear();
  n.title = "IO";
  n.style = NodeCardStyle::PackageFolder;
  size_graph_node(n);
  paint();
  const double cx = n.x + n.width / 2;
  const auto tab = view.canvas().hit({cx, n.y + design::folder_tab_height / 2});
  check(tab && tab == view.canvas().hit({cx, n.y + n.height / 2}),
        "Tab and body activate the same package");
  check(node_anchor_position(n, GraphPortSide::Top).y == n.y,
        "A widened tab receives a top connection");
  check(view.stats().strings_generated == 2,
        "The tab label and title are readable at natural scale");
  const auto first = h.pixels();
  n.header_tag = "Group · 7";
  paint();
  check(first != h.pixels(),
        "Changing the supplied count changes the visible package caption");
  const auto tag = [&] {
    for (const auto &label : view.visible_labels()) {
      if (label.kind == GraphLabelKind::Tag)
        return label.text;
    }
    return std::string{};
  };
  paint(0.96);
  check(tag() == n.header_tag, "A package keeps its tab caption below 100%");
  paint(0.72);
  check(tag() == "7", "The count outlives a tab too shallow for text");
}

void metric_columns_and_collapse_target_fit_the_card() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphOptions options;
  options.grid_style = GraphGridStyle::None;
  options.show_shadows = false;
  NodeGraphView view(h.body(), "metrics", options);
  prepare_body(h, view);
  h.frame();

  GraphScene scene;
  GraphNode n;
  n.id = "reader";
  n.title = "Reader";
  n.style = NodeCardStyle::SystemBox;
  n.x = 24;
  n.y = 24;
  n.width = 216;
  n.height = design::card_size(0, 0, 2, false, false, true).height;
  n.rows = {{1, "Processing", "4.8 ms"}, {1, "I/O", "12.34 ms"}};
  scene.nodes.push_back(n);
  view.set_scene(scene);
  view.canvas().set_view({});
  view.update();
  h.frame();
  check(view.stats().strings_generated == 5,
        "Both measured pairs and the Reader title are visible");

  // Compare the rightmost ink of two different-length values ending in the same
  // glyph.
  const auto pixels = h.pixels();
  const auto plan = design::plan_card(1, n.width - 2 * design::inset, n.height,
                                      2, false, false, true);
  const int right = static_cast<int>(n.x + n.width - design::inset);
  const int middle = static_cast<int>(n.x + n.width / 2);
  const auto ink_end = [&](int line) {
    const int top =
        static_cast<int>(n.y + plan.top + plan.title_height + plan.section_gap +
                         line * plan.line_height);
    int end = 0;
    for (int y = top; y < top + plan.line_height; ++y) {
      const auto offset =
          static_cast<std::size_t>(y * h.workbench_frame().width) * 4;
      for (int x = middle; x <= right + 2; ++x) {
        if (std::abs(pixels[offset + 4 * x] - pixels[offset + 4 * middle]) > 32)
          end = std::max(end, x);
      }
    }
    return end;
  };
  const int first = ink_end(0), second = ink_end(1);
  check(first >= right - design::gap && first <= right &&
            std::abs(first - second) <= 1,
        "Metric values share a trailing edge inside the content inset");

  scene.nodes.front().rows = {{1, "Count", "12345678901234567890 ms"}};
  scene.nodes.front().width = 120;
  view.set_scene(scene);
  h.frame();
  check(view.stats().strings_generated == 1,
        "An oversized value leaves neither a partial number nor a lone label");

  n.collapsible = true;
  scene.nodes.front() = n;
  view.set_scene(std::move(scene));
  h.frame();
  const CanvasPoint button{right - design::pointer_target / 2,
                           n.y + plan.top + plan.title_height / 2};
  const auto id = view.canvas().hit(button);
  check(id.has_value(), "Collapse button is pickable");
  const auto bounds = view.canvas().item_bounds(*id);
  check(bounds && bounds->width >= design::pointer_target &&
            bounds->height >= design::pointer_target,
        "Collapse control meets the pointer target floor");
  h.context().ProcessMouseMove(static_cast<int>(button.x),
                               static_cast<int>(button.y), 0);
  h.context().ProcessMouseButtonDown(0, 0);
  view.update();
  h.frame();
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  check(view.scene().nodes.front().collapsed,
        "The measured button collapses the card instead of dragging it");
}

void tiny_nodes_yield_to_direct_shape_hits() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphView view(h.body(), "tiny_cards");
  prepare_body(h, view);
  h.frame();
  GraphScene scene;
  GraphNode n;
  n.style = NodeCardStyle::SystemBox;
  n.id = "left";
  n.x = 20;
  n.y = 20;
  n.width = n.height = 8;
  scene.nodes.push_back(n);
  n.id = "right";
  n.x = 36;
  scene.nodes.push_back(n);
  n.id = "decision";
  n.style = NodeCardStyle::Diamond;
  n.x = n.y = 100;
  n.width = n.height = 120;
  scene.nodes.push_back(n);
  GraphEdge edge;
  edge.id = "link";
  edge.src_node = "left";
  edge.dst_node = "right";
  edge.style = GraphEdgeStyle::Straight;
  edge.head_marker = GraphMarker::None;
  edge.waypoints = {{0, 32}, {90, 32}};
  scene.edges.push_back(edge);
  view.set_scene(std::move(scene));
  view.canvas().set_view({});
  view.update();
  h.frame();

  const auto click = [&](int x, int y, std::string_view expected) {
    h.context().ProcessMouseMove(x, y, 0);
    h.context().ProcessMouseButtonDown(0, 0);
    h.context().ProcessMouseButtonUp(0, 0);
    view.update();
    h.frame();
    check(view.selection().size() == 1 && view.selection().front() == expected,
          "Expanded pointer targets choose the nearest card only on empty "
          "canvas");
  };
  click(30, 20, "left");
  click(35, 20, "right");
  click(30, 32, "link");
  check(!view.canvas().hit({105, 105}) && view.canvas().hit({160, 160}),
        "A diamond remains pickable through its interior, not its cut-out "
        "corners");
}

void flow_symbols_keep_their_selected_silhouettes() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphOptions options;
  options.grid_style = GraphGridStyle::None;
  NodeGraphView view(h.body(), "flow_symbols", options);
  prepare_body(h, view);
  h.frame();
  GraphScene scene;
  auto &node = scene.nodes.emplace_back();
  node.id = "stage";
  node.title = "Read";
  node.header_tag = "metadata";
  node.rows = {{1, "hidden"}};
  node.x = node.y = 24;
  node.width = 160;
  node.height = 80;
  const auto paint = [&](NodeCardStyle style) {
    node.style = style;
    view.set_scene(scene);
    view.canvas().set_view({});
    view.set_selection({node.id});
    view.update();
    h.frame();
    check(view.stats().strings_generated == 1,
          "A selected flow symbol shows only its name");
  };
  paint(NodeCardStyle::FlowProcess);
  check(view.canvas().hit({25, 25}) && h.pixel(24, 64) != h.pixel(30, 64),
        "A process has square, closed and selectable corners");
  paint(NodeCardStyle::FlowIO);
  check(!view.canvas().hit({26, 26}) && view.canvas().hit({26, 102}) &&
            view.canvas().hit({182, 26}) && !view.canvas().hit({182, 102}),
        "An input/output symbol passes through only the two slanted cutouts");
  paint(NodeCardStyle::FlowSubprocess);
  check(h.pixel(24 + design::inset, 64) != h.pixel(30, 64) &&
            h.pixel(184 - design::inset, 64) != h.pixel(178, 64),
        "The two subprocess rules remain distinct from the selected fill");
  paint(NodeCardStyle::FlowStore);
  check(h.pixel(24, 64) == h.pixel(30, 64) &&
            h.pixel(183, 64) == h.pixel(178, 64) &&
            h.pixel(30, 24) != h.pixel(30, 64) &&
            h.pixel(30, 103) != h.pixel(30, 64) && view.canvas().hit({25, 64}),
        "The selected store keeps both horizontal rules, open sides and a "
        "usable interior target");
}

void minimap_yields_to_fit_selection_and_charts() {
  CanvasHarness h(1.0f, 800, 560);
  NodeGraphView view(h.body(), "overview");
  prepare_body(h, view);
  h.frame();
  GraphScene scene;
  for (int i = 0; i < 6; ++i) {
    GraphNode n;
    n.id = "stage:" + std::to_string(i);
    n.title = n.id;
    n.x = i == 4 ? 650 : 200 * i;
    n.y = i == 4 ? 430 : 40;
    if (i == 4)
      n.diagnostic_severity = "error";
    n.width = 128;
    n.height = 76;
    scene.nodes.push_back(n);
  }
  constexpr std::string_view overlay = "o:minimap";
  const auto has_map = [&] {
    AccessibilityFrame frame;
    view.canvas().describe_accessibility(frame, "host", 1.0f);
    const bool named = std::any_of(
        frame.controls.begin(), frame.controls.end(),
        [](const AccessibleControl &control) {
          return control.name == "Diagram Minimap";
        });
    const auto box = view.canvas().item_bounds(overlay);
    check(named == box.has_value(),
          "The overview and its accessible control appear together");
    if (box)
      check(view.canvas().hit({box->x + box->width / 2,
                               box->y + box->height / 2}) == overlay,
            "The overview receives clicks wherever it is placed");
    return named;
  };
  view.set_scene(scene);
  h.frame();
  const CanvasPoint grab{716.0, 467.0};
  const auto card = view.canvas().hit(grab);
  check(card && card != overlay && has_map() &&
            view.canvas().item_bounds(overlay)->x < 100,
        "The overview moves to the other side of an unselected card");
  GraphNode blocker = scene.nodes.front();
  blocker.id = "blocker";
  blocker.x = 20;
  blocker.y = 430;
  scene.nodes.push_back(std::move(blocker));
  view.set_scene(scene);
  h.frame();
  check(!has_map(), "With a card in every corner the overview hides");
  scene.nodes.pop_back();
  view.set_scene(scene);
  h.frame();
  view.fit_view();
  h.frame();
  check(!has_map(), "Fit removes both the map and its target");
  const auto fit = view.view();
  h.context().ProcessMouseMove(static_cast<int>(grab.x),
                               static_cast<int>(grab.y), 0);
  h.context().ProcessMouseButtonDown(0, 0);
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  check(view.view().origin.x == fit.origin.x &&
            view.view().origin.y == fit.origin.y,
        "Clicking the old overview location cannot pan the fitted diagram");
  auto pan = fit;
  pan.pan(160, 0);
  view.canvas().set_view(pan);
  view.update();
  h.frame();
  check(has_map(), "Panning a fitted scene out of view restores the overview "
                   "without a zoom");
  view.fit_view();
  h.frame();
  check(!has_map(), "Refitting at unchanged scale clears the overlay");
  scene.guides.push_back({GraphGuideKind::ActivationBar, "", 700, 450, 0, 0, 56,
                          14, GraphColorRole::Blue});
  view.canvas().set_view({});
  view.set_scene(std::move(scene));
  h.frame();
  check(has_map() && view.canvas().item_bounds(overlay)->x < 100,
        "A clipped chart's data marks take precedence over the overview");
}

void captions_and_peer_titles_survive_fit() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphOptions options;
  options.show_minimap = false;
  NodeGraphView view(h.body(), "fit_labels", options);
  prepare_body(h, view);
  h.frame();
  GraphScene scene;
  GraphNode node;
  node.id = "a";
  node.title = "io";
  node.style = NodeCardStyle::SystemBox;
  node.x = 20;
  node.y = 40;
  node.width = 160;
  node.height = 60;
  scene.nodes.push_back(node);
  node.id = "b";
  node.title = "calibration";
  node.x = 250;
  scene.nodes.push_back(node);
  auto &edge = scene.edges.emplace_back();
  edge.id = "link";
  edge.src_node = "a";
  edge.dst_node = "b";
  edge.style = GraphEdgeStyle::Straight;
  edge.show_label = true;
  const auto label = [&](std::string_view id) {
    const auto labels = view.visible_labels();
    const auto found =
        std::find_if(labels.begin(), labels.end(),
                     [&](const GraphLabel &l) { return l.id == id; });
    return found == labels.end() ? GraphLabel{} : *found;
  };
  const auto paint = [&](std::string caption, double zoom) {
    scene.edges.front().label = std::move(caption);
    view.set_scene(scene);
    view.canvas().set_view({{0, 0}, zoom, zoom});
    view.update();
    h.frame();
  };
  paint("Call \xC3\x97"
        "12",
        1);
  check(label("link").text == "\xC3\x97"
                              "12",
        "A cramped caption keeps its multiplier, not a cut relation");
  paint("36 composedOf", 1);
  check(label("link").text == "36", "A count outlives the relation it counts");
  paint("Busy 9 ms", 1);
  check(label("link").text == "9 ms", "A measured quantity keeps its unit");
  paint("", 0.8);
  const auto brief = label("a"), longer = label("b");
  check(brief.text == "io" && longer.text == "calibration" &&
            brief.size_dp == longer.size_dp && brief.bold == longer.bold,
        "Peers share one title style whatever the length of their names");
}

static_assert(std::is_aggregate_v<GraphNode> &&
                  std::is_aggregate_v<NodeGraphOptions>,
              "Consumer code initializes public graph records as aggregates");

GraphScene inspection_scene() {
  GraphScene scene;
  GraphNode node;
  node.id = "first";
  node.title = "One";
  node.x = 40;
  node.y = 50;
  node.width = 180;
  node.height = 80;
  scene.nodes.push_back(node);
  node.id = "second";
  node.x = 360;
  node.title = "unabridged <button> & identity with a long qualified name";
  node.compact_title = "Two";
  node.subtitle = "A second subtitle";
  node.header_tag = "Example";
  node.badge = "Ready";
  node.full_description = "Full host description";
  node.rows.push_back({1, "Mode", "Read only", ""});
  scene.nodes.push_back(std::move(node));
  return scene;
}

void graph_details_keep_full_text_and_yield_to_drags() {
  CanvasHarness h(2, 640, 440);
  h.add_content_sheet(workbench_views_stylesheet);
  NodeGraphOptions options;
  options.show_node_details = true;
  options.show_node_context_menu = true;
  options.node_details_delay_ms = 0;
  options.show_minimap = false;
  options.allow_port_connect = false;
  options.snap_to_grid = false;
  NodeGraphView view(h.body(), "details", options);
  prepare_body(h, view);
  h.frame();
  auto scene = inspection_scene();
  auto &node = scene.nodes.back();
  node.x = 1050;
  node.y = 750;
  for (int i = 0; i < 12; ++i)
    node.rows.push_back({1, "Sample", std::to_string(i), ""});
  view.set_scene(std::move(scene));
  view.restore_view({{0, 0}, 0.25, 0.25});
  view.set_selection({"first"});
  h.frame();
  const auto move = [&](int x, int y) {
    h.context().ProcessMouseMove(x, y, 0);
    view.update();
    h.frame();
  };
  move(570, 395);
  AccessibilityFrame frame;
  view.describe_accessibility(frame, "", 2);
  check(!frame.controls.empty(),
        "The inspection card has an accessibility entry");
  const auto &tip = frame.controls.back();
  check(view.node_details_visible() && tip.role == AccessibleRole::Text &&
            tip.name.find(view.scene().nodes.back().title) !=
                std::string::npos &&
            tip.name.find("A second subtitle") != std::string::npos &&
            tip.name.find("Example") != std::string::npos &&
            tip.name.find("Full host description") != std::string::npos &&
            tip.name.find("Mode") != std::string::npos &&
            tip.name.find("Read only") != std::string::npos &&
            !h.body().QuerySelector(".rv-node-details button"),
        "The tiny card exposes full literal data, not the painted alias or "
        "markup");
  const auto box = tip.bounds;
  check(box.x >= 0 && box.y >= 0 && box.width > 0 && box.height > 0 &&
            box.x + box.width <= view.view_size().x + 0.5 &&
            box.y + box.height <= view.view_size().y + 0.5,
        "The inspection card fits the high-density canvas at its bottom-right "
        "corner");
  move(static_cast<int>(2 * box.x + box.width),
       static_cast<int>(2 * box.y + box.height));
  h.context().ProcessMouseWheel(Rml::Vector2f{0, 1}, 0);
  view.update();
  check(view.node_details_visible() && view.view().scale_x == 0.25 &&
            view.selection() == std::vector<std::string>{"first"},
        "Pointer entry and scrolling the details never zoom or select");
  h.context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
  view.update();
  move(571, 395);
  check(!view.node_details_visible() &&
            view.selection() == std::vector<std::string>{"first"},
        "Escape suppresses the same target until the pointer leaves");
  move(180, 260);
  move(570, 395);
  check(view.node_details_visible(), "Re-entering the card restores its help");
  h.context().ProcessMouseButtonDown(0, 0);
  move(545, 380);
  move(500, 350);
  h.context().ProcessKeyDown(Rml::Input::KI_F10, Rml::Input::KM_SHIFT);
  h.context().ProcessKeyUp(Rml::Input::KI_F10, Rml::Input::KM_SHIFT);
  view.update();
  check(!view.node_menu_open() && !view.node_details_visible(),
        "Neither delayed help nor the menu covers a drag");
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  check(view.scene().nodes.back().x < 1050 && view.can_undo(),
        "A gesture that dismissed the card still moves the actual node");
  const auto &moved = view.scene().nodes.back();
  const auto size = view.view_size();
  view.restore_view({{moved.x + moved.width / 2 - size.x / 6,
                      moved.y + moved.height / 2 - size.y / 6},
                     3,
                     3});
  move(320, 220);
  check(view.node_details_visible() &&
            h.context().GetElementAtPoint({320, 220}) ==
                view.canvas().element(),
        "A viewport-filling card does not cover the pointer with its own "
        "tooltip");
  check(h.log.empty(), "The themed inspection card logs no RmlUi errors");
}

void graph_context_commands_capture_the_clicked_node() {
  CanvasHarness h(1, 640, 400);
  h.add_content_sheet(workbench_views_stylesheet);
  NodeGraphOptions options;
  options.show_minimap = false;
  NodeGraphView view(h.body(), "menu", options);
  prepare_body(h, view);
  h.frame();
  view.set_scene(inspection_scene());
  view.restore_view({{0, 0}, 0.5, 0.5});
  view.set_selection({"first"});
  h.frame();
  const auto secondary = [&](int x, int release) {
    h.context().ProcessMouseMove(x, 45, 0);
    h.context().ProcessMouseButtonDown(1, 0);
    h.context().ProcessMouseMove(release, 45, 0);
    h.context().ProcessMouseButtonUp(1, 0);
    view.update();
    h.frame();
  };
  secondary(225, 225);
  secondary(590, 590);
  check(!view.node_menu_open() &&
            view.selection() == std::vector<std::string>{"first"},
        "A host-owned context gesture cannot select a different card or clear "
        "selection");
  options.show_node_context_menu = true;
  options.node_secondary_action = "Compare";
  view.set_options(options);
  secondary(225, 250);
  check(!view.node_menu_open(), "A secondary drag is not a context click");
  h.context().ProcessMouseButtonDown(1, 0);
  h.context().ProcessMouseMove(200, 45, 0);
  h.context().ProcessMouseMove(250, 45, 0);
  h.context().ProcessMouseButtonUp(1, 0);
  view.update();
  check(!view.node_menu_open(),
        "A secondary drag remains a drag even after returning to the start");
  ActionRegistry actions;
  int invocations = 0;
  actions.add_contextual({"inspect", "Inspect"},
                         [&](const ActionContext &) { ++invocations; });
  ContextMenu host(h.body(), actions);
  h.context().ProcessMouseMove(225, 45, 0);
  h.context().ProcessMouseButtonDown(1, 0);
  h.context().ProcessMouseButtonUp(1, 0);
  host.open(225, 45, {0, 0, 640, 400}, {{"inspect", ""}});
  view.update();
  h.context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_RETURN, 0);
  check(!view.node_menu_open() && invocations == 1,
        "An existing host menu keeps the context request and keyboard focus");
  h.frame();
  secondary(225, 225);
  AccessibilityFrame frame;
  view.describe_accessibility(frame, "", 1);
  check(
      view.node_menu_open() && frame.modal && frame.controls.size() == 3 &&
          frame.controls[1].name == "Zoom to Node" &&
          frame.controls[2].name == "Compare" &&
          frame.focused == frame.controls[1].id &&
          view.selection() == std::vector<std::string>{"first"},
      "A right click opens both commands on the exact node, without selecting");
  view.set_selection({});
  view.take_events();
  h.context().ProcessKeyDown(Rml::Input::KI_DOWN, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_DOWN, 0);
  h.context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_RETURN, 0);
  view.update();
  const auto events = view.take_events();
  check(
      !view.node_menu_open() && view.selection().empty() &&
          std::count_if(events.begin(), events.end(),
                        [](const auto &event) {
                          return event.type ==
                                     NodeGraphEventType::NodeSecondaryAction &&
                                 event.node_id == "second";
                        }) == 1 &&
          view.view().scale_x == 0.5,
      "The host command reports the original item once even if selection "
      "changes");
  secondary(225, 225);
  AccessibilityFrame next;
  view.describe_accessibility(next, "", 1);
  check(next.modal && next.controls.size() == 3 &&
            !view.handle_accessibility(
                {AccessibleAction::Invoke, frame.controls[2].id, {}}) &&
            view.handle_accessibility(
                {AccessibleAction::Invoke, next.controls[1].id, {}}),
        "A stale assistive invocation cannot target a newly opened menu");
  view.update();
  const auto center = view.view().to_view({450, 90});
  check(
      std::abs(center.x - 320) < 1e-6 && std::abs(center.y - 200) < 1e-6 &&
          view.view().scale_x > 1 && view.selection().empty() &&
          !view.can_undo(),
      "Zoom reads the clicked card without changing selection or edit history");
  const auto zoomed = view.take_events();
  check(std::any_of(zoomed.begin(), zoomed.end(),
                    [](const auto &event) {
                      return event.type == NodeGraphEventType::ViewportChanged;
                    }),
        "A menu zoom notifies the owning viewport");
  view.restore_view({{0, 0}, 0.5, 0.5});
  secondary(225, 225);
  view.set_scene(inspection_scene());
  view.update();
  check(!view.node_menu_open() && view.view().scale_x == 0.5 &&
            !view.handle_accessibility(
                {AccessibleAction::Invoke, next.controls[1].id, {}}),
        "Reinstalling a scene invalidates the open menu, even if IDs repeat");
}

void graph_reading_zoom_respects_a_narrow_split() {
  CanvasHarness h(1, 360, 320);
  NodeGraphOptions options;
  options.show_node_context_menu = true;
  options.show_minimap = false;
  NodeGraphView view(h.body(), "narrow", options);
  h.add_content_sheet(workbench_views_stylesheet);
  prepare_body(h, view);
  auto scene = inspection_scene();
  scene.nodes.back().width = 960;
  GraphGroup hidden;
  hidden.id = "fold";
  hidden.x = 10;
  hidden.y = 20;
  hidden.width = 240;
  hidden.height = 150;
  hidden.auto_fit = false;
  hidden.collapsed = true;
  scene.groups.push_back(hidden);
  scene.nodes.front().parent_group_id = hidden.id;
  view.set_scene(std::move(scene));
  h.frame();
  view.restore_view({{0, 0}, 2, 2});
  check(!view.zoom_to_node("first") && !view.zoom_to_node("unknown") &&
            view.view().scale_x == 2 && view.view().origin.x == 0,
        "Reading zoom does not reveal or move to folded-away or absent nodes");
  check(view.zoom_to_node("second"), "A large card can be framed in a split");
  const auto left = view.view().to_view({360, 50});
  const auto right = view.view().to_view({1320, 130});
  check(
      left.x > 0 && right.x < view.view_size().x &&
          std::abs(left.x + right.x - view.view_size().x) < 1e-6,
      "A wide card fits with balanced margins even when initially over-zoomed");
}

void graph_keyboard_inspection_and_companion_preview() {
  CanvasHarness h(1, 640, 400);
  h.add_content_sheet(workbench_views_stylesheet);
  NodeGraphOptions options;
  options.show_node_details = true;
  options.show_node_context_menu = true;
  options.node_details_delay_ms = 60000;
  options.show_minimap = false;
  options.allow_node_drag = false;
  NodeGraphView view(h.body(), "keyboard", options);
  prepare_body(h, view);
  h.frame();
  view.set_scene(inspection_scene());
  view.restore_view({{0, 0}, 1, 1});
  view.set_selection({"first"});
  h.frame();
  const auto unmarked = h.pixels();
  view.take_events();
  view.set_preview_node("second");
  h.frame();
  check(h.pixels() != unmarked && view.hovered_id().empty() &&
            !view.scene().nodes.back().highlighted &&
            view.take_events().empty(),
        "Companion emphasis paints without editing or echoing a hover event");
  view.set_preview_node({});
  AccessibilityFrame accessible;
  view.describe_accessibility(accessible, "", 1);
  const auto second =
      std::find_if(accessible.controls.begin(), accessible.controls.end(),
                   [&](const auto &control) {
                     return control.name == view.scene().nodes.back().title;
                   });
  check(second != accessible.controls.end() &&
            view.handle_accessibility(
                {AccessibleAction::AddSelection, second->id, {}}) &&
            view.selection() == std::vector<std::string>({"first", "second"}) &&
            view.handle_accessibility(
                {AccessibleAction::RemoveSelection, second->id, {}}) &&
            view.selection() == std::vector<std::string>{"first"},
        "Assistive selection changes update graph selection independently of "
        "focus");
  view.update();
  h.body().Focus();
  view.update();
  view.canvas().clear_item_focus();
  h.context().ProcessMouseMove(460, 90, 0);
  view.update();
  check(view.hovered_id() == "second" && !view.node_details_visible(),
        "Pointer emphasis is immediate but inspection waits for the delay");
  options.node_details_delay_ms = 0;
  view.set_options(options);
  check(view.canvas().element()->Focus(true),
        "The canvas accepts keyboard input");
  view.update();
  h.frame();
  const auto key = [&](Rml::Input::KeyIdentifier code, int mods = 0) {
    h.context().ProcessKeyDown(code, mods);
    h.context().ProcessKeyUp(code, mods);
    view.update();
    h.frame();
  };
  key(Rml::Input::KI_RIGHT);
  check(view.node_details_visible() && view.hovered_id() == "second" &&
            view.selection() == std::vector<std::string>{"first"} &&
            !view.can_undo(),
        "Keyboard inspection changes focus and help but not selection or "
        "history");
  key(Rml::Input::KI_ESCAPE);
  check(!view.node_details_visible() &&
            view.selection() == std::vector<std::string>{"first"},
        "Escape closes the card before clearing the selection");
  key(Rml::Input::KI_F10, Rml::Input::KM_SHIFT);
  check(view.node_menu_open(), "Shift+F10 opens actions on the focused card");
  key(Rml::Input::KI_ESCAPE);
  check(!view.node_menu_open() &&
            h.context().GetFocusElement() == view.canvas().element() &&
            view.selection() == std::vector<std::string>{"first"},
        "Escape from the context menu restores graph focus without selecting");
  auto *window = glfwGetCurrentContext();
  GlfwInput router(window, h.workbench(), h.context());
  const auto callback = glfwSetKeyCallback(window, nullptr);
  glfwSetKeyCallback(window, callback);
  callback(window, GLFW_KEY_MENU, 0, GLFW_PRESS, 0);
  callback(window, GLFW_KEY_MENU, 0, GLFW_RELEASE, 0);
  view.update();
  check(view.node_menu_open(),
        "The physical Menu key reaches the focused graph");
  key(Rml::Input::KI_RETURN);
  const auto center = view.view().to_view({450, 90});
  check(std::abs(center.x - 320) < 1e-6 && std::abs(center.y - 200) < 1e-6 &&
            view.selection() == std::vector<std::string>{"first"},
        "A keyboard zoom uses focus, not the prior selection");
  key(Rml::Input::KI_SPACE);
  check(view.selection() == std::vector<std::string>{"second"},
        "Space commits the focused node");
  view.take_events();
  key(Rml::Input::KI_RETURN);
  const auto events = view.take_events();
  check(std::any_of(events.begin(), events.end(),
                    [](const auto &event) {
                      return event.type ==
                                 NodeGraphEventType::NodeDoubleClicked &&
                             event.node_id == "second";
                    }),
        "Enter activates the same focused node as a double click");
  options.allow_node_drag = true;
  view.set_options(options);
  view.restore_view({{0, 0}, 1, 1});
  key(Rml::Input::KI_LEFT, Rml::Input::KM_CTRL);
  check(view.hovered_id() == "first" && !view.can_undo() &&
            view.selection() == std::vector<std::string>{"second"},
        "Ctrl+Arrow inspects without nudging a movable selection");
  const auto before = view.scene().nodes.back().x;
  key(Rml::Input::KI_RIGHT);
  check(view.scene().nodes.back().x > before && view.can_undo(),
        "Plain Arrow still moves the selection in an editable graph");
}

void interval_picks_survive_hover_and_repeated_labels() {
  CanvasHarness h(1.0f, 800, 480);
  NodeGraphView view(h.body(), "interval_picks");
  prepare_body(h, view);
  h.frame();
  GraphScene scene;
  GraphNode row;
  row.id = "mark:first";
  row.title = "Same component";
  row.x = 40;
  row.y = 40;
  row.width = 160;
  row.height = 64;
  row.draggable = false;
  scene.nodes.push_back(row);
  row.id = "mark:second";
  row.y = 180;
  scene.nodes.push_back(row);
  scene.guides = {
      {GraphGuideKind::ActivationBar, "same", 280, 60, 0, 0, 360, 24,
       GraphColorRole::Blue, "mark:first"},
      {GraphGuideKind::ActivationBar, "same", 280, 200, 0, 0, 200, 24,
       GraphColorRole::Blue, "mark:second"},
      {GraphGuideKind::ActivationBar, "", 280, 340, 0, 0, 360, 24},
      {GraphGuideKind::ActivationBar, "same", 510, 200, 0, 0, 130, 24,
       GraphColorRole::Blue, "mark:second"},
  };
  view.set_scene(std::move(scene));
  view.restore_view({{0, 0}, 1, 1});
  h.frame();
  const auto top =
      view.canvas().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
  auto click = [&](int x, int y, std::string_view id) {
    h.context().ProcessMouseMove(static_cast<int>(top.x) + x,
                                 static_cast<int>(top.y) + y, 0);
    h.context().ProcessMouseButtonDown(0, 0);
    view.update();
    h.frame();
    h.context().ProcessMouseButtonUp(0, 0);
    view.update();
    h.frame();
    check(view.hovered_id() == id && view.selection().size() == 1 &&
              view.selection().front() == id,
          "A redraw between press and release keeps the picked mark, even with "
          "duplicate names");
  };
  click(100, 72, "mark:first");
  click(410, 212, "mark:second");
  view.take_events();
  click(580, 212, "mark:second");
  const auto events = view.take_events();
  check(std::any_of(events.begin(), events.end(),
                    [](const NodeGraphEvent &ev) {
                      return ev.type == NodeGraphEventType::SelectionChanged &&
                             ev.node_id == "mark:second" &&
                             ev.guide_index == 3u;
                    }),
        "Picking another interval on the same row identifies its exact guide, "
        "including preceding decorations");
  check(!view.canvas().hit({410, 352}),
        "An unattached sequence bar remains decoration");
  view.canvas().element()->Focus();
  h.context().ProcessKeyDown(Rml::Input::KI_RIGHT, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_RIGHT, 0);
  view.update();
  check(!view.can_undo() && view.scene().nodes[1].x == 40 &&
            view.scene().guides[1].x == 280,
        "A fixed chart cannot accumulate phantom layout edits from arrow keys");
  view.fit_selection_or_view(32);
  const auto left = view.view().to_view({40, 180}),
             right = view.view().to_view({640, 244});
  check(
      left.x >= 31.99 && right.x <= view.view_size().x - 31.99 &&
          std::abs(left.x + right.x - view.view_size().x) < 1e-6,
      "Fit selection includes both the selected row and its attached interval");
}

void deferred_edge_fit_and_midpoint_focus() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphView view(h.body(), "edge_fit");
  prepare_body(h, view);
  GraphScene scene;
  GraphNode peer;
  peer.id = "distant";
  peer.x = 8000;
  scene.nodes.push_back(peer);
  GraphEdge edge;
  edge.id = "path";
  edge.style = GraphEdgeStyle::Straight;
  edge.waypoints = {{-120, 300}, {1080, 300}};
  scene.edges.push_back(edge);
  view.set_scene(std::move(scene));
  view.set_selection({edge.id});
  view.fit_selection_or_view(40);
  h.frame();
  view.update();
  const auto size = view.view_size();
  const auto start = view.view().to_view({-120, 300}),
             end = view.view().to_view({1080, 300});
  check(std::abs(start.x - 40) < 1e-6 && std::abs(end.x - (size.x - 40)) < 1e-6,
        "A selection fit requested before layout frames the edge, not the "
        "distant peer or provisional pane");
  check(view.focus_edge(edge.id, 1.0), "A rendered path is focusable");
  const auto center = view.view().to_content({size.x / 2, size.y / 2});
  check(std::abs(center.x - 480) < 1e-6 && std::abs(center.y - 300) < 1e-6,
        "Focusing a two-point edge centers the stroke instead of its "
        "destination");

  // Half of this route's total length lands more than a viewport away from
  // the caption, which is painted in the middle of the long horizontal run.
  GraphScene routed;
  edge.waypoints = {{0, 100}, {0, 2000}, {4800, 2000}, {4800, 2100}};
  edge.label = "Transfer";
  edge.show_label = true;
  routed.edges.push_back(edge);
  view.set_scene(std::move(routed));
  view.fit_view();
  view.set_selection({edge.id});
  check(view.focus_edge(edge.id, 1),
        "A labeled polyline is focusable from fit");
  const auto label = view.view().to_view({2400, 2000});
  check(std::abs(label.x - size.x / 2) < 1e-6 &&
            std::abs(label.y - size.y / 2) < 1e-6,
        "Focus reveals the label anchor rather than the arc-length midpoint");
}

void graph_tints_and_activations_keep_their_roles() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphOptions options;
  options.grid_style = GraphGridStyle::None;
  NodeGraphView view(h.body(), "chart_ink", options);
  prepare_body(h, view);
  h.frame();

  GraphScene scene;
  GraphNode node;
  node.id = "plain";
  node.style = NodeCardStyle::SystemBox;
  node.color_role = GraphColorRole::Blue;
  node.x = 20;
  node.y = 30;
  node.width = 140;
  node.height = 52;
  scene.nodes.push_back(node);
  node.id = "tinted";
  node.x = 200;
  node.tint_surface = true;
  scene.nodes.push_back(node);
  scene.guides = {
      {GraphGuideKind::ActivationBar, "", 20, 130, 0, 0, 140, 24},
      {GraphGuideKind::ActivationBar, "", 200, 130, 0, 0, 140, 24,
       GraphColorRole::Blue},
      {GraphGuideKind::ActivationBar, "", 380, 130, 0, 0, 140, 24,
       GraphColorRole::Green},
  };
  view.set_scene(std::move(scene));
  for (const auto theme : {BuiltinTheme::Dark2026, BuiltinTheme::Light2026}) {
    h.set_theme(theme);
    view.set_theme(h.workbench(), theme == BuiltinTheme::Light2026);
    h.frame();
    check(h.pixel(70, 60) != h.pixel(250, 60),
          "Opt-in tint distinguishes layer cards from plain cards");
    const auto neutral = h.pixel(70, 140);
    const auto blue = h.pixel(250, 140);
    const auto green = h.pixel(430, 140);
    check(neutral != blue && neutral != green && blue != green,
          "Role-colored intervals must remain distinct from neutral sequence "
          "activations and each other");
  }
}

void dense_edges_keep_direction_at_fit() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphOptions options;
  options.grid_style = GraphGridStyle::None;
  NodeGraphView view(h.body(), "dense_routes", options);
  prepare_body(h, view);
  h.frame();
  GraphScene scene;
  GraphNode source;
  source.id = "source";
  source.x = 40;
  source.y = 40;
  source.width = 80;
  source.height = 720;
  GraphNode sink = source;
  sink.id = "sink";
  sink.x = 620;
  scene.nodes = {source, sink};
  for (int i = 0; i < 25; ++i) {
    GraphEdge edge;
    edge.id = std::to_string(i);
    edge.src_node = source.id;
    edge.dst_node = sink.id;
    edge.style = GraphEdgeStyle::Straight;
    edge.color_role = GraphColorRole::Blue;
    const double y = 60.0 + i * 28.0;
    edge.waypoints = {{120.0, y}, {620.0, y}};
    scene.edges.push_back(std::move(edge));
  }
  view.canvas().set_view({{0, 0}, 0.5, 0.5});
  view.set_scene(std::move(scene));
  h.frame();
  const auto bg = h.pixel(304, 35);
  const auto wing = h.pixel(304, 31);
  const auto shaft = h.pixel(200, 30);
  check(std::abs(wing[2] - bg[2]) > 36 && std::abs(shaft[2] - bg[2]) > 36,
        "Dense edges keep a contrasting shaft and a visible arrow wing below "
        "55% zoom");
}

void diagnostic_ink_respects_zoom_and_focus() {
  CanvasHarness h(1.0f, 640, 400);
  NodeGraphOptions options;
  options.grid_style = GraphGridStyle::None;
  options.show_shadows = false;
  NodeGraphView view(h.body(), "diagnostics", options);
  prepare_body(h, view);
  h.frame();

  GraphScene scene;
  GraphNode node;
  node.id = "a";
  node.style = NodeCardStyle::DocumentCard;
  node.title = "Source";
  node.x = 16;
  node.y = 48;
  node.width = 80;
  node.height = 48;
  scene.nodes.push_back(node);
  node.id = "b";
  node.title = "Sink";
  node.x = 216;
  scene.nodes.push_back(node);
  auto &edge = scene.edges.emplace_back();
  edge.id = "link";
  edge.src_node = "a";
  edge.dst_node = "b";
  edge.style = GraphEdgeStyle::Straight;
  const auto paint = [&](double zoom) {
    view.set_scene(scene);
    view.canvas().set_view({{0, 0}, zoom, zoom});
    view.update();
    h.frame();
  };
  paint(1);
  const auto border = h.pixel(32, 48);
  const auto wire = h.pixel(150, 72);
  const auto labels = view.stats().strings_generated;
  view.set_selection({"a"});
  h.frame();
  const auto selected = h.pixel(32, 48);
  const auto incident = h.pixel(150, 72);
  view.set_selection({});

  scene.nodes[0].diagnostic_severity = "error";
  scene.nodes[1].diagnostic_severity = "warning";
  edge.diagnostic_severity = "warning";
  paint(1);
  check(h.pixel(32, 48) != border && h.pixel(150, 72) != wire &&
            view.stats().strings_generated == labels,
        "Diagnostic ink changes inactive outlines and routes without "
        "displacing card text");
  const auto error = h.pixel(76, 45);
  const auto warning = h.pixel(276, 45);
  const auto background = h.pixel(76, 34);
  check(error != warning && error != background && warning != background &&
            !view.canvas().hit({76, 45}),
        "Distinct severity marks above the rim do not intercept clicks");
  check(h.pixel(156, 75) == warning,
        "A clear edge run carries the same warning triangle as a card");
  view.set_selection({"a"});
  h.frame();
  check(h.pixel(32, 48) == selected && h.pixel(150, 72) == incident &&
            h.pixel(76, 45) == error,
        "Selection and incident direction take priority without losing the "
        "symbol");
  view.set_selection({});
  paint(2);
  const int above = 96 - static_cast<int>(design::base_length("--line-badge-s")) +
                    static_cast<int>(design::gap / 2) - 2;
  check(h.pixel(152, 93) == error && h.pixel(552, 93) == warning &&
            h.pixel(152, above) == background,
        "The diagnostic symbols remain screen-sized at detail zoom");
  paint(0.25);
  check(h.pixel(19, 9) == background && h.pixel(69, 9) == background,
        "Compact views omit the rim symbols");

  edge.waypoints = {{276, 16}, {76, 16}, {76, 48}};
  scene.nodes[0].diagnostic_severity.clear();
  paint(1);
  const auto arrow = h.pixel(76, 44);
  scene.nodes[0].diagnostic_severity = "error";
  paint(1);
  check(
      arrow != background && h.pixel(76, 44) == arrow,
      "An incoming arrowhead takes precedence over the node diagnostic symbol");
}

void focused_edges_survive_weight_filter() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphOptions options;
  options.min_edge_weight = 2;
  NodeGraphView view(h.body(), "focused_edges", options);
  prepare_body(h, view);
  auto scene = make_sample_workflow_graph();
  for (auto &edge : scene.edges)
    edge.diagnostic_severity = "error";
  view.set_scene(std::move(scene));
  h.frame();
  check(!view.edge_visible("edge:model") && !view.edge_visible("edge:vae"),
        "Low-weight edges are hidden without focus");
  view.set_selection({"node:ksampler"});
  h.frame();
  check(view.edge_visible("edge:model") && view.edge_visible("edge:latent") &&
            !view.edge_visible("edge:vae"),
        "Selecting a node reveals incoming and outgoing edges but not "
        "unrelated links");
  view.set_selection({});
  h.frame();
  check(!view.edge_visible("edge:model"),
        "Clearing focus removes the previously visible link");
  options.min_edge_weight = 1;
  view.set_options(options);
  h.frame();
  check(view.edge_visible("edge:model") && view.edge_visible("edge:vae"),
        "Relaxing the weight filter restores the links without a selection");
}

void drag_node_updates_position_and_emits_event() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphOptions opts;
  opts.snap_to_grid = false;
  NodeGraphView view(h.body(), "drag", opts);
  prepare_body(h, view);

  view.set_scene(make_sample_workflow_graph());
  view.set_theme(h.workbench(), false);
  h.frame();
  check(view.focus_node("node:ckpt", 1.0),
        "Focus checkpoint node before dragging");
  h.frame();

  const GraphNode *before = find_graph_node(view.scene(), "node:ckpt");
  check(before != nullptr, "Checkpoint node exists");
  const double start_x = before->x;
  const double start_y = before->y;
  const CanvasPoint hit_view =
      view.view().to_view({start_x + 40.0, start_y + 20.0});
  const auto top =
      view.canvas().element()->GetAbsoluteOffset(Rml::BoxArea::Content);

  // RmlUi begins Drag on the move past drag slop and emits Drag on subsequent
  // moves.
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + hit_view.x)),
      static_cast<int>(std::lround(top.y + hit_view.y)), 0);
  h.context().ProcessMouseButtonDown(0, 0);
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + hit_view.x + 12.0)),
      static_cast<int>(std::lround(top.y + hit_view.y)), 0);
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + hit_view.x + 60.0)),
      static_cast<int>(std::lround(top.y + hit_view.y + 36.0)), 0);
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  h.frame();

  const GraphNode *after = find_graph_node(view.scene(), "node:ckpt");
  if (!(after != nullptr && std::abs(after->x - (start_x + 60.0)) < 2.0 &&
        std::abs(after->y - (start_y + 36.0)) < 2.0)) {
    const auto hit_check = view.canvas().hit(hit_view);
    throw std::runtime_error(
        "Drag failed: start=(" + std::to_string(start_x) + "," +
        std::to_string(start_y) + ") after=(" +
        std::to_string(after ? after->x : -1.0) + "," +
        std::to_string(after ? after->y : -1.0) + ") vs=(" +
        std::to_string(view.view_size().x) + "," +
        std::to_string(view.view_size().y) + ") top=(" + std::to_string(top.x) +
        "," + std::to_string(top.y) + ") hv=(" + std::to_string(hit_view.x) +
        "," + std::to_string(hit_view.y) +
        ") hit=" + (hit_check ? *hit_check : "<none>") +
        " built=" + std::to_string(view.stats().items_built));
  }

  bool saw_moved = false;
  for (const auto &ev : view.take_events()) {
    if (ev.type == NodeGraphEventType::NodeMoved && ev.node_id == "node:ckpt") {
      saw_moved = true;
    }
  }
  check(saw_moved, "Dragging a node emits NodeMoved event");
  check(h.log.empty(), "Node drag logged no RmlUi errors");
}

void port_wire_connect_drop_and_disconnect() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphOptions opts;
  opts.allow_port_connect = true;
  opts.auto_mutate_connections = true;
  NodeGraphView view(h.body(), "wire", opts);
  prepare_body(h, view);

  GraphScene scene = make_sample_workflow_graph();
  // Disconnect cls:PipelineRunner -> node:ksampler(in_latent) so
  // node:ksampler(in_latent) is free and connectable.
  disconnect_edge(scene, "edge:dep");
  const std::size_t initial_edges = scene.edges.size();
  view.set_scene(std::move(scene));
  view.set_theme(h.workbench(), false);
  h.frame();
  view.reset_zoom();
  h.frame();

  const GraphNode *src_node =
      find_graph_node(view.scene(), "cls:PipelineRunner");
  const GraphNode *dst_node = find_graph_node(view.scene(), "node:ksampler");
  check(src_node != nullptr && dst_node != nullptr,
        "Connector test nodes exist");
  const GraphPoint src_pt =
      port_world_position(*src_node, *find_graph_port(*src_node, "exec"));
  const GraphPoint dst_pt =
      port_world_position(*dst_node, *find_graph_port(*dst_node, "in_latent"));
  const CanvasPoint v_src = view.view().to_view({src_pt.x, src_pt.y});
  const CanvasPoint v_dst = view.view().to_view({dst_pt.x, dst_pt.y});
  const auto top =
      view.canvas().element()->GetAbsoluteOffset(Rml::BoxArea::Content);

  // 1. Drag wire from Output port to compatible Input port -> EdgeConnected +
  // edge added.
  h.context().ProcessMouseMove(static_cast<int>(std::lround(top.x + v_src.x)),
                               static_cast<int>(std::lround(top.y + v_src.y)),
                               0);
  h.context().ProcessMouseButtonDown(0, 0);
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + v_src.x + 20.0)),
      static_cast<int>(std::lround(top.y + v_src.y)), 0);
  h.context().ProcessMouseMove(static_cast<int>(std::lround(top.x + v_dst.x)),
                               static_cast<int>(std::lround(top.y + v_dst.y)),
                               0);
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  h.frame();

  check(view.scene().edges.size() == initial_edges + 1u,
        "Wire drop added a new edge");
  std::string created_id;
  for (const auto &ev : view.take_events()) {
    if (ev.type == NodeGraphEventType::EdgeConnected) {
      created_id = ev.edge_id;
    }
  }
  check(!created_id.empty(),
        "Wire drop emitted EdgeConnected with created edge ID");

  // 2. Drag wire from decode output port to empty canvas ->
  // WireDroppedOnCanvas.
  const GraphNode *dec = find_graph_node(view.scene(), "node:decode");
  const GraphPoint dec_out =
      port_world_position(*dec, *find_graph_port(*dec, "image"));
  const CanvasPoint v_dec = view.view().to_view({dec_out.x, dec_out.y});
  h.context().ProcessMouseMove(static_cast<int>(std::lround(top.x + v_dec.x)),
                               static_cast<int>(std::lround(top.y + v_dec.y)),
                               0);
  h.context().ProcessMouseButtonDown(0, 0);
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + v_dec.x + 15.0)),
      static_cast<int>(std::lround(top.y + v_dec.y)), 0);
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + v_dec.x + 80.0)),
      static_cast<int>(std::lround(top.y + v_dec.y + 40.0)), 0);
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  h.frame();

  bool saw_drop_canvas = false;
  for (const auto &ev : view.take_events()) {
    if (ev.type == NodeGraphEventType::WireDroppedOnCanvas &&
        ev.node_id == "node:decode" && ev.port_id == "image") {
      saw_drop_canvas = true;
    }
  }
  check(saw_drop_canvas,
        "Dropping a wire on empty canvas emits WireDroppedOnCanvas");

  // 3. Select the newly connected edge and press Delete -> EdgeDisconnected +
  // edge removed.
  view.set_selection({created_id});
  view.canvas().element()->Focus();
  h.context().ProcessKeyDown(Rml::Input::KI_DELETE, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_DELETE, 0);
  view.update();
  h.frame();
  check(view.scene().edges.size() == initial_edges,
        "Delete key removes selected edge");
  bool saw_disconn = false;
  for (const auto &ev : view.take_events()) {
    if (ev.type == NodeGraphEventType::EdgeDisconnected &&
        ev.edge_id == created_id) {
      saw_disconn = true;
    }
  }
  check(saw_disconn, "Delete key emits EdgeDisconnected");
  check(h.log.empty(), "Port connector flow logged no RmlUi errors");
}

void zoom_scaled_text_zero_fallbacks_and_deferred_fit() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphView view(h.body(), "zoom_text");
  prepare_body(h, view);
  view.set_scene(make_sample_workflow_graph());
  view.set_theme(h.workbench(), false);
  // Call fit_view BEFORE initial layout so deferred auto-fit runs once Canvas
  // gets real size.
  view.fit_view(36.0);
  h.frame();
  view.update();
  h.frame();

  const CanvasView after_fit = view.view();
  check(after_fit.scale_x > 0.25 && after_fit.scale_x < 1.15,
        "Deferred fit_view centered workflow graph");
  check(view.stats().text_size_fallbacks == 0u,
        "Fit zoom incurred zero text_size_fallbacks");

  // Visit every regular and bold slot without exceeding the canvas face budget.
  for (const double target : {0.25, 0.48, 0.68, 0.92, 1.26, 1.61, 2.01}) {
    const double ratio = target / std::max(0.1, view.view().scale_x);
    view.zoom_by(ratio);
    view.update();
    h.frame();
    check(view.stats().text_size_fallbacks == 0u,
          "Zoom sweep incurred zero text_size_fallbacks");
  }
  check(h.log.empty(), "Zoom text sweep logged no RmlUi errors");
}

void drag_node_keeps_static_waypoint_edges_connected() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphOptions opts;
  opts.snap_to_grid = false;
  NodeGraphView view(h.body(), "drag_waypoints", opts);
  prepare_body(h, view);

  GraphScene scene;
  GraphNode a;
  a.id = "n:a";
  a.title = "Node A";
  a.x = 100;
  a.y = 120;
  a.width = 160;
  a.height = 80;
  GraphNode b;
  b.id = "n:b";
  b.title = "Node B";
  b.x = 380;
  b.y = 120;
  b.width = 160;
  b.height = 80;
  GraphEdge e;
  e.id = "e:ab";
  e.src_node = "n:a";
  e.dst_node = "n:b";
  e.waypoints = {{260, 160}, {320, 160}, {320, 160}, {380, 160}};
  scene.nodes = {a, b};
  scene.edges = {e};

  view.set_scene(std::move(scene));
  view.set_theme(h.workbench(), false);
  h.frame();
  view.reset_zoom();
  h.frame();

  const CanvasPoint hit_view = view.view().to_view({150.0, 140.0});
  const auto top =
      view.canvas().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + hit_view.x)),
      static_cast<int>(std::lround(top.y + hit_view.y)), 0);
  h.context().ProcessMouseButtonDown(0, 0);
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + hit_view.x + 16.0)),
      static_cast<int>(std::lround(top.y + hit_view.y)), 0);
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + hit_view.x + 40.0)),
      static_cast<int>(std::lround(top.y + hit_view.y + 80.0)), 0);
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  h.frame();

  const GraphEdge &moved_e = view.scene().edges.front();
  check(moved_e.waypoints.empty(),
        "Dragging a node clears stale static waypoints on incident edges");
  check(h.log.empty(), "Dragging node with waypoints logged no RmlUi errors");
}

void moving_a_card_across_an_authored_step() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphOptions opts;
  opts.snap_to_grid = false;
  opts.show_alignment_guides = false;
  opts.show_minimap = false;
  NodeGraphView view(h.body(), "step_detour", opts);
  prepare_body(h, view);

  GraphScene scene;
  GraphNode a;
  a.id = "a";
  a.x = 80;
  a.y = 200;
  a.width = 140;
  a.height = 80;
  GraphNode b = a;
  b.id = "b";
  b.x = 740;
  GraphNode blocker = a;
  blocker.id = "blocker";
  blocker.x = 410;
  blocker.y = 400;
  scene.nodes = {a, b, blocker};
  GraphEdge message;
  message.id = "message";
  message.src_node = a.id;
  message.dst_node = b.id;
  message.style = GraphEdgeStyle::OrthogonalStep;
  message.waypoints = {{220, 240}, {740, 240}};
  scene.edges.push_back(message);
  message.id = "bypass";
  message.waypoints = {{220, 220}, {300, 220}, {300, 120},
                       {660, 120}, {660, 220}, {740, 220}};
  scene.edges.push_back(std::move(message));
  view.set_scene(std::move(scene));
  view.set_theme(h.workbench(), false);
  h.frame();
  view.restore_view({{0, 0}, 1, 1});
  h.frame();

  const auto top =
      view.canvas().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
  auto move = [&](int y) {
    h.context().ProcessMouseMove(static_cast<int>(std::lround(top.x + 470)),
                                 static_cast<int>(std::lround(top.y + y)), 0);
  };
  move(420);
  h.context().ProcessMouseButtonDown(0, 0);
  move(390);
  move(220);
  view.update();
  check(view.scene().edges[0].waypoints.empty(),
        "A preview routes around the card while it covers the message");
  move(320);
  view.update();
  check(view.scene().edges[0].waypoints.size() == 2 &&
            view.scene().nodes[2].y == 300,
        "A clear preview recovers the authored track before release");
  move(220);
  h.context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  h.frame();
  check(view.scene().nodes[2].y == 400 &&
            view.scene().edges[0].waypoints.size() == 2 && !view.can_undo(),
        "Escape cancels the move and the later release cannot commit it");

  move(420);
  h.context().ProcessMouseButtonDown(0, 0);
  move(390);
  move(220);
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  h.frame();

  const auto *moved = find_graph_node(view.scene(), "blocker");
  check(moved && moved->y < 240 && moved->y + moved->height > 240,
        "Dragged card covers the old message");
  check(view.canvas().hit(view.view().to_view({480, 120})).has_value(),
        "Dragging through the route bounds but not its legs keeps the authored "
        "bypass");
  check(view.focus_edge("message", 1), "Can focus the rerouted message");
  h.frame();
  const double y =
      view.view().origin.y + view.view_size().y / (2 * view.view().scale_y);
  check(y < moved->y || y > moved->y + moved->height,
        "Message detours outside the dragged card");
  const auto left = view.canvas().hit(view.view().to_view({360, y}));
  check(left && left == view.canvas().hit(view.view().to_view({600, y})),
        "A straight, selectable step spans both sides of the obstacle");
}

void edited_messages_respect_terminal_sides() {
  GraphScene scene;
  GraphNode a;
  a.id = "sender";
  a.x = 80;
  a.y = 60;
  a.width = 140;
  a.height = 64;
  GraphNode b = a;
  b.id = "recipient";
  b.x = 500;
  scene.nodes = {a, b};
  auto &edge = scene.edges.emplace_back();
  edge.id = "message";
  edge.src_node = a.id;
  edge.dst_node = b.id;
  edge.style = GraphEdgeStyle::OrthogonalStep;
  edge.waypoints = {{220, 92}, {500, 92}};

  translate_graph_selection(scene, {b.id}, 40, 220);
  auto route = resolve_edge_polyline(scene, edge, nullptr);
  check(route.size() >= 4 && route.front().x == 150 && route.front().y == 124 &&
            route[1].x == 150 && route[1].y > 124 && route.back().x == 610 &&
            route.back().y == 280 && route[route.size() - 2].x == 610 &&
            route[route.size() - 2].y < 280,
        "A rerouted message leaves the sender below and enters the lower "
        "recipient from above");

  translate_graph_selection(scene, {a.id}, 0, 520);
  route = resolve_edge_polyline(scene, edge, nullptr);
  check(route.size() >= 4 && route.front().x == 80 && route[1].x < 80 &&
            route[1].y == route.front().y && route.back().x == 540 &&
            route[route.size() - 2].x < 80 &&
            route[route.size() - 2].y == route.back().y,
        "A long reverse message uses a corridor outside both left-facing "
        "anchors");

  GraphPort top;
  top.id = "north";
  top.side = GraphPortSide::Top;
  scene.nodes[0].ports.push_back(top);
  scene.nodes[1].ports.push_back(top);
  edge.src_port = edge.dst_port = top.id;
  route = resolve_edge_polyline(scene, edge, nullptr);
  check(route.size() >= 4 && route[1].y < 280 &&
            route[route.size() - 2].y < 280 && route[1].x == route.front().x &&
            route[route.size() - 2].x == route.back().x,
        "An explicit pair of top ports uses an exterior horizontal corridor");
}

void edited_association_follows_the_actors_hand() {
  GraphScene scene;
  GraphNode actor;
  actor.id = "actor";
  actor.title = "A caption much wider than the figure";
  actor.style = NodeCardStyle::ActorFigure;
  actor.x = 300;
  actor.y = 80;
  actor.width = 320;
  actor.height = 120;
  GraphNode oval;
  oval.id = "case";
  oval.style = NodeCardStyle::UseCaseOval;
  oval.x = 710;
  oval.y = 100;
  oval.width = 160;
  oval.height = 80;
  scene.nodes = {actor, oval};
  auto &edge = scene.edges.emplace_back();
  edge.id = "association";
  edge.src_node = actor.id;
  edge.dst_node = oval.id;
  edge.waypoints = {{476, 116}, {710, 140}};

  translate_graph_selection(scene, {oval.id}, 40, 270);
  auto route = resolve_edge_polyline(scene, edge, nullptr);
  check(route.size() >= 2 && route.front().x == 476 && route.front().y == 116 &&
            route[1].x > route.front().x && route[1].y == 116,
        "Dragging the oval down keeps the line on the outstretched hand rather "
        "than the caption box");
  translate_graph_selection(scene, {oval.id}, -720, 0);
  std::swap(edge.src_node, edge.dst_node);
  route = resolve_edge_polyline(scene, edge, nullptr);
  check(route.size() >= 2 && route.back().x == 444 && route.back().y == 116 &&
            route[route.size() - 2].x < 444 && route[route.size() - 2].y == 116,
        "An incoming association from the other side ends at the left hand");
}

void obstacle_avoiding_route_and_anchor_spreading() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphView view(h.body(), "detour_spread");
  prepare_body(h, view);

  // 1. Sample workflow: edge:vae (node:ckpt -> node:decode) detours cleanly
  // around node:ksampler.
  const GraphScene wf = make_sample_workflow_graph();
  const GraphNode *ksampler = find_graph_node(wf, "node:ksampler");
  check(ksampler != nullptr, "KSampler obstacle exists");
  view.set_scene(wf);
  view.set_theme(h.workbench(), false);
  h.frame();
  check(view.focus_edge("edge:vae", 1.0), "Focus edge:vae succeeds");
  h.frame();
  const CanvasView v_vae = view.view();
  const CanvasPoint vs = view.view_size();
  const double mid_x = v_vae.origin.x + 0.5 * (vs.x / v_vae.scale_x);
  const double mid_y = v_vae.origin.y + 0.5 * (vs.y / v_vae.scale_y);
  const bool inside_ksampler =
      (mid_x > ksampler->x && mid_x < ksampler->x + ksampler->width &&
       mid_y > ksampler->y && mid_y < ksampler->y + ksampler->height);
  check(!inside_ksampler, "Obstacle-avoiding route keeps edge:vae midpoint "
                          "outside KSampler bounds");

  // 2. Parallel portless edges spread cleanly across distinct perimeter
  // anchors.
  GraphScene spread;
  GraphNode top_n;
  top_n.id = "n:top";
  top_n.title = "Top";
  top_n.x = 120;
  top_n.y = 60;
  top_n.width = 240;
  top_n.height = 90;
  GraphNode bot_n;
  bot_n.id = "n:bot";
  bot_n.title = "Bottom";
  bot_n.x = 120;
  bot_n.y = 300;
  bot_n.width = 240;
  bot_n.height = 90;
  spread.nodes = {top_n, bot_n};
  for (int i = 1; i <= 3; ++i) {
    GraphEdge e;
    e.id = "e:" + std::to_string(i);
    e.src_node = "n:top";
    e.dst_node = "n:bot";
    spread.edges.push_back(std::move(e));
  }
  view.set_scene(std::move(spread));
  h.frame();
  check(view.focus_edge("e:1", 1.0), "Focus e:1 succeeds");
  const double ox1 = view.view().origin.x;
  check(view.focus_edge("e:3", 1.0), "Focus e:3 succeeds");
  const double ox3 = view.view().origin.x;
  check(std::abs(ox3 - ox1) > 40.0,
        "Parallel portless edges spread across node perimeter");
  check(
      view.stats().dropped_items == 0u &&
          view.stats().text_size_fallbacks == 0u,
      "Obstacle detour and anchor spreading render with zero drops/fallbacks");
  check(h.log.empty(), "Obstacle/spreading test logged no RmlUi errors");
}

void canvas_text_align_center_right_zero_fallbacks() {
  CanvasHarness h(1.0f, 800, 600);
  h.body().SetProperty("display", "block");
  h.body().SetProperty("width", "100%");
  h.body().SetProperty("height", "100%");
  Canvas c(h.body(), "align_canvas");
  c.element()->SetProperty("width", "100%");
  c.element()->SetProperty("height", "100%");

  auto items = std::make_shared<std::vector<CanvasItem>>();
  const CanvasTextAlign aligns[] = {
      CanvasTextAlign::Left, CanvasTextAlign::Center, CanvasTextAlign::Right};
  for (int i = 0; i < 3; ++i) {
    CanvasItem it;
    it.id = "t" + std::to_string(i);
    it.shape = CanvasShape::Text;
    it.points = {{40.0, 40.0 + i * 36.0}, {240.0, 64.0 + i * 36.0}};
    it.size_dp = 12.0f;
    it.text = "Aligned Sample";
    it.text_align = aligns[i];
    it.hit_testable = false;
    it.style.fill_rgba = Color{230, 234, 240, 255};
    items->push_back(std::move(it));
  }
  c.set_layer("text", 1, items);
  h.frame();
  const CanvasStats st = c.stats();
  check(st.strings_generated == 3u && st.dropped_items == 0u &&
            st.text_size_fallbacks == 0u,
        "Centered and right-aligned canvas text renders cleanly without "
        "fallbacks");
  check(h.log.empty(), "Canvas text align test logged no RmlUi errors");
}

void tall_frame_fit_zoom_and_restore() {
  CanvasHarness h(1.0f, 1024, 736);
  NodeGraphView view(h.body(), "tall_frame");
  prepare_body(h, view);
  GraphGroup frame;
  frame.id = "states";
  frame.kind = GraphGroupKind::Frame;
  frame.auto_fit = false;
  frame.x = -120;
  frame.y = -400;
  frame.width = 900;
  frame.height = 16000;
  GraphNode entry;
  entry.id = "entry";
  entry.parent_group_id = frame.id;
  entry.x = 40;
  entry.y = -280;
  GraphNode exit = entry;
  exit.id = "exit";
  exit.y = 15400;
  GraphScene scene;
  scene.groups = {frame};
  scene.nodes = {entry, exit};
  view.set_scene(std::move(scene));
  h.frame();
  view.fit_view(48);
  h.frame();
  const auto fitted = view.view();
  const auto size = view.view_size();
  const auto top = fitted.to_view({frame.x, frame.y});
  const auto bottom =
      fitted.to_view({frame.x + frame.width, frame.y + frame.height});
  check(top.x >= 48 && bottom.x <= size.x - 48 && std::abs(top.y - 48) < 1e-6 &&
            std::abs(bottom.y - (size.y - 48)) < 1e-6,
        "Fit shows the full authored frame with padding, including both "
        "distant states");

  const auto offset =
      view.canvas().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
  const CanvasPoint pointer{275 - offset.x, 160 - offset.y};
  const auto anchor = fitted.to_content(pointer);
  h.context().ProcessMouseMove(275, 160, 0);
  h.context().ProcessMouseWheel(Rml::Vector2f{0, 1}, 0);
  view.update();
  const auto projected = view.view().to_view(anchor);
  check(view.view().scale_x < fitted.scale_x &&
            std::abs(projected.x - pointer.x) < 1e-6 &&
            std::abs(projected.y - pointer.y) < 1e-6,
        "Wheel zoom out from a tall frame stays anchored and never zooms in");
  const auto saved = view.view();
  view.zoom_by(1.12);
  check(std::abs(view.view().scale_x - saved.scale_x * 1.12) < 1e-9,
        "Toolbar zoom in starts at the wheel scale without jumping");
  view.restore_view(saved);
  check(view.view().scale_x == saved.scale_x &&
            view.view().origin.x == saved.origin.x &&
            view.view().origin.y == saved.origin.y,
        "The panned sub-fit camera round-trips without clamping");
  const auto center = saved.to_content({size.x / 2, size.y / 2});
  h.body().SetProperty("height", "540dp");
  h.frame();
  view.update();
  const auto after =
      view.view().to_content({view.view_size().x / 2, view.view_size().y / 2});
  check(std::abs(center.x - after.x) < 1e-6 &&
            std::abs(center.y - after.y) < 1e-6,
        "Resizing after a sub-fit pan preserves the world center");
}

void restore_view_supersedes_deferred_fit_and_preserves_selection() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphView view(h.body(), "restore_view");
  prepare_body(h, view);
  view.set_scene(make_sample_workflow_graph());
  view.reset_zoom();
  view.zoom_by(0.3125);
  CanvasView saved = view.view();
  saved.origin = {-317.125, 42.875};

  view.set_scene(GraphScene{});
  view.fit_view();
  view.set_scene(make_sample_workflow_graph());
  view.set_selection({"node:ksampler"});
  view.fit_view();
  view.restore_view(saved);
  h.frame();
  view.update();

  const auto restored = [&] {
    return view.view().origin.x == saved.origin.x &&
           view.view().origin.y == saved.origin.y &&
           view.view().scale_x == saved.scale_x &&
           view.view().scale_y == saved.scale_y;
  };
  check(restored(), "The first layout keeps the exact pan and sub-unit zoom "
                    "instead of fitting");
  check(view.selection().size() == 1u &&
            view.selection().front() == "node:ksampler",
        "Restoring a camera does not clear the selected stage");

  view.restore_view({{std::numeric_limits<double>::max(), 0.0}, 1.0, 1.0});
  view.restore_view({{0.0, 0.0}, 0.0, 0.0});
  view.restore_view({{0.0, 0.0}, 0.5, 1.0});
  check(restored(),
        "An unusable camera cannot partially overwrite the restored view");

  const auto center =
      saved.to_content({view.view_size().x / 2, view.view_size().y / 2});
  h.body().SetProperty("width", "720dp");
  h.frame();
  view.update();
  const auto after =
      view.view().to_content({view.view_size().x / 2, view.view_size().y / 2});
  check(view.view().scale_x == saved.scale_x &&
            std::abs(center.x - after.x) < 1e-6 &&
            std::abs(center.y - after.y) < 1e-6,
        "A resize after restoring a camera preserves its center instead of "
        "reactivating auto-fit");
}

void viewport_resize_preserves_world_center_and_paints_canvas_bg() {
  CanvasHarness h(1.0f, 1000, 680);
  NodeGraphView view(h.body(), "resize_center");
  view.canvas().element()->SetProperty("height", "100%");
  h.body().SetProperty("display", "block");
  h.body().SetProperty("width", "1000dp");
  h.body().SetProperty("height", "100%");
  view.canvas().element()->SetProperty("width", "100%");

  view.set_scene(make_sample_workflow_graph());
  view.set_theme(h.workbench(), true);
  view.fit_view(36.0);
  h.frame();
  view.update();
  h.frame();

  const CanvasView before_v = view.view();
  const CanvasPoint before_vs = view.view_size();
  const double before_cx =
      before_v.origin.x + 0.5 * (before_vs.x / before_v.scale_x);
  const double before_cy =
      before_v.origin.y + 0.5 * (before_vs.y / before_v.scale_y);

  h.body().SetProperty("width", "700dp");
  h.frame();
  view.update();
  h.frame();

  const CanvasView after_v = view.view();
  const CanvasPoint after_vs = view.view_size();
  const double after_cx =
      after_v.origin.x + 0.5 * (after_vs.x / after_v.scale_x);
  const double after_cy =
      after_v.origin.y + 0.5 * (after_vs.y / after_v.scale_y);
  check(std::abs(after_cx - before_cx) < 1.0 &&
            std::abs(after_cy - before_cy) < 1.0,
        "Viewport resize keeps world center pinned cleanly");

  // Empty scene with GraphGridStyle::None still paints and draws the recessed
  // backdrop rect on grid layer.
  view.set_scene(GraphScene{});
  view.set_grid_style(GraphGridStyle::None);
  h.frame();
  check(view.stats().items_built >= 1u && view.stats().draws >= 1u &&
            view.stats().dropped_items == 0u,
        "Recessed canvas backdrop draws even with empty scene and "
        "GraphGridStyle::None");
  check(h.log.empty(), "Viewport resize test logged no RmlUi errors");
}

// Read the pattern off the screen, whatever draws it: two inks of the agreed
// contrast, each in marks of one size, up to the far edges of the canvas.
void grid_is_even_and_equally_visible_in_every_theme() {
  using Pixel = std::array<std::uint8_t, 4>;
  const auto contrast = [](const Pixel &a, const Pixel &b) {
    const auto luminance = [](const Pixel &c) {
      double sum = 0;
      const double weights[] = {0.2126, 0.7152, 0.0722};
      for (std::size_t i = 0; i < 3; ++i) {
        const double v = c[i] / 255.0;
        sum += weights[i] * (v <= 0.04045 ? v / 12.92
                                          : std::pow((v + 0.055) / 1.055, 2.4));
      }
      return sum + 0.05;
    };
    const double x = luminance(a), y = luminance(b);
    return std::max(x, y) / std::min(x, y);
  };
  CanvasHarness h(2.0f, 1280, 840);
  NodeGraphView view(h.body(), "grid");
  prepare_body(h, view);
  view.set_scene(GraphScene{});
  h.frame();
  view.canvas().set_view({{-31.4, 17.3}, 0.7, 0.7});
  struct Screen {
    int width, height;
    float ratio;
  };
  for (const auto theme :
       {BuiltinTheme::Dark2026, BuiltinTheme::Light2026,
        BuiltinTheme::HighContrastDark, BuiltinTheme::HighContrastLight}) {
    h.set_theme(theme);
    view.set_theme(h.workbench(), false);
    for (const auto style : {GraphGridStyle::Dots, GraphGridStyle::Lines}) {
      view.set_grid_style(style);
      const bool dots = style == GraphGridStyle::Dots;
      // Only the pixel ratio changes between the first three.
      for (const Screen screen :
           {Screen{1280, 840, 2.0f}, Screen{960, 630, 1.5f},
            Screen{640, 420, 1.0f}, Screen{1280, 840, 1.0f}}) {
        const float ratio = screen.ratio;
        h.set_dp_ratio(ratio);
        h.set_size(screen.width, screen.height);
        h.frame();
        view.update();
        h.frame();
        const auto pixels = h.pixels();
        // The empty workbench of the harness paints its own top left corner.
        const int corner = static_cast<int>(16 * ratio);
        const int width = screen.width - corner, height = screen.height - corner;
        const auto at = [&](int x, int y) {
          const auto offset = (y + corner) * screen.width + x + corner;
          Pixel c;
          std::copy_n(&pixels[static_cast<std::size_t>(offset) * 4], 4,
                      c.begin());
          return c;
        };
        std::map<Pixel, std::size_t> area;
        for (int y = 0; y < height; ++y)
          for (int x = 0; x < width; ++x)
            ++area[at(x, y)];
        check(area.size() == 3, "The pattern needs two inks and no blur");
        const Pixel canvas = std::max_element(area.begin(), area.end(),
                                              [](const auto &a, const auto &b) {
                                                return a.second < b.second;
                                              })
                                 ->first;
        area.erase(canvas);
        Pixel minor = area.begin()->first, major = area.rbegin()->first;
        if (contrast(minor, canvas) > contrast(major, canvas))
          std::swap(minor, major);
        const auto reaches = [&](const Pixel &ink, double target) {
          const double value = contrast(ink, canvas);
          return value >= target && value < target + 0.1;
        };
        check(reaches(minor, dots ? design::grid_dot_contrast
                                  : design::grid_line_contrast) &&
                  reaches(major, dots ? design::grid_major_dot_contrast
                                      : design::grid_major_line_contrast),
              "The pattern needs the same contrast in every theme");

        std::map<Pixel, std::set<int>> sizes;
        const auto scan = [&](int length, int lanes, const auto &pixel) {
          int furthest = 0;
          for (int lane = 0; lane < lanes; ++lane) {
            bool along = true; // a line, which has no size in this direction
            for (int i = 0; i < length && along; ++i)
              along = pixel(i, lane) != canvas;
            for (int i = 0, end = 0; i < length && !along; i = end) {
              const Pixel ink = pixel(i, lane);
              while (end < length && pixel(end, lane) == ink)
                ++end;
              if (ink == canvas)
                continue;
              furthest = std::max(furthest, end);
              if (i > 0 && end < length)
                sizes[ink].insert(end - i);
            }
          }
          check(furthest > length - 44 * ratio,
                "The pattern must not stop before the edge of the canvas");
        };
        scan(width, height, [&](int i, int lane) { return at(i, lane); });
        scan(height, width, [&](int i, int lane) { return at(lane, i); });
        check(sizes[minor].size() == 1 && sizes[major].size() == 1,
              "Marks of one kind need one size");
      }
    }
  }
  check(h.log.empty(), "The grid test logged no RmlUi errors");
}

void node_graph_auto_refits_on_resize_and_paints_grid_after_unhide() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphView view(h.body(), "split_unhide");
  prepare_body(h, view);
  h.body().SetProperty("display", "none");

  view.set_scene(make_sample_workflow_graph());
  view.set_theme(h.workbench(), false);
  view.fit_view(36.0);
  h.frame();
  view.update();
  h.frame();

  // Reveal pane (simulating opening or splitting a previously hidden canvas
  // pane), update layout, then render.
  h.body().RemoveProperty("display");
  h.context().Update();
  view.update();
  h.frame();

  const CanvasStats shown_st = view.stats();
  check(shown_st.items_built > 0u && shown_st.draws > 0u &&
            shown_st.visible_tiles > 0u && shown_st.dropped_items == 0u,
        "Revealing previously hidden NodeGraphView renders grid and nodes "
        "immediately");
  const double initial_scale = view.view().scale_x;

  // Shrink height (simulating Split Down) -> auto-fit scales diagram cleanly
  // inside half-height pane.
  h.body().SetProperty("height", "280dp");
  h.context().Update();
  view.update();
  h.frame();
  check(view.view().scale_x < initial_scale && view.stats().dropped_items == 0u,
        "Auto-fitted NodeGraphView rescales to keep graph visible inside "
        "shrunk split pane");
  check(h.log.empty(), "Unhide & split-resize test logged no RmlUi errors");
}

void expanded_frame_drag_moves_lanes_and_connectors() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphOptions opts;
  opts.snap_to_grid = false;
  opts.show_minimap = false;
  NodeGraphView view(h.body(), "frame_drag", opts);
  prepare_body(h, view);

  GraphScene scene;
  GraphGroup frame;
  frame.id = "frame";
  frame.title = "State machine";
  frame.kind = GraphGroupKind::Frame;
  frame.collapsible = false;
  frame.x = 32;
  frame.y = 32;
  frame.width = 650;
  frame.height = 392;
  GraphGroup lane;
  lane.id = "lane";
  lane.kind = GraphGroupKind::Swimlane;
  lane.parent_group_id = frame.id;
  lane.x = 64;
  lane.y = 104;
  lane.width = 250;
  lane.height = 220;
  scene.groups = {frame, lane};
  lane.id = "other";
  lane.x = 380;
  scene.groups.push_back(lane);
  GraphNode a;
  a.id = "a";
  a.parent_group_id = "lane";
  a.style = NodeCardStyle::StateBox;
  a.x = 124;
  a.y = 186;
  a.width = 120;
  a.height = 64;
  GraphNode b = a;
  b.id = "b";
  b.parent_group_id = "other";
  b.x = 424;
  b.y = 236;
  GraphNode peer = b;
  peer.id = "peer";
  peer.parent_group_id.clear();
  peer.x = 776;
  GraphNode left = peer;
  left.id = "left";
  left.x = 64;
  left.y = 430;
  GraphNode right = left;
  right.id = "right";
  right.x = 720;
  scene.nodes = {a, b, peer, left, right};
  GraphEdge edge;
  edge.id = "transition";
  edge.src_node = a.id;
  edge.dst_node = b.id;
  edge.style = GraphEdgeStyle::OrthogonalStep;
  edge.waypoints = {{244, 218}, {344, 218}, {344, 268}, {424, 268}};
  scene.edges.push_back(edge);
  edge.id = "crossing";
  edge.src_node = b.id;
  edge.dst_node = peer.id;
  edge.waypoints = {{544, 268}, {776, 268}};
  scene.edges.push_back(edge);
  edge.id = "stationary";
  edge.src_node = left.id;
  edge.dst_node = right.id;
  edge.waypoints = {{184, 462}, {720, 462}};
  scene.edges.push_back(edge);
  scene.guides.push_back({GraphGuideKind::FinalNode, "", 484, 300, 484, 344, 20,
                          20, GraphColorRole::Neutral, b.id});
  view.set_scene(std::move(scene));
  h.frame();
  view.restore_view({{0, 0}, 1, 1});
  h.frame();

  auto positions = [&](double dx, double dy) {
    const auto &moved = view.scene();
    check(moved.groups[0].x == 32 + dx && moved.groups[0].y == 32 + dy &&
              moved.groups[1].x == 64 + dx && moved.groups[2].y == 104 + dy &&
              moved.nodes[0].x == 124 + dx && moved.nodes[0].y == 186 + dy &&
              moved.nodes[1].x == 424 + dx && moved.nodes[1].y == 236 + dy &&
              moved.nodes[2].x == 776 && moved.nodes[2].y == 236,
          "The outer frame, both lanes and both states share one displacement, "
          "not the peer");
    const auto &path = moved.edges[0].waypoints;
    const auto &guide = moved.guides[0];
    check(
        path.size() == 4 && path[1].x == 344 + dx && path[2].y == 268 + dy &&
            guide.x == 484 + dx && guide.y == 300 + dy &&
            guide.x2 == 484 + dx && guide.y2 == 344 + dy,
        "Transition bends and both ends of the final marker follow the states");
    const auto &stationary = moved.edges[2].waypoints;
    check(stationary.size() == 2 && stationary.front().x == 184 &&
              stationary.back().y == 462,
          "A detour leaves no trace on a clear authored message");
  };
  const auto top =
      view.canvas().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
  auto pointer = [&](int dx, int dy) {
    h.context().ProcessMouseMove(
        static_cast<int>(std::lround(top.x + 600 + dx)),
        static_cast<int>(std::lround(top.y + 390 + dy)), 0);
  };
  pointer(0, 0); // Empty frame body, well below the nested headers.
  h.context().ProcessMouseButtonDown(0, 0);
  pointer(
      10,
      0); // Cross the platform drag threshold before sampling the live preview.
  pointer(10, 226);
  view.update();
  h.frame();
  check(view.scene().edges[2].waypoints.empty(),
        "An unrelated track reroutes while the moving lane obstructs it");
  pointer(20, -10);
  view.update();
  h.frame();
  positions(20, -10);
  pointer(76, -40);
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  h.frame();
  positions(76, -40);
  const auto body = view.canvas().hit({676, 350});
  const auto bend = view.canvas().hit({420, 203});
  check(body && bend && body != bend && view.canvas().hit({344, 243}) == body,
        "Only the translated transition, not its old position, intercepts a "
        "frame hit");
  check(view.scene().edges[1].waypoints.empty() &&
            view.edge_visible("crossing"),
        "A boundary connector is redrawn from the moved state to its "
        "stationary peer");
  int commits = 0;
  for (const auto &event : view.take_events()) {
    if (event.type != NodeGraphEventType::GroupMoved)
      continue;
    ++commits;
    check(event.group_id == frame.id && event.delta.x == 76 &&
              event.delta.y == -40,
          "The frame event carries the total world displacement");
  }
  check(commits == 1 && view.undo() && !view.can_undo(),
        "A multi-step frame drag has one undo entry");
  positions(0, 0);
  check(view.scene().edges[1].waypoints.size() == 2 && view.redo(),
        "Undo restores the authored crossing");
  positions(76, -40);
  check(view.scene().edges[1].waypoints.empty(),
        "Redo restores the rerouted connection");

  view.set_selection({frame.id, "lane", a.id});
  view.canvas().element()->Focus();
  h.context().ProcessKeyDown(Rml::Input::KI_RIGHT, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_RIGHT, 0);
  view.update();
  positions(76 + opts.grid_step / 2, -40);

  const double moved_x = 76 + opts.grid_step / 2;
  const auto grab = [&](int dx, int dy) {
    h.context().ProcessMouseMove(
        static_cast<int>(std::lround(top.x + a.x + moved_x + 36 + dx)),
        static_cast<int>(std::lround(top.y + a.y - 40 + 24 + dy)), 0);
  };
  grab(0, 0);
  h.context().ProcessMouseButtonDown(0, 0);
  grab(10, 0);
  grab(40, 24);
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  positions(moved_x + 40, -16);
  check(view.undo(), "Dragging a selected descendant commits the same subtree "
                     "union as its header");
  positions(moved_x, -40);
}

void group_drag_collapse_undo_redo_and_minimap() {
  CanvasHarness h(1.0f, 1024, 680);
  NodeGraphOptions opts;
  opts.snap_to_grid = false;
  NodeGraphView view(h.body(), "hier_group", opts);
  prepare_body(h, view);

  GraphScene scene = make_sample_workflow_graph();
  // Ensure >= 6 nodes so minimap renders too.
  GraphNode extra;
  extra.id = "node:save";
  extra.parent_group_id = "grp:pipeline";
  extra.title = "Save Output";
  extra.style = NodeCardStyle::SystemBox;
  extra.color_role = GraphColorRole::Green;
  extra.x = 1148;
  extra.y = 320;
  extra.width = 230;
  extra.height = 72;
  scene.nodes.push_back(std::move(extra));

  view.set_scene(std::move(scene));
  view.set_theme(h.workbench(), false);
  h.frame();
  view.reset_zoom();
  h.frame();

  const GraphGroup *g0 = find_graph_group(view.scene(), "grp:pipeline");
  const GraphNode *n0 = find_graph_node(view.scene(), "node:ckpt");
  check(g0 != nullptr && n0 != nullptr, "Group and child node exist");
  const double g0x = g0->x;
  const double n0x = n0->x;
  const CanvasPoint g_hit =
      view.view().to_view({g0->x + g0->width * 0.5, g0->y + 18.0});
  const auto top =
      view.canvas().element()->GetAbsoluteOffset(Rml::BoxArea::Content);

  h.context().ProcessMouseMove(static_cast<int>(std::lround(top.x + g_hit.x)),
                               static_cast<int>(std::lround(top.y + g_hit.y)),
                               0);
  h.context().ProcessMouseButtonDown(0, 0);
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + g_hit.x + 14.0)),
      static_cast<int>(std::lround(top.y + g_hit.y)), 0);
  h.context().ProcessMouseMove(
      static_cast<int>(std::lround(top.x + g_hit.x + 80.0)),
      static_cast<int>(std::lround(top.y + g_hit.y + 40.0)), 0);
  h.context().ProcessMouseButtonUp(0, 0);
  view.update();
  h.frame();

  const GraphGroup *g1 = find_graph_group(view.scene(), "grp:pipeline");
  const GraphNode *n1 = find_graph_node(view.scene(), "node:ckpt");
  check(std::abs((g1->x - g0x) - 80.0) < 2.5 &&
            std::abs((n1->x - n0x) - 80.0) < 2.5,
        "Dragging group header translates group and child nodes together");
  check(view.can_undo(), "Committed group drag pushes undo state");
  check(view.undo(), "Undo reverts group drag");
  check(std::abs(find_graph_group(view.scene(), "grp:pipeline")->x - g0x) <
                1.0 &&
            view.can_redo(),
        "Undo restores original group coordinates and enables redo");
  check(view.redo(), "Redo re-applies group drag");
  check(std::abs((find_graph_group(view.scene(), "grp:pipeline")->x - g0x) -
                 80.0) < 2.5,
        "Redo moves group forward again");

  view.toggle_group_collapsed("grp:pipeline");
  h.frame();
  check(find_graph_group(view.scene(), "grp:pipeline")->collapsed &&
            view.stats().dropped_items == 0u &&
            view.stats().text_size_fallbacks == 0u,
        "Group collapse renders cleanly with zero font fallbacks or dropped "
        "items");
  view.toggle_group_collapsed("grp:pipeline");
  view.toggle_node_collapsed("node:ksampler");
  h.frame();
  check(find_graph_node(view.scene(), "node:ksampler")->collapsed &&
            view.stats().dropped_items == 0u,
        "Node collapse toggle updates height cleanly");
  view.reset_layout();
  h.frame();
  check(std::abs(find_graph_group(view.scene(), "grp:pipeline")->x - g0x) <
                1.0 &&
            !find_graph_group(view.scene(), "grp:pipeline")->collapsed,
        "reset_layout restores initial scene state");
  check(h.log.empty(),
        "Hierarchical group/undo/minimap test logged no RmlUi errors");
}

} // namespace

int main() {
  return run_cases(
      "node_graph_test.cpp",
      {
          {"render_workflow_dark_and_light_zero_drops",
           render_workflow_dark_and_light_zero_drops},
          {"uniform_zoom_lod_transitions_and_selection",
           uniform_zoom_lod_transitions_and_selection},
          {"sequence_disclosure_uses_projected_height",
           sequence_disclosure_uses_projected_height},
          {"silhouette_hides_unreadable_labels_and_chrome",
           silhouette_hides_unreadable_labels_and_chrome},
          {"measured_titles_and_complete_metrics_at_fit",
           measured_titles_and_complete_metrics_at_fit},
          {"folded_card_and_package_ink_follow_their_hit_shape",
           folded_card_and_package_ink_follow_their_hit_shape},
          {"metric_columns_and_collapse_target_fit_the_card",
           metric_columns_and_collapse_target_fit_the_card},
          {"tiny_nodes_yield_to_direct_shape_hits",
           tiny_nodes_yield_to_direct_shape_hits},
          {"flow_symbols_keep_their_selected_silhouettes",
           flow_symbols_keep_their_selected_silhouettes},
          {"minimap_yields_to_fit_selection_and_charts",
           minimap_yields_to_fit_selection_and_charts},
          {"captions_and_peer_titles_survive_fit",
           captions_and_peer_titles_survive_fit},
          {"graph_details_keep_full_text_and_yield_to_drags",
           graph_details_keep_full_text_and_yield_to_drags},
          {"graph_context_commands_capture_the_clicked_node",
           graph_context_commands_capture_the_clicked_node},
          {"graph_reading_zoom_respects_a_narrow_split",
           graph_reading_zoom_respects_a_narrow_split},
          {"graph_keyboard_inspection_and_companion_preview",
           graph_keyboard_inspection_and_companion_preview},
          {"interval_picks_survive_hover_and_repeated_labels",
           interval_picks_survive_hover_and_repeated_labels},
          {"deferred_edge_fit_and_midpoint_focus",
           deferred_edge_fit_and_midpoint_focus},
          {"graph_tints_and_activations_keep_their_roles",
           graph_tints_and_activations_keep_their_roles},
          {"dense_edges_keep_direction_at_fit",
           dense_edges_keep_direction_at_fit},
          {"diagnostic_ink_respects_zoom_and_focus",
           diagnostic_ink_respects_zoom_and_focus},
          {"focused_edges_survive_weight_filter",
           focused_edges_survive_weight_filter},
          {"drag_node_updates_position_and_emits_event",
           drag_node_updates_position_and_emits_event},
          {"port_wire_connect_drop_and_disconnect",
           port_wire_connect_drop_and_disconnect},
          {"zoom_scaled_text_zero_fallbacks_and_deferred_fit",
           zoom_scaled_text_zero_fallbacks_and_deferred_fit},
          {"drag_node_keeps_static_waypoint_edges_connected",
           drag_node_keeps_static_waypoint_edges_connected},
          {"moving_a_card_across_an_authored_step",
           moving_a_card_across_an_authored_step},
          {"edited_messages_respect_terminal_sides",
           edited_messages_respect_terminal_sides},
          {"edited_association_follows_the_actors_hand",
           edited_association_follows_the_actors_hand},
          {"obstacle_avoiding_route_and_anchor_spreading",
           obstacle_avoiding_route_and_anchor_spreading},
          {"canvas_text_align_center_right_zero_fallbacks",
           canvas_text_align_center_right_zero_fallbacks},
          {"tall_frame_fit_zoom_and_restore", tall_frame_fit_zoom_and_restore},
          {"restore_view_supersedes_deferred_fit_and_preserves_selection",
           restore_view_supersedes_deferred_fit_and_preserves_selection},
          {"viewport_resize_preserves_world_center_and_paints_canvas_bg",
           viewport_resize_preserves_world_center_and_paints_canvas_bg},
          {"grid_is_even_and_equally_visible_in_every_theme",
           grid_is_even_and_equally_visible_in_every_theme},
          {"node_graph_auto_refits_on_resize_and_paints_grid_after_unhide",
           node_graph_auto_refits_on_resize_and_paints_grid_after_unhide},
          {"expanded_frame_drag_moves_lanes_and_connectors",
           expanded_frame_drag_moves_lanes_and_connectors},
          {"group_drag_collapse_undo_redo_and_minimap",
           group_drag_collapse_undo_redo_and_minimap},
      });
}
