#include <rmlui_visual/project.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace rmlui_visual {

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using OrderedJson = nlohmann::ordered_json;

inline constexpr auto project_format = "rmlui-visual-project";

// Version 2 adds the ref and time tags, so a version 1 file reads unchanged.
void migrate_1(Json& root) { root["version"] = 2; }

// Step N - 1 rewrites version-N JSON as version N + 1 JSON.
const std::vector<void (*)(Json&)> migrations = {&migrate_1};

std::atomic<unsigned> temporary_serial{0};

// Writes the bytes to a new file named `temporary`, flushes them to the disk and moves the file over `path`, so
// the path holds the old bytes or all of the new ones. A failure removes the temporary file. `taken` reports that
// a file or link already had the temporary name; it is never followed or truncated.
#ifdef _WIN32
std::error_code last_error() { return {static_cast<int>(GetLastError()), std::system_category()}; }

unsigned long process_id() { return GetCurrentProcessId(); }

std::error_code write_replacing(const fs::path& temporary, const fs::path& path, std::string_view bytes, bool& taken) {
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        taken = error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS;
        return {static_cast<int>(error), std::system_category()};
    }
    std::error_code error;
    for (std::size_t offset = 0; !error && offset < bytes.size();) {
        DWORD written = 0;
        const auto size = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - offset, std::size_t(1) << 30));
        if (!WriteFile(file, bytes.data() + offset, size, &written, nullptr)) error = last_error();
        else if (written == 0) error = std::make_error_code(std::errc::io_error);
        offset += written;
    }
    if (!error && !FlushFileBuffers(file)) error = last_error();
    CloseHandle(file);
    if (!error && !MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        error = last_error();
    if (error) DeleteFileW(temporary.c_str());
    return error;
}
#else
std::error_code last_error() { return {errno, std::generic_category()}; }

unsigned long process_id() { return static_cast<unsigned long>(getpid()); }

std::error_code write_replacing(const fs::path& temporary, const fs::path& path, std::string_view bytes, bool& taken) {
    const int file = open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
    if (file == -1) {
        taken = errno == EEXIST;
        return last_error();
    }
    std::error_code error;
    for (std::size_t offset = 0; !error && offset < bytes.size();) {
        const auto written = write(file, bytes.data() + offset, bytes.size() - offset);
        if (written > 0) offset += static_cast<std::size_t>(written);
        else if (written == 0) error = std::make_error_code(std::errc::io_error);
        else if (errno != EINTR) error = last_error();
    }
    if (!error && fsync(file) != 0) error = last_error();
    if (close(file) != 0 && !error) error = last_error();
    if (!error && std::rename(temporary.c_str(), path.c_str()) != 0) error = last_error();
    if (error) {
        unlink(temporary.c_str());
        return error;
    }
    // The rename lasts once the directory is on the disk. The new file is in place by now, so a failure here is
    // not reported as a failed save.
    const auto directory = path.has_parent_path() ? path.parent_path() : fs::path(".");
    const int handle = open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (handle != -1) {
        fsync(handle);
        close(handle);
    }
    return error;
}
#endif

// The system's text for the error, in UTF-8. On Windows, std::error_code::message() uses the ANSI code page, so
// the text comes from FormatMessageW instead.
std::string system_text(const std::error_code& error) {
#ifdef _WIN32
    if (error.category() == std::system_category()) {
        wchar_t wide[1024];
        const auto length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
            static_cast<DWORD>(error.value()), 0, wide, static_cast<DWORD>(std::size(wide)), nullptr);
        if (length == 0) return {};
        const auto size = WideCharToMultiByte(CP_UTF8, 0, wide, static_cast<int>(length), nullptr, 0, nullptr,
            nullptr);
        if (size <= 0) return {};
        std::string text(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide, static_cast<int>(length), text.data(), size, nullptr, nullptr);
        return text;
    }
#endif
    return error.message();
}

// The ASCII characters that end an OS message. An explicit set, because std::isspace depends on the locale and could
// cut a byte of a multi-byte UTF-8 sequence.
bool trimmed(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '.'; }

// A fragment without the trailing line break, period or ideographic full stop, or the code when there is no text.
std::string reason(const std::error_code& error) {
    static constexpr std::string_view full_stop = "\xE3\x80\x82";
    auto text = system_text(error);
    for (;;) {
        if (text.size() >= full_stop.size() && text.compare(text.size() - full_stop.size(), full_stop.size(),
                full_stop) == 0)
            text.resize(text.size() - full_stop.size());
        else if (!text.empty() && trimmed(text.back()))
            text.pop_back();
        else
            break;
    }
    return text.empty() ? "error " + std::to_string(error.value()) : text;
}

// RFC 3629: no overlong forms, surrogates or code points above U+10FFFF, as the JSON writer requires.
bool valid_utf8(std::string_view text) {
    static constexpr std::uint32_t smallest[] = {0, 0, 0x80, 0x800, 0x10000};
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        const std::size_t length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 :
            (lead >> 3) == 0x1E ? 4 : 0;
        if (length == 0 || length > text.size() - i) return false;
        std::uint32_t code = length == 1 ? lead : lead & (0x7F >> length);
        for (std::size_t k = 1; k < length; ++k) {
            const auto next = static_cast<unsigned char>(text[i + k]);
            if ((next & 0xC0) != 0x80) return false;
            code = code << 6 | (next & 0x3F);
        }
        if (code < smallest[length] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) return false;
        i += length;
    }
    return true;
}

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
        } else if constexpr (std::is_same_v<T, Ref>) {
            result["ref"] = v.id;
        } else if constexpr (std::is_same_v<T, Time>) {
            result["time"] = v.flicks;
        } else {
            static_assert(std::is_same_v<T, DocumentColor>);
            result["color"] = OrderedJson::array({v.r, v.g, v.b, v.a});
        }
    }, value);
    return result;
}

// Recurses once per level, so the depth cap also bounds the stack, here and in the JSON library's dump().
OrderedJson object_json(const Document& document, const std::string& id, std::size_t depth) {
    const auto not_utf8 = [](const std::string& what) {
        return std::runtime_error("Cannot save text that is not UTF-8: " + what);
    };
    if (!valid_utf8(id)) throw not_utf8("an object ID");
    if (depth > project_max_depth) throw std::runtime_error("Project hierarchy too deep: " + id);
    if (!valid_utf8(document.type(id))) throw not_utf8("the type of " + id);
    OrderedJson properties = OrderedJson::object();
    for (const auto& [name, value] : document.properties(id)) {
        if (!valid_utf8(name)) throw not_utf8("a property name of " + id);
        if (!finite(value)) throw std::runtime_error("Cannot save a non-finite number: " + id + "." + name);
        const auto* text = std::get_if<std::string>(&value);
        const auto* ref = std::get_if<Ref>(&value);
        if ((text && !valid_utf8(*text)) || (ref && !valid_utf8(ref->id))) throw not_utf8(id + "." + name);
        properties[name] = value_json(value);
    }
    OrderedJson children = OrderedJson::array();
    for (const auto& child : document.children(id)) children.push_back(object_json(document, child, depth + 1));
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
    } catch (const Json::parse_error& error) {
        throw std::runtime_error("Damaged project file at byte " + std::to_string(error.byte));
    } catch (const Json::out_of_range&) {
        throw std::runtime_error("Damaged project file: number out of range");
    } catch (const Json::exception&) {
        throw std::runtime_error("Damaged project file");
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

// The file's own version, before any migration, decides which tags it may hold: ref and time came in version 2.
DocumentValue read_value(const Json& value, const std::string& id, const std::string& name, std::size_t version) {
    const auto invalid = [&] { return std::runtime_error("Invalid value for property: " + id + "." + name); };
    if (!value.is_object() || value.size() != 1) throw invalid();
    const auto entry = value.begin();
    const auto& tag = entry.key();
    const Json& content = entry.value();
    if (tag == "bool") {
        if (!content.is_boolean()) throw invalid();
        return content.get<bool>();
    }
    // A JSON integer within int64. The parser keeps one above INT64_MAX as unsigned.
    const auto integer = [&] {
        if (content.is_number_unsigned()) {
            const auto number = content.get<std::uint64_t>();
            if (number > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) throw invalid();
            return static_cast<std::int64_t>(number);
        }
        if (!content.is_number_integer()) throw invalid();
        return content.get<std::int64_t>();
    };
    if (tag == "int") return integer();
    if ((tag == "time" || tag == "ref") && version < 2) throw invalid();
    if (tag == "time") return Time{integer()};
    if (tag == "ref") {
        if (!content.is_string()) throw invalid();
        return Ref{content.get<std::string>()};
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
    for (const auto& id : document.roots()) objects.push_back(object_json(document, id, 1));
    OrderedJson root = OrderedJson::object();
    root["format"] = project_format;
    root["version"] = project_version;
    root["objects"] = std::move(objects);
    return root.dump(2) + "\n";
}

Document read_project(std::string_view text) {
    auto root = parse(text);
    const auto original = file_version(root);
    for (auto version = original; version < static_cast<std::size_t>(project_version); ++version)
        migrations.at(version - 1)(root);
    check_keys(root, {"format", "version", "objects"});
    const auto objects = root.find("objects");
    if (objects == root.end() || !objects->is_array()) throw std::runtime_error("Not a project file");

    // Breadth first, so every parent is created before its children and siblings keep their order. The loop
    // stops at the depth cap, however deep the file nests.
    struct Pending {
        const Json* object;
        std::string parent;
        std::size_t depth, index;
    };
    Change change;
    std::vector<Pending> pending;
    for (std::size_t index = 0; index < objects->size(); ++index)
        pending.push_back({&(*objects)[index], std::string(), 1, index});
    for (std::size_t i = 0; i < pending.size(); ++i) {
        const Json& object = *pending[i].object;
        const auto parent = pending[i].parent;
        const auto depth = pending[i].depth;
        const auto position = std::to_string(pending[i].index);
        const auto unnamed = [&] {
            return std::runtime_error("Invalid project object: " +
                (parent.empty() ? "objects[" + position + "]" : parent + ".children[" + position + "]"));
        };
        if (!object.is_object()) throw unnamed();
        check_keys(object, {"id", "type", "properties", "children"});
        const auto id = object.find("id");
        if (id == object.end() || !id->is_string() || id->get_ref<const std::string&>().empty()) throw unnamed();
        const auto& name = id->get_ref<const std::string&>();
        if (depth > project_max_depth) throw std::runtime_error("Project hierarchy too deep: " + name);
        const auto type = object.find("type");
        const auto properties = object.find("properties");
        const auto children = object.find("children");
        if (type == object.end() || !type->is_string() || properties == object.end() || !properties->is_object() ||
                children == object.end() || !children->is_array())
            throw std::runtime_error("Invalid project object: " + name);
        Properties values;
        for (const auto& entry : properties->items())
            values.emplace(entry.key(), read_value(entry.value(), name, entry.key(), original));
        change.create_child(parent, name, type->get<std::string>(), std::move(values));
        for (std::size_t index = 0; index < children->size(); ++index)
            pending.push_back({&(*children)[index], name, depth + 1, index});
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
    std::error_code error;
    for (int attempt = 0; attempt < 8; ++attempt) {
        auto temporary = path;
        temporary += "." + std::to_string(process_id()) + "-" + std::to_string(++temporary_serial) + ".tmp";
        bool taken = false;
        error = write_replacing(temporary, path, text, taken);
        if (!error) return;
        if (!taken) break;
    }
    throw std::runtime_error("Cannot write the project file: " + path.u8string() + " (" + reason(error) + ")");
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
