#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include <rmlui_visual/document.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/session.hpp>

#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace nb = nanobind;

namespace {

using namespace rmlui_visual;

Vec3 py_to_vec3(nb::handle obj) {
    nb::sequence seq = nb::cast<nb::sequence>(obj);
    if (nb::len(seq) != 3) throw std::invalid_argument("Expected 3 numeric components");
    return {nb::cast<double>(seq[0]), nb::cast<double>(seq[1]), nb::cast<double>(seq[2])};
}

std::optional<BlobDType> dlpack_to_blob_dtype(nb::dlpack::dtype dt) {
    if (dt == nb::dtype<float>()) return BlobDType::Float32;
    if (dt == nb::dtype<double>()) return BlobDType::Float64;
    if (dt == nb::dtype<std::int8_t>()) return BlobDType::Int8;
    if (dt == nb::dtype<std::uint8_t>()) return BlobDType::UInt8;
    if (dt == nb::dtype<std::int16_t>()) return BlobDType::Int16;
    if (dt == nb::dtype<std::uint16_t>()) return BlobDType::UInt16;
    if (dt == nb::dtype<std::int32_t>()) return BlobDType::Int32;
    if (dt == nb::dtype<std::uint32_t>()) return BlobDType::UInt32;
    if (dt == nb::dtype<std::int64_t>()) return BlobDType::Int64;
    if (dt == nb::dtype<std::uint64_t>()) return BlobDType::UInt64;
    return std::nullopt;
}

Blob ndarray_to_blob(nb::handle obj, std::string mime = {}) {
    nb::object holder;
    nb::ndarray<nb::c_contig, nb::device::cpu> arr;
    try {
        arr = nb::cast<nb::ndarray<nb::c_contig, nb::device::cpu>>(obj);
    } catch (const nb::cast_error&) {
        holder = nb::module_::import_("numpy").attr("ascontiguousarray")(obj);
        arr = nb::cast<nb::ndarray<nb::c_contig, nb::device::cpu>>(holder);
    }
    const auto dtype = dlpack_to_blob_dtype(arr.dtype());
    if (!dtype) throw std::invalid_argument("Unsupported numpy array dtype for Blob");
    std::vector<std::uint64_t> shape;
    shape.reserve(arr.ndim());
    for (std::size_t i = 0; i < arr.ndim(); ++i) shape.push_back(static_cast<std::uint64_t>(arr.shape(i)));
    const std::size_t byte_size = arr.size() * blob_dtype_size(*dtype);
    std::vector<std::uint8_t> bytes(byte_size);
    if (byte_size > 0) std::memcpy(bytes.data(), arr.data(), byte_size);
    return Blob::from_bytes(std::move(bytes), *dtype, std::move(shape), std::move(mime));
}

std::vector<std::uint8_t> buffer_to_bytes(nb::handle obj) {
    if (nb::isinstance<nb::bytes>(obj)) {
        const auto view = nb::cast<nb::bytes>(obj);
        const auto* ptr = static_cast<const std::uint8_t*>(view.data());
        return std::vector<std::uint8_t>(ptr, ptr + view.size());
    }
    nb::object as_bytes = nb::module_::import_("builtins").attr("bytes")(obj);
    const auto view = nb::cast<nb::bytes>(as_bytes);
    const auto* ptr = static_cast<const std::uint8_t*>(view.data());
    return std::vector<std::uint8_t>(ptr, ptr + view.size());
}

DocumentValue py_to_document_value(nb::handle obj) {
    if (nb::isinstance<nb::bool_>(obj)) return nb::cast<bool>(obj);
    if (nb::isinstance<nb::int_>(obj)) return nb::cast<std::int64_t>(obj);
    if (nb::isinstance<nb::float_>(obj)) return nb::cast<double>(obj);
    if (nb::isinstance<nb::str>(obj)) return nb::cast<std::string>(obj);
    if (nb::isinstance<nb::bytes>(obj) || nb::isinstance<nb::bytearray>(obj)) {
        auto raw = buffer_to_bytes(obj);
        const auto size = static_cast<std::uint64_t>(raw.size());
        return Blob::from_bytes(std::move(raw), BlobDType::Bytes, {size}, {});
    }
    if (nb::isinstance<nb::ndarray<>>(obj)) return ndarray_to_blob(obj);

    if (nb::isinstance<nb::dict>(obj)) {
        nb::dict d = nb::cast<nb::dict>(obj);
        if (!d.contains("$type")) throw std::invalid_argument("Expected $type key in typed value dict");
        const std::string kind = nb::cast<std::string>(d["$type"]);
        if (kind == "int") return nb::cast<std::int64_t>(d["value"]);
        if (kind == "vec3") return py_to_vec3(d["value"]);
        if (kind == "transform") {
            return Transform{
                py_to_vec3(d["translation"]),
                py_to_vec3(d["rotation"]),
                py_to_vec3(d["scale"]),
            };
        }
        if (kind == "color") {
            nb::handle val = d["value"];
            if (nb::isinstance<nb::str>(val)) {
                const auto parsed = parse_color(nb::cast<std::string>(val));
                if (!parsed) throw std::invalid_argument("Invalid color string");
                return *parsed;
            }
            nb::sequence seq = nb::cast<nb::sequence>(val);
            const std::size_t n = nb::len(seq);
            if (n != 3 && n != 4) throw std::invalid_argument("Expected 3 or 4 color channels");
            return DocumentColor{
                nb::cast<double>(seq[0]),
                nb::cast<double>(seq[1]),
                nb::cast<double>(seq[2]),
                n == 4 ? nb::cast<double>(seq[3]) : 1.0,
            };
        }
        if (kind == "ref") return Ref{nb::cast<std::string>(d["id"])};
        if (kind == "time") return Time{nb::cast<std::int64_t>(d["flicks"])};
        if (kind == "blob") {
            const std::string mime = d.contains("mime") && !d["mime"].is_none()
                ? nb::cast<std::string>(d["mime"])
                : std::string();
            nb::handle data = d["data"];
            if (nb::isinstance<nb::ndarray<>>(data)) return ndarray_to_blob(data, mime);
            const std::string dtype_name = d.contains("dtype") && !d["dtype"].is_none()
                ? nb::cast<std::string>(d["dtype"])
                : std::string("bytes");
            const auto dtype = parse_blob_dtype(dtype_name);
            if (!dtype) throw std::invalid_argument("Invalid blob dtype: " + dtype_name);
            std::vector<std::uint64_t> shape;
            if (d.contains("shape") && !d["shape"].is_none()) {
                for (nb::handle item : nb::cast<nb::sequence>(d["shape"])) {
                    shape.push_back(nb::cast<std::uint64_t>(item));
                }
            }
            return Blob::from_bytes(buffer_to_bytes(data), *dtype, std::move(shape), mime);
        }
        throw std::invalid_argument("Unsupported $type: " + kind);
    }

    if (nb::isinstance<nb::tuple>(obj) || nb::isinstance<nb::list>(obj)) return py_to_vec3(obj);
    throw std::invalid_argument("Unsupported Python value for DocumentValue");
}

nb::object document_value_to_py(const DocumentValue& value) {
    return std::visit([](const auto& v) -> nb::object {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bool> || std::is_same_v<T, std::int64_t> ||
                std::is_same_v<T, double> || std::is_same_v<T, std::string>) {
            return nb::cast(v);
        } else if constexpr (std::is_same_v<T, Vec3>) {
            nb::dict out;
            out["$type"] = "vec3";
            nb::list coords;
            coords.append(v.x);
            coords.append(v.y);
            coords.append(v.z);
            out["value"] = std::move(coords);
            return out;
        } else if constexpr (std::is_same_v<T, Transform>) {
            nb::dict out;
            out["$type"] = "transform";
            nb::list t, r, s;
            t.append(v.translation.x); t.append(v.translation.y); t.append(v.translation.z);
            r.append(v.rotation_degrees.x); r.append(v.rotation_degrees.y); r.append(v.rotation_degrees.z);
            s.append(v.scale.x); s.append(v.scale.y); s.append(v.scale.z);
            out["translation"] = std::move(t);
            out["rotation"] = std::move(r);
            out["scale"] = std::move(s);
            return out;
        } else if constexpr (std::is_same_v<T, DocumentColor>) {
            nb::dict out;
            out["$type"] = "color";
            out["value"] = format_color(v);
            return out;
        } else if constexpr (std::is_same_v<T, Ref>) {
            nb::dict out;
            out["$type"] = "ref";
            out["id"] = v.id;
            return out;
        } else if constexpr (std::is_same_v<T, Time>) {
            nb::dict out;
            out["$type"] = "time";
            out["flicks"] = v.flicks;
            return out;
        } else if constexpr (std::is_same_v<T, Blob>) {
            nb::dict out;
            out["$type"] = "blob";
            out["hash"] = v.hash;
            out["dtype"] = std::string(blob_dtype_name(v.dtype));
            nb::list shape;
            for (const auto dim : v.shape) shape.append(dim);
            out["shape"] = std::move(shape);
            out["byteSize"] = v.byte_size();
            if (!v.mime.empty()) out["mime"] = v.mime;
            return out;
        }
    }, value);
}

class NativeSession {
    mutable std::mutex mutex_;
    Session session_;

public:
    NativeSession() = default;
    ~NativeSession() {
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        stop_web();
#endif
    }

    nb::dict run_operator(const std::string& id, nb::dict params) {
        OperatorParams cpp_params;
        for (const auto& [k, v] : params) {
            cpp_params.emplace(nb::cast<std::string>(k), py_to_document_value(v));
        }
        OperatorResult result;
        {
            nb::gil_scoped_release release;
            std::lock_guard<std::mutex> lock(mutex_);
            result = session_.operators().run(id, std::move(cpp_params));
        }
        nb::dict out;
        out["done"] = result.done;
        out["reason"] = result.reason;
        out["error"] = result.error;
        nb::list created;
        for (const auto& item : result.created) created.append(item);
        out["created"] = std::move(created);
        return out;
    }

    void set_stream_override(const std::string& object_id, const std::string& prop, nb::handle value) {
        DocumentValue doc_val = py_to_document_value(value);
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        session_.set_stream_override(object_id, prop, std::move(doc_val));
    }

    bool clear_stream_override(const std::string& object_id, const std::string& prop) {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.clear_stream_override(object_id, prop);
    }

    void clear_stream_overrides(const std::string& object_id) {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        session_.clear_stream_overrides(object_id);
    }

    void clear_all_stream_overrides() {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        session_.clear_all_stream_overrides();
    }

    nb::object effective_property(const std::string& object_id, const std::string& prop) const {
        std::optional<DocumentValue> copy;
        {
            nb::gil_scoped_release release;
            std::lock_guard<std::mutex> lock(mutex_);
            if (const auto* val = session_.effective_property(object_id, prop)) copy = *val;
        }
        return copy ? document_value_to_py(*copy) : nb::none();
    }

    nb::object get_property(const std::string& object_id, const std::string& prop) const {
        std::optional<DocumentValue> copy;
        {
            nb::gil_scoped_release release;
            std::lock_guard<std::mutex> lock(mutex_);
            if (const auto* val = session_.document().get(object_id, prop)) copy = *val;
        }
        return copy ? document_value_to_py(*copy) : nb::none();
    }

    nb::object get_property_blob(const std::string& object_id, const std::string& prop) const {
        std::shared_ptr<const std::vector<std::uint8_t>> data;
        {
            nb::gil_scoped_release release;
            std::lock_guard<std::mutex> lock(mutex_);
            const auto* val = session_.effective_property(object_id, prop);
            if (!val) val = session_.document().get(object_id, prop);
            if (val) {
                if (const auto* blob = std::get_if<Blob>(val)) data = blob->data;
            }
        }
        if (!data) return nb::none();
        return nb::bytes(reinterpret_cast<const char*>(data->data()), data->size());
    }

    bool contains(const std::string& id) const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.document().contains(id);
    }

    std::string type_of(const std::string& id) const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return std::string(session_.document().type(id));
    }

    std::vector<std::string> roots() const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto& r = session_.document().roots();
        return std::vector<std::string>(r.begin(), r.end());
    }

    nb::dict objects() const {
        struct SnapshotObj {
            std::string id, type, parent;
            std::vector<std::string> children;
            Properties properties;
        };
        std::vector<SnapshotObj> snapshot;
        {
            nb::gil_scoped_release release;
            std::lock_guard<std::mutex> lock(mutex_);
            const auto& doc = session_.document();
            for (const auto& id : doc.preorder()) {
                const auto& children = doc.children(id);
                snapshot.push_back({
                    id,
                    std::string(doc.type(id)),
                    std::string(doc.parent(id)),
                    std::vector<std::string>(children.begin(), children.end()),
                    doc.properties(id),
                });
            }
        }
        nb::dict out;
        for (const auto& item : snapshot) {
            nb::dict entry;
            entry["id"] = item.id;
            entry["type"] = item.type;
            entry["parent"] = item.parent;
            nb::list ch;
            for (const auto& c : item.children) ch.append(c);
            entry["children"] = std::move(ch);
            nb::dict props;
            for (const auto& [k, v] : item.properties) {
                props[nb::cast(k)] = document_value_to_py(v);
            }
            entry["properties"] = std::move(props);
            out[nb::cast(item.id)] = std::move(entry);
        }
        return out;
    }

    std::string scene_schema_json() const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.scene_schema_json();
    }

    std::uint64_t document_revision() const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.document().revision();
    }

    std::uint64_t stream_revision() const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.stream_revision();
    }

    bool undo() {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.undo().undo();
    }

    bool redo() {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.undo().redo();
    }

    bool can_undo() const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.undo().can_undo();
    }

    bool can_redo() const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.undo().can_redo();
    }

    bool modified() const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.undo().modified();
    }

    void save_project(const std::string& path) {
        std::string error;
        bool ok = false;
        {
            nb::gil_scoped_release release;
            std::lock_guard<std::mutex> lock(mutex_);
            ok = session_.save_project_as(std::filesystem::u8path(path), &error);
        }
        if (!ok) throw std::runtime_error(error.empty() ? "Failed to save project" : error);
    }

    void open_project(const std::string& path) {
        std::string error;
        bool ok = false;
        {
            nb::gil_scoped_release release;
            std::lock_guard<std::mutex> lock(mutex_);
            ok = session_.open_project(std::filesystem::u8path(path), &error);
        }
        if (!ok) throw std::runtime_error(error.empty() ? "Failed to open project" : error);
    }

    void new_project() {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        session_.new_project();
    }

#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    void start_web(const std::string& host, std::uint16_t port, const std::string& static_dir,
            const std::string& auth_token) {
        WebBridgeOptions options;
        options.host = host;
        options.port = port;
        if (!static_dir.empty()) options.static_dir = std::filesystem::u8path(static_dir);
        options.auth_token = auth_token;
        std::string error;
        bool ok = false;
        {
            nb::gil_scoped_release release;
            std::lock_guard<std::mutex> lock(mutex_);
            ok = session_.start_web(std::move(options), &error);
        }
        if (!ok) throw std::runtime_error(error.empty() ? "Failed to start WebBridge" : error);
    }

    void stop_web() {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        session_.stop_web();
    }

    bool web_running() const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.web_running();
    }

    std::uint16_t web_port() const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.web_port();
    }

    std::string web_url() const {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.web_url();
    }
#else
    void start_web(const std::string&, std::uint16_t, const std::string&, const std::string&) {
        throw std::runtime_error("Built without RMLUI_VISUAL_WITH_WEB_BRIDGE");
    }
    void stop_web() {}
    bool web_running() const { return false; }
    std::uint16_t web_port() const { return 0; }
    std::string web_url() const { return {}; }
#endif

    bool tick() {
        nb::gil_scoped_release release;
        std::lock_guard<std::mutex> lock(mutex_);
        return session_.tick();
    }
};

} // namespace

NB_MODULE(_native, m) {
    m.doc() = "nanobind bindings for rmlui_visual headless C++ Session";

    nb::class_<NativeSession>(m, "NativeSession")
        .def(nb::init<>())
        .def("run_operator", &NativeSession::run_operator, nb::arg("id"), nb::arg("params") = nb::dict())
        .def("set_stream_override", &NativeSession::set_stream_override)
        .def("clear_stream_override", &NativeSession::clear_stream_override)
        .def("clear_stream_overrides", &NativeSession::clear_stream_overrides)
        .def("clear_all_stream_overrides", &NativeSession::clear_all_stream_overrides)
        .def("effective_property", &NativeSession::effective_property)
        .def("get_property", &NativeSession::get_property)
        .def("get_property_blob", &NativeSession::get_property_blob)
        .def("contains", &NativeSession::contains)
        .def("type_of", &NativeSession::type_of)
        .def("roots", &NativeSession::roots)
        .def("objects", &NativeSession::objects)
        .def("scene_schema_json", &NativeSession::scene_schema_json)
        .def("document_revision", &NativeSession::document_revision)
        .def("stream_revision", &NativeSession::stream_revision)
        .def("undo", &NativeSession::undo)
        .def("redo", &NativeSession::redo)
        .def("can_undo", &NativeSession::can_undo)
        .def("can_redo", &NativeSession::can_redo)
        .def("modified", &NativeSession::modified)
        .def("save_project", &NativeSession::save_project)
        .def("open_project", &NativeSession::open_project)
        .def("new_project", &NativeSession::new_project)
        .def("start_web", &NativeSession::start_web,
            nb::arg("host") = "127.0.0.1", nb::arg("port") = 0,
            nb::arg("static_dir") = "", nb::arg("auth_token") = "")
        .def("stop_web", &NativeSession::stop_web)
        .def("web_running", &NativeSession::web_running)
        .def("web_port", &NativeSession::web_port)
        .def("web_url", &NativeSession::web_url)
        .def("tick", &NativeSession::tick);
}
