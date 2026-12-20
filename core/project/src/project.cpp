#include <rmlui_visual/project.hpp>
#include <rmlui_visual/sha256.hpp>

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
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <unordered_map>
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

// Flush a new file before publishing it at `path`. Only a collision at the temporary name sets `taken`
// and merits another attempt; a collision at the destination must reach the caller.
#ifdef _WIN32
std::error_code last_error() { return {static_cast<int>(GetLastError()), std::system_category()}; }

unsigned long process_id() { return GetCurrentProcessId(); }

std::error_code write_and_publish(const fs::path& temporary, const fs::path& path, std::string_view bytes,
        bool replace, bool& taken) {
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
    const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!error && !MoveFileExW(temporary.c_str(), path.c_str(), flags)) error = last_error();
    if (error) DeleteFileW(temporary.c_str());
    return error;
}
#else
std::error_code last_error() { return {errno, std::generic_category()}; }

unsigned long process_id() { return static_cast<unsigned long>(getpid()); }

std::error_code write_and_publish(const fs::path& temporary, const fs::path& path, std::string_view bytes,
        bool replace, bool& taken) {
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
    if (!error) {
        // link() publishes the completed inode only if the destination name is still free.
        const int result = replace ? std::rename(temporary.c_str(), path.c_str()) : link(temporary.c_str(), path.c_str());
        if (result != 0) error = last_error();
    }
    if (error || !replace) unlink(temporary.c_str());
    if (error) return error;
    // The change lasts once the directory is on the disk. The new file is in place by now, so a failure here is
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

using BlobMap = std::map<std::string, std::shared_ptr<const std::vector<std::uint8_t>>, std::less<>>;
using BlobTable = std::unordered_map<std::string, std::shared_ptr<const std::vector<std::uint8_t>>>;

bool document_has_blobs(const Document& document) {
    for (const auto& id : document.preorder()) {
        for (const auto& [name, value] : document.properties(id)) {
            (void)name;
            if (std::holds_alternative<Blob>(value)) return true;
        }
    }
    return false;
}

Blob normalized_blob(const Blob& blob) {
    if (!blob.hash.empty() && blob.data) return blob;
    return Blob::from_shared(blob.data, blob.dtype, blob.shape, blob.mime);
}

bool valid_blob_hash(std::string_view hash) {
    if (hash.size() != 64) return false;
    for (const char c : hash) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

std::size_t align16(std::size_t value) { return (value + 15u) & ~std::size_t(15); }

void append_le32(std::string& out, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<char>((value >> shift) & 0xffu));
}

void append_le64(std::string& out, std::uint64_t value) {
    for (int shift = 0; shift < 64; shift += 8) out.push_back(static_cast<char>((value >> shift) & 0xffu));
}

std::uint32_t read_le32(const char* ptr) {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(static_cast<unsigned char>(ptr[i])) << (i * 8);
    return value;
}

std::uint64_t read_le64(const char* ptr) {
    std::uint64_t value = 0;
    for (int i = 0; i < 8; ++i) value |= static_cast<std::uint64_t>(static_cast<unsigned char>(ptr[i])) << (i * 8);
    return value;
}

OrderedJson value_json(const DocumentValue& value, BlobMap* blobs) {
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
        } else if constexpr (std::is_same_v<T, Blob>) {
            const auto blob = normalized_blob(v);
            if (blobs) blobs->emplace(blob.hash, blob.data);
            OrderedJson entry = OrderedJson::object();
            entry["hash"] = blob.hash;
            entry["dtype"] = std::string(blob_dtype_name(blob.dtype));
            OrderedJson shape = OrderedJson::array();
            for (const std::uint64_t dim : blob.shape) shape.push_back(dim);
            entry["shape"] = std::move(shape);
            entry["mime"] = blob.mime;
            result["blob"] = std::move(entry);
        } else {
            static_assert(std::is_same_v<T, DocumentColor>);
            result["color"] = OrderedJson::array({v.r, v.g, v.b, v.a});
        }
    }, value);
    return result;
}

// Recurses once per level, so the depth cap also bounds the stack, here and in the JSON library's dump().
OrderedJson object_json(const Document& document, const std::string& id, std::size_t depth, BlobMap* blobs) {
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
        const auto* blob = std::get_if<Blob>(&value);
        if ((text && !valid_utf8(*text)) || (ref && !valid_utf8(ref->id)) || (blob && !valid_utf8(blob->mime)))
            throw not_utf8(id + "." + name);
        properties[name] = value_json(value, blobs);
    }
    OrderedJson children = OrderedJson::array();
    for (const auto& child : document.children(id))
        children.push_back(object_json(document, child, depth + 1, blobs));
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
    constexpr int max_json_depth = 500000;
    std::vector<std::set<std::string>> keys;
    std::string duplicate;
    const Json::parser_callback_t callback = [&](int depth, Json::parse_event_t event, Json& parsed) {
        if (depth > max_json_depth) throw std::runtime_error("Damaged project file: nesting too deep");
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

std::string version_text(const Json& value) {
    if (!value.is_primitive()) return std::string(value.type_name());
    if (value.is_string() && value.get_ref<const std::string&>().size() > 64) return "string";
    return value.dump();
}

std::size_t file_version(const Json& root) {
    const auto version = root.find("version");
    if (version == root.end()) throw std::runtime_error("Unsupported project version: none");
    if (!version->is_number_unsigned()) throw std::runtime_error("Unsupported project version: " + version_text(*version));
    const auto number = version->get<std::uint64_t>();
    if (number > static_cast<std::uint64_t>(project_version))
        throw std::runtime_error("The project needs a newer version: " + version_text(*version));
    if (number < 1) throw std::runtime_error("Unsupported project version: " + version_text(*version));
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

// The file's own version, before any migration, decides which tags it may hold: ref and time came in version 2,
// blob came in version 3 (RVIS binary container).
DocumentValue read_value(const Json& value, const std::string& id, const std::string& name, std::size_t version,
        const BlobTable* blobs) {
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
    if (tag == "blob") {
        if (version < 3 || !blobs || !content.is_object() || content.size() != 4) throw invalid();
        const auto hash_it = content.find("hash");
        const auto dtype_it = content.find("dtype");
        const auto shape_it = content.find("shape");
        const auto mime_it = content.find("mime");
        if (hash_it == content.end() || !hash_it->is_string() ||
                dtype_it == content.end() || !dtype_it->is_string() ||
                shape_it == content.end() || !shape_it->is_array() ||
                mime_it == content.end() || !mime_it->is_string())
            throw invalid();
        const auto& hash = hash_it->get_ref<const std::string&>();
        const auto found = blobs->find(hash);
        if (found == blobs->end()) throw invalid();
        const auto dtype = parse_blob_dtype(dtype_it->get_ref<const std::string&>());
        if (!dtype) throw invalid();
        std::vector<std::uint64_t> shape;
        shape.reserve(shape_it->size());
        for (const auto& dim : *shape_it) {
            if (!dim.is_number_unsigned()) throw invalid();
            shape.push_back(dim.get<std::uint64_t>());
        }
        const auto& mime = mime_it->get_ref<const std::string&>();
        if (!valid_utf8(mime)) throw invalid();
        try {
            return Blob::from_shared_verified(found->second, hash, *dtype, std::move(shape), mime);
        } catch (const std::invalid_argument&) {
            throw invalid();
        }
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

Document read_objects_tree(const Json& root, std::size_t original_version, const BlobTable* blobs) {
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
            values.emplace(entry.key(), read_value(entry.value(), name, entry.key(), original_version, blobs));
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

Document read_binary_project(std::string_view bytes) {
    if (bytes.size() < 16) throw std::runtime_error("Damaged project file: truncated RVIS header");
    const std::uint32_t bin_version = read_le32(bytes.data() + 4);
    if (bin_version < static_cast<std::uint32_t>(project_binary_version))
        throw std::runtime_error("Unsupported project version: " + std::to_string(bin_version));
    if (bin_version > static_cast<std::uint32_t>(project_binary_version))
        throw std::runtime_error("The project needs a newer version: " + std::to_string(bin_version));
    const std::uint64_t json_length = read_le64(bytes.data() + 8);
    if (json_length > static_cast<std::uint64_t>(bytes.size() - 16))
        throw std::runtime_error("Damaged project file: truncated JSON section");

    const auto root = parse(bytes.substr(16, static_cast<std::size_t>(json_length)));
    const auto version = root.find("version");
    if (version == root.end() || !version->is_number_unsigned() ||
            version->get<std::uint64_t>() != static_cast<std::uint64_t>(project_binary_version)) {
        throw std::runtime_error("Unsupported project version: " + (version == root.end() ? std::string("none") :
            version_text(*version)));
    }
    check_keys(root, {"format", "version", "objects", "blobs"});

    const auto blobs_json = root.find("blobs");
    if (blobs_json == root.end() || !blobs_json->is_array())
        throw std::runtime_error("Damaged project file: invalid blobs table");

    const std::size_t min_offset = align16(std::size_t(16) + static_cast<std::size_t>(json_length));
    struct PendingBlob {
        std::string hash;
        std::uint64_t offset;
        std::uint64_t size;
    };
    std::vector<PendingBlob> pending_blobs;
    pending_blobs.reserve(blobs_json->size());
    std::set<std::string> seen_hashes;
    for (const auto& entry : *blobs_json) {
        if (!entry.is_object()) throw std::runtime_error("Damaged project file: invalid blob entry");
        check_keys(entry, {"hash", "offset", "size"});
        const auto hash_it = entry.find("hash");
        const auto offset_it = entry.find("offset");
        const auto size_it = entry.find("size");
        if (hash_it == entry.end() || !hash_it->is_string() ||
                offset_it == entry.end() || !offset_it->is_number_unsigned() ||
                size_it == entry.end() || !size_it->is_number_unsigned()) {
            throw std::runtime_error("Damaged project file: invalid blob metadata");
        }
        const auto& hash = hash_it->get_ref<const std::string&>();
        if (!valid_blob_hash(hash)) throw std::runtime_error("Damaged project file: invalid blob hash");
        if (!seen_hashes.insert(hash).second) throw std::runtime_error("Duplicate project blob: " + hash);

        const std::uint64_t offset = offset_it->get<std::uint64_t>();
        const std::uint64_t size = size_it->get<std::uint64_t>();
        if ((offset % 16) != 0 || offset < min_offset ||
                offset > static_cast<std::uint64_t>(bytes.size()) ||
                size > static_cast<std::uint64_t>(bytes.size()) - offset) {
            throw std::runtime_error("Damaged project file: invalid blob span for " + hash);
        }
        pending_blobs.push_back({hash, offset, size});
    }
    std::sort(pending_blobs.begin(), pending_blobs.end(),
        [](const PendingBlob& a, const PendingBlob& b) { return a.offset < b.offset; });
    for (std::size_t i = 1; i < pending_blobs.size(); ++i) {
        const auto& prev = pending_blobs[i - 1];
        if (pending_blobs[i].offset < prev.offset + prev.size) {
            throw std::runtime_error("Damaged project file: overlapping blob spans");
        }
    }
    BlobTable blob_table;
    for (const auto& pending : pending_blobs) {
        const auto* ptr = reinterpret_cast<const std::uint8_t*>(bytes.data() + static_cast<std::size_t>(pending.offset));
        const std::size_t len = static_cast<std::size_t>(pending.size);
        if (sha256_hex(ptr, len) != pending.hash) throw std::runtime_error("Damaged project blob: " + pending.hash);
        blob_table.emplace(pending.hash, std::make_shared<std::vector<std::uint8_t>>(ptr, ptr + len));
    }

    return read_objects_tree(root, static_cast<std::size_t>(project_binary_version), &blob_table);
}

}

std::string write_project_binary(const Document& document) {
    BlobMap blobs;
    OrderedJson objects = OrderedJson::array();
    for (const auto& id : document.roots()) objects.push_back(object_json(document, id, 1, &blobs));

    std::vector<std::uint64_t> offsets(blobs.size(), 0);
    std::string json_text;
    std::size_t data_start = 0;
    bool converged = false;
    for (int pass = 0; pass < 32; ++pass) {
        OrderedJson toc = OrderedJson::array();
        std::size_t i = 0;
        for (const auto& [hash, data] : blobs) {
            OrderedJson entry = OrderedJson::object();
            entry["hash"] = hash;
            entry["offset"] = offsets[i++];
            entry["size"] = static_cast<std::uint64_t>(data->size());
            toc.push_back(std::move(entry));
        }
        OrderedJson root = OrderedJson::object();
        root["format"] = project_format;
        root["version"] = project_binary_version;
        root["blobs"] = std::move(toc);
        root["objects"] = objects;
        json_text = root.dump() + "\n";

        const std::size_t next_start = align16(std::size_t(16) + json_text.size());
        std::vector<std::uint64_t> next_offsets;
        next_offsets.reserve(blobs.size());
        std::size_t cursor = next_start;
        for (const auto& [hash, data] : blobs) {
            (void)hash;
            next_offsets.push_back(static_cast<std::uint64_t>(cursor));
            cursor = align16(cursor + data->size());
        }
        if (next_start == data_start && next_offsets == offsets) {
            converged = true;
            break;
        }
        data_start = next_start;
        offsets = std::move(next_offsets);
        if (pass == 0 && blobs.empty()) {
            converged = true;
            break;
        }
    }
    if (!converged) throw std::runtime_error("Project binary offset table did not converge");

    std::string out;
    const std::size_t final_size = offsets.empty() ? data_start :
        align16(static_cast<std::size_t>(offsets.back()) + std::prev(blobs.end())->second->size());
    out.reserve(final_size);
    out.append("RVIS", 4);
    append_le32(out, static_cast<std::uint32_t>(project_binary_version));
    append_le64(out, static_cast<std::uint64_t>(json_text.size()));
    out.append(json_text);
    while (out.size() < data_start) out.push_back('\0');
    for (const auto& [hash, data] : blobs) {
        (void)hash;
        if (!data->empty())
            out.append(reinterpret_cast<const char*>(data->data()), data->size());
        const std::size_t padded = align16(out.size());
        while (out.size() < padded) out.push_back('\0');
    }
    return out;
}

std::string write_project(const Document& document) {
    if (document_has_blobs(document)) return write_project_binary(document);
    OrderedJson objects = OrderedJson::array();
    for (const auto& id : document.roots()) objects.push_back(object_json(document, id, 1, nullptr));
    OrderedJson root = OrderedJson::object();
    root["format"] = project_format;
    root["version"] = project_version;
    root["objects"] = std::move(objects);
    return root.dump(2) + "\n";
}

Document read_project(std::string_view text) {
    if (text.size() >= 4 && text.compare(0, 4, "RVIS") == 0) return read_binary_project(text);
    auto root = parse(text);
    const auto original = file_version(root);
    for (auto version = original; version < static_cast<std::size_t>(project_version); ++version)
        migrations.at(version - 1)(root);
    check_keys(root, {"format", "version", "objects"});
    return read_objects_tree(root, original, nullptr);
}

namespace {

std::error_code store_file(const fs::path& path, std::string_view bytes, bool replace) {
    std::error_code error;
    for (int attempt = 0; attempt < 8; ++attempt) {
        auto temporary = path;
        temporary += "." + std::to_string(process_id()) + "-" + std::to_string(++temporary_serial) + ".tmp";
        bool taken = false;
        error = write_and_publish(temporary, path, bytes, replace, taken);
        if (!taken) break;
    }
    return error;
}

}

std::error_code save_file_atomically(const fs::path& path, std::string_view bytes) {
    return store_file(path, bytes, true);
}

std::error_code create_file_atomically(const fs::path& path, std::string_view bytes) {
    return store_file(path, bytes, false);
}

void save_project(const Document& document, const fs::path& path) {
    if (const auto error = save_file_atomically(path, write_project(document)))
        throw std::runtime_error("Cannot write the project file: " + path.u8string() + " (" + reason(error) + ")");
}

Document load_project(const fs::path& path) {
    static constexpr std::size_t max_project_file_bytes = 256u * 1024u * 1024u;
    const auto failure = [&] { return std::runtime_error("Cannot read the project file: " + path.u8string()); };
    const auto too_large = [&] { return std::runtime_error("Project file too large: " + path.u8string()); };
    std::error_code error;
    if (!fs::is_regular_file(path, error)) throw failure();
    const auto size = fs::file_size(path, error);
    if (!error && size > max_project_file_bytes) throw too_large();
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw failure();
    std::string text;
    char buffer[65536];
    while (stream.read(buffer, sizeof buffer) || stream.gcount() > 0) {
        const auto count = static_cast<std::size_t>(stream.gcount());
        if (count > max_project_file_bytes - text.size()) throw too_large();
        text.append(buffer, count);
    }
    if (stream.bad()) throw failure();
    return read_project(text);
}

}
