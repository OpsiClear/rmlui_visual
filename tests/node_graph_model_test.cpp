#include <rmlui_visual/font_advances.hpp>
#include <rmlui_visual/node_graph_model.hpp>

#include "check.hpp"

#include <cmath>

#ifdef RMLUI_VISUAL_NODE_GRAPH_GEOMETRY_CASES
#include <nlohmann/json.hpp>

#include <fstream>
#include <string>
#endif

namespace {

using namespace rmlui_visual;

bool near_val(double a, double b, double eps = 1e-6) {
  return std::abs(a - b) <= eps;
}

void port_world_positions_and_slots() {
  GraphNode node;
  node.id = "n1";
  node.style = NodeCardStyle::WorkflowCard;
  node.x = 100.0;
  node.y = 50.0;
  node.width = 240.0;
  node.height = 160.0;
  node.ports = {
      {"in0", "a", GraphPortSide::Left, GraphPortKind::Input, "T",
       GraphColorRole::Blue, std::nullopt, 0.5, 0},
      {"in1", "b", GraphPortSide::Left, GraphPortKind::Input, "T",
       GraphColorRole::Blue, std::nullopt, 0.5, 1},
      {"top", "ctrl", GraphPortSide::Top, GraphPortKind::Input, "T",
       GraphColorRole::Amber, std::nullopt, 0.5, -1},
  };

  const GraphPoint p0 = port_world_position(node, node.ports[0]);
  const GraphPoint p1 = port_world_position(node, node.ports[1]);
  const GraphPoint pt = port_world_position(node, node.ports[2]);
  check(near_val(p0.x, 100.0) && near_val(p1.x, 100.0),
        "Left ports stay on the left edge");
  check(p0.y > node.y && p1.y > p0.y && p1.y < node.y + node.height,
        "Indexed left ports order top-to-bottom");
  check(near_val(pt.x, 220.0) && near_val(pt.y, 50.0),
        "Top normalized port centers on top edge");
}

void intrinsic_card_measures_roles_and_compartments() {
  GraphNode card;
  card.id = "operation";
  card.style = NodeCardStyle::DocumentCard;
  card.title = "Reader";
  card.header_tag = "source";
  card.subtitle = "File";
  card.rows = {{1, "Read bandwidth", "3.25 GiB/s", ""}, {2, "read()", "", ""}};
  card.x = 41;
  card.y = 73;
  card.width = card.height = 900;
  size_graph_node(card);
  const auto field =
      design::metric_width(design::text_width("Read bandwidth", design::body),
                           design::text_width("3.25 GiB/s", design::body));
  check(near_val(card.x, 41) && near_val(card.y, 73) &&
            design::inset_span(card.width) >= field &&
            design::inset_span(card.width) < field + design::unit,
        "A metric reserves both measured columns and a gutter, without moving "
        "the card");
  const auto plan =
      design::plan_card(design::focus_zoom, design::inset_span(card.width),
                        card.height, 2, true, true, true, 1);
  check(
      plan.show_tag && plan.show_subtitle && plan.capacity == 2 &&
          near_val(plan.top, design::inset),
      "Tag, subtitle and both compartments fit at focus with no unused footer");

  const double split_height = card.height;
  card.rows[1].section = 1;
  size_graph_node(card);
  check(near_val(split_height - card.height, plan.section_gap),
        "Only a real compartment boundary adds a separator");
  const double expanded = card.height;
  set_node_collapsed(card, true);
  const double compact = card.height;
  check(
      compact < expanded &&
          near_val(compact,
                   design::card_size(0, 0, 0, true, true, true).height),
      "Collapsing leaves a measured heading and summary, not empty row tracks");
  set_node_collapsed(card, false);
  check(near_val(card.height, expanded),
        "Expansion restores the exact measured height");
  card.height = expanded + design::inset;
  set_node_collapsed(card, true);
  set_node_collapsed(card, false);
  check(near_val(card.height, expanded + design::inset),
        "An authored height survives a collapse cycle");

  card.style = NodeCardStyle::ActorFigure;
  size_graph_node(card);
  check(near_val(card.height,
                 design::actor_height +
                     design::card_size(0, 0, 0, false, false, false).height),
        "An actor reserves its silhouette and name, not hidden body rows");
}

void intrinsic_layout_preserves_identity_and_port_attachment() {
  GraphScene scene;
  scene.intrinsic_sizing = true;
  GraphNode wide;
  wide.id = "wide";
  wide.title = "WWWWWWWWWW";
  wide.x = 20;
  wide.y = 10;
  wide.ports = {{"out", "result", GraphPortSide::Right, GraphPortKind::Output,
                 "", GraphColorRole::Blue, std::nullopt}};
  GraphNode narrow;
  narrow.id = "narrow";
  narrow.title = "iiiiiiiiii";
  narrow.x = wide.x;
  narrow.y = wide.y + 1;
  scene.nodes = {narrow, wide};
  GraphEdge edge;
  edge.id = "wire";
  edge.src_node = wide.id;
  edge.src_port = "out";
  edge.dst_node = narrow.id;
  scene.edges.push_back(edge);
  layout_graph_scene(scene);
  const auto &lower = scene.nodes[0];
  const auto &upper = scene.nodes[1];
  check(lower.id == "narrow" && upper.id == "wide" &&
            upper.width > lower.width && near_val(upper.height, lower.height) &&
            near_val(lower.y, upper.y + upper.height + design::outer_gap),
        "Proportional titles drive width; only colliding rows move and paint "
        "order is unchanged");
  const auto p = port_world_position(upper, upper.ports.front());
  check(near_val(p.x, upper.x + upper.width) &&
            near_val(p.y, upper.y + upper.height / 2) &&
            scene.edges.front().src_port == upper.ports.front().id &&
            scene.edges.front().waypoints.empty(),
        "The wire stays attached to the resized perimeter by stable port ID");
  const auto y = lower.y;
  layout_graph_scene(scene);
  check(near_val(lower.y, y) &&
            near_val(port_world_position(upper, upper.ports.front()).x, p.x),
        "Repeated scene installation does not accumulate displacement");

  GraphNode diamond;
  diamond.style = NodeCardStyle::Diamond;
  diamond.width = 120;
  diamond.height = 80;
  const auto spike = node_anchor_position(diamond, GraphPortSide::Right, 0.25);
  check(near_val(spike.x, 90) && near_val(spike.y, 20),
        "A distributed route meets the diamond outline, not an empty corner");
}

void flow_titles_and_slanted_anchors() {
  GraphNode node;
  node.title = "Read manifest";
  node.header_tag = "metadata";
  node.badge = "hidden";
  node.rows = {{1, "A body row is not part of the symbol"}};
  node.x = 32;
  node.y = 48;
  const double text = design::text_width(node.title, design::title, true);
  for (const auto style :
       {NodeCardStyle::FlowProcess, NodeCardStyle::FlowStore,
        NodeCardStyle::FlowSubprocess, NodeCardStyle::FlowIO}) {
    node.style = style;
    size_graph_node(node);
    const bool narrow = style == NodeCardStyle::FlowIO ||
                        style == NodeCardStyle::FlowSubprocess;
    const double available =
        design::inset_span(node.width, (narrow ? 2 : 1) * design::inset);
    check(available >= text && available < text + design::unit &&
              near_val(node.height,
                       design::line_box(design::title) + 2 * design::inset),
          "A flow symbol fits its name between its marks without measuring "
          "hidden metadata");
  }

  node.style = NodeCardStyle::FlowIO;
  node.width = 64;
  node.height = 80;
  const auto left = node_anchor_position(node, GraphPortSide::Left, 0.25);
  const auto right = node_anchor_position(node, GraphPortSide::Right, 0.25);
  check(near_val(left.x, node.x + 0.75 * design::inset) &&
            near_val(left.y, node.y + 20) &&
            near_val(right.x, node.x + node.width - 0.25 * design::inset) &&
            near_val(left.y, right.y),
        "Parallel links follow the two slanted sides rather than the bounding "
        "box");
  GraphPort port;
  port.side = GraphPortSide::Top;
  port.offset = design::inset / (2 * node.width);
  const auto top = port_world_position(node, port);
  check(near_val(top.x, node.x + design::inset / 2) &&
            near_val(top.y, node.y + node.height / 2),
        "A top port over the cutout meets the sloping outline");
}

void authored_routes_and_timing_are_fixed() {
  GraphScene scene;
  GraphNode a;
  a.id = "a";
  a.title = "A very long label must not dislodge a routed endpoint";
  a.width = 76;
  a.height = 23;
  GraphNode b = a;
  b.id = "b";
  b.y = 27;
  scene.nodes = {a, b};
  layout_graph_scene(scene);
  check(near_val(scene.nodes[0].width, a.width) &&
            near_val(scene.nodes[1].y, b.y),
        "Authored boxes are the default even when rows are close");
  GraphEdge edge;
  edge.id = "fixed";
  edge.src_node = a.id;
  edge.dst_node = b.id;
  edge.waypoints = {{38, 23}, {45, 25}, {38, 27}};
  scene.edges.push_back(edge);
  scene.intrinsic_sizing = true;
  scene.separate_rows = true;
  layout_graph_scene(scene);
  const auto &path = scene.edges.front().waypoints;
  const auto start =
      node_anchor_position(scene.nodes[0], GraphPortSide::Bottom);
  const auto end = node_anchor_position(scene.nodes[1], GraphPortSide::Top);
  check(path.size() == 3 && near_val(path[0].x, start.x) &&
            near_val(path[0].y, start.y) && near_val(path[1].x, 45) &&
            near_val(path[1].y, 25) && near_val(path[2].x, end.x) &&
            near_val(path[2].y, end.y),
        "Explicit routes freeze both endpoints and intermediate bends even "
        "when intrinsic sizing was requested");
  scene.edges.clear();
  scene.nodes.front().style = NodeCardStyle::TimingBand;
  layout_graph_scene(scene);
  check(near_val(scene.nodes.front().width, a.width) &&
            near_val(scene.nodes.back().y, b.y),
        "A timing axis remains authoritative even without an explicit edge");
}

void guide_bounds_and_row_separation() {
  GraphScene scene;
  scene.guides.push_back(
      {GraphGuideKind::ActivationBar, "", 800, 500, 0, 0, 220, 32});
  auto box = compute_graph_bounds(scene);
  check(box.x == 800 && box.y == 500 && box.width == 220,
        "A guide-only chart fits the bar, not the unused endpoint or scene "
        "canvas");
  scene.guides.push_back({GraphGuideKind::TimeAxis, "", 900, 500, 0, 0});
  box = compute_graph_bounds(scene);
  check(box.x == 0 && box.y == 0 && box.width == 1020 && box.height == 532,
        "The origin remains a valid line endpoint");

  GraphNode first;
  first.id = "one";
  first.height = 100;
  GraphNode second = first;
  second.id = "two";
  second.y = 10;
  scene.nodes = {first, second};
  scene.guides = {{GraphGuideKind::InitialNode, "", -40, 60, 0, 60, 16, 16,
                   GraphColorRole::Neutral, second.id}};
  scene.separate_rows = true;
  layout_graph_scene(scene);
  const auto row_y = scene.nodes[1].y;
  check(row_y >= first.height && scene.guides[0].y == row_y + 50 &&
            scene.guides[0].y2 == row_y + 50,
        "Separation moves both ends of an attached terminal with its own row");
  scene.groups.emplace_back().kind = GraphGroupKind::TimingLane;
  scene.nodes[1].y = 10;
  scene.guides.clear();
  layout_graph_scene(scene);
  check(scene.nodes[1].y == 10,
        "A timing lane without ticks still locks authored row positions");
}

void fixed_child_does_not_clip_descendant_marks() {
  GraphScene scene;
  GraphGroup parent;
  parent.id = "recording";
  GraphGroup child;
  child.id = "path";
  child.parent_group_id = parent.id;
  child.auto_fit = false;
  child.x = 100;
  child.y = 100;
  child.width = 240;
  child.height = 160;
  scene.groups = {child, parent};
  GraphNode row;
  row.id = "invocation";
  row.parent_group_id = child.id;
  row.x = 160;
  row.y = 320;
  scene.nodes.push_back(row);
  scene.guides.push_back({GraphGuideKind::ActivationBar, "", 600, 340, 0, 0,
                          200, 20, GraphColorRole::Blue, row.id});
  refit_group_bounds(scene, parent.id);
  const auto &frame = scene.groups[1];
  check(frame.x + frame.width > 800 &&
            frame.y + frame.height > row.y + row.height &&
            scene.groups[0].width == child.width &&
            scene.groups[0].height == child.height,
        "The fitted ancestor encloses a row and its interval beyond an "
        "authored child without resizing the child");
  set_group_collapsed(scene, child.id, true);
  check(
      frame.x + frame.width < 600 && frame.y + frame.height < row.y,
      "A folded child exposes its summary, not its hidden row and chart marks");
}

void measured_group_titles_and_single_member_fit() {
  GraphScene scene;
  scene.intrinsic_sizing = true;
  auto &group = scene.groups.emplace_back();
  group.id = "scope";
  group.title = "WWWWWWWWWWWW";
  auto &node = scene.nodes.emplace_back();
  node.id = "item";
  node.title = "i";
  node.parent_group_id = group.id;
  node.x = 60;
  node.y = 110;
  layout_graph_scene(scene);
  const auto wide = group.width;
  check(group.y + group.header_height + design::inset <= node.y &&
            group.x <= node.x - group.padding &&
            group.x + group.width >= node.x + node.width + group.padding,
        "A single member receives the same inset and header clearance as a "
        "populated group");
  group.title = "iiiiiiiiiiii";
  refit_group_bounds(scene, group.id);
  check(group.width < wide,
        "A group title uses proportional glyphs instead of UTF-8 length");
  group.title = "界界界界界界界界";
  refit_group_bounds(scene, group.id);
  const auto measured =
      design::group_size(design::text_width(group.title, design::title, true),
                         design::text_width("1", design::body), true);
  check(near_val(group.width, measured.width),
        "Multibyte titles occupy their advance and affordances only");
  const auto center = group.x + group.width / 2;
  const auto width = group.width;
  set_group_collapsed(scene, group.id, true);
  check(near_val(group.x + group.width / 2, center) &&
            group.height > group.header_height &&
            visible_endpoint_for_node(scene, node.id) == group.id,
        "A collapsed summary remains centered and owns the visible endpoint");
  set_group_collapsed(scene, group.id, false);
  check(near_val(group.width, width) &&
            near_val(group.x + group.width / 2, center),
        "Expanded bounds are stable across collapse and refit");
  group.kind = GraphGroupKind::Frame;
  group.width = design::card_max_width;
  group.title = "iiiiiiiiiiii";
  const auto small_tab = group_header_bounds(group);
  group.title = "WWWWWWWWWWWW";
  const auto large_tab = group_header_bounds(group);
  check(large_tab.width > small_tab.width && large_tab.width <= group.width,
        "The routing obstacle is the measured frame tab rather than the full "
        "heading band");
}

void smooth_bezier_endpoints_midpoint_and_loopback() {
  const auto forward = route_smooth_bezier({100, 100}, GraphPortSide::Right,
                                           {420, 220}, GraphPortSide::Left);
  check(near_val(forward[0].x, 100) && near_val(forward[0].y, 100),
        "Start matches anchor A");
  check(near_val(forward[3].x, 420) && near_val(forward[3].y, 220),
        "End matches anchor B");
  check(forward[1].x > forward[0].x && forward[2].x < forward[3].x,
        "Forward handles extend outward");

  const GraphPoint mid = cubic_bezier_point(forward, 0.5);
  check(near_val(mid.x, 260.0) && near_val(mid.y, 160.0),
        "Symmetric S-curve midpoint sits at center");

  const auto loopback = route_smooth_bezier({420, 100}, GraphPortSide::Right,
                                            {100, 260}, GraphPortSide::Left);
  check(loopback[1].x - loopback[0].x >= 70.0,
        "Backward loop widens outgoing handle tension");
}

void sample_workflow_and_bounds() {
  const GraphScene scene = make_sample_workflow_graph();
  check(scene.nodes.size() >= 4u && scene.edges.size() >= 5u &&
            !scene.groups.empty(),
        "Sample workflow includes groups, nodes, and edges");
  const Rect b = compute_graph_bounds(scene);
  check(b.width > 500.f && b.height > 200.f,
        "Bounds encompass the sample workflow scene");
  const auto *n = find_graph_node(scene, "node:ksampler");
  check(n != nullptr && find_graph_port(*n, "in_model") != nullptr,
        "Lookup helpers find sample node and port");
}

void connector_validation_mutation_and_sync() {
  GraphScene scene = make_sample_workflow_graph();
  check(can_connect_ports(scene, "node:ckpt", "model", "node:ckpt", "clip") ==
            PortConnectResult::SameNode,
        "Rejects same-node self-loop by default");
  check(can_connect_ports(scene, "node:ckpt", "model", "node:decode",
                          "image") == PortConnectResult::IncompatibleDirection,
        "Rejects Output->Output connection");
  check(can_connect_ports(scene, "node:ckpt", "model", "node:decode", "vae") ==
            PortConnectResult::IncompatibleType,
        "Rejects incompatible typed ports (MODEL -> VAE)");
  check(can_connect_ports(scene, "node:ckpt", "model", "node:ksampler",
                          "in_model") == PortConnectResult::DuplicateEdge,
        "Detects duplicate existing connection");
  check(can_connect_ports(scene, "node:ksampler", "in_latent", "node:ckpt",
                          "clip") == PortConnectResult::PortFull,
        "Rejects second wire onto occupied non-multi input port");
  check(disconnect_edge(scene, "edge:dep"),
        "Disconnects edge:dep freeing in_latent");
  check(can_connect_ports(scene, "node:ksampler", "in_latent", "node:ckpt",
                          "clip") == PortConnectResult::Ok,
        "Accepts reversed drag (wildcard Input -> Output) once input port is "
        "free");

  const std::size_t edges_before = scene.edges.size();
  const auto eid =
      connect_ports(scene, "node:ksampler", "in_latent", "node:ckpt", "clip");
  check(eid.has_value() && scene.edges.size() == edges_before + 1u,
        "connect_ports creates normalized edge");
  const auto *added = &scene.edges.back();
  check(added->src_node == "node:ckpt" && added->dst_node == "node:ksampler",
        "connect_ports normalizes direction from Output to Input");

  check(disconnect_edge(scene, *eid) && scene.edges.size() == edges_before,
        "disconnect_edge removes created edge");
  const auto *sampler = find_graph_node(scene, "node:ksampler");
  check(sampler != nullptr &&
            !find_graph_port(*sampler, "in_latent")->connected,
        "disconnect_edge updates port connected state");
}

void group_refit_reserves_only_visible_internal_tracks() {
  GraphScene scene;
  GraphGroup frame;
  frame.id = "frame";
  frame.kind = GraphGroupKind::Frame;
  GraphGroup lane;
  lane.id = "lane";
  lane.parent_group_id = frame.id;
  lane.width = 600;
  lane.height = 440;
  scene.groups = {frame, lane};

  GraphNode a;
  a.id = "a";
  a.parent_group_id = lane.id;
  a.x = 80;
  a.y = 200;
  a.width = 140;
  a.height = 64;
  GraphNode b = a;
  b.id = "b";
  b.x = 360;
  GraphNode c = a;
  c.id = "c";
  c.x = 730;
  c.parent_group_id = frame.id;
  scene.nodes = {a, b, c};
  GraphEdge message;
  message.id = "outward";
  message.style = GraphEdgeStyle::OrthogonalStep;
  message.src_node = a.id;
  message.dst_node = b.id;
  message.waypoints = {{150, 200}, {150, 82}, {430, 82}, {430, 200}};
  scene.edges.push_back(message);
  message.id = "loop";
  message.src_node = b.id;
  message.waypoints = {{450, 264}, {450, 300}, {610, 300},
                       {610, 410}, {410, 410}, {410, 264}};
  scene.edges.push_back(message);
  message.id = "crossing";
  message.dst_node = c.id;
  message.waypoints = {{430, 200}, {430, -140}, {800, -140}, {800, 200}};
  scene.edges.push_back(message);

  set_group_collapsed(scene, lane.id, true);
  check(scene.groups[0].y + scene.groups[0].header_height > -140 &&
            scene.groups[0].y + scene.groups[0].height < 410,
        "Collapsed proxy links do not reserve the hidden message tracks");
  set_group_collapsed(scene, lane.id, false);
  const auto &inner = scene.groups[1];
  check(inner.y + inner.header_height < 82 && inner.y + inner.height > 410 &&
            inner.x + inner.width > 610,
        "Reopening a lane keeps its upper bypass and exterior loop clear of "
        "the header and border");
  const auto &outer = scene.groups[0];
  const auto tab = group_header_bounds(outer);
  check(inner.y + inner.header_height > -140 && inner.x + inner.width < 730 &&
            near_val(outer.y + tab.height + design::inset, -140) &&
            near_val(outer.height,
                     tab.height + design::grid_ceil(inner.y + inner.height +
                                                    140 + 2 * design::inset)),
        "The inter-lane track fits under the enclosing frame tab, not in the "
        "child lane");
}

void overlapping_selection_moves_hidden_members_and_routes_once() {
  GraphScene scene;
  GraphGroup frame;
  frame.id = "frame";
  frame.kind = GraphGroupKind::Frame;
  frame.width = 900;
  frame.height = 460;
  GraphGroup lane;
  lane.id = "lane";
  lane.parent_group_id = frame.id;
  lane.x = 50;
  lane.y = 80;
  lane.width = 600;
  lane.height = 320;
  GraphGroup folded;
  folded.id = "folded";
  folded.parent_group_id = lane.id;
  folded.x = 80;
  folded.y = 150;
  folded.width = 220;
  folded.height = 60;
  folded.collapsed = true;
  // The child need not follow its parent in storage.
  scene.groups = {folded, lane, frame};

  GraphNode a;
  a.id = "a";
  a.parent_group_id = folded.id;
  a.x = 100;
  a.y = 230;
  a.width = 120;
  a.height = 60;
  a.draggable = false;
  GraphNode b = a;
  b.id = "b";
  b.draggable = true;
  b.parent_group_id = lane.id;
  b.x = 440;
  GraphNode outside = b;
  outside.id = "outside";
  outside.parent_group_id.clear();
  outside.x = 720;
  scene.nodes = {a, b, outside};
  GraphEdge route;
  route.id = "internal";
  route.src_node = a.id;
  route.dst_node = b.id;
  route.waypoints = {{220, 260}, {280, 240}, {380, 300}, {440, 260}};
  scene.edges.push_back(route);
  route.id = "incoming";
  route.src_node = outside.id;
  route.style = GraphEdgeStyle::TimelineStep;
  route.waypoints = {{720, 260}, {680, 220}, {560, 260}};
  scene.edges.push_back(route);
  scene.guides = {
      {GraphGuideKind::InitialNode, "", 60, 260, 100, 260, 16, 16,
       GraphColorRole::Neutral, a.id},
      {GraphGuideKind::FinalNode, "", 840, 260, 880, 260, 20, 20,
       GraphColorRole::Neutral, outside.id},
  };

  layout_graph_scene(scene);
  translate_graph_selection(scene, {folded.id, frame.id, b.id}, 35, -15);
  check(scene.groups[0].collapsed && scene.groups[0].x == 115 &&
            scene.groups[0].y == 135 && scene.groups[1].x == 85 &&
            scene.groups[1].y == 65 && scene.groups[1].width == lane.width &&
            scene.groups[2].x == 35 && scene.groups[2].y == -15 &&
            scene.groups[2].height == frame.height,
        "Overlapping roots translate each group once without refitting an "
        "already moved parent");
  check(scene.nodes[0].x == 135 && scene.nodes[0].y == 215 &&
            scene.nodes[1].x == 475 && scene.nodes[1].y == 215 &&
            scene.nodes[2].x == 720 && scene.nodes[2].y == 230,
        "Hidden and locked descendants follow; a top-level peer overlapping "
        "the frame does not");
  const auto &curve = scene.edges[0].waypoints;
  const auto &incoming = scene.edges[1].waypoints;
  check(curve.size() == 4 && curve[0].x == 255 && curve[1].y == 225 &&
            curve[2].x == 415 && curve[3].y == 245 && incoming.size() == 3 &&
            incoming[0].x == 720 && incoming[1].y == 220 &&
            incoming[2].x == 595 && incoming[2].y == 245,
        "Internal controls move rigidly and only the attached end of an "
        "incoming timeline moves");
  check(scene.guides[0].x == 95 && scene.guides[0].x2 == 135 &&
            scene.guides[0].y2 == 245 && scene.guides[1].x == 840 &&
            scene.guides[1].x2 == 880 &&
            is_guide_hidden_by_collapsed_group(scene, scene.guides[0]),
        "A hidden terminal travels with its endpoint while an unrelated "
        "terminal stays fixed");
  set_group_collapsed(scene, folded.id, false);
  check(!is_guide_hidden_by_collapsed_group(scene, scene.guides[0]) &&
            scene.groups[0].x < scene.guides[0].x - scene.guides[0].width / 2,
        "Expanding the child reveals and encloses the translated terminal");
}

void selection_preview_uses_the_gesture_origin() {
  GraphScene original;
  GraphGroup root;
  root.id = "root";
  root.width = 1000;
  root.height = 750;
  GraphGroup lane;
  lane.id = "lane";
  lane.parent_group_id = root.id;
  lane.x = 260;
  lane.y = 300;
  lane.width = 200;
  lane.height = 170;
  original.groups = {root, lane};
  GraphNode left;
  left.id = "left";
  left.parent_group_id = root.id;
  left.x = 40;
  left.y = 140;
  left.width = 100;
  left.height = 60;
  GraphNode right = left;
  right.id = "right";
  right.x = 660;
  GraphNode card = left;
  card.id = "card";
  card.parent_group_id = lane.id;
  card.x = 300;
  card.y = 360;
  original.nodes = {left, right, card};
  original.guides = {
      {GraphGuideKind::FinalNode, "", 350, 420, 350, 490, 16, 16,
       GraphColorRole::Neutral, card.id},
      {GraphGuideKind::ActivationBar, "", 320, 430, 0, 0, 30, 60,
       GraphColorRole::Neutral, card.id},
  };
  GraphEdge track;
  track.id = "track";
  track.src_node = left.id;
  track.dst_node = right.id;
  track.style = GraphEdgeStyle::OrthogonalStep;
  track.waypoints = {{90, 140}, {90, 80}, {710, 80}, {710, 140}};
  original.edges.push_back(track);
  GraphEdge wire;
  wire.id = "wire";
  wire.src_node = card.id;
  wire.dst_node = right.id;
  wire.waypoints = {{400, 390}, {580, 390}, {580, 170}, {660, 170}};
  original.edges.push_back(wire);
  wire.id = "timeline";
  wire.style = GraphEdgeStyle::TimelineStep;
  original.edges.push_back(wire);
  wire.id = "floating";
  wire.style = GraphEdgeStyle::OrthogonalStep;
  wire.dst_node = "unbound";
  original.edges.push_back(wire);

  const std::vector<std::string> roots{lane.id, card.id};
  auto preview = original;
  preview_graph_selection(preview, original, roots, 25, -300);
  check(preview.edges[0].waypoints.empty() && preview.edges[1].waypoints.empty(),
        "A live obstacle and a crossing wire both require automatic routing");
  preview_graph_selection(preview, original, roots, 0, 0);
  check(preview.groups[0].width == root.width &&
            preview.groups[0].height == root.height &&
            preview.edges[0].waypoints.size() == 4 &&
            preview.edges[1].waypoints.size() == 4 &&
            preview.guides[0].y2 == 490,
        "Returning to the grab point restores even an oversized authored frame");
  preview_graph_selection(preview, original, roots, 25, -300);
  preview_graph_selection(preview, original, roots, 46, 28);
  auto direct = original;
  translate_graph_selection(direct, roots, 46, 28);
  const auto &frame = preview.groups.front();
  const auto &expected = direct.groups.front();
  check(frame.x == expected.x && frame.y == expected.y &&
            frame.width == expected.width && frame.height == expected.height &&
            frame.y + frame.header_height < 80 &&
            frame.y + frame.height > 518 && preview.groups[1].x == 306 &&
            preview.nodes[2].y == 388,
        "A detour refits the same parent around the recovered track and guide");
  check(preview.edges[0].waypoints.size() == 4 &&
            preview.edges[0].waypoints[2].y == 80 &&
            preview.edges[1].waypoints.empty(),
        "The clear stationary track recovers but the crossing wire reroutes");
  for (const auto i : {2, 3}) {
    const auto &points = preview.edges[i].waypoints;
    check(points.size() == 4 && points[0].x == 446 && points[0].y == 418 &&
              points[1].x == 580 && points[1].y == 390 && points[3].x == 660,
          "Timeline and geometry-only wires move just their attached end");
  }
  check(preview.guides[0].x == 396 && preview.guides[0].y2 == 518 &&
            preview.guides[1].x == 366 && preview.guides[1].y == 458 &&
            preview.guides[1].x2 == 0 && preview.guides[1].y2 == 0,
        "The marker's endpoints and bar's rectangle use total displacement");
}

void hierarchical_group_translate_refit_and_collapse() {
  GraphScene scene;
  GraphGroup parent;
  parent.id = "grp:parent";
  parent.title = "Parent Tier";
  parent.x = 10;
  parent.y = 10;
  parent.width = 400;
  parent.height = 240;

  GraphGroup child_grp;
  child_grp.id = "grp:sub";
  child_grp.parent_group_id = "grp:parent";
  child_grp.title = "Sub Group";
  child_grp.x = 40;
  child_grp.y = 60;
  child_grp.width = 220;
  child_grp.height = 140;

  GraphNode a;
  a.id = "n:a";
  a.parent_group_id = "grp:sub";
  a.x = 64;
  a.y = 110;
  a.width = 140;
  a.height = 68;

  GraphNode b;
  b.id = "n:b";
  b.parent_group_id = "grp:parent";
  b.x = 290;
  b.y = 110;
  b.width = 100;
  b.height = 68;

  GraphNode ext;
  ext.id = "n:ext";
  ext.x = 560;
  ext.y = 110;
  ext.width = 120;
  ext.height = 68;

  scene.groups = {parent, child_grp};
  scene.nodes = {a, b, ext};

  check(group_descendant_nodes(scene, "grp:parent").size() == 2u,
        "Descendant query covers nested subgroups");
  translate_group_subtree(scene, "grp:parent", 50.0, 30.0);
  const auto *pa = find_graph_node(scene, "n:a");
  const auto *pb = find_graph_node(scene, "n:b");
  const auto *psub = find_graph_group(scene, "grp:sub");
  const auto *pext = find_graph_node(scene, "n:ext");
  check(near_val(pa->x, 114.0) && near_val(pa->y, 140.0) &&
            near_val(pb->x, 340.0) && near_val(psub->x, 90.0) &&
            near_val(pext->x, 560.0),
        "translate_group_subtree moves entire group tree and leaves external "
        "nodes untouched");

  // Move child outward and verify refit_group_bounds expands ancestor
  // containers cleanly.
  scene.nodes[0].x += 220.0;
  refit_group_bounds(scene, "grp:sub");
  const auto *refit_sub = find_graph_group(scene, "grp:sub");
  const auto *refit_par = find_graph_group(scene, "grp:parent");
  check(refit_sub->x + refit_sub->width >=
                scene.nodes[0].x + scene.nodes[0].width + design::inset &&
            refit_par->x + refit_par->width >=
                refit_sub->x + refit_sub->width + design::inset,
        "refit_group_bounds cascades upward cleanly");

  const double prev_w = refit_par->width;
  set_group_collapsed(scene, "grp:parent", true);
  check(is_node_hidden_by_collapsed_group(scene, scene.nodes[0]) &&
            is_group_hidden_by_ancestor(scene, "grp:sub") &&
            visible_endpoint_for_node(scene, "n:a") == "grp:parent" &&
            visible_endpoint_for_node(scene, "n:ext") == "n:ext",
        "Collapsed parent hides descendants and remaps edge endpoints");
  set_group_collapsed(scene, "grp:parent", false);
  check(!is_node_hidden_by_collapsed_group(scene, scene.nodes[0]) &&
            near_val(find_graph_group(scene, "grp:parent")->width, prev_w),
        "Expanding parent group restores visibility and bounds");
}

void shared_geometry_helpers_and_figure_anchors() {
  check(near_val(design::anchor_margin(0), 0.25) &&
            near_val(design::anchor_margin(120), 0.1),
        "anchor_margin matches clamped spacing ratio");
  check(near_val(design::slot_offset(0, 1), 0.5) &&
            near_val(design::slot_offset(1, 5), 0.3),
        "slot_offset distributes parallel links evenly");
  check(near_val(design::self_loop_delta(20), 0.25) &&
            near_val(design::self_loop_delta(80), 0.125),
        "self_loop_delta clamps to anchor_margin_max");
  check(near_val(design::lane_offset(3, 0), 27.0) &&
            near_val(design::lane_offset(2, 20), 26.0),
        "lane_offset wraps modulo 5 and adds bidir separation");
  check(near_val(design::shape_width_for_span(120, 48, false), 240.0) &&
            near_val(design::shape_width_for_span(120, 48, true), 140.0),
        "shape_width_for_span widens diamonds and ovals for title line");
  check(near_val(design::bezier_tension(200, 100, 0), 88.0) &&
            near_val(design::bezier_tension(300, -100, -160), 184.0),
        "bezier_tension distinguishes forward and loopback wires");
  const auto pt = design::cubic_point(0, 0, 0, 200, 200, 200, 200, 0, 0.5);
  const auto tan = design::cubic_tangent(0, 0, 0, 200, 200, 200, 200, 0, 0.5);
  check(near_val(pt.x, 100.0) && near_val(pt.y, 150.0) &&
            near_val(tan.x, 300.0) && near_val(tan.y, 0.0),
        "cubic_point and cubic_tangent evaluate midpoint and derivative");
  check(design::step_overlaps_rect(0, 50, 100, 50, 40, 40, 20, 20) &&
            !design::step_overlaps_rect(0, 40, 100, 40, 40, 40, 20, 20),
        "step_overlaps_rect treats perimeter contact as clear");
  check(design::inside_rounded_rect(3, 3, 100, 40, 8) &&
            !design::inside_rounded_rect(2, 2, 100, 40, 8),
        "inside_rounded_rect tests corner arcs");
  check(near_val(design::segment_distance_sq(5, 5, 0, 0, 10, 0), 25.0) &&
            near_val(design::segment_distance_sq(3, 4, 5, 5, 5, 5), 5.0),
        "segment_distance_sq handles interior and degenerate segments");

  GraphNode actor;
  actor.style = NodeCardStyle::ActorFigure;
  actor.x = 100.0;
  actor.y = 50.0;
  actor.width = 200.0;
  actor.height = 100.0;
  const auto left = node_anchor_position(actor, GraphPortSide::Left, 0.25);
  const auto right = node_anchor_position(actor, GraphPortSide::Right, 0.75);
  const auto top = node_anchor_position(actor, GraphPortSide::Top, 0.25);
  const auto bottom = node_anchor_position(actor, GraphPortSide::Bottom, 0.75);
  check(near_val(left.x, 184.0) && near_val(left.y, 86.0) &&
            near_val(right.x, 216.0) && near_val(right.y, 86.0),
        "ActorFigure horizontal anchors meet the hands");
  check(near_val(top.x, 150.0) && near_val(top.y, 50.0) &&
            near_val(bottom.x, 250.0) && near_val(bottom.y, 150.0),
        "ActorFigure vertical anchors land on top and bottom edges");

#ifdef RMLUI_VISUAL_NODE_GRAPH_GEOMETRY_CASES
  std::ifstream input(RMLUI_VISUAL_NODE_GRAPH_GEOMETRY_CASES);
  check(input.is_open(), "Opens node_graph_geometry.json parity fixture");
  const auto fixture = nlohmann::json::parse(input);
  for (const auto &c : fixture.at("anchor_margin")) {
    const auto &a = c.at("args");
    check(near_val(design::anchor_margin(a[0].get<double>()),
                   c.at("expected").get<double>()),
          "parity anchor_margin");
  }
  for (const auto &c : fixture.at("slot_offset")) {
    const auto &a = c.at("args");
    check(near_val(design::slot_offset(a[0].get<int>(), a[1].get<int>()),
                   c.at("expected").get<double>()),
          "parity slot_offset");
  }
  for (const auto &c : fixture.at("self_loop_delta")) {
    const auto &a = c.at("args");
    check(near_val(design::self_loop_delta(a[0].get<double>()),
                   c.at("expected").get<double>()),
          "parity self_loop_delta");
  }
  for (const auto &c : fixture.at("lane_offset")) {
    const auto &a = c.at("args");
    check(near_val(design::lane_offset(a[0].get<int>(), a[1].get<double>()),
                   c.at("expected").get<double>()),
          "parity lane_offset");
  }
  for (const auto &c : fixture.at("shape_width_for_span")) {
    const auto &a = c.at("args");
    check(near_val(design::shape_width_for_span(a[0].get<double>(),
                                                a[1].get<double>(),
                                                a[2].get<bool>()),
                   c.at("expected").get<double>()),
          "parity shape_width_for_span");
  }
  for (const auto &c : fixture.at("bezier_tension")) {
    const auto &a = c.at("args");
    check(near_val(design::bezier_tension(a[0].get<double>(),
                                          a[1].get<double>(),
                                          a[2].get<double>()),
                   c.at("expected").get<double>()),
          "parity bezier_tension");
  }
  for (const auto &c : fixture.at("cubic_point")) {
    const auto &a = c.at("args");
    const auto &e = c.at("expected");
    const auto p = design::cubic_point(
        a[0].get<double>(), a[1].get<double>(), a[2].get<double>(),
        a[3].get<double>(), a[4].get<double>(), a[5].get<double>(),
        a[6].get<double>(), a[7].get<double>(), a[8].get<double>());
    const std::array<GraphPoint, 4> curve{
        {{a[0].get<double>(), a[1].get<double>()},
         {a[2].get<double>(), a[3].get<double>()},
         {a[4].get<double>(), a[5].get<double>()},
         {a[6].get<double>(), a[7].get<double>()}}};
    const auto mp = cubic_bezier_point(curve, a[8].get<double>());
    check(near_val(p.x, e[0].get<double>()) &&
              near_val(p.y, e[1].get<double>()) && near_val(mp.x, p.x) &&
              near_val(mp.y, p.y),
          "parity cubic_point");
  }
  for (const auto &c : fixture.at("cubic_tangent")) {
    const auto &a = c.at("args");
    const auto &e = c.at("expected");
    const auto v = design::cubic_tangent(
        a[0].get<double>(), a[1].get<double>(), a[2].get<double>(),
        a[3].get<double>(), a[4].get<double>(), a[5].get<double>(),
        a[6].get<double>(), a[7].get<double>(), a[8].get<double>());
    const std::array<GraphPoint, 4> curve{
        {{a[0].get<double>(), a[1].get<double>()},
         {a[2].get<double>(), a[3].get<double>()},
         {a[4].get<double>(), a[5].get<double>()},
         {a[6].get<double>(), a[7].get<double>()}}};
    const auto mv = cubic_bezier_tangent(curve, a[8].get<double>());
    check(near_val(v.x, e[0].get<double>()) &&
              near_val(v.y, e[1].get<double>()) && near_val(mv.x, v.x) &&
              near_val(mv.y, v.y),
          "parity cubic_tangent");
  }
  for (const auto &c : fixture.at("step_overlaps_rect")) {
    const auto &a = c.at("args");
    check(design::step_overlaps_rect(
              a[0].get<double>(), a[1].get<double>(), a[2].get<double>(),
              a[3].get<double>(), a[4].get<double>(), a[5].get<double>(),
              a[6].get<double>(), a[7].get<double>()) ==
              c.at("expected").get<bool>(),
          "parity step_overlaps_rect");
  }
  for (const auto &c : fixture.at("inside_rounded_rect")) {
    const auto &a = c.at("args");
    check(design::inside_rounded_rect(a[0].get<double>(), a[1].get<double>(),
                                      a[2].get<double>(), a[3].get<double>(),
                                      a[4].get<double>()) ==
              c.at("expected").get<bool>(),
          "parity inside_rounded_rect");
  }
  for (const auto &c : fixture.at("segment_distance_sq")) {
    const auto &a = c.at("args");
    check(near_val(design::segment_distance_sq(
                       a[0].get<double>(), a[1].get<double>(),
                       a[2].get<double>(), a[3].get<double>(),
                       a[4].get<double>(), a[5].get<double>()),
                   c.at("expected").get<double>()),
          "parity segment_distance_sq");
  }
  for (const auto &c : fixture.at("figure_anchors")) {
    const auto &n = c.at("node");
    const auto &e = c.at("expected");
    GraphNode fig;
    fig.style = NodeCardStyle::ActorFigure;
    fig.x = n.at("x").get<double>();
    fig.y = n.at("y").get<double>();
    fig.width = n.at("width").get<double>();
    fig.height = n.at("height").get<double>();
    const auto side_name = c.at("side").get<std::string>();
    const auto side = side_name == "left"     ? GraphPortSide::Left
                      : side_name == "right"  ? GraphPortSide::Right
                      : side_name == "top"    ? GraphPortSide::Top
                                              : GraphPortSide::Bottom;
    const auto p = node_anchor_position(fig, side, c.at("offset").get<double>());
    check(near_val(p.x, e[0].get<double>()) && near_val(p.y, e[1].get<double>()),
          "parity figure_anchors");
  }
#endif
}

} // namespace

int main() {
  return run_cases(
      "node_graph_model_test.cpp",
      {
          {"port_world_positions_and_slots", port_world_positions_and_slots},
          {"intrinsic_card_measures_roles_and_compartments",
           intrinsic_card_measures_roles_and_compartments},
          {"intrinsic_layout_preserves_identity_and_port_attachment",
           intrinsic_layout_preserves_identity_and_port_attachment},
          {"flow_titles_and_slanted_anchors", flow_titles_and_slanted_anchors},
          {"authored_routes_and_timing_are_fixed",
           authored_routes_and_timing_are_fixed},
          {"guide_bounds_and_row_separation", guide_bounds_and_row_separation},
          {"fixed_child_does_not_clip_descendant_marks",
           fixed_child_does_not_clip_descendant_marks},
          {"measured_group_titles_and_single_member_fit",
           measured_group_titles_and_single_member_fit},
          {"smooth_bezier_endpoints_midpoint_and_loopback",
           smooth_bezier_endpoints_midpoint_and_loopback},
          {"sample_workflow_and_bounds", sample_workflow_and_bounds},
          {"connector_validation_mutation_and_sync",
           connector_validation_mutation_and_sync},
          {"group_refit_reserves_only_visible_internal_tracks",
           group_refit_reserves_only_visible_internal_tracks},
          {"overlapping_selection_moves_hidden_members_and_routes_once",
           overlapping_selection_moves_hidden_members_and_routes_once},
          {"selection_preview_uses_the_gesture_origin",
           selection_preview_uses_the_gesture_origin},
          {"hierarchical_group_translate_refit_and_collapse",
           hierarchical_group_translate_refit_and_collapse},
          {"shared_geometry_helpers_and_figure_anchors",
           shared_geometry_helpers_and_figure_anchors},
      });
}
