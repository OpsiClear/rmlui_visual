#pragma once

#include <rmlui_visual/extensions.hpp>

namespace rmlui_visual::detail {

using ProviderValues = std::map<std::string, std::variant<bool, std::string>, std::less<>>;
// An empty choice list declares a Boolean.
using ProviderKeys = std::map<std::string, std::vector<std::string>, std::less<>>;

struct NativeCollection {
    LiveCollection view;
    std::function<const ProviderValues&()> context;
    std::map<std::string, LiveRowAction, std::less<>> actions;
};

NativeCollection activate_native_provider(const std::filesystem::path& binary, std::string_view package,
    std::string_view source_id, const NativeProviderSource&, const ProviderKeys&);

}
