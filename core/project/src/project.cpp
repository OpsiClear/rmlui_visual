#include <rmlui_visual/project.hpp>

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <set>
#include <stdexcept>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace rmlui_visual {

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using OrderedJson = nlohmann::ordered_json;

inline constexpr auto project_format = "rmlui-visual-project";

// Step N - 1 rewrites version-N JSON as version N + 1 JSON. Version 1 is the first format, so there is none yet.
const std::vector<void (*)(Json&)> migrations;

bool all_finite(std::initializer_list<double> numbers) {
    for (const double number : numbers)
        if (!std::isfinite(number)) return false;
    return true;
}

bool finite(const DocumentValue& value) {
    if (const auto* number = std::get_if<double>(&value)) return std::isfinite(*number);
    if (const auto* v = std::get_if<Vec3>(&value)) return all_finite({v->x, v->y, v->z});
    if (const auto* t = std::get_if<Transform>(&value)) {
        return all_finite({t->translation.x, t->translation.y, t->translation.z, t->rotation_degrees.x,
            t->rotation_degrees.y, t->rotation_degrees.z, t->scale.x, t->scale.y, t->scale.z});
    }
    if (const auto* c = std::get_if<DocumentColor>(&value)) return all_finite({c->r, c->g, c->b, c->a});
    return true;
}

OrderedJson vec3_json(const Vec3& v) { return OrderedJson::array({v.x, v.y, v.z}); }

OrderedJson value_json(const DocumentValue& value) {
    OrderedJson result = OrderedJson::object();
    std::visit([&](const auto& v) {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bool>) result["bool"] = v;
        else if constexpr (std::is_same_v<T, std::int64_t>) result["int"] = v;
        else if constexpr (std::is_same_v<T, double>) result["double"] = v;
        else if constexpr (std::is_same_v<T, std::string>) result["string"] = v;
        else if constexpr (std::is_same_v<T, Vec3>) result["vec3"] = vec3_json(v);
        else if constexpr (std::is_same_v<T, Transform>) {
            OrderedJson transform = OrderedJson::object();
            transform["translation"] = vec3_json(v.translation);
            transform["rotation_degrees"] = vec3_json(v.rotation_degrees);
            transform["scale"] = vec3_json(v.scale);
            result["transform"] = std::move(transform);
        } else {
            static_assert(std::is_same_v<T, DocumentColor>);
            result["color"] = OrderedJson::array({v.r, v.g, v.b, v.a});
        }
    }, value);
    return result;
}

OrderedJson object_json(const Document& document, const std::string& id) {
    OrderedJson properties = OrderedJson::object();
    for (const auto& [name, value] : document.properties(id)) {
        if (!finite(value)) throw std::runtime_error("Cannot save a non-finite number: " + id + "." + name);
        properties[name] = value_json(value);
    }
    OrderedJson children = OrderedJson::array();
    for (const auto& child : document.children(id)) children.push_back(object_json(document, child));
    OrderedJson object = OrderedJson::object();
    object["id"] = id;
    object["type"] = std::string(document.type(id));
    object["properties"] = std::move(properties);
    object["children"] = std::move(children);
    return object;
}

// Parses strictly: no comments, and a key repeated inside one JSON object fails, because the parser would keep
// only one of the values.
Json parse(std::string_view text) {
    std::vector<std::set<std::string>> keys;
    std::string duplicate;
    const Json::parser_callback_t callback = [&](int, Json::parse_event_t event, Json& parsed) {
        switch (event) {
        case Json::parse_event_t::object_start: keys.emplace_back(); break;
        case Json::parse_event_t::object_end: keys.pop_back(); break;
        case Json::parse_event_t::key:
            if (!keys.back().insert(parsed.get<std::string>()).second && duplicate.empty())
                duplicate = parsed.get<std::string>();
            break;
        default: break;
        }
        return true;
    };
    Json root;
    try {
        root = Json::parse(text.begin(), text.end(), callback);
    } catch (const Json::exception&) {
        throw std::runtime_error("Not a project file");
    }
    const auto format = root.is_object() ? root.find("format") : root.end();
    if (!root.is_object() || format == root.end() || *format != project_format)
        throw std::runtime_error("Not a project file");
    if (!duplicate.empty()) throw std::runtime_error("Duplicate project key: " + duplicate);
    return root;
}

std::size_t file_version(const Json& root) {
    const auto version = root.find("version");
    if (version == root.end()) throw std::runtime_error("Unsupported project version: none");
    if (!version->is_number_unsigned()) throw std::runtime_error("Unsupported project version: " + version->dump());
    const auto number = version->get<std::uint64_t>();
    if (number > static_cast<std::uint64_t>(project_version))
        throw std::runtime_error("The project needs a newer version: " + version->dump());
    if (number < 1) throw std::runtime_error("Unsupported project version: " + version->dump());
    return static_cast<std::size_t>(number);
}

bool read_number(const Json& json, double& out) {
    if (!json.is_number()) return false;
    out = json.get<double>();
    return std::isfinite(out);
}

bool read_vec3(const Json& json, Vec3& out) {
    return json.is_array() && json.size() == 3 && read_number(json[0], out.x) && read_number(json[1], out.y) &&
        read_number(json[2], out.z);
}

DocumentValue read_value(const Json& value, const std::string& id, const std::string& name) {
    const auto invalid = [&] { return std::runtime_error("Invalid value for property: " + id + "." + name); };
    if (!value.is_object() || value.size() != 1) throw invalid();
    const auto entry = value.begin();
    const auto& tag = entry.key();
    const Json& content = entry.value();
    if (tag == "bool") {
        if (!content.is_boolean()) throw invalid();
        return content.get<bool>();
    }
    if (tag == "int") {
        if (content.is_number_unsigned()) {
            const auto number = content.get<std::uint64_t>();
            if (number > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) throw invalid();
            return static_cast<std::int64_t>(number);
        }
        if (!content.is_number_integer()) throw invalid();
        return content.get<std::int64_t>();
    }
    if (tag == "double") {
        double number = 0;
        if (!read_number(content, number)) throw invalid();
        return number;
    }
    if (tag == "string") {
        if (!content.is_string()) throw invalid();
        return content.get<std::string>();
    }
    if (tag == "vec3") {
        Vec3 v;
        if (!read_vec3(content, v)) throw invalid();
        return v;
    }
    if (tag == "transform") {
        Transform t;
        const auto field = [&](const char* key, Vec3& out) {
            const auto found = content.find(key);
            return found != content.end() && read_vec3(*found, out);
        };
        if (!content.is_object() || content.size() != 3 || !field("translation", t.translation) ||
                !field("rotation_degrees", t.rotation_degrees) || !field("scale", t.scale))
            throw invalid();
        return t;
    }
    if (tag == "color") {
        DocumentColor c;
        if (!content.is_array() || content.size() != 4 || !read_number(content[0], c.r) ||
                !read_number(content[1], c.g) || !read_number(content[2], c.b) || !read_number(content[3], c.a))
            throw invalid();
        return c;
    }
    throw std::runtime_error("Unknown value tag: " + tag);
}

void check_keys(const Json& object, std::initializer_list<const char*> known) {
    for (const auto& entry : object.items()) {
        bool found = false;
        for (const auto* key : known) found = found || entry.key() == key;
        if (!found) throw std::runtime_error("Unknown project key: " + entry.key());
    }
}

}

std::string write_project(const Document& document) {
    OrderedJson objects = OrderedJson::array();
    for (const auto& id : document.roots()) objects.push_back(object_json(document, id));
    OrderedJson root = OrderedJson::object();
    root["format"] = project_format;
    root["version"] = project_version;
    root["objects"] = std::move(objects);
    try {
        return root.dump(2) + "\n";
    } catch (const OrderedJson::type_error&) {
        throw std::runtime_error("Cannot save text that is not UTF-8");
    }
}

Document read_project(std::string_view text) {
    auto root = parse(text);
    for (auto version = file_version(root); version < static_cast<std::size_t>(project_version); ++version)
        migrations.at(version - 1)(root);
    check_keys(root, {"format", "version", "objects"});
    const auto objects = root.find("objects");
    if (objects == root.end() || !objects->is_array()) throw std::runtime_error("Not a project file");

    // Breadth first, so every parent is created before its children and siblings keep their order.
    Change change;
    std::vector<std::pair<const Json*, std::string>> pending;
    for (const auto& object : *objects) pending.emplace_back(&object, std::string());
    for (std::size_t i = 0; i < pending.size(); ++i) {
        const Json& object = *pending[i].first;
        const auto parent = pending[i].second;
        if (!object.is_object()) throw std::runtime_error("Invalid project object");
        check_keys(object, {"id", "type", "properties", "children"});
        const auto id = object.find("id");
        if (id == object.end() || !id->is_string() || id->get_ref<const std::string&>().empty())
            throw std::runtime_error("Invalid project object");
        const auto& name = id->get_ref<const std::string&>();
        const auto type = object.find("type");
        const auto properties = object.find("properties");
        const auto children = object.find("children");
        if (type == object.end() || !type->is_string() || properties == object.end() || !properties->is_object() ||
                children == object.end() || !children->is_array())
            throw std::runtime_error("Invalid project object: " + name);
        Properties values;
        for (const auto& entry : properties->items())
            values.emplace(entry.key(), read_value(entry.value(), name, entry.key()));
        change.create_child(parent, name, type->get<std::string>(), std::move(values));
        for (const auto& child : *children) pending.emplace_back(&child, name);
    }

    Document document;
    try {
        document.apply(change);
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error(error.what());
    }
    return document;
}

void save_project(const Document& document, const fs::path& path) {
    const auto text = write_project(document);
    auto temporary = path;
    temporary += ".tmp";
    const auto failure = [&] { return std::runtime_error("Cannot write the project file: " + path.u8string()); };
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    if (!stream) throw failure();
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    stream.close();
    std::error_code error;
    if (stream) fs::rename(temporary, path, error);
    if (!stream || error) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw failure();
    }
}

Document load_project(const fs::path& path) {
    const auto failure = [&] { return std::runtime_error("Cannot read the project file: " + path.u8string()); };
    std::error_code error;
    if (!fs::is_regular_file(path, error)) throw failure();
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw failure();
    std::string text;
    char buffer[65536];
    while (stream.read(buffer, sizeof buffer) || stream.gcount() > 0)
        text.append(buffer, static_cast<std::size_t>(stream.gcount()));
    if (stream.bad()) throw failure();
    return read_project(text);
}

}
