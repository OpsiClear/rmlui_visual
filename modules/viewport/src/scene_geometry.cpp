#include "scene_geometry.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

constexpr double pi = 3.14159265358979323846;

struct Float3 {
    float x = 0, y = 0, z = 0;
};

Float3 operator+(const Float3& a, const Float3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 operator-(const Float3& a, const Float3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 operator*(const Float3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }

Float3 cross_f(const Float3& a, const Float3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float length_f(const Float3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

Float3 normalize_f(const Float3& v, const Float3& fallback = {0.f, 1.f, 0.f}) {
    const float len = length_f(v);
    if (!(len > 1e-8f) || !std::isfinite(len)) return fallback;
    return {v.x / len, v.y / len, v.z / len};
}

template <typename T>
T read_unaligned(const std::uint8_t* ptr) {
    T out{};
    std::memcpy(&out, ptr, sizeof(T));
    return out;
}

std::vector<float> read_floats(const Blob& blob) {
    if (blob.empty() || blob.dtype != BlobDType::Float32) return {};
    const std::size_t count = blob.byte_size() / sizeof(float);
    std::vector<float> out(count);
    std::memcpy(out.data(), blob.bytes(), count * sizeof(float));
    return out;
}

std::vector<std::array<float, 4>> read_color_array(const Blob& blob, std::size_t expected_count) {
    std::vector<std::array<float, 4>> out;
    if (blob.empty() || expected_count == 0) return out;
    const auto* raw = blob.bytes();
    const std::size_t bytes = blob.byte_size();
    if (blob.dtype == BlobDType::Float32) {
        const std::size_t total_floats = bytes / sizeof(float);
        const std::size_t channels = (total_floats >= expected_count * 4) ? 4 :
            (total_floats >= expected_count * 3 ? 3 : 0);
        if (channels == 0) return out;
        out.resize(expected_count, {1.f, 1.f, 1.f, 1.f});
        for (std::size_t i = 0; i < expected_count; ++i) {
            const std::size_t base = (i * channels) * sizeof(float);
            out[i][0] = read_unaligned<float>(raw + base);
            out[i][1] = read_unaligned<float>(raw + base + 4);
            out[i][2] = read_unaligned<float>(raw + base + 8);
            if (channels == 4) out[i][3] = read_unaligned<float>(raw + base + 12);
        }
    } else if (blob.dtype == BlobDType::UInt8) {
        const std::size_t channels = (bytes >= expected_count * 4) ? 4 :
            (bytes >= expected_count * 3 ? 3 : 0);
        if (channels == 0) return out;
        out.resize(expected_count, {1.f, 1.f, 1.f, 1.f});
        for (std::size_t i = 0; i < expected_count; ++i) {
            const std::size_t base = i * channels;
            out[i][0] = static_cast<float>(raw[base]) / 255.f;
            out[i][1] = static_cast<float>(raw[base + 1]) / 255.f;
            out[i][2] = static_cast<float>(raw[base + 2]) / 255.f;
            if (channels == 4) out[i][3] = static_cast<float>(raw[base + 3]) / 255.f;
        }
    }
    return out;
}

void compute_mesh_bounds(CpuMesh& mesh) {
    mesh.bounds = {};
    for (const auto& v : mesh.vertices)
        mesh.bounds.expand({v.position[0], v.position[1], v.position[2]});
}

void finalize_mesh_normals(CpuMesh& mesh, bool has_normals, bool flat_shading) {
    if (flat_shading) {
        CpuMesh expanded;
        expanded.vertices.reserve(mesh.indices.size());
        expanded.indices.reserve(mesh.indices.size());
        for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            const auto i0 = mesh.indices[i], i1 = mesh.indices[i + 1], i2 = mesh.indices[i + 2];
            if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) continue;
            auto v0 = mesh.vertices[i0];
            auto v1 = mesh.vertices[i1];
            auto v2 = mesh.vertices[i2];
            const Float3 p0{v0.position[0], v0.position[1], v0.position[2]};
            const Float3 p1{v1.position[0], v1.position[1], v1.position[2]};
            const Float3 p2{v2.position[0], v2.position[1], v2.position[2]};
            const Float3 n = normalize_f(cross_f(p1 - p0, p2 - p0));
            for (auto* v : {&v0, &v1, &v2}) {
                v->normal[0] = n.x;
                v->normal[1] = n.y;
                v->normal[2] = n.z;
                expanded.indices.push_back(static_cast<std::uint32_t>(expanded.vertices.size()));
                expanded.vertices.push_back(*v);
            }
        }
        mesh = std::move(expanded);
        compute_mesh_bounds(mesh);
        return;
    }

    if (!has_normals) {
        std::vector<Float3> accum(mesh.vertices.size());
        for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            const auto i0 = mesh.indices[i], i1 = mesh.indices[i + 1], i2 = mesh.indices[i + 2];
            if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) continue;
            const Float3 p0{mesh.vertices[i0].position[0], mesh.vertices[i0].position[1], mesh.vertices[i0].position[2]};
            const Float3 p1{mesh.vertices[i1].position[0], mesh.vertices[i1].position[1], mesh.vertices[i1].position[2]};
            const Float3 p2{mesh.vertices[i2].position[0], mesh.vertices[i2].position[1], mesh.vertices[i2].position[2]};
            const Float3 n = cross_f(p1 - p0, p2 - p0);
            accum[i0] = accum[i0] + n;
            accum[i1] = accum[i1] + n;
            accum[i2] = accum[i2] + n;
        }
        for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
            const Float3 n = normalize_f(accum[i]);
            mesh.vertices[i].normal[0] = n.x;
            mesh.vertices[i].normal[1] = n.y;
            mesh.vertices[i].normal[2] = n.z;
        }
    }
    compute_mesh_bounds(mesh);
}

void push_line(std::vector<LineVertex>& lines, const Float3& a, const Float3& b, const std::array<float, 4>& color) {
    lines.push_back({{a.x, a.y, a.z}, {color[0], color[1], color[2], color[3]}});
    lines.push_back({{b.x, b.y, b.z}, {color[0], color[1], color[2], color[3]}});
}

Float3 eval_catmull_rom_segment(const Float3& p0, const Float3& p1, const Float3& p2, const Float3& p3,
        float t, double alpha, double tension) {
    const auto dist_pow = [alpha](const Float3& a, const Float3& b) {
        const float d = length_f(b - a);
        const double safe = std::max<double>(d, 1e-5);
        return static_cast<float>(std::pow(safe, alpha));
    };
    const float t0 = 0.0f;
    const float t1 = t0 + dist_pow(p0, p1);
    const float t2 = t1 + dist_pow(p1, p2);
    const float t3 = t2 + dist_pow(p2, p3);

    if (alpha <= 1e-4) {
        // Uniform Catmull-Rom scaled by tension factor.
        const float s = static_cast<float>(tension);
        const Float3 m1 = (p2 - p0) * s;
        const Float3 m2 = (p3 - p1) * s;
        const float t2_sq = t * t;
        const float t3_cu = t2_sq * t;
        return p1 * (2 * t3_cu - 3 * t2_sq + 1) + m1 * (t3_cu - 2 * t2_sq + t) +
            p2 * (-2 * t3_cu + 3 * t2_sq) + m2 * (t3_cu - t2_sq);
    }

    const float u = t1 + t * (t2 - t1);
    const auto lerp_safe = [](const Float3& a, const Float3& b, float ta, float tb, float tu) {
        const float denom = tb - ta;
        if (std::abs(denom) < 1e-6f) return a;
        return a * ((tb - tu) / denom) + b * ((tu - ta) / denom);
    };
    const Float3 a1 = lerp_safe(p0, p1, t0, t1, u);
    const Float3 a2 = lerp_safe(p1, p2, t1, t2, u);
    const Float3 a3 = lerp_safe(p2, p3, t2, t3, u);
    const Float3 b1 = lerp_safe(a1, a2, t0, t2, u);
    const Float3 b2 = lerp_safe(a2, a3, t1, t3, u);
    return lerp_safe(b1, b2, t1, t2, u);
}

// Minimal GLB v2 JSON/BIN accessor helper.
struct GlbAccessorView {
    const std::uint8_t* base = nullptr;
    std::size_t available = 0;
    std::size_t count = 0;
    std::size_t stride = 0;
    int component_type = 0;
    int components = 0;
    bool normalized = false;
};

int gltf_components(std::string_view type) {
    if (type == "SCALAR") return 1;
    if (type == "VEC2") return 2;
    if (type == "VEC3") return 3;
    if (type == "VEC4") return 4;
    if (type == "MAT4") return 16;
    return 0;
}

std::size_t gltf_component_size(int component_type) {
    switch (component_type) {
    case 5120:
    case 5121: return 1;
    case 5122:
    case 5123: return 2;
    case 5125:
    case 5126: return 4;
    default: return 0;
    }
}

bool read_json_size(const nlohmann::json& v, std::size_t& out) {
    if (v.is_number_unsigned()) {
        out = v.get<std::size_t>();
        return true;
    }
    if (v.is_number_integer()) {
        const auto s = v.get<std::int64_t>();
        if (s < 0) return false;
        out = static_cast<std::size_t>(s);
        return true;
    }
    return false;
}

bool read_json_int(const nlohmann::json& v, int& out) {
    if (v.is_number_integer()) {
        const auto s = v.get<std::int64_t>();
        if (s < std::numeric_limits<int>::min() || s > std::numeric_limits<int>::max()) return false;
        out = static_cast<int>(s);
        return true;
    }
    return false;
}

bool read_json_double(const nlohmann::json& v, double& out) {
    if (!v.is_number()) return false;
    const double d = v.get<double>();
    if (!std::isfinite(d)) return false;
    out = d;
    return true;
}

bool make_accessor_view(const nlohmann::json& doc, const std::uint8_t* bin_ptr, std::size_t bin_size,
        std::size_t accessor_index, GlbAccessorView& out) {
    if (!bin_ptr || !doc.contains("accessors") || !doc["accessors"].is_array() ||
            accessor_index >= doc["accessors"].size())
        return false;
    if (!doc.contains("bufferViews") || !doc["bufferViews"].is_array()) return false;
    const auto& acc = doc["accessors"][accessor_index];
    if (!acc.is_object() || !acc.contains("bufferView") || !acc.contains("count") ||
            !acc.contains("componentType") || !acc.contains("type") ||
            !acc["type"].is_string())
        return false;
    std::size_t view_idx = 0;
    if (!read_json_size(acc["bufferView"], view_idx) || view_idx >= doc["bufferViews"].size()) return false;
    const auto& view = doc["bufferViews"][view_idx];
    if (!view.is_object()) return false;
    int buffer_idx = 0;
    if (view.contains("buffer") && (!read_json_int(view["buffer"], buffer_idx) || buffer_idx != 0)) return false;

    const int comps = gltf_components(acc["type"].get<std::string>());
    int comp_type = 0;
    if (!read_json_int(acc["componentType"], comp_type)) return false;
    const std::size_t comp_size = gltf_component_size(comp_type);
    if (comps <= 0 || comp_size == 0) return false;

    std::size_t count = 0;
    if (!read_json_size(acc["count"], count)) return false;
    std::size_t view_offset = 0;
    if (view.contains("byteOffset") && !read_json_size(view["byteOffset"], view_offset)) return false;
    std::size_t view_length = 0;
    if (view.contains("byteLength") && !read_json_size(view["byteLength"], view_length)) return false;
    std::size_t acc_offset = 0;
    if (acc.contains("byteOffset") && !read_json_size(acc["byteOffset"], acc_offset)) return false;
    const std::size_t elem_size = static_cast<std::size_t>(comps) * comp_size;
    std::size_t raw_stride = elem_size;
    if (view.contains("byteStride") && !read_json_size(view["byteStride"], raw_stride)) return false;
    const std::size_t stride = std::max(raw_stride, elem_size);

    if (view_offset > bin_size || view_length > bin_size - view_offset) return false;
    if (acc_offset > view_length) return false;
    const std::size_t total_offset = view_offset + acc_offset;
    const std::size_t remaining = view_length - acc_offset;
    if (count > 0 && (elem_size > remaining || (count - 1) > (remaining - elem_size) / stride)) return false;

    out.base = bin_ptr + total_offset;
    out.available = remaining;
    out.count = count;
    out.stride = stride;
    out.component_type = comp_type;
    out.components = comps;
    out.normalized = acc.contains("normalized") && acc["normalized"].is_boolean() && acc["normalized"].get<bool>();
    return true;
}

float read_accessor_scalar_float(const GlbAccessorView& view, std::size_t index, int comp) {
    const std::uint8_t* ptr = view.base + index * view.stride +
        static_cast<std::size_t>(comp) * gltf_component_size(view.component_type);
    switch (view.component_type) {
    case 5126: return read_unaligned<float>(ptr);
    case 5121: return view.normalized ? static_cast<float>(ptr[0]) / 255.f : static_cast<float>(ptr[0]);
    case 5120: {
        const auto v = static_cast<std::int8_t>(ptr[0]);
        return view.normalized ? std::max(-1.f, static_cast<float>(v) / 127.f) : static_cast<float>(v);
    }
    case 5123: {
        const auto v = read_unaligned<std::uint16_t>(ptr);
        return view.normalized ? static_cast<float>(v) / 65535.f : static_cast<float>(v);
    }
    case 5122: {
        const auto v = read_unaligned<std::int16_t>(ptr);
        return view.normalized ? std::max(-1.f, static_cast<float>(v) / 32767.f) : static_cast<float>(v);
    }
    case 5125: return static_cast<float>(read_unaligned<std::uint32_t>(ptr));
    default: return 0.f;
    }
}

std::uint32_t read_accessor_index(const GlbAccessorView& view, std::size_t index) {
    const std::uint8_t* ptr = view.base + index * view.stride;
    switch (view.component_type) {
    case 5121: return ptr[0];
    case 5123: return read_unaligned<std::uint16_t>(ptr);
    case 5125: return read_unaligned<std::uint32_t>(ptr);
    default: return 0;
    }
}

Matrix4 gltf_node_matrix(const nlohmann::json& node) {
    if (!node.is_object()) return identity_matrix;
    if (node.contains("matrix") && node["matrix"].is_array() && node["matrix"].size() == 16) {
        Matrix4 m = identity_matrix;
        bool ok = true;
        for (std::size_t i = 0; i < 16; ++i) {
            if (!read_json_double(node["matrix"][i], m[i])) {
                ok = false;
                break;
            }
        }
        return ok ? m : identity_matrix;
    }
    double tx = 0, ty = 0, tz = 0;
    if (node.contains("translation") && node["translation"].is_array() && node["translation"].size() == 3) {
        double v0 = 0, v1 = 0, v2 = 0;
        if (read_json_double(node["translation"][0], v0) &&
                read_json_double(node["translation"][1], v1) &&
                read_json_double(node["translation"][2], v2)) {
            tx = v0;
            ty = v1;
            tz = v2;
        }
    }
    double sx = 1, sy = 1, sz = 1;
    if (node.contains("scale") && node["scale"].is_array() && node["scale"].size() == 3) {
        double v0 = 1, v1 = 1, v2 = 1;
        if (read_json_double(node["scale"][0], v0) &&
                read_json_double(node["scale"][1], v1) &&
                read_json_double(node["scale"][2], v2)) {
            sx = v0;
            sy = v1;
            sz = v2;
        }
    }
    double qx = 0, qy = 0, qz = 0, qw = 1;
    if (node.contains("rotation") && node["rotation"].is_array() && node["rotation"].size() == 4) {
        double v0 = 0, v1 = 0, v2 = 0, v3 = 1;
        if (read_json_double(node["rotation"][0], v0) &&
                read_json_double(node["rotation"][1], v1) &&
                read_json_double(node["rotation"][2], v2) &&
                read_json_double(node["rotation"][3], v3)) {
            qx = v0;
            qy = v1;
            qz = v2;
            qw = v3;
        }
    }
    const double xx = qx * qx, yy = qy * qy, zz = qz * qz;
    const double xy = qx * qy, xz = qx * qz, yz = qy * qz;
    const double wx = qw * qx, wy = qw * qy, wz = qw * qz;
    return {
        (1.0 - 2.0 * (yy + zz)) * sx, (2.0 * (xy + wz)) * sx, (2.0 * (xz - wy)) * sx, 0.0,
        (2.0 * (xy - wz)) * sy, (1.0 - 2.0 * (xx + zz)) * sy, (2.0 * (yz + wx)) * sy, 0.0,
        (2.0 * (xz + wy)) * sz, (2.0 * (yz - wx)) * sz, (1.0 - 2.0 * (xx + yy)) * sz, 0.0,
        tx, ty, tz, 1.0
    };
}

Vec3 transform_point(const Matrix4& m, const Vec3& p) {
    return {
        m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12],
        m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
        m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]
    };
}

struct GlbBudget {
    static constexpr std::size_t max_visits = 4096;
    static constexpr std::size_t max_vertices = 4u * 1024u * 1024u;
    static constexpr std::size_t max_indices = 12u * 1024u * 1024u;
    std::size_t visits = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
};

void collect_glb_node(const nlohmann::json& doc, const std::uint8_t* bin_ptr, std::size_t bin_size,
        std::size_t node_idx, const Matrix4& parent_world, std::vector<GlbMeshPart>& parts, Aabb& out_bounds,
        std::vector<bool>& visiting, GlbBudget& budget, std::size_t depth = 0) {
    constexpr std::size_t max_glb_depth = 128;
    if (depth > max_glb_depth || budget.visits >= GlbBudget::max_visits ||
            !doc.contains("nodes") || !doc["nodes"].is_array() ||
            node_idx >= doc["nodes"].size() || node_idx >= visiting.size() || visiting[node_idx])
        return;
    ++budget.visits;
    struct VisitingGuard {
        std::vector<bool>& flags;
        std::size_t idx;
        ~VisitingGuard() { flags[idx] = false; }
    };
    visiting[node_idx] = true;
    const VisitingGuard visiting_guard{visiting, node_idx};

    const auto& node = doc["nodes"][node_idx];
    if (!node.is_object()) return;
    const Matrix4 world = matrix_product(parent_world, gltf_node_matrix(node));

    if (node.contains("mesh") && doc.contains("meshes") && doc["meshes"].is_array()) {
        std::size_t mesh_idx = 0;
        if (read_json_size(node["mesh"], mesh_idx) && mesh_idx < doc["meshes"].size()) {
            const auto& mesh_json = doc["meshes"][mesh_idx];
            if (mesh_json.is_object() && mesh_json.contains("primitives") && mesh_json["primitives"].is_array()) {
                for (const auto& prim : mesh_json["primitives"]) {
                    if (!prim.is_object()) continue;
                    int mode = 4;
                    if (prim.contains("mode") && !read_json_int(prim["mode"], mode)) continue;
                    if (mode != 4) continue;
                    if (!prim.contains("attributes") || !prim["attributes"].is_object()) continue;
                    const auto& attrs = prim["attributes"];
                    if (!attrs.contains("POSITION")) continue;
                    std::size_t pos_acc = 0;
                    GlbAccessorView pos_view;
                    if (!read_json_size(attrs["POSITION"], pos_acc) ||
                            !make_accessor_view(doc, bin_ptr, bin_size, pos_acc, pos_view) ||
                            pos_view.components < 3 || pos_view.count == 0 ||
                            pos_view.count > GlbBudget::max_vertices - budget.vertices)
                        continue;
                    budget.vertices += pos_view.count;

                    GlbAccessorView norm_view;
                    std::size_t norm_acc = 0;
                    const bool has_norm = attrs.contains("NORMAL") && read_json_size(attrs["NORMAL"], norm_acc) &&
                        make_accessor_view(doc, bin_ptr, bin_size, norm_acc, norm_view) &&
                        norm_view.components >= 3 && norm_view.count == pos_view.count;

                    GlbAccessorView col_view;
                    std::size_t col_acc = 0;
                    const bool has_col = attrs.contains("COLOR_0") && read_json_size(attrs["COLOR_0"], col_acc) &&
                        make_accessor_view(doc, bin_ptr, bin_size, col_acc, col_view) &&
                        col_view.components >= 3 && col_view.count == pos_view.count;

                    GlbMeshPart part;
                    part.node_matrix = world;
                    if (prim.contains("material") && doc.contains("materials") && doc["materials"].is_array()) {
                        std::size_t mat_idx = 0;
                        if (read_json_size(prim["material"], mat_idx) && mat_idx < doc["materials"].size()) {
                            const auto& mat = doc["materials"][mat_idx];
                            if (mat.is_object() && mat.contains("pbrMetallicRoughness") &&
                                    mat["pbrMetallicRoughness"].is_object() &&
                                    mat["pbrMetallicRoughness"].contains("baseColorFactor") &&
                                    mat["pbrMetallicRoughness"]["baseColorFactor"].is_array() &&
                                    mat["pbrMetallicRoughness"]["baseColorFactor"].size() == 4) {
                                const auto& bcf = mat["pbrMetallicRoughness"]["baseColorFactor"];
                                std::array<float, 4> parsed_color{1.f, 1.f, 1.f, 1.f};
                                bool color_ok = true;
                                for (std::size_t c = 0; c < 4; ++c) {
                                    double ch = 1.0;
                                    if (!read_json_double(bcf[c], ch)) {
                                        color_ok = false;
                                        break;
                                    }
                                    parsed_color[c] = static_cast<float>(ch);
                                }
                                if (color_ok) part.base_color = parsed_color;
                            }
                        }
                    }

                    part.mesh.vertices.resize(pos_view.count);
                    for (std::size_t i = 0; i < pos_view.count; ++i) {
                        auto& v = part.mesh.vertices[i];
                        v.position[0] = read_accessor_scalar_float(pos_view, i, 0);
                        v.position[1] = read_accessor_scalar_float(pos_view, i, 1);
                        v.position[2] = read_accessor_scalar_float(pos_view, i, 2);
                        if (has_norm) {
                            v.normal[0] = read_accessor_scalar_float(norm_view, i, 0);
                            v.normal[1] = read_accessor_scalar_float(norm_view, i, 1);
                            v.normal[2] = read_accessor_scalar_float(norm_view, i, 2);
                        } else {
                            v.normal[0] = 0.f;
                            v.normal[1] = 1.f;
                            v.normal[2] = 0.f;
                        }
                        if (has_col) {
                            v.color[0] = read_accessor_scalar_float(col_view, i, 0);
                            v.color[1] = read_accessor_scalar_float(col_view, i, 1);
                            v.color[2] = read_accessor_scalar_float(col_view, i, 2);
                            v.color[3] = col_view.components >= 4 ? read_accessor_scalar_float(col_view, i, 3) : 1.f;
                        } else {
                            v.color[0] = v.color[1] = v.color[2] = v.color[3] = 1.f;
                        }
                    }

                    if (prim.contains("indices")) {
                        std::size_t idx_acc = 0;
                        GlbAccessorView idx_view;
                        if (read_json_size(prim["indices"], idx_acc) &&
                                make_accessor_view(doc, bin_ptr, bin_size, idx_acc, idx_view) &&
                                idx_view.components == 1 &&
                                idx_view.count <= GlbBudget::max_indices - budget.indices) {
                            budget.indices += idx_view.count;
                            const std::size_t tri_count = (idx_view.count / 3) * 3;
                            part.mesh.indices.reserve(tri_count);
                            const auto vcount = part.mesh.vertices.size();
                            for (std::size_t i = 0; i < tri_count; i += 3) {
                                const auto i0 = read_accessor_index(idx_view, i);
                                const auto i1 = read_accessor_index(idx_view, i + 1);
                                const auto i2 = read_accessor_index(idx_view, i + 2);
                                if (i0 < vcount && i1 < vcount && i2 < vcount) {
                                    part.mesh.indices.push_back(i0);
                                    part.mesh.indices.push_back(i1);
                                    part.mesh.indices.push_back(i2);
                                }
                            }
                        }
                    } else if (pos_view.count <= GlbBudget::max_indices - budget.indices) {
                        budget.indices += pos_view.count;
                        part.mesh.indices.reserve(pos_view.count);
                        for (std::size_t i = 0; i < pos_view.count; ++i)
                            part.mesh.indices.push_back(static_cast<std::uint32_t>(i));
                    }

                    finalize_mesh_normals(part.mesh, has_norm, false);
                    for (const auto& v : part.mesh.vertices) {
                        out_bounds.expand(transform_point(world, {v.position[0], v.position[1], v.position[2]}));
                    }
                    if (!part.mesh.indices.empty()) parts.push_back(std::move(part));
                }
            }
        }
    }

    if (node.contains("children") && node["children"].is_array()) {
        for (const auto& child : node["children"]) {
            if (budget.visits >= GlbBudget::max_visits) break;
            std::size_t child_idx = 0;
            if (read_json_size(child, child_idx))
                collect_glb_node(doc, bin_ptr, bin_size, child_idx, world, parts, out_bounds, visiting, budget,
                    depth + 1);
        }
    }
}

// Compact 5x7 ASCII glyph rows (each uint8_t holds 5 bits MSB-to-LSB for one row).
std::array<std::uint8_t, 7> glyph_5x7(char raw_ch) {
    const unsigned char c = static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(raw_ch)));
    switch (c) {
    case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
    case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
    case 'D': return {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
    case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
    case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
    case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
    case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case 'J': return {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C};
    case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
    case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
    case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
    case 'N': return {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11};
    case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
    case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
    case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
    case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
    case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
    case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
    case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
    case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
    case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
    case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
    case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
    case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case '2': return {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F};
    case '3': return {0x1F, 0x02, 0x04, 0x06, 0x01, 0x11, 0x0E};
    case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
    case '5': return {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
    case '6': return {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E};
    case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
    case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
    case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C};
    case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
    case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
    case '_': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F};
    case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
    case ',': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x08};
    case ':': return {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00};
    case '/': return {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
    case '!': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
    case '=': return {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00};
    case ' ': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    default: return {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04};
    }
}

} // namespace

void Aabb::expand(const Vec3& point) {
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) return;
    if (!valid) {
        min = point;
        max = point;
        valid = true;
        return;
    }
    min.x = std::min(min.x, point.x);
    min.y = std::min(min.y, point.y);
    min.z = std::min(min.z, point.z);
    max.x = std::max(max.x, point.x);
    max.y = std::max(max.y, point.y);
    max.z = std::max(max.z, point.z);
}

void Aabb::expand_box(const Aabb& other) {
    if (!other.valid) return;
    expand(other.min);
    expand(other.max);
}

void Aabb::pad_min_half_extent(double min_half) {
    if (!valid) {
        min = {-min_half, -min_half, -min_half};
        max = {min_half, min_half, min_half};
        valid = true;
        return;
    }
    const auto pad = [min_half](double& lo, double& hi) {
        const double center = 0.5 * (lo + hi);
        const double half = std::max(0.5 * (hi - lo), min_half);
        lo = center - half;
        hi = center + half;
    };
    pad(min.x, max.x);
    pad(min.y, max.y);
    pad(min.z, max.z);
}

CpuMesh build_unit_cube_mesh() {
    struct Face {
        Vec3 normal, tangent, bitangent;
    };
    const Face faces[] = {
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}}, {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}}, {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
    };
    const double corners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    CpuMesh mesh;
    for (const auto& [n, t, b] : faces) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& corner : corners) {
            const auto at = [&corner](double normal, double tangent, double bitangent) {
                return static_cast<float>((normal + corner[0] * tangent + corner[1] * bitangent) / 2);
            };
            mesh.vertices.push_back({
                {at(n.x, t.x, b.x), at(n.y, t.y, b.y), at(n.z, t.z, b.z)},
                {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)},
                {1.f, 1.f, 1.f, 1.f}
            });
        }
        for (const std::uint32_t index : {0u, 1u, 2u, 0u, 2u, 3u}) mesh.indices.push_back(base + index);
    }
    mesh.bounds = {{-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}, true};
    return mesh;
}

CpuMesh build_icosphere_mesh(int subdivisions, bool flat_shading) {
    const int detail = std::max(0, std::min(5, subdivisions));
    const float t = static_cast<float>((1.0 + std::sqrt(5.0)) * 0.5);
    std::vector<Float3> pos = {
        normalize_f({-1, t, 0}), normalize_f({1, t, 0}), normalize_f({-1, -t, 0}), normalize_f({1, -t, 0}),
        normalize_f({0, -1, t}), normalize_f({0, 1, t}), normalize_f({0, -1, -t}), normalize_f({0, 1, -t}),
        normalize_f({t, 0, -1}), normalize_f({t, 0, 1}), normalize_f({-t, 0, -1}), normalize_f({-t, 0, 1}),
    };
    std::vector<std::uint32_t> indices = {
        0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11,
        1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8,
        3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9,
        4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1
    };

    for (int step = 0; step < detail; ++step) {
        std::map<std::uint64_t, std::uint32_t> midpoint_cache;
        const auto midpoint = [&](std::uint32_t a, std::uint32_t b) {
            const std::uint32_t lo = std::min(a, b), hi = std::max(a, b);
            const std::uint64_t key = (static_cast<std::uint64_t>(lo) << 32) | hi;
            const auto found = midpoint_cache.find(key);
            if (found != midpoint_cache.end()) return found->second;
            const Float3 mid = normalize_f((pos[a] + pos[b]) * 0.5f);
            const auto idx = static_cast<std::uint32_t>(pos.size());
            pos.push_back(mid);
            midpoint_cache.emplace(key, idx);
            return idx;
        };
        std::vector<std::uint32_t> next_indices;
        next_indices.reserve(indices.size() * 4);
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            const auto i0 = indices[i], i1 = indices[i + 1], i2 = indices[i + 2];
            const auto a = midpoint(i0, i1), b = midpoint(i1, i2), c = midpoint(i2, i0);
            next_indices.insert(next_indices.end(), {i0, a, c, i1, b, a, i2, c, b, a, b, c});
        }
        indices = std::move(next_indices);
    }

    CpuMesh mesh;
    mesh.vertices.reserve(pos.size());
    for (const auto& p : pos) {
        mesh.vertices.push_back({{p.x, p.y, p.z}, {p.x, p.y, p.z}, {1.f, 1.f, 1.f, 1.f}});
    }
    mesh.indices = std::move(indices);
    finalize_mesh_normals(mesh, !flat_shading, flat_shading);
    return mesh;
}

CpuMesh build_cylinder_mesh(int radial_segments, bool flat_shading) {
    const int segs = std::max(3, std::min(128, radial_segments));
    CpuMesh mesh;
    // Side ring vertices: top (y = +0.5) and bottom (y = -0.5) with duplicate seam vertex for smooth wrapping.
    const std::uint32_t side_base = 0;
    for (int i = 0; i <= segs; ++i) {
        const double angle = 2.0 * pi * static_cast<double>(i) / segs;
        const float x = static_cast<float>(std::sin(angle));
        const float z = static_cast<float>(std::cos(angle));
        mesh.vertices.push_back({{x, 0.5f, z}, {x, 0.f, z}, {1.f, 1.f, 1.f, 1.f}});
        mesh.vertices.push_back({{x, -0.5f, z}, {x, 0.f, z}, {1.f, 1.f, 1.f, 1.f}});
    }
    for (int i = 0; i < segs; ++i) {
        const std::uint32_t top0 = side_base + static_cast<std::uint32_t>(i * 2);
        const std::uint32_t bot0 = top0 + 1;
        const std::uint32_t top1 = top0 + 2;
        const std::uint32_t bot1 = top0 + 3;
        mesh.indices.insert(mesh.indices.end(), {top0, bot0, bot1, top0, bot1, top1});
    }

    // Top cap (y = +0.5, normal +Y).
    const auto top_center = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{0.f, 0.5f, 0.f}, {0.f, 1.f, 0.f}, {1.f, 1.f, 1.f, 1.f}});
    const auto top_ring = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int i = 0; i <= segs; ++i) {
        const double angle = 2.0 * pi * static_cast<double>(i) / segs;
        mesh.vertices.push_back({
            {static_cast<float>(std::sin(angle)), 0.5f, static_cast<float>(std::cos(angle))},
            {0.f, 1.f, 0.f},
            {1.f, 1.f, 1.f, 1.f}
        });
    }
    for (int i = 0; i < segs; ++i) {
        mesh.indices.insert(mesh.indices.end(),
            {top_center, top_ring + static_cast<std::uint32_t>(i), top_ring + static_cast<std::uint32_t>(i + 1)});
    }

    // Bottom cap (y = -0.5, normal -Y).
    const auto bot_center = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{0.f, -0.5f, 0.f}, {0.f, -1.f, 0.f}, {1.f, 1.f, 1.f, 1.f}});
    const auto bot_ring = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int i = 0; i <= segs; ++i) {
        const double angle = 2.0 * pi * static_cast<double>(i) / segs;
        mesh.vertices.push_back({
            {static_cast<float>(std::sin(angle)), -0.5f, static_cast<float>(std::cos(angle))},
            {0.f, -1.f, 0.f},
            {1.f, 1.f, 1.f, 1.f}
        });
    }
    for (int i = 0; i < segs; ++i) {
        mesh.indices.insert(mesh.indices.end(),
            {bot_center, bot_ring + static_cast<std::uint32_t>(i + 1), bot_ring + static_cast<std::uint32_t>(i)});
    }

    finalize_mesh_normals(mesh, !flat_shading, flat_shading);
    return mesh;
}

CpuMesh build_user_mesh(const Blob& vertices, const Blob& faces, const Blob* normals, const Blob* colors,
        bool flat_shading) {
    CpuMesh mesh;
    const auto pos = read_floats(vertices);
    const std::size_t vert_count = pos.size() / 3;
    if (vert_count == 0 || faces.empty()) return mesh;

    std::vector<std::uint32_t> raw_indices;
    if (faces.dtype == BlobDType::UInt32) {
        const std::size_t count = faces.byte_size() / sizeof(std::uint32_t);
        raw_indices.resize(count);
        std::memcpy(raw_indices.data(), faces.bytes(), count * sizeof(std::uint32_t));
    } else if (faces.dtype == BlobDType::UInt16) {
        const std::size_t count = faces.byte_size() / sizeof(std::uint16_t);
        raw_indices.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
            raw_indices.push_back(read_unaligned<std::uint16_t>(faces.bytes() + i * 2));
    } else {
        return mesh;
    }

    mesh.indices.reserve(raw_indices.size());
    for (std::size_t i = 0; i + 2 < raw_indices.size(); i += 3) {
        const auto a = raw_indices[i], b = raw_indices[i + 1], c = raw_indices[i + 2];
        if (a < vert_count && b < vert_count && c < vert_count) {
            mesh.indices.push_back(a);
            mesh.indices.push_back(b);
            mesh.indices.push_back(c);
        }
    }
    if (mesh.indices.empty()) return mesh;

    std::vector<float> norm_floats;
    bool has_normals = false;
    if (normals && !normals->empty()) {
        norm_floats = read_floats(*normals);
        has_normals = norm_floats.size() >= vert_count * 3;
    }

    const auto col_vec = colors ? read_color_array(*colors, vert_count) : std::vector<std::array<float, 4>>{};
    const bool has_colors = col_vec.size() == vert_count;

    mesh.vertices.resize(vert_count);
    for (std::size_t i = 0; i < vert_count; ++i) {
        auto& v = mesh.vertices[i];
        v.position[0] = pos[i * 3];
        v.position[1] = pos[i * 3 + 1];
        v.position[2] = pos[i * 3 + 2];
        if (has_normals) {
            const Float3 n = normalize_f({norm_floats[i * 3], norm_floats[i * 3 + 1], norm_floats[i * 3 + 2]});
            v.normal[0] = n.x;
            v.normal[1] = n.y;
            v.normal[2] = n.z;
        } else {
            v.normal[0] = 0.f;
            v.normal[1] = 1.f;
            v.normal[2] = 0.f;
        }
        if (has_colors) {
            v.color[0] = col_vec[i][0];
            v.color[1] = col_vec[i][1];
            v.color[2] = col_vec[i][2];
            v.color[3] = col_vec[i][3];
        } else {
            v.color[0] = v.color[1] = v.color[2] = v.color[3] = 1.f;
        }
    }

    finalize_mesh_normals(mesh, has_normals, flat_shading);
    return mesh;
}

std::vector<LineVertex> build_wireframe_lines(const CpuMesh& mesh) {
    std::vector<LineVertex> lines;
    lines.reserve(mesh.indices.size() * 2);
    const std::array<float, 4> white{1.f, 1.f, 1.f, 1.f};
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto i0 = mesh.indices[i], i1 = mesh.indices[i + 1], i2 = mesh.indices[i + 2];
        if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) continue;
        const auto& a = mesh.vertices[i0].position;
        const auto& b = mesh.vertices[i1].position;
        const auto& c = mesh.vertices[i2].position;
        const Float3 pa{a[0], a[1], a[2]}, pb{b[0], b[1], b[2]}, pc{c[0], c[1], c[2]};
        push_line(lines, pa, pb, white);
        push_line(lines, pb, pc, white);
        push_line(lines, pc, pa, white);
    }
    return lines;
}

std::vector<LineVertex> build_line_segments(const Blob& points, const Blob* colors,
        const std::array<float, 4>& fallback_color, Aabb& out_bounds) {
    out_bounds = {};
    const auto floats = read_floats(points);
    const std::size_t vert_count = floats.size() / 3;
    const std::size_t seg_verts = (vert_count / 2) * 2;
    if (seg_verts < 2) return {};

    const auto per_vert_colors = colors ? read_color_array(*colors, seg_verts) : std::vector<std::array<float, 4>>{};
    const bool has_colors = per_vert_colors.size() == seg_verts;
    std::vector<LineVertex> lines;
    lines.reserve(seg_verts);
    for (std::size_t i = 0; i < seg_verts; ++i) {
        const float x = floats[i * 3], y = floats[i * 3 + 1], z = floats[i * 3 + 2];
        out_bounds.expand({x, y, z});
        const auto& c = has_colors ? per_vert_colors[i] : fallback_color;
        lines.push_back({{x, y, z}, {c[0], c[1], c[2], c[3]}});
    }
    out_bounds.pad_min_half_extent(0.01);
    return lines;
}

std::vector<LineVertex> build_catmull_rom_lines(const Blob& points, std::string_view curve_type, double tension,
        bool closed, int segments, const std::array<float, 4>& color, Aabb& out_bounds) {
    out_bounds = {};
    const auto floats = read_floats(points);
    const std::size_t count = floats.size() / 3;
    if (count < 2) return {};
    std::vector<Float3> pts;
    pts.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const Float3 p{floats[i * 3], floats[i * 3 + 1], floats[i * 3 + 2]};
        pts.push_back(p);
        out_bounds.expand({p.x, p.y, p.z});
    }
    const double alpha = (curve_type == "chordal") ? 1.0 :
        (curve_type == "catmullrom" ? 0.0 : 0.5);
    const int steps = std::max(4, std::min(1024, segments));
    const std::size_t span_count = closed ? count : count - 1;
    std::vector<Float3> sampled;
    sampled.reserve(static_cast<std::size_t>(steps) + 1);
    for (int s = 0; s <= steps; ++s) {
        const double u = static_cast<double>(s) / steps * static_cast<double>(span_count);
        const std::size_t seg = std::min(span_count - 1, static_cast<std::size_t>(std::floor(u)));
        const float local_t = static_cast<float>(u - static_cast<double>(seg));
        const auto get_pt = [&](std::ptrdiff_t idx) -> Float3 {
            if (closed) {
                const auto wrapped = ((idx % static_cast<std::ptrdiff_t>(count)) +
                    static_cast<std::ptrdiff_t>(count)) % static_cast<std::ptrdiff_t>(count);
                return pts[static_cast<std::size_t>(wrapped)];
            }
            if (idx < 0) return pts[0] + (pts[0] - pts[1]);
            if (idx >= static_cast<std::ptrdiff_t>(count)) return pts[count - 1] + (pts[count - 1] - pts[count - 2]);
            return pts[static_cast<std::size_t>(idx)];
        };
        const std::ptrdiff_t i1 = static_cast<std::ptrdiff_t>(seg);
        const Float3 p = eval_catmull_rom_segment(get_pt(i1 - 1), get_pt(i1), get_pt(i1 + 1), get_pt(i1 + 2),
            local_t, alpha, tension);
        sampled.push_back(p);
        out_bounds.expand({p.x, p.y, p.z});
    }
    std::vector<LineVertex> lines;
    for (std::size_t i = 0; i + 1 < sampled.size(); ++i) push_line(lines, sampled[i], sampled[i + 1], color);
    out_bounds.pad_min_half_extent(0.01);
    return lines;
}

std::vector<LineVertex> build_cubic_bezier_lines(const Blob& points, const Blob& control_points, int segments,
        const std::array<float, 4>& color, Aabb& out_bounds) {
    out_bounds = {};
    const auto p_floats = read_floats(points);
    const auto c_floats = read_floats(control_points);
    const std::size_t num_pts = p_floats.size() / 3;
    const std::size_t num_ctrl = c_floats.size() / 3;
    if (num_pts < 2) return {};

    const int steps = std::max(4, std::min(512, segments));
    std::vector<LineVertex> lines;
    for (std::size_t i = 0; i + 1 < num_pts && (i * 2 + 1) < num_ctrl; ++i) {
        const Float3 p0{p_floats[i * 3], p_floats[i * 3 + 1], p_floats[i * 3 + 2]};
        const Float3 c0{c_floats[i * 6], c_floats[i * 6 + 1], c_floats[i * 6 + 2]};
        const Float3 c1{c_floats[i * 6 + 3], c_floats[i * 6 + 4], c_floats[i * 6 + 5]};
        const Float3 p1{p_floats[(i + 1) * 3], p_floats[(i + 1) * 3 + 1], p_floats[(i + 1) * 3 + 2]};
        Float3 prev = p0;
        out_bounds.expand({prev.x, prev.y, prev.z});
        for (int s = 1; s <= steps; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(steps);
            const float u = 1.f - t;
            const Float3 cur = p0 * (u * u * u) + c0 * (3.f * u * u * t) + c1 * (3.f * u * t * t) + p1 * (t * t * t);
            out_bounds.expand({cur.x, cur.y, cur.z});
            push_line(lines, prev, cur, color);
            prev = cur;
        }
    }
    out_bounds.pad_min_half_extent(0.01);
    return lines;
}

std::vector<LineVertex> build_frame_axes_lines(double axes_length) {
    const float len = static_cast<float>(std::max(0.005, axes_length));
    std::vector<LineVertex> lines;
    push_line(lines, {0.f, 0.f, 0.f}, {len, 0.f, 0.f}, {1.f, 0.2f, 0.2f, 1.f});
    push_line(lines, {0.f, 0.f, 0.f}, {0.f, len, 0.f}, {0.2f, 0.9f, 0.2f, 1.f});
    push_line(lines, {0.f, 0.f, 0.f}, {0.f, 0.f, len}, {0.2f, 0.5f, 1.f, 1.f});
    return lines;
}

std::vector<LineVertex> build_grid_lines(double width, double height, std::string_view plane,
        const std::array<float, 4>& cell_color, double cell_size, const std::array<float, 4>& section_color,
        double section_size, Aabb& out_bounds) {
    out_bounds = {};
    const double hw = std::max(0.05, width) * 0.5;
    const double hh = std::max(0.05, height) * 0.5;
    const double step = std::max(0.02, cell_size);
    const double major = std::max(step, section_size);

    const auto map_pt = [plane](double u, double v) -> Float3 {
        if (plane == "xz") return {static_cast<float>(u), 0.f, static_cast<float>(v)};
        if (plane == "yz") return {0.f, static_cast<float>(u), static_cast<float>(v)};
        return {static_cast<float>(u), static_cast<float>(v), 0.f};
    };

    const int max_lines = 400;
    const int nu = std::min(max_lines, std::max(1, static_cast<int>(std::floor(hw / step))));
    const int nv = std::min(max_lines, std::max(1, static_cast<int>(std::floor(hh / step))));
    const auto is_major = [major](double coord) {
        const double ratio = std::abs(coord) / major;
        return std::abs(ratio - std::round(ratio)) < 1e-4;
    };

    std::vector<LineVertex> lines;
    lines.reserve(static_cast<std::size_t>(nu + nv + 2) * 4);
    for (int i = -nu; i <= nu; ++i) {
        const double u = static_cast<double>(i) * step;
        if (std::abs(u) > hw + 1e-6) continue;
        const auto a = map_pt(u, -hh), b = map_pt(u, hh);
        out_bounds.expand({a.x, a.y, a.z});
        out_bounds.expand({b.x, b.y, b.z});
        push_line(lines, a, b, is_major(u) ? section_color : cell_color);
    }
    for (int j = -nv; j <= nv; ++j) {
        const double v = static_cast<double>(j) * step;
        if (std::abs(v) > hh + 1e-6) continue;
        const auto a = map_pt(-hw, v), b = map_pt(hw, v);
        out_bounds.expand({a.x, a.y, a.z});
        out_bounds.expand({b.x, b.y, b.z});
        push_line(lines, a, b, is_major(v) ? section_color : cell_color);
    }
    out_bounds.pad_min_half_extent(0.01);
    return lines;
}

std::vector<LineVertex> build_camera_frustum_lines(double fov_radians, double aspect, double scale,
        const std::array<float, 4>& color, Aabb& out_bounds) {
    out_bounds = {};
    const double clamped_fov = std::max(0.05, std::min(3.0, fov_radians));
    const double clamped_aspect = std::max(0.1, aspect);
    const double clamped_scale = std::max(0.01, scale);
    const float half_h = static_cast<float>(std::tan(clamped_fov * 0.5) * clamped_scale);
    const float half_w = half_h * static_cast<float>(clamped_aspect);
    const float z = -static_cast<float>(clamped_scale);

    const Float3 apex{0.f, 0.f, 0.f};
    const Float3 tl{-half_w, half_h, z}, tr{half_w, half_h, z}, br{half_w, -half_h, z}, bl{-half_w, -half_h, z};
    for (const auto& p : {apex, tl, tr, br, bl}) out_bounds.expand({p.x, p.y, p.z});
    out_bounds.pad_min_half_extent(0.01);

    std::vector<LineVertex> lines;
    for (const auto& c : {tl, tr, br, bl}) push_line(lines, apex, c, color);
    push_line(lines, tl, tr, color);
    push_line(lines, tr, br, color);
    push_line(lines, br, bl, color);
    push_line(lines, bl, tl, color);
    return lines;
}

std::vector<PointInstance> build_point_cloud_instances(const Blob& points, const Blob* colors,
        const std::array<float, 4>& fallback_color, Aabb& out_bounds) {
    out_bounds = {};
    const auto pos = read_floats(points);
    const std::size_t count = pos.size() / 3;
    if (count == 0) return {};
    const auto col_vec = colors ? read_color_array(*colors, count) : std::vector<std::array<float, 4>>{};
    const bool has_colors = col_vec.size() == count;

    std::vector<PointInstance> instances;
    instances.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const float x = pos[i * 3], y = pos[i * 3 + 1], z = pos[i * 3 + 2];
        out_bounds.expand({x, y, z});
        const auto& c = has_colors ? col_vec[i] : fallback_color;
        instances.push_back({{x, y, z}, {c[0], c[1], c[2], c[3]}});
    }
    out_bounds.pad_min_half_extent(0.02);
    return instances;
}

std::vector<SplatInstance> extract_gaussian_splats(const Blob& centers, const Blob& rgbs, const Blob& opacities,
        const Blob& covariances, Aabb& out_bounds) {
    out_bounds = {};
    const auto pos = read_floats(centers);
    const std::size_t count = pos.size() / 3;
    if (count == 0) return {};

    const auto col_vec = read_color_array(rgbs, count);
    const auto alpha_vec = read_floats(opacities);
    const auto cov_vec = read_floats(covariances);
    const std::size_t cov_stride = (cov_vec.size() >= count * 9) ? 9 :
        (cov_vec.size() >= count * 6 ? 6 : 0);

    std::vector<SplatInstance> splats;
    splats.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const float x = pos[i * 3], y = pos[i * 3 + 1], z = pos[i * 3 + 2];
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) continue;
        out_bounds.expand({x, y, z});
        float r = 1.f, g = 1.f, b = 1.f;
        if (i < col_vec.size()) {
            r = std::isfinite(col_vec[i][0]) ? col_vec[i][0] : 1.f;
            g = std::isfinite(col_vec[i][1]) ? col_vec[i][1] : 1.f;
            b = std::isfinite(col_vec[i][2]) ? col_vec[i][2] : 1.f;
        }
        float a = (i < alpha_vec.size()) ? alpha_vec[i] : 1.f;
        a = std::max(0.f, std::min(1.f, std::isfinite(a) ? a : 0.f));

        float sigma = 0.05f;
        if (cov_stride == 6) {
            const float d0 = std::isfinite(cov_vec[i * 6]) ? cov_vec[i * 6] : 0.f;
            const float d1 = std::isfinite(cov_vec[i * 6 + 3]) ? cov_vec[i * 6 + 3] : 0.f;
            const float d2 = std::isfinite(cov_vec[i * 6 + 5]) ? cov_vec[i * 6 + 5] : 0.f;
            const float diag_max = std::max(d0, std::max(d1, d2));
            sigma = std::sqrt(std::max(diag_max, 1e-6f));
        } else if (cov_stride == 9) {
            const float d0 = std::isfinite(cov_vec[i * 9]) ? cov_vec[i * 9] : 0.f;
            const float d1 = std::isfinite(cov_vec[i * 9 + 4]) ? cov_vec[i * 9 + 4] : 0.f;
            const float d2 = std::isfinite(cov_vec[i * 9 + 8]) ? cov_vec[i * 9 + 8] : 0.f;
            const float diag_max = std::max(d0, std::max(d1, d2));
            sigma = std::sqrt(std::max(diag_max, 1e-6f));
        }
        sigma = std::max(0.005f, std::min(50.f, std::isfinite(sigma) ? sigma : 0.05f));
        // Scale quad half-extent by ~2.5*sigma so Gaussian tails reach ~4% at edge.
        const float radius = sigma * 2.5f;
        splats.push_back({{x, y, z}, radius, {r, g, b, a}});
    }
    if (!splats.empty()) out_bounds.pad_min_half_extent(0.02);
    return splats;
}

std::vector<GlbMeshPart> parse_glb_v2(const Blob& blob, Aabb& out_bounds) {
    out_bounds = {};
    std::vector<GlbMeshPart> parts;
    if (blob.byte_size() < 20) return parts;
    const auto* data = blob.bytes();
    const std::size_t size = blob.byte_size();

    const std::uint32_t magic = read_unaligned<std::uint32_t>(data);
    const std::uint32_t version = read_unaligned<std::uint32_t>(data + 4);
    const std::uint32_t total_length = read_unaligned<std::uint32_t>(data + 8);
    if (magic != 0x46546C67u || version != 2u || total_length > size) return parts;

    std::string_view json_text;
    const std::uint8_t* bin_ptr = nullptr;
    std::size_t bin_size = 0;

    std::size_t offset = 12;
    while (offset + 8 <= total_length) {
        const std::uint32_t chunk_len = read_unaligned<std::uint32_t>(data + offset);
        const std::uint32_t chunk_type = read_unaligned<std::uint32_t>(data + offset + 4);
        offset += 8;
        if (chunk_len > total_length - offset) return parts;
        if (chunk_type == 0x4E4F534Au && json_text.empty()) {
            json_text = std::string_view(reinterpret_cast<const char*>(data + offset), chunk_len);
        } else if (chunk_type == 0x004E4942u && !bin_ptr) {
            bin_ptr = data + offset;
            bin_size = chunk_len;
        }
        offset += chunk_len;
    }
    if (json_text.empty()) return parts;

    constexpr int max_glb_json_depth = 64;
    const nlohmann::json::parser_callback_t depth_guard = [](int depth, nlohmann::json::parse_event_t, nlohmann::json&) {
        if (depth > max_glb_json_depth) throw std::runtime_error("GLB JSON nesting too deep");
        return true;
    };
    try {
        const auto doc = nlohmann::json::parse(json_text, depth_guard, false);
        if (doc.is_discarded() || !doc.is_object() || !doc.contains("nodes") || !doc["nodes"].is_array())
            return parts;

        std::vector<std::size_t> root_nodes;
        if (doc.contains("scenes") && doc["scenes"].is_array() && !doc["scenes"].empty()) {
            std::size_t scene_idx = 0;
            if (doc.contains("scene")) (void)read_json_size(doc["scene"], scene_idx);
            scene_idx = std::min<std::size_t>(scene_idx, doc["scenes"].size() - 1);
            const auto& scene = doc["scenes"][scene_idx];
            if (scene.is_object() && scene.contains("nodes") && scene["nodes"].is_array()) {
                for (const auto& n : scene["nodes"]) {
                    std::size_t idx = 0;
                    if (read_json_size(n, idx)) root_nodes.push_back(idx);
                }
            }
        }
        if (root_nodes.empty() && !doc["nodes"].empty()) {
            std::vector<bool> has_parent(doc["nodes"].size(), false);
            for (const auto& n : doc["nodes"]) {
                if (!n.is_object() || !n.contains("children") || !n["children"].is_array()) continue;
                for (const auto& c : n["children"]) {
                    std::size_t child_idx = 0;
                    if (read_json_size(c, child_idx) && child_idx < has_parent.size())
                        has_parent[child_idx] = true;
                }
            }
            for (std::size_t i = 0; i < doc["nodes"].size(); ++i)
                if (!has_parent[i]) root_nodes.push_back(i);
            if (root_nodes.empty()) root_nodes.push_back(0);
        }

        std::vector<bool> visiting(doc["nodes"].size(), false);
        GlbBudget budget;
        for (const std::size_t root : root_nodes) {
            if (budget.visits >= GlbBudget::max_visits) break;
            collect_glb_node(doc, bin_ptr, bin_size, root, identity_matrix, parts, out_bounds, visiting, budget);
        }
    } catch (const std::exception&) {
        parts.clear();
        out_bounds = {};
    }
    return parts;
}

DecodedImage rasterize_label_rgba8(std::string_view text) {
    if (text.empty()) text = " ";
    const std::size_t max_chars = 40;
    const std::size_t n = std::min(text.size(), max_chars);
    constexpr std::uint32_t scale = 2;
    constexpr std::uint32_t pad_x = 8;
    constexpr std::uint32_t pad_y = 6;
    constexpr std::uint32_t glyph_w = 5;
    constexpr std::uint32_t glyph_h = 7;
    constexpr std::uint32_t glyph_gap = 1;

    const std::uint32_t content_w = static_cast<std::uint32_t>(n * (glyph_w + glyph_gap) - glyph_gap) * scale;
    const std::uint32_t content_h = glyph_h * scale;
    DecodedImage img;
    img.width = content_w + pad_x * 2;
    img.height = content_h + pad_y * 2;
    img.rgba.resize(static_cast<std::size_t>(img.width) * img.height * 4);
    for (std::size_t i = 0; i < static_cast<std::size_t>(img.width) * img.height; ++i) {
        img.rgba[i * 4] = 20;
        img.rgba[i * 4 + 1] = 22;
        img.rgba[i * 4 + 2] = 26;
        img.rgba[i * 4 + 3] = 220;
    }

    for (std::size_t ch_idx = 0; ch_idx < n; ++ch_idx) {
        const auto rows = glyph_5x7(text[ch_idx]);
        const std::uint32_t origin_x = pad_x + static_cast<std::uint32_t>(ch_idx) * (glyph_w + glyph_gap) * scale;
        for (std::uint32_t row = 0; row < glyph_h; ++row) {
            for (std::uint32_t col = 0; col < glyph_w; ++col) {
                if (((rows[row] >> (4 - col)) & 1u) == 0) continue;
                for (std::uint32_t sy = 0; sy < scale; ++sy) {
                    for (std::uint32_t sx = 0; sx < scale; ++sx) {
                        const std::uint32_t px = origin_x + col * scale + sx;
                        const std::uint32_t py = pad_y + row * scale + sy;
                        const std::size_t idx = (static_cast<std::size_t>(py) * img.width + px) * 4;
                        img.rgba[idx] = 240;
                        img.rgba[idx + 1] = 240;
                        img.rgba[idx + 2] = 240;
                        img.rgba[idx + 3] = 255;
                    }
                }
            }
        }
    }
    return img;
}

} // namespace rmlui_visual
