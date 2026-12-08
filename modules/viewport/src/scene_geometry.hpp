#pragma once

#include <rmlui_visual/document.hpp>
#include <rmlui_visual/scene.hpp>

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace rmlui_visual {

struct MeshVertex {
    float position[3];
    float normal[3];
    float color[4];
};

struct LineVertex {
    float position[3];
    float color[4];
};

struct PointInstance {
    float position[3];
    float color[4];
};

struct SplatInstance {
    float position[3];
    float radius;
    float color[4];
};

struct QuadVertex {
    float position[3];
    float uv[2];
};

struct Aabb {
    Vec3 min{0, 0, 0};
    Vec3 max{0, 0, 0};
    bool valid = false;

    void expand(const Vec3& point);
    void expand_box(const Aabb& other);
    void pad_min_half_extent(double min_half);
};

struct CpuMesh {
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    Aabb bounds;
};

struct GlbMeshPart {
    Matrix4 node_matrix = identity_matrix;
    std::array<float, 4> base_color{1.f, 1.f, 1.f, 1.f};
    CpuMesh mesh;
};

struct DecodedImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

CpuMesh build_unit_cube_mesh();
CpuMesh build_icosphere_mesh(int subdivisions, bool flat_shading);
CpuMesh build_cylinder_mesh(int radial_segments, bool flat_shading);
CpuMesh build_user_mesh(const Blob& vertices, const Blob& faces, const Blob* normals, const Blob* colors,
    bool flat_shading);

std::vector<LineVertex> build_wireframe_lines(const CpuMesh& mesh);
std::vector<LineVertex> build_line_segments(const Blob& points, const Blob* colors,
    const std::array<float, 4>& fallback_color, Aabb& out_bounds);
std::vector<LineVertex> build_catmull_rom_lines(const Blob& points, std::string_view curve_type, double tension,
    bool closed, int segments, const std::array<float, 4>& color, Aabb& out_bounds);
std::vector<LineVertex> build_cubic_bezier_lines(const Blob& points, const Blob& control_points, int segments,
    const std::array<float, 4>& color, Aabb& out_bounds);
std::vector<LineVertex> build_frame_axes_lines(double axes_length);
std::vector<LineVertex> build_grid_lines(double width, double height, std::string_view plane,
    const std::array<float, 4>& cell_color, double cell_size, const std::array<float, 4>& section_color,
    double section_size, Aabb& out_bounds);
std::vector<LineVertex> build_camera_frustum_lines(double fov_radians, double aspect, double scale,
    const std::array<float, 4>& color, Aabb& out_bounds);

std::vector<PointInstance> build_point_cloud_instances(const Blob& points, const Blob* colors,
    const std::array<float, 4>& fallback_color, Aabb& out_bounds);
std::vector<SplatInstance> extract_gaussian_splats(const Blob& centers, const Blob& rgbs, const Blob& opacities,
    const Blob& covariances, Aabb& out_bounds);

std::vector<GlbMeshPart> parse_glb_v2(const Blob& blob, Aabb& out_bounds);
DecodedImage decode_image_rgba8(const Blob& blob);
DecodedImage rasterize_label_rgba8(std::string_view text);

} // namespace rmlui_visual
