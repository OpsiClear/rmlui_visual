#include <rmlui_visual/scene.hpp>

#include <cmath>
#include <string>
#include <variant>
#include <vector>

namespace rmlui_visual {

namespace {

constexpr double pi = 3.14159265358979323846;

double radians(double degrees) { return degrees * pi / 180; }

Matrix4 local_matrix(const EvaluatedView& view, std::string_view object) {
    const auto* value = view.get(object, object_transform_property);
    const auto* transform = value ? std::get_if<Transform>(value) : nullptr;
    return transform_matrix(transform ? *transform : Transform{});
}

}

Matrix4 transform_matrix(const Transform& transform) {
    const auto& degrees = transform.rotation_degrees;
    const double cx = std::cos(radians(degrees.x)), sx = std::sin(radians(degrees.x));
    const double cy = std::cos(radians(degrees.y)), sy = std::sin(radians(degrees.y));
    const double cz = std::cos(radians(degrees.z)), sz = std::sin(radians(degrees.z));
    // Rz * Ry * Rx, row by row.
    const double turn[3][3] = {{cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx},
        {sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx},
        {-sy, cy * sx, cy * cx}};
    const double scale[3] = {transform.scale.x, transform.scale.y, transform.scale.z};
    Matrix4 matrix = identity_matrix;
    for (int column = 0; column < 3; ++column)
        for (int row = 0; row < 3; ++row) matrix[column * 4 + row] = turn[row][column] * scale[column];
    matrix[12] = transform.translation.x;
    matrix[13] = transform.translation.y;
    matrix[14] = transform.translation.z;
    return matrix;
}

Matrix4 matrix_product(const Matrix4& a, const Matrix4& b) {
    Matrix4 product{};
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            for (int k = 0; k < 4; ++k) product[column * 4 + row] += a[k * 4 + row] * b[column * 4 + k];
    return product;
}

Matrix4 object_world_matrix(const EvaluatedView& view, std::string_view object) {
    const auto& document = view.document();
    if (!document.contains(object)) return identity_matrix;
    // The object and its ancestors, nearest first; document_max_depth bounds the chain.
    std::vector<std::string_view> chain;
    for (auto at = object; !at.empty(); at = document.parent(at)) chain.push_back(at);
    Matrix4 world = identity_matrix;
    for (auto at = chain.rbegin(); at != chain.rend(); ++at) world = matrix_product(world, local_matrix(view, *at));
    return world;
}

Matrix4 parent_world_matrix(const EvaluatedView& view, std::string_view object) {
    const auto& document = view.document();
    if (!document.contains(object)) return identity_matrix;
    const auto parent = document.parent(object);
    return parent.empty() ? identity_matrix : object_world_matrix(view, parent);
}

Matrix4 object_world_matrix(const Document& document, std::string_view object) {
    const EvaluatedView stored(document);
    return object_world_matrix(stored, object);
}

Matrix4 parent_world_matrix(const Document& document, std::string_view object) {
    const EvaluatedView stored(document);
    return parent_world_matrix(stored, object);
}

WorldMatrices::WorldMatrices(const EvaluatedView& view) : view_(view) {}

const Matrix4& WorldMatrices::world(std::string_view object) const {
    // The view's revision is never 0, so the first call starts from an empty cache.
    const auto revision = view_.revision();
    const auto& document = view_.document();
    if (revision != revision_) {
        // A clear keeps the buckets, so a frame that reads the same objects refills without rehashing. A table built
        // for a far larger document, such as one before a replace, is released instead.
        if (cache_.bucket_count() > 4 * document.size() + 1024) cache_ = {};
        else cache_.clear();
        revision_ = revision;
    }
    if (!document.contains(object)) return identity_matrix;
    // Up to the nearest cached ancestor, then down from it, so each object is computed once per revision.
    std::vector<std::string_view> missing;
    std::string key;
    const Matrix4* above = &identity_matrix;
    for (auto at = object; !at.empty(); at = document.parent(at)) {
        key.assign(at.data(), at.size());
        const auto found = cache_.find(key);
        if (found != cache_.end()) {
            above = &found->second;
            break;
        }
        missing.push_back(at);
    }
    for (auto at = missing.rbegin(); at != missing.rend(); ++at)
        above = &cache_.emplace(std::string(*at), matrix_product(*above, local_matrix(view_, *at))).first->second;
    return *above;
}

Matrix4 WorldMatrices::parent_world(std::string_view object) const {
    const auto& document = view_.document();
    if (!document.contains(object)) return identity_matrix;
    const auto parent = document.parent(object);
    return parent.empty() ? identity_matrix : world(parent);
}

}
