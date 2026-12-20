#include <rmlui_visual/node_graph_model.hpp>

#include "check.hpp"

#include <cmath>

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
        {"in0", "a", GraphPortSide::Left, GraphPortKind::Input, "T", GraphColorRole::Blue, std::nullopt, 0.5, 0},
        {"in1", "b", GraphPortSide::Left, GraphPortKind::Input, "T", GraphColorRole::Blue, std::nullopt, 0.5, 1},
        {"top", "ctrl", GraphPortSide::Top, GraphPortKind::Input, "T", GraphColorRole::Amber, std::nullopt, 0.5, -1},
    };

    const GraphPoint p0 = port_world_position(node, node.ports[0]);
    const GraphPoint p1 = port_world_position(node, node.ports[1]);
    const GraphPoint pt = port_world_position(node, node.ports[2]);
    check(near_val(p0.x, 100.0) && near_val(p1.x, 100.0), "Left ports stay on the left edge");
    check(p0.y > node.y && p1.y > p0.y && p1.y < node.y + node.height, "Indexed left ports order top-to-bottom");
    check(near_val(pt.x, 220.0) && near_val(pt.y, 50.0), "Top normalized port centers on top edge");
}

void smooth_bezier_endpoints_midpoint_and_loopback() {
    const auto forward = route_smooth_bezier({100, 100}, GraphPortSide::Right, {420, 220}, GraphPortSide::Left);
    check(near_val(forward[0].x, 100) && near_val(forward[0].y, 100), "Start matches anchor A");
    check(near_val(forward[3].x, 420) && near_val(forward[3].y, 220), "End matches anchor B");
    check(forward[1].x > forward[0].x && forward[2].x < forward[3].x, "Forward handles extend outward");

    const GraphPoint mid = cubic_bezier_point(forward, 0.5);
    check(near_val(mid.x, 260.0) && near_val(mid.y, 160.0), "Symmetric S-curve midpoint sits at center");

    const auto loopback = route_smooth_bezier({420, 100}, GraphPortSide::Right, {100, 260}, GraphPortSide::Left);
    check(loopback[1].x - loopback[0].x >= 70.0, "Backward loop widens outgoing handle tension");
}

void sample_workflow_and_bounds() {
    const GraphScene scene = make_sample_workflow_graph();
    check(scene.nodes.size() >= 4u && scene.edges.size() >= 5u && !scene.groups.empty(),
          "Sample workflow includes groups, nodes, and edges");
    const Rect b = compute_graph_bounds(scene);
    check(b.width > 500.f && b.height > 200.f, "Bounds encompass the sample workflow scene");
    const auto* n = find_graph_node(scene, "node:ksampler");
    check(n != nullptr && find_graph_port(*n, "in_model") != nullptr, "Lookup helpers find sample node and port");
}

void connector_validation_mutation_and_sync() {
    GraphScene scene = make_sample_workflow_graph();
    check(can_connect_ports(scene, "node:ckpt", "model", "node:ckpt", "clip") == PortConnectResult::SameNode,
          "Rejects same-node self-loop by default");
    check(can_connect_ports(scene, "node:ckpt", "model", "node:decode", "image") ==
              PortConnectResult::IncompatibleDirection,
          "Rejects Output->Output connection");
    check(can_connect_ports(scene, "node:ckpt", "model", "node:decode", "vae") ==
              PortConnectResult::IncompatibleType,
          "Rejects incompatible typed ports (MODEL -> VAE)");
    check(can_connect_ports(scene, "node:ckpt", "model", "node:ksampler", "in_model") ==
              PortConnectResult::DuplicateEdge,
          "Detects duplicate existing connection");
    check(can_connect_ports(scene, "node:ksampler", "in_latent", "node:ckpt", "clip") ==
              PortConnectResult::PortFull,
          "Rejects second wire onto occupied non-multi input port");
    check(disconnect_edge(scene, "edge:dep"), "Disconnects edge:dep freeing in_latent");
    check(can_connect_ports(scene, "node:ksampler", "in_latent", "node:ckpt", "clip") == PortConnectResult::Ok,
          "Accepts reversed drag (wildcard Input -> Output) once input port is free");

    const std::size_t edges_before = scene.edges.size();
    const auto eid = connect_ports(scene, "node:ksampler", "in_latent", "node:ckpt", "clip");
    check(eid.has_value() && scene.edges.size() == edges_before + 1u,
          "connect_ports creates normalized edge");
    const auto* added = &scene.edges.back();
    check(added->src_node == "node:ckpt" && added->dst_node == "node:ksampler",
          "connect_ports normalizes direction from Output to Input");

    check(disconnect_edge(scene, *eid) && scene.edges.size() == edges_before,
          "disconnect_edge removes created edge");
    const auto* sampler = find_graph_node(scene, "node:ksampler");
    check(sampler != nullptr && !find_graph_port(*sampler, "in_latent")->connected,
          "disconnect_edge updates port connected state");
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

    check(group_descendant_nodes(scene, "grp:parent").size() == 2u, "Descendant query covers nested subgroups");
    translate_group_subtree(scene, "grp:parent", 50.0, 30.0);
    const auto* pa = find_graph_node(scene, "n:a");
    const auto* pb = find_graph_node(scene, "n:b");
    const auto* psub = find_graph_group(scene, "grp:sub");
    const auto* pext = find_graph_node(scene, "n:ext");
    check(near_val(pa->x, 114.0) && near_val(pa->y, 140.0) && near_val(pb->x, 340.0) &&
              near_val(psub->x, 90.0) && near_val(pext->x, 560.0),
          "translate_group_subtree moves entire group tree and leaves external nodes untouched");

    // Move child outward and verify refit_group_bounds expands ancestor containers cleanly.
    scene.nodes[0].x += 220.0;
    refit_group_bounds(scene, "grp:sub");
    const auto* refit_sub = find_graph_group(scene, "grp:sub");
    const auto* refit_par = find_graph_group(scene, "grp:parent");
    check(refit_sub->x + refit_sub->width >= scene.nodes[0].x + scene.nodes[0].width + 20.0 &&
              refit_par->x + refit_par->width >= refit_sub->x + refit_sub->width + 20.0,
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

} // namespace

int main() {
    return run_cases("node_graph_model_test.cpp", {
        {"port_world_positions_and_slots", port_world_positions_and_slots},
        {"smooth_bezier_endpoints_midpoint_and_loopback", smooth_bezier_endpoints_midpoint_and_loopback},
        {"sample_workflow_and_bounds", sample_workflow_and_bounds},
        {"connector_validation_mutation_and_sync", connector_validation_mutation_and_sync},
        {"hierarchical_group_translate_refit_and_collapse", hierarchical_group_translate_refit_and_collapse},
    });
}
