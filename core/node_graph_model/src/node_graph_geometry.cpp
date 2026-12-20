#include <rmlui_visual/node_graph_model.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace rmlui_visual {
namespace {

double header_offset_for_style(const GraphNode& node) {
    double base = 26.0;
    switch (node.style) {
    case NodeCardStyle::WorkflowCard:
    case NodeCardStyle::DocumentCard:
    case NodeCardStyle::SystemBox:
        base = node.header_tag.empty() ? 34.0 : 44.0;
        break;
    case NodeCardStyle::PackageFolder:
        base = 52.0;
        break;
    default:
        break;
    }
    if (!node.subtitle.empty()) {
        base += 18.0;
    }
    return base;
}

GraphPoint side_tangent(GraphPortSide side) {
    switch (side) {
    case GraphPortSide::Left: return {-1.0, 0.0};
    case GraphPortSide::Right: return {1.0, 0.0};
    case GraphPortSide::Top: return {0.0, -1.0};
    case GraphPortSide::Bottom: return {0.0, 1.0};
    }
    return {1.0, 0.0};
}

} // namespace

GraphPoint node_anchor_position(const GraphNode& node, GraphPortSide side) {
    const double top_y = (node.style == NodeCardStyle::PackageFolder) ? (node.y + 18.0) : node.y;
    const double cx = node.x + node.width * 0.5;
    const double cy = node.y + node.height * 0.5;
    switch (side) {
    case GraphPortSide::Left: return {node.x, cy};
    case GraphPortSide::Right: return {node.x + node.width, cy};
    case GraphPortSide::Top: return {cx, top_y};
    case GraphPortSide::Bottom: return {cx, node.y + node.height};
    }
    return {cx, cy};
}

GraphPoint port_world_position(const GraphNode& node, const GraphPort& port) {
    const double top_y = (node.style == NodeCardStyle::PackageFolder) ? (node.y + 18.0) : node.y;
    if (port.slot_index < 0) {
        const double t = std::clamp(port.offset, 0.05, 0.95);
        switch (port.side) {
        case GraphPortSide::Left: return {node.x, node.y + node.height * t};
        case GraphPortSide::Right: return {node.x + node.width, node.y + node.height * t};
        case GraphPortSide::Top: return {node.x + node.width * t, top_y};
        case GraphPortSide::Bottom: return {node.x + node.width * t, node.y + node.height};
        }
    }

    int count_on_side = 0;
    for (const auto& candidate : node.ports) {
        if (candidate.side == port.side && candidate.slot_index >= 0) ++count_on_side;
    }
    const int n = std::max(1, count_on_side);
    const int idx = std::clamp(port.slot_index, 0, n - 1);
    if (port.side == GraphPortSide::Left || port.side == GraphPortSide::Right) {
        const double top_pad = std::min(header_offset_for_style(node), node.height * 0.48);
        const double avail = std::max(16.0, node.height - top_pad - 12.0);
        const double step = std::min(22.0, avail / static_cast<double>(n));
        const double py = node.y + top_pad + 10.0 + step * static_cast<double>(idx);
        const double px = (port.side == GraphPortSide::Left) ? node.x : (node.x + node.width);
        return {px, py};
    }
    const double pad = 16.0;
    const double avail = std::max(20.0, node.width - 2.0 * pad);
    const double step = avail / static_cast<double>(n + 1);
    const double px = node.x + pad + step * static_cast<double>(idx + 1);
    const double py = (port.side == GraphPortSide::Top) ? top_y : (node.y + node.height);
    return {px, py};
}

std::array<GraphPoint, 4> route_smooth_bezier(GraphPoint a, GraphPortSide side_a, GraphPoint b, GraphPortSide side_b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double dist = std::hypot(dx, dy);
    const GraphPoint ta = side_tangent(side_a);
    const GraphPoint tb = side_tangent(side_b);

    double tension = std::clamp(dist * 0.44, 34.0, 175.0);
    // Widen handle tension when endpoints oppose normal flow (loop-back wires).
    const double alignment = dx * ta.x + dy * ta.y;
    if (alignment < -12.0) {
        tension = std::clamp(90.0 + std::abs(dy) * 0.25 + dist * 0.18, 70.0, 220.0);
    }

    const GraphPoint c1{a.x + ta.x * tension, a.y + ta.y * tension};
    const GraphPoint c2{b.x + tb.x * tension, b.y + tb.y * tension};
    return {a, c1, c2, b};
}

GraphPoint cubic_bezier_point(const std::array<GraphPoint, 4>& curve, double t) {
    const double s = std::clamp(t, 0.0, 1.0);
    const double u = 1.0 - s;
    const double wa = u * u * u;
    const double wb = 3.0 * u * u * s;
    const double wc = 3.0 * u * s * s;
    const double wd = s * s * s;
    return {
        wa * curve[0].x + wb * curve[1].x + wc * curve[2].x + wd * curve[3].x,
        wa * curve[0].y + wb * curve[1].y + wc * curve[2].y + wd * curve[3].y,
    };
}

GraphPoint cubic_bezier_tangent(const std::array<GraphPoint, 4>& curve, double t) {
    const double s = std::clamp(t, 0.0, 1.0);
    const double u = 1.0 - s;
    const double wa = 3.0 * u * u;
    const double wb = 6.0 * u * s;
    const double wc = 3.0 * s * s;
    return {
        wa * (curve[1].x - curve[0].x) + wb * (curve[2].x - curve[1].x) + wc * (curve[3].x - curve[2].x),
        wa * (curve[1].y - curve[0].y) + wb * (curve[2].y - curve[1].y) + wc * (curve[3].y - curve[2].y),
    };
}

Rect compute_graph_bounds(const GraphScene& scene) {
    if (scene.nodes.empty() && scene.groups.empty() && scene.edges.empty()) {
        return {0.f, 0.f, static_cast<float>(std::max(120.0, scene.width)),
                static_cast<float>(std::max(120.0, scene.height))};
    }
    double min_x = std::numeric_limits<double>::infinity();
    double min_y = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double max_y = -std::numeric_limits<double>::infinity();
    auto expand = [&](double x, double y) {
        min_x = std::min(min_x, x);
        min_y = std::min(min_y, y);
        max_x = std::max(max_x, x);
        max_y = std::max(max_y, y);
    };
    for (const auto& g : scene.groups) {
        if (is_group_hidden_by_ancestor(scene, g.id)) continue;
        expand(g.x, g.y);
        expand(g.x + g.width, g.y + g.height);
    }
    for (const auto& n : scene.nodes) {
        if (is_node_hidden_by_collapsed_group(scene, n)) continue;
        expand(n.x, n.y);
        expand(n.x + n.width, n.y + n.height);
    }
    for (const auto& e : scene.edges) {
        for (const auto& p : e.waypoints) expand(p.x, p.y);
    }
    for (const auto& g : scene.guides) {
        expand(g.x, g.y);
        if (g.x2 != 0 || g.y2 != 0) expand(g.x2, g.y2);
        if (g.width > 0 || g.height > 0) expand(g.x + g.width, g.y + g.height);
    }
    if (!std::isfinite(min_x)) {
        return {0.f, 0.f, 120.f, 120.f};
    }
    return {
        static_cast<float>(min_x),
        static_cast<float>(min_y),
        static_cast<float>(std::max(120.0, max_x - min_x)),
        static_cast<float>(std::max(120.0, max_y - min_y)),
    };
}

const GraphNode* find_graph_node(const GraphScene& scene, std::string_view id) {
    for (const auto& n : scene.nodes) {
        if (n.id == id) return &n;
    }
    return nullptr;
}

const GraphPort* find_graph_port(const GraphNode& node, std::string_view port_id) {
    for (const auto& p : node.ports) {
        if (p.id == port_id) return &p;
    }
    return nullptr;
}

const GraphGroup* find_graph_group(const GraphScene& scene, std::string_view id) {
    for (const auto& g : scene.groups) {
        if (g.id == id) return &g;
    }
    return nullptr;
}

GraphGroup* find_graph_group_mut(GraphScene& scene, std::string_view id) {
    for (auto& g : scene.groups) {
        if (g.id == id) return &g;
    }
    return nullptr;
}

std::vector<std::string> group_descendant_groups(const GraphScene& scene, std::string_view group_id) {
    std::vector<std::string> result;
    std::unordered_set<std::string> visited;
    visited.emplace(group_id);
    std::vector<std::string> queue{std::string(group_id)};
    for (std::size_t qi = 0u; qi < queue.size(); ++qi) {
        const std::string cur = queue[qi];
        for (const auto& g : scene.groups) {
            if (g.parent_group_id == cur && visited.insert(g.id).second) {
                result.push_back(g.id);
                queue.push_back(g.id);
            }
        }
    }
    return result;
}

std::vector<std::string> group_descendant_nodes(const GraphScene& scene, std::string_view group_id) {
    std::unordered_set<std::string> active_groups;
    active_groups.emplace(group_id);
    for (std::string& sub : group_descendant_groups(scene, group_id)) {
        active_groups.insert(std::move(sub));
    }
    std::vector<std::string> out;
    for (const auto& n : scene.nodes) {
        if (!n.parent_group_id.empty() && active_groups.count(n.parent_group_id) > 0u) {
            out.push_back(n.id);
        }
    }
    return out;
}

bool is_group_hidden_by_ancestor(const GraphScene& scene, std::string_view group_id) {
    const GraphGroup* g = find_graph_group(scene, group_id);
    if (!g) return false;
    std::unordered_set<std::string> seen;
    seen.emplace(g->id);
    std::string cur = g->parent_group_id;
    while (!cur.empty() && seen.insert(cur).second) {
        const GraphGroup* anc = find_graph_group(scene, cur);
        if (!anc) break;
        if (anc->collapsed) return true;
        cur = anc->parent_group_id;
    }
    return false;
}

bool is_node_hidden_by_collapsed_group(const GraphScene& scene, const GraphNode& node) {
    if (node.parent_group_id.empty()) return false;
    std::unordered_set<std::string> seen;
    std::string cur = node.parent_group_id;
    while (!cur.empty() && seen.insert(cur).second) {
        const GraphGroup* anc = find_graph_group(scene, cur);
        if (!anc) break;
        if (anc->collapsed) return true;
        cur = anc->parent_group_id;
    }
    return false;
}

std::string visible_endpoint_for_node(const GraphScene& scene, std::string_view node_id) {
    const GraphNode* n = find_graph_node(scene, node_id);
    if (!n || n->parent_group_id.empty()) return std::string(node_id);
    std::unordered_set<std::string> seen;
    std::string highest_collapsed;
    std::string cur = n->parent_group_id;
    while (!cur.empty() && seen.insert(cur).second) {
        const GraphGroup* anc = find_graph_group(scene, cur);
        if (!anc) break;
        if (anc->collapsed) {
            highest_collapsed = anc->id;
        }
        cur = anc->parent_group_id;
    }
    return highest_collapsed.empty() ? std::string(node_id) : highest_collapsed;
}

void translate_group_subtree(GraphScene& scene, std::string_view group_id, double dx, double dy) {
    if (std::abs(dx) < 1e-9 && std::abs(dy) < 1e-9) return;
    GraphGroup* root = find_graph_group_mut(scene, group_id);
    if (!root) return;

    std::unordered_set<std::string> grp_set;
    grp_set.emplace(root->id);
    for (std::string& gid : group_descendant_groups(scene, group_id)) {
        grp_set.insert(std::move(gid));
    }
    for (auto& g : scene.groups) {
        if (grp_set.count(g.id) > 0u) {
            g.x += dx;
            g.y += dy;
        }
    }
    for (auto& n : scene.nodes) {
        if (!n.parent_group_id.empty() && grp_set.count(n.parent_group_id) > 0u) {
            n.x += dx;
            n.y += dy;
        }
    }
}

void refit_group_bounds(GraphScene& scene, std::string_view group_id) {
    if (group_id.empty()) return;
    std::unordered_set<std::string> seen;
    std::string cur = std::string(group_id);
    while (!cur.empty() && seen.insert(cur).second) {
        GraphGroup* grp = find_graph_group_mut(scene, cur);
        if (!grp) break;
        if (grp->collapsed || !grp->auto_fit) {
            cur = grp->parent_group_id;
            continue;
        }
        double min_x = std::numeric_limits<double>::infinity();
        double min_y = std::numeric_limits<double>::infinity();
        double max_x = -std::numeric_limits<double>::infinity();
        double max_y = -std::numeric_limits<double>::infinity();
        for (const auto& n : scene.nodes) {
            if (n.parent_group_id == grp->id) {
                min_x = std::min(min_x, n.x);
                min_y = std::min(min_y, n.y);
                max_x = std::max(max_x, n.x + n.width);
                max_y = std::max(max_y, n.y + n.height);
            }
        }
        for (const auto& sg : scene.groups) {
            if (sg.parent_group_id == grp->id) {
                min_x = std::min(min_x, sg.x);
                min_y = std::min(min_y, sg.y);
                max_x = std::max(max_x, sg.x + sg.width);
                max_y = std::max(max_y, sg.y + sg.height);
            }
        }
        if (std::isfinite(min_x)) {
            const double pad = std::max(12.0, grp->padding);
            const double hdr = std::max(28.0, grp->header_height);
            const double min_hdr_w = grp->title.empty()
                                         ? 180.0
                                         : std::clamp(static_cast<double>(grp->title.size()) * 8.2 + 128.0, 220.0, 440.0);
            const double w_final = std::max(min_hdr_w, (max_x - min_x) + 2.0 * pad);
            grp->x = 0.5 * (min_x + max_x) - 0.5 * w_final;
            grp->y = min_y - hdr - 10.0;
            grp->width = w_final;
            grp->height = std::max(84.0, (max_y - min_y) + hdr + 10.0 + pad);
            grp->expanded_width = grp->width;
            grp->expanded_height = grp->height;
        }
        cur = grp->parent_group_id;
    }
}

void set_group_collapsed(GraphScene& scene, std::string_view group_id, bool collapsed) {
    GraphGroup* grp = find_graph_group_mut(scene, group_id);
    if (!grp || grp->collapsed == collapsed) return;
    if (collapsed) {
        const double min_hdr_w = grp->title.empty()
                                     ? 250.0
                                     : std::clamp(static_cast<double>(grp->title.size()) * 8.2 + 128.0, 250.0, 440.0);
        const double old_w = grp->width;
        grp->expanded_width = old_w;
        grp->expanded_height = grp->height;
        grp->collapsed = true;
        grp->width = std::clamp(old_w, min_hdr_w, 440.0);
        grp->height = 84.0;
        grp->x += 0.5 * (old_w - grp->width);
    } else {
        const double old_w = grp->width;
        grp->collapsed = false;
        if (grp->expanded_width > 40.0) grp->width = grp->expanded_width;
        if (grp->expanded_height > 40.0) grp->height = grp->expanded_height;
        grp->x -= 0.5 * (grp->width - old_w);
        refit_group_bounds(scene, grp->id);
    }
    if (!grp->parent_group_id.empty()) {
        refit_group_bounds(scene, grp->parent_group_id);
    }
}

void assign_groups_by_containment(GraphScene& scene) {
    for (auto& n : scene.nodes) {
        if (!n.parent_group_id.empty()) continue;
        const double cx = n.x + n.width * 0.5;
        const double cy = n.y + n.height * 0.5;
        double best_area = std::numeric_limits<double>::infinity();
        std::string best_id;
        for (const auto& g : scene.groups) {
            if (cx >= g.x && cx <= g.x + g.width && cy >= g.y && cy <= g.y + g.height) {
                const double area = g.width * g.height;
                if (area < best_area) {
                    best_area = area;
                    best_id = g.id;
                }
            }
        }
        if (!best_id.empty()) {
            n.parent_group_id = std::move(best_id);
        }
    }
}

} // namespace rmlui_visual
