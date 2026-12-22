#include "native_provider.hpp"

#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/provider_plugin.h>
#include <algorithm>
#include <cstddef>
#include <memory>
#include <set>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace rmlui_visual::detail {
namespace {

class Library {
#ifdef _WIN32
    HMODULE handle_;
#else
    void* handle_;
#endif
public:
    explicit Library(const std::filesystem::path& path)
#ifdef _WIN32
        : handle_(LoadLibraryExW(path.c_str(), nullptr,
              LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)) {
#else
        : handle_(dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL)) {
#endif
        if (!handle_) throw std::runtime_error("Could not load native provider " + path.filename().u8string());
    }

    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle_);
#else
        dlclose(handle_);
#endif
    }

    rvis_provider_entry_v1 entry() const {
#ifdef _WIN32
        return reinterpret_cast<rvis_provider_entry_v1>(GetProcAddress(handle_, "rvis_provider_get_api_v1"));
#else
        return reinterpret_cast<rvis_provider_entry_v1>(dlsym(handle_, "rvis_provider_get_api_v1"));
#endif
    }
};

rvis_provider_text_v1 wire(std::string_view value) { return {value.data(), value.size()}; }

std::string_view text(rvis_provider_text_v1 value, std::size_t limit) {
    if (!value.size) return {};
    if (!value.data || value.size > limit) throw std::runtime_error("Invalid native provider text length");
    const std::string_view result(value.data, value.size);
    if (std::any_of(result.begin(), result.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; }))
        throw std::runtime_error("Invalid native provider text");
    return result;
}

bool local_id(std::string_view id) {
    return !id.empty() && id.front() >= 'a' && id.front() <= 'z' &&
        std::all_of(id.begin(), id.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        });
}

struct Input {
    NativeProviderSource::Snapshot source;
    std::vector<rvis_provider_row_v1> rows;

    explicit Input(const NativeProviderSource& capability) : source(capability.read()) {
        if (!source.collection) return;
        rows.reserve(source.collection->rows.size());
        for (const auto& row : source.collection->rows)
            rows.push_back({wire(row.id), wire(row.title), wire(row.detail)});
    }

    rvis_provider_input_v1 view() const {
        return {rows.data(), rows.size(), wire(source.collection->scope), wire(source.active_item)};
    }

    bool has_target(const ActionContext& target) const {
        return source.collection && source.collection->state == CollectionState::Ready &&
            !target.scope.empty() && source.collection->scope == target.scope && !target.item.empty() &&
            std::any_of(source.collection->rows.begin(), source.collection->rows.end(),
                [&](const auto& row) { return row.id == target.item; });
    }
};

struct Projection {
    const CollectionSnapshot& source;
    const ProviderKeys& keys;
    CollectionSnapshot snapshot;
    ProviderValues values;
    std::set<std::string, std::less<>> emitted;
    bool valid = true;

    template<class Write>
    int write(Write operation) noexcept {
        if (!valid) return 0;
        try { valid = operation(); }
        catch (...) { valid = false; }
        return valid ? 1 : 0;
    }

    rvis_provider_sink_v1 sink() {
        return {this,
            [](void* user, size_t index, rvis_provider_text_v1 title, rvis_provider_text_v1 detail) {
                auto& self = *static_cast<Projection*>(user);
                return self.write([&] {
                    if (index >= self.source.rows.size()) return false;
                    const auto& id = self.source.rows[index].id;
                    const auto label = text(title, 1024);
                    if (id.empty() || label.empty() || !self.emitted.insert(id).second) return false;
                    self.snapshot.rows.push_back({id, std::string(label), std::string(text(detail, 2048))});
                    return true;
                });
            },
            [](void* user, rvis_provider_text_v1 key, int value) {
                auto& self = *static_cast<Projection*>(user);
                return self.write([&] {
                    const auto at = self.keys.find(text(key, 96));
                    return at != self.keys.end() && at->second.empty() && (value == 0 || value == 1) &&
                        self.values.emplace(at->first, value == 1).second;
                });
            },
            [](void* user, rvis_provider_text_v1 key, rvis_provider_text_v1 value) {
                auto& self = *static_cast<Projection*>(user);
                return self.write([&] {
                    const auto at = self.keys.find(text(key, 96));
                    const auto choice = text(value, 96);
                    return at != self.keys.end() &&
                        std::find(at->second.begin(), at->second.end(), choice) != at->second.end() &&
                        self.values.emplace(at->first, std::string(choice)).second;
                });
            }};
    }
};

struct Instance {
    Library library;
    const rvis_provider_api_v1* api = nullptr;
    void* instance = nullptr;
    NativeProviderSource source;
    ProviderKeys keys;
    ProviderValues values;
    std::string active_item;

    Instance(const std::filesystem::path& path, std::string_view package, std::string_view source_id,
            const NativeProviderSource& capability, const ProviderKeys& keys)
        : library(path), source(capability), keys(keys) {
        const auto entry = library.entry();
        api = entry ? entry() : nullptr;
        if (!api || api->abi_version != RVIS_PROVIDER_ABI_V1 || api->struct_size < sizeof(*api))
            throw std::runtime_error("Unsupported native provider ABI for " + std::string(package));
        if (text(api->package_id, 96) != package)
            throw std::runtime_error("The native provider belongs to a different UI extension");
        if (text(api->source_id, 96) != source_id)
            throw std::runtime_error("Native provider requires host source " + std::string(text(api->source_id, 96)));
        if (!api->project || bool(api->start) != bool(api->stop) || api->action_count > 32 ||
                (api->action_count && (!api->actions || !api->status || !api->invoke)))
            throw std::runtime_error("Incomplete native provider interface for " + std::string(package));
        if (api->start && api->start(&instance) != 1)
            throw std::runtime_error("Native provider could not start for " + std::string(package));
    }

    ~Instance() { if (api->stop) api->stop(instance); }

    std::shared_ptr<const CollectionSnapshot> read() {
        values.clear();
        active_item.clear();
        const Input input(source);
        if (!input.source.collection) return {};
        const auto& original = *input.source.collection;
        if (original.state == CollectionState::Loading || original.state == CollectionState::Error)
            return std::make_shared<const CollectionSnapshot>(
                CollectionSnapshot{{}, {}, original.state, original.message});

        const auto view = input.view();
        Projection projection{original, keys};
        const auto sink = projection.sink();
        if (api->project(instance, &view, &sink) != 1 || !projection.valid ||
                projection.values.size() != keys.size())
            return std::make_shared<const CollectionSnapshot>(CollectionSnapshot{
                {}, {}, CollectionState::Error, message("The native provider returned invalid collection data.")});

        auto& snapshot = projection.snapshot;
        snapshot.state = snapshot.rows.empty() ? CollectionState::Empty : CollectionState::Ready;
        snapshot.scope = original.scope;
        if (snapshot.rows.empty()) snapshot.message = original.message;
        if (projection.emitted.count(input.source.active_item)) active_item = input.source.active_item;
        values = std::move(projection.values);
        return std::make_shared<const CollectionSnapshot>(std::move(snapshot));
    }

    ActionStatus status(std::size_t action, const ActionContext& target) const {
        const Input input(source);
        if (!input.has_target(target)) return {true, false, false, message("This item is unavailable.")};
        const auto view = input.view();
        const auto reply = api->status(instance, action, &view, wire(target.item));
        if (reply.state == RVIS_PROVIDER_ENABLED_V1) return {};
        if (reply.state == RVIS_PROVIDER_HIDDEN_V1) return {false, false};
        try { return {true, false, false, std::string(text(reply.reason, 512))}; }
        catch (const std::runtime_error&) { return {true, false, false, "The native provider returned an invalid status."}; }
    }

    void invoke(std::size_t action, const ActionContext& target) const {
        const Input input(source);
        if (!input.has_target(target)) return;
        const auto view = input.view();
        if (api->invoke(instance, action, &view, wire(target.item)) == RVIS_PROVIDER_OPEN_ITEM_V1)
            source.open(target.item);
    }
};

}

NativeCollection activate_native_provider(const std::filesystem::path& binary, std::string_view package,
        std::string_view source_id, const NativeProviderSource& source, const ProviderKeys& keys) {
    auto instance = std::make_shared<Instance>(binary, package, source_id, source, keys);
    NativeCollection result;
    result.view.read = [instance] { return instance->read(); };
    result.view.view_action_item = [instance] { return instance->active_item; };
    result.context = [instance]() -> const ProviderValues& { return instance->values; };
    std::set<std::string> ids;
    for (std::size_t i = 0; i < instance->api->action_count; ++i) {
        const auto& declared = instance->api->actions[i];
        auto id = std::string(text(declared.id, 96));
        auto title = std::string(text(declared.title, 160));
        if (!local_id(id) || !ids.insert(id).second || title.empty() || declared.is_row_action > 1)
            throw std::runtime_error("Invalid or duplicate native provider action " + id);
        LiveRowAction action{id, std::move(title), [instance, i](const ActionContext& target) {
            instance->invoke(i, target);
        }, [instance, i](const ActionContext& target) { return instance->status(i, target); }};
        if (declared.is_row_action) result.view.row_actions.push_back(std::move(action));
        else result.actions.emplace(std::move(id), std::move(action));
    }
    return result;
}

}
