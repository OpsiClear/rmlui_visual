#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/collection.hpp>

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

struct LiveRowAction {
    std::string id, title;
    ActionRegistry::Handler invoke;
    ActionRegistry::Availability status;
};

struct LiveCollection {
    std::function<std::shared_ptr<const CollectionSnapshot>()> read;
    std::vector<LiveRowAction> row_actions;
    // Optional identity for commands on the view itself. Row actions continue
    // to use the exact row supplied by the interaction.
    std::function<std::string()> view_action_item;
};

using LiveCollectionFactory = std::function<LiveCollection()>;

struct NativeProviderSource {
    struct Snapshot {
        std::shared_ptr<const CollectionSnapshot> collection;
        std::string active_item;
    };
    std::function<Snapshot()> read;
    std::function<void(std::string_view)> open;
};

}
