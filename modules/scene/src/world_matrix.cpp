#include <rmlui_visual/scene.hpp>

#include <cmath>
#include <string>
#include <variant>

namespace rmlui_visual {

namespace {

constexpr double pi = 3.14159265358979323846;

double radians(double degrees) { return degrees * pi / 180; }

Transform transform_of(const Document& document, std::string_view object) {
    const auto* value = document.get(object, object_transform_property);
    const auto* transform = value ? std::get_if<Transform>(value) : nullptr;
    return transform ? *transform : Transform{};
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

Matrix4 object_world_matrix(const Document& document, std::string_view object) {
    if (!document.contains(object)) return identity_matrix;
    return matrix_product(parent_world_matrix(document, object), transform_matrix(transform_of(document, object)));
}

Matrix4 parent_world_matrix(const Document& document, std::string_view object) {
    if (!document.contains(object)) return identity_matrix;
    const auto parent = document.parent(object);
    return parent.empty() ? identity_matrix : object_world_matrix(document, parent);
}

}
