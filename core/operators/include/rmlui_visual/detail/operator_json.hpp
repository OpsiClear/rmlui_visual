#pragma once

#include <rmlui_visual/operators.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual::operator_json {

using Json = nlohmann::json;

inline std::int64_t read_integer(const Json& value) {
    if (!value.is_number_integer() || (value.is_number_unsigned() &&
        value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())))
        throw std::invalid_argument("Expected a signed 64-bit integer");
    return value.get<std::int64_t>();
}

inline double read_real(const Json& value) {
    if (!value.is_number()) throw std::invalid_argument("Expected a number");
    const auto result = value.get<double>();
    if (!std::isfinite(result)) throw std::invalid_argument("Expected a finite number");
    return result;
}

inline Vec3 read_vec3(const Json& value) {
    if (!value.is_array() || value.size() != 3) throw std::invalid_argument("Expected three vector components");
    return {read_real(value[0]), read_real(value[1]), read_real(value[2])};
}

// Both transports use the Layer 1 value tags. Only the bridge has a binary transport and a blob store.
template<class ReadBlob>
DocumentValue read_value(const Json& value, std::optional<ParameterType> expected, ReadBlob read_blob) {
    if (value.is_boolean()) return value.get<bool>();
    if (value.is_number_integer() && expected != ParameterType::Real) return read_integer(value);
    if (value.is_number()) return read_real(value);
    if (value.is_array()) return read_vec3(value);
    if (value.is_string() && expected != ParameterType::Color) return value.get<std::string>();

    const std::string_view type = value.is_string() ? std::string_view{"color"} :
        value.at("$type").get_ref<const std::string&>();
    if (type == "int") return read_integer(value.at("value"));
    if (type == "vec3") return read_vec3(value.at("value"));
    if (type == "transform")
        return Transform{read_vec3(value.at("translation")), read_vec3(value.at("rotation")),
            read_vec3(value.at("scale"))};
    if (type == "color") {
        const auto color = parse_color((value.is_string() ? value : value.at("value")).get_ref<const std::string&>());
        if (color) return *color;
    }
    if (type == "ref") return Ref{value.at("id").get<std::string>()};
    if (type == "time") return Time{read_integer(value.at("flicks"))};
    if (type == "blob") {
        const auto dtype = parse_blob_dtype(value.value("dtype", "bytes"));
        if (!dtype) throw std::invalid_argument("Invalid blob dtype");
        std::vector<std::uint64_t> shape;
        if (const auto shape_it = value.find("shape"); shape_it != value.end()) {
            if (!shape_it->is_array()) throw std::invalid_argument("Expected blob shape array");
            shape.reserve(shape_it->size());
            for (const auto& dim : *shape_it) {
                const auto signed_dim = read_integer(dim);
                if (signed_dim < 0) throw std::invalid_argument("Negative blob shape dimension");
                shape.push_back(static_cast<std::uint64_t>(signed_dim));
            }
        }
        return read_blob(value, *dtype, std::move(shape), value.value("mime", std::string()));
    }
    throw std::invalid_argument("Invalid document value");
}

template<class ReadValue>
OperatorParams read_params(const Json& message, const std::optional<OperatorDescription>& description, ReadValue read) {
    OperatorParams params;
    const auto values = message.find("params");
    if (values == message.end()) return params;
    if (!values->is_object()) throw std::invalid_argument("Expected an operator parameter map");
    for (const auto& [key, value] : values->items()) {
        std::optional<ParameterType> expected;
        if (description) {
            const auto& parameters = description->parameters;
            const auto param = std::find_if(parameters.begin(), parameters.end(),
                [&](const OperatorParameter& item) { return item.name == key; });
            if (param != parameters.end()) expected = param->type;
        }
        params.emplace(key, read(value, expected));
    }
    return params;
}

} // namespace rmlui_visual::operator_json
