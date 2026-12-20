#include <rmlui_visual/node_graph_model.hpp>

#include <algorithm>
#include <cctype>
#include <utility>

namespace rmlui_visual {
namespace {

bool equals_ci(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) return false;
    }
    return true;
}

bool is_wildcard_type(std::string_view tag) {
    return tag.empty() || tag == "*" || equals_ci(tag, "any");
}

bool compatible_types(std::string_view a, std::string_view b) {
    return is_wildcard_type(a) || is_wildcard_type(b) || equals_ci(a, b);
}

bool can_source_to_target(const GraphPort& from, const GraphPort& to) {
    const bool from_out = (from.kind == GraphPortKind::Output || from.kind == GraphPortKind::Bidirectional);
    const bool to_in = (to.kind == GraphPortKind::Input || to.kind == GraphPortKind::Bidirectional);
    return from_out && to_in;
}

struct NormalizedEndpoints {
    std::string_view src_node;
    std::string_view src_port;
    std::string_view dst_node;
    std::string_view dst_port;
    const GraphPort* src = nullptr;
    const GraphPort* dst = nullptr;
    bool valid = false;
};

NormalizedEndpoints normalize_direction(const GraphScene& scene, std::string_view a_node, std::string_view a_port,
                                        std::string_view b_node, std::string_view b_port) {
    const GraphNode* na = find_graph_node(scene, a_node);
    const GraphNode* nb = find_graph_node(scene, b_node);
    if (!na || !nb) return {};
    const GraphPort* pa = find_graph_port(*na, a_port);
    const GraphPort* pb = find_graph_port(*nb, b_port);
    if (!pa || !pb) return {};

    if (can_source_to_target(*pa, *pb)) {
        return {a_node, a_port, b_node, b_port, pa, pb, true};
    }
    if (can_source_to_target(*pb, *pa)) {
        return {b_node, b_port, a_node, a_port, pb, pa, true};
    }
    return {a_node, a_port, b_node, b_port, pa, pb, false};
}

} // namespace

PortConnectResult can_connect_ports(const GraphScene& scene, std::string_view src_node, std::string_view src_port,
                                    std::string_view dst_node, std::string_view dst_port, bool allow_self_loop) {
    const GraphNode* na = find_graph_node(scene, src_node);
    const GraphNode* nb = find_graph_node(scene, dst_node);
    if (!na || !nb) return PortConnectResult::NotFound;
    const GraphPort* pa = find_graph_port(*na, src_port);
    const GraphPort* pb = find_graph_port(*nb, dst_port);
    if (!pa || !pb) return PortConnectResult::NotFound;

    if (!allow_self_loop && src_node == dst_node) {
        return PortConnectResult::SameNode;
    }

    const NormalizedEndpoints norm = normalize_direction(scene, src_node, src_port, dst_node, dst_port);
    if (!norm.valid) {
        return PortConnectResult::IncompatibleDirection;
    }

    if (!compatible_types(norm.src->type_tag, norm.dst->type_tag)) {
        return PortConnectResult::IncompatibleType;
    }

    for (const GraphEdge& e : scene.edges) {
        if (e.src_node == norm.src_node && e.src_port == norm.src_port &&
            e.dst_node == norm.dst_node && e.dst_port == norm.dst_port) {
            return PortConnectResult::DuplicateEdge;
        }
    }

    if (!norm.dst->multi && norm.dst->kind == GraphPortKind::Input) {
        for (const GraphEdge& e : scene.edges) {
            if (e.dst_node == norm.dst_node && e.dst_port == norm.dst_port) {
                return PortConnectResult::PortFull;
            }
        }
    }
    return PortConnectResult::Ok;
}

std::optional<std::string> connect_ports(GraphScene& scene, std::string_view src_node, std::string_view src_port,
                                         std::string_view dst_node, std::string_view dst_port, std::string label,
                                         bool replace_single_input) {
    const PortConnectResult check = can_connect_ports(scene, src_node, src_port, dst_node, dst_port, false);
    if (check != PortConnectResult::Ok && !(replace_single_input && check == PortConnectResult::PortFull)) {
        return std::nullopt;
    }
    const NormalizedEndpoints norm = normalize_direction(scene, src_node, src_port, dst_node, dst_port);
    if (!norm.valid) return std::nullopt;

    if (check == PortConnectResult::PortFull && replace_single_input) {
        scene.edges.erase(std::remove_if(scene.edges.begin(), scene.edges.end(),
                                         [&](const GraphEdge& e) {
                                             return e.dst_node == norm.dst_node && e.dst_port == norm.dst_port;
                                         }),
                          scene.edges.end());
    }

    std::size_t counter = scene.edges.size() + 1u;
    std::string edge_id;
    while (true) {
        edge_id = "edge:conn:" + std::to_string(counter);
        const bool exists = std::any_of(scene.edges.begin(), scene.edges.end(),
                                        [&](const GraphEdge& e) { return e.id == edge_id; });
        if (!exists) break;
        ++counter;
    }

    GraphEdge edge;
    edge.id = edge_id;
    edge.src_node = std::string(norm.src_node);
    edge.src_port = std::string(norm.src_port);
    edge.dst_node = std::string(norm.dst_node);
    edge.dst_port = std::string(norm.dst_port);
    if (!label.empty()) {
        edge.label = std::move(label);
        edge.show_label = true;
    } else if (!norm.src->type_tag.empty() && !is_wildcard_type(norm.src->type_tag)) {
        edge.label = norm.src->type_tag;
        edge.show_label = true;
    }
    edge.color_role = norm.src->color_role;
    edge.custom_color = norm.src->custom_color;
    scene.edges.push_back(std::move(edge));
    sync_port_connected_states(scene);
    return edge_id;
}

bool disconnect_edge(GraphScene& scene, std::string_view edge_id) {
    const auto prev = scene.edges.size();
    scene.edges.erase(std::remove_if(scene.edges.begin(), scene.edges.end(),
                                     [&](const GraphEdge& e) { return e.id == edge_id; }),
                      scene.edges.end());
    if (scene.edges.size() == prev) return false;
    sync_port_connected_states(scene);
    return true;
}

void sync_port_connected_states(GraphScene& scene) {
    for (GraphNode& n : scene.nodes) {
        for (GraphPort& p : n.ports) {
            p.connected = false;
        }
    }
    auto mark = [&](std::string_view node_id, std::string_view port_id) {
        for (GraphNode& n : scene.nodes) {
            if (n.id != node_id) continue;
            for (GraphPort& p : n.ports) {
                if (p.id == port_id) p.connected = true;
            }
            break;
        }
    };
    for (const GraphEdge& e : scene.edges) {
        if (!e.src_port.empty()) mark(e.src_node, e.src_port);
        if (!e.dst_port.empty()) mark(e.dst_node, e.dst_port);
    }
}

std::vector<std::string> connected_edges_for_node(const GraphScene& scene, std::string_view node_id) {
    std::vector<std::string> out;
    for (const GraphEdge& e : scene.edges) {
        if (e.src_node == node_id || e.dst_node == node_id) {
            out.push_back(e.id);
        }
    }
    return out;
}

GraphScene make_sample_workflow_graph() {
    GraphScene scene;
    scene.title = "Image Pipeline & UML Sample Graph";
    scene.grid_spacing = 24.0;

    GraphGroup stage_grp;
    stage_grp.id = "grp:pipeline";
    stage_grp.title = "Latent Diffusion Pipeline";
    stage_grp.tag = "workflow";
    stage_grp.kind = GraphGroupKind::Backdrop;
    stage_grp.color_role = GraphColorRole::Indigo;
    stage_grp.x = 36;
    stage_grp.y = 20;
    stage_grp.width = 1432;
    stage_grp.height = 460;
    stage_grp.header_height = 40.0;
    stage_grp.padding = 24.0;
    scene.groups.push_back(std::move(stage_grp));

    GraphNode loader;
    loader.id = "node:ckpt";
    loader.parent_group_id = "grp:pipeline";
    loader.collapsible = true;
    loader.title = "Load Checkpoint";
    loader.subtitle = "sdxl_base_v1.safetensors";
    loader.header_tag = "loader";
    loader.badge = "cached";
    loader.style = NodeCardStyle::WorkflowCard;
    loader.color_role = GraphColorRole::Purple;
    loader.execution_state = NodeExecutionState::Success;
    loader.x = 72;
    loader.y = 82;
    loader.width = 272;
    loader.height = 202;
    loader.ports = {
        {"model", "MODEL", GraphPortSide::Right, GraphPortKind::Output, "MODEL", GraphColorRole::Purple, std::nullopt, 0.35, 0, true, false},
        {"clip", "CLIP", GraphPortSide::Right, GraphPortKind::Output, "CLIP", GraphColorRole::Amber, std::nullopt, 0.60, 1, true, false},
        {"vae", "VAE", GraphPortSide::Right, GraphPortKind::Output, "VAE", GraphColorRole::Red, std::nullopt, 0.85, 2, true, false},
    };
    loader.rows = {
        {1, "ckpt", "sdxl_base_v1", "", GraphColorRole::Neutral},
        {1, "dtype", "fp16 · GPU", "", GraphColorRole::Cyan},
    };

    GraphNode sampler;
    sampler.id = "node:ksampler";
    sampler.parent_group_id = "grp:pipeline";
    sampler.collapsible = true;
    sampler.title = "KSampler";
    sampler.subtitle = "euler_ancestral · normal";
    sampler.header_tag = "compute";
    sampler.badge = "24 steps";
    sampler.style = NodeCardStyle::WorkflowCard;
    sampler.color_role = GraphColorRole::Blue;
    sampler.execution_state = NodeExecutionState::Running;
    sampler.x = 440;
    sampler.y = 74;
    sampler.width = 264;
    sampler.height = 248;
    sampler.ports = {
        {"in_model", "model", GraphPortSide::Left, GraphPortKind::Input, "MODEL", GraphColorRole::Purple, std::nullopt, 0.3, 0, true, false},
        {"in_pos", "positive", GraphPortSide::Left, GraphPortKind::Input, "CLIP", GraphColorRole::Amber, std::nullopt, 0.55, 1, true, false},
        {"in_latent", "latent", GraphPortSide::Left, GraphPortKind::Input, "*", GraphColorRole::Pink, std::nullopt, 0.8, 2, false, false},
        {"out_latent", "LATENT", GraphPortSide::Right, GraphPortKind::Output, "LATENT", GraphColorRole::Pink, std::nullopt, 0.45, 0, true, false},
    };
    sampler.rows = {
        {1, "seed", "42019384", "", GraphColorRole::Neutral},
        {1, "steps", "24", "", GraphColorRole::Neutral},
        {1, "cfg", "7.0", "", GraphColorRole::Cyan},
    };

    GraphNode decode;
    decode.id = "node:decode";
    decode.parent_group_id = "grp:pipeline";
    decode.collapsible = true;
    decode.title = "VAE Decode";
    decode.subtitle = "RGB Tensor Output";
    decode.header_tag = "output";
    decode.style = NodeCardStyle::WorkflowCard;
    decode.color_role = GraphColorRole::Teal;
    decode.execution_state = NodeExecutionState::Idle;
    decode.x = 808;
    decode.y = 104;
    decode.width = 236;
    decode.height = 182;
    decode.ports = {
        {"samples", "samples", GraphPortSide::Left, GraphPortKind::Input, "LATENT", GraphColorRole::Pink, std::nullopt, 0.35, 0, true, false},
        {"vae", "vae", GraphPortSide::Left, GraphPortKind::Input, "VAE", GraphColorRole::Red, std::nullopt, 0.7, 1, true, false},
        {"image", "IMAGE", GraphPortSide::Right, GraphPortKind::Output, "IMAGE", GraphColorRole::Teal, std::nullopt, 0.5, 0, false, false},
    };
    decode.rows = {
        {1, "tile_size", "512", "", GraphColorRole::Neutral},
    };

    GraphNode webhook;
    webhook.id = "node:webhook";
    webhook.parent_group_id = "grp:pipeline";
    webhook.collapsible = true;
    webhook.title = "Publish Webhook";
    webhook.subtitle = "POST /artifacts/render";
    webhook.header_tag = "sink";
    webhook.badge = "ready";
    webhook.style = NodeCardStyle::WorkflowCard;
    webhook.color_role = GraphColorRole::Orange;
    webhook.execution_state = NodeExecutionState::Idle;
    webhook.x = 1148;
    webhook.y = 110;
    webhook.width = 256;
    webhook.height = 168;
    webhook.ports = {
        {"payload", "image", GraphPortSide::Left, GraphPortKind::Input, "IMAGE", GraphColorRole::Teal, std::nullopt, 0.5, 0, false, false},
        {"done", "ACK", GraphPortSide::Right, GraphPortKind::Output, "*", GraphColorRole::Orange, std::nullopt, 0.5, 0, false, false},
    };
    webhook.rows = {
        {1, "format", "png · sRGB", "", GraphColorRole::Neutral},
    };

    GraphNode uml_cls;
    uml_cls.id = "cls:PipelineRunner";
    uml_cls.parent_group_id = "grp:pipeline";
    uml_cls.collapsible = true;
    uml_cls.title = "PipelineRunner";
    uml_cls.header_tag = "service";
    uml_cls.style = NodeCardStyle::DocumentCard;
    uml_cls.color_role = GraphColorRole::Green;
    uml_cls.x = 72;
    uml_cls.y = 338;
    uml_cls.width = 272;
    uml_cls.height = 116;
    uml_cls.ports = {
        {"exec", "exec", GraphPortSide::Right, GraphPortKind::Output, "*", GraphColorRole::Green, std::nullopt, 0.5, 0, true, false},
    };
    uml_cls.rows = {
        {1, "- queue", "ExecutionQueue", "", GraphColorRole::Neutral},
        {2, "+ enqueue()", "JobId", "", GraphColorRole::Cyan},
    };

    scene.nodes = {std::move(loader), std::move(sampler), std::move(decode), std::move(webhook), std::move(uml_cls)};

    GraphEdge e1;
    e1.id = "edge:model";
    e1.src_node = "node:ckpt";
    e1.src_port = "model";
    e1.dst_node = "node:ksampler";
    e1.dst_port = "in_model";
    e1.label = "MODEL";
    e1.show_label = true;
    e1.color_role = GraphColorRole::Purple;

    GraphEdge e2;
    e2.id = "edge:clip";
    e2.src_node = "node:ckpt";
    e2.src_port = "clip";
    e2.dst_node = "node:ksampler";
    e2.dst_port = "in_pos";
    e2.color_role = GraphColorRole::Amber;

    GraphEdge e3;
    e3.id = "edge:latent";
    e3.src_node = "node:ksampler";
    e3.src_port = "out_latent";
    e3.dst_node = "node:decode";
    e3.dst_port = "samples";
    e3.label = "LATENT";
    e3.show_label = true;
    e3.color_role = GraphColorRole::Pink;

    GraphEdge e4;
    e4.id = "edge:vae";
    e4.src_node = "node:ckpt";
    e4.src_port = "vae";
    e4.dst_node = "node:decode";
    e4.dst_port = "vae";
    e4.stroke = GraphEdgeStroke::Dashed;
    e4.color_role = GraphColorRole::Red;

    GraphEdge e5;
    e5.id = "edge:dep";
    e5.src_node = "cls:PipelineRunner";
    e5.src_port = "exec";
    e5.dst_node = "node:ksampler";
    e5.dst_port = "in_latent";
    e5.label = "<<orchestrates>>";
    e5.show_label = true;
    e5.stroke = GraphEdgeStroke::Dashed;
    e5.head_marker = GraphMarker::OpenArrow;
    e5.color_role = GraphColorRole::Green;

    scene.edges = {std::move(e1), std::move(e2), std::move(e3), std::move(e4), std::move(e5)};
    sync_port_connected_states(scene);

    const Rect bounds = compute_graph_bounds(scene);
    scene.width = bounds.x + bounds.width + 60.0;
    scene.height = bounds.y + bounds.height + 60.0;
    return scene;
}

} // namespace rmlui_visual
