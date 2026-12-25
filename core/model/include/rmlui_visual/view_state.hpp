#pragma once

#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/user_message.hpp>
#include <rmlui_visual/wait_tier.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {

// The explicit state of a data view. A failure is never shown as an empty result.
using ViewAction = CollectionEmptyAction;   // id, label, enabled
struct ViewReady {};
// wait is how long the view has waited; the default shows the plain loading text, so a caller that does not time its wait is unchanged
// query marks a wait on the view's own query, whose long message offers a way to change it
struct ViewLoading { std::string text; WaitTier wait = WaitTier::Short; bool query = false; };
struct ViewEmpty { std::string reason; std::optional<ViewAction> action; };
struct ViewPartial { std::size_t shown = 0, total = 0; std::optional<ViewAction> action; };
struct ViewStale {};
struct ViewFailed { UserMessage message; std::optional<ViewAction> action; };
using ViewState = std::variant<ViewReady, ViewLoading, ViewEmpty, ViewPartial, ViewStale, ViewFailed>;

struct ViewStateText {
    std::string_view state;   // "ready" | "loading" | "empty" | "partial" | "stale" | "failed"
    std::string text, details;
    bool alert = false, busy = false;
    std::optional<ViewAction> action;
};

std::string_view view_state_text(std::string_view view, std::string_view state);   // empty when the pair has no row
std::optional<ViewAction> view_state_action(std::string_view view, std::string_view state);
// Default failure copy for a view; an unknown view yields the default three-part failure, with the details
UserMessage view_failure(std::string_view view, std::string_view details = {});
std::vector<std::pair<std::string_view, std::string_view>> view_state_keys();     // every (view, state) row, failures as "failed"
ViewState view_state_from(const CollectionSnapshot& snapshot, std::string_view view);
ViewStateText describe_view_state(std::string_view view, const ViewState& state);

}
