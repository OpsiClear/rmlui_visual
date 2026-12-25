#pragma once

#include <rmlui_visual/detail/operator_json.hpp>
#include <rmlui_visual/web_bridge.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace rmlui_visual {
class EvaluatedView;
} // namespace rmlui_visual

namespace rmlui_visual::web_bridge_detail {

using Json = nlohmann::json;
using Bytes = std::vector<std::uint8_t>;
using operator_json::read_integer;

class BlobStore;

inline constexpr std::array dialog_kinds{"info", "confirm", "prompt", "file"};
inline constexpr std::array file_modes{"openFile", "openFolder", "saveFile"};
inline constexpr std::array layer_kinds{"pyramid", "labelMask", "vector"};
inline constexpr std::array blend_modes{"normal", "additive"};
inline constexpr std::array tools{"select", "rect", "ellipse", "polygon", "polyline", "points", "brush", "vertexEdit",
    "measure"};
inline constexpr std::array geometry_kinds{"point", "points", "rect", "ellipse", "polygon", "polyline"};
inline constexpr std::array pixel_formats{"RGBA8", "R8", "R16UInt", "R32F", "R8UInt", "R16Label"};

template<class Enum, std::size_t Size>
Enum enum_value(const Json& json, const std::array<const char*, Size>& names) {
    const auto value = json.get<std::string>();
    const auto it = std::find(names.begin(), names.end(), value);
    if (it == names.end()) throw std::invalid_argument("Unknown enum value");
    return static_cast<Enum>(it - names.begin());
}

template<class Integer>
Integer read_integer(const Json& value) {
    if (value.is_number_unsigned()) {
        const auto number = value.get<std::uint64_t>();
        if (number <= static_cast<std::uint64_t>(std::numeric_limits<Integer>::max()))
            return static_cast<Integer>(number);
    } else if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        if constexpr (std::is_signed_v<Integer>) {
            if (number >= std::numeric_limits<Integer>::min() && number <= std::numeric_limits<Integer>::max())
                return static_cast<Integer>(number);
        } else if (number >= 0 && static_cast<std::uint64_t>(number) <= std::numeric_limits<Integer>::max()) {
            return static_cast<Integer>(number);
        }
    }
    throw std::invalid_argument("Integer out of range");
}

template<class Integer>
bool parse_integer(std::string_view text, Integer& value) {
    if (text.empty()) return false;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

Json decode_msgpack(const Bytes& bytes);
std::string agent_tool_json(const Json& message);

Json vec3_json(const Vec3& value);
Json value_json(const DocumentValue& value, BlobStore* store = nullptr);
DocumentValue read_value(const Json& value, std::optional<ParameterType> expected, BlobStore* store = nullptr);
OperatorParams read_params(const Json& message, const std::optional<OperatorDescription>& description,
    BlobStore* store = nullptr);
std::optional<std::string_view> command_editor(const Json& message);
ActionContext read_context(const Json& message);

Json object_json(const Document& document, const std::string& id, BlobStore* store = nullptr);
Json objects_json(const Document& document, BlobStore* store = nullptr);
Json document_snapshot(const Document& document, BlobStore* store = nullptr);
Json layout_snapshot(std::string snapshot, std::string_view request_id = {});
Json action_states_json(const ActionRegistry& actions, const ActionContext& context,
    const std::function<bool(std::string_view)>& allow_action);
Json context_keys_json(const ContextKeyService& keys);

const char* theme_type(ColorThemeType type);
Json theme_colors(const ResolvedColors& colors);
void set_theme_tokens(Json& message, const ColorTheme& theme, const ColorCustomizations& customizations);

Json selection_json(const WebSelectionState& selection);
Json timeline_json(const WebTimelineState& timeline);
Json status_bar_json(const std::vector<UiStatusBarItemConfig>& items);
Json evaluated_json(const Document& document, const EvaluatedView& view, BlobStore* store = nullptr);

Json editor_snapshot(const WebEditorSession& session);
std::optional<WebEditorSession> editor_update(const Json& request, const Json& published);
double read_finite(const Json& value);

Json table_query_json(const TableQuery& query);
Json table_json(const TableSnapshot& table);
Json jobs_json(const JobsSnapshot& jobs);
Json dialog_json(const DialogState& dialog);
Json camera_json(const Viewport2DCamera& camera);
Json points_json(const std::vector<Point2D>& points);
Json geometry_json(const Viewport2DGeometry& geometry);
Json rgba_json(Rgba8 color);
Json viewport_json(const Viewport2DState& state);

TableQuery read_table_query(const Json& json);
Viewport2DCamera read_camera(const Json& json);
std::vector<Point2D> read_points(const Json& json);
Viewport2DGeometry read_geometry(const Json& json);

} // namespace rmlui_visual::web_bridge_detail
