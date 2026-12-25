#include <rmlui_visual/view_state.hpp>

#include <array>
#include <type_traits>

namespace rmlui_visual {

namespace {

// Mirrored in web/src; tests/parity/view_states.json holds both copies to the same text.
struct StateRow {
    std::string_view view, state, text, action_id, action_label;
};

struct FailureRow {
    std::string_view view, what, why, next, action_id, action_label;
};

constexpr std::array<StateRow, 14> state_rows{{
    {"table", "loading", "Loading rows\xE2\x80\xA6", {}, {}},
    {"table", "empty", "No rows yet. Rows appear here when the source publishes them.", {}, {}},
    {"table", "stale", "May be out of date", {}, {}},
    {"jobs", "loading", "Loading jobs\xE2\x80\xA6", {}, {}},
    {"jobs", "empty", "No jobs yet. Start a task to see its progress here.", {}, {}},
    {"collection", "loading", "Loading\xE2\x80\xA6", {}, {}},
    {"collection", "empty", "No items yet. Items appear here when the source lists them.", {}, {}},
    {"controls", "empty", "No controls yet. Controls appear here when a script or the host adds them.", {}, {}},
    {"log", "empty", "No log output yet. Messages appear here as tasks run.", {}, {}},
    {"scatter", "empty", "No points to plot. Points appear when the source sends samples.", {}, {}},
    {"channels", "empty", "No channels yet. Channels appear when the source lists them.", {}, {}},
    {"viewport2d", "loading", "Loading image\xE2\x80\xA6", {}, {}},
    {"viewport2d", "empty", "Nothing to show yet. Images appear here when the host adds a layer.", {}, {}},
    {"viewport2d", "partial", "Showing {shown} of {total} tiles. Retry to load the rest.", "viewport2d.retryTiles", "Retry"},
}};

constexpr std::array<FailureRow, 9> failure_rows{{
    {"table", "Could not load rows", "This table has nothing to show", "Reopen the view to try again", {}, {}},
    {"jobs", "Could not load jobs", "Running tasks are not listed", "Reopen the view to try again", {}, {}},
    {"collection", "Could not load items", "This list has nothing to show", "Reopen the view to try again", {}, {}},
    {"scatter", "Could not load the plot data", "The plot is not drawn", "Retry", "retry", "Retry"},
    {"histogram", "Could not load the histogram", "The range controls still work", "Retry", "retry", "Retry"},
    {"channels", "Could not read the channel list", "Channel settings are hidden",
        "Reload the document or fix the script that sets it", {}, {}},
    {"viewport2d", "The 2D view stopped drawing", "The image and its overlays are hidden",
        "Retry, or reload the page if it fails again", "viewport2d.restart", "Retry"},
    {"viewer", "The viewer stopped", "The viewport hit an error it cannot recover from",
        "Reload to restore the session", "viewer.reload", "Reload"},
    {"filePicker", "The file picker could not open", "No path was chosen", "Type the path in the field instead", {}, {}},
}};

// The copy for a view with no row of its own, so no state but ready ever shows blank text.
constexpr std::string_view default_loading = "Loading\xE2\x80\xA6";
constexpr std::string_view default_empty = "Nothing to show yet. Content appears here when the source sends it.";
constexpr std::string_view default_partial = "Showing {shown} of {total}. The rest could not be loaded.";
constexpr std::string_view default_stale = "May be out of date";
constexpr FailureRow default_failure{{}, "Could not load this view", "Nothing is shown here", "Reopen the view to try again", {}, {}};

// What a view calls its content in the long-wait message, and what the person can do about it.
struct LongWait {
    std::string_view noun, remedy;
};
// A first load has no filter or sort to change, so only a view's own query offers that remedy.
LongWait long_wait_for(std::string_view view, bool query) {
    if (query && view == "table") return {"rows", "Change the filter or sort to try again."};
    constexpr std::string_view remedy = "Check the connection, or keep waiting.";
    if (view == "table") return {"rows", remedy};
    if (view == "jobs") return {"jobs", remedy};
    if (view == "collection") return {"items", remedy};
    if (view == "viewport2d") return {"the image", remedy};
    return {"content", remedy};
}

const StateRow* find_state(std::string_view view, std::string_view state) {
    for (const auto& row : state_rows)
        if (row.view == view && row.state == state) return &row;
    return nullptr;
}

const FailureRow* find_failure(std::string_view view) {
    for (const auto& row : failure_rows)
        if (row.view == view) return &row;
    return nullptr;
}

std::optional<ViewAction> row_action(std::string_view id, std::string_view label) {
    if (id.empty()) return std::nullopt;
    return ViewAction{std::string(id), std::string(label), true};
}

std::string_view trim(std::string_view text) {
    constexpr std::string_view space = " \t\r\n";
    const auto first = text.find_first_not_of(space);
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(space) - first + 1);
}

std::string fill_counts(std::string text, std::size_t shown, std::size_t total) {
    const auto replace = [&text](std::string_view key, std::size_t value) {
        const auto at = text.find(key);
        if (at != std::string::npos) text.replace(at, key.size(), std::to_string(value));
    };
    replace("{shown}", shown);
    replace("{total}", total);
    return text;
}

}

std::string_view view_state_text(std::string_view view, std::string_view state) {
    const auto* row = find_state(view, state);
    return row ? row->text : std::string_view{};
}

std::optional<ViewAction> view_state_action(std::string_view view, std::string_view state) {
    if (state == "failed") {
        const auto* failure = find_failure(view);
        return failure ? row_action(failure->action_id, failure->action_label) : std::nullopt;
    }
    const auto* row = find_state(view, state);
    return row ? row_action(row->action_id, row->action_label) : std::nullopt;
}

UserMessage view_failure(std::string_view view, std::string_view details) {
    UserMessage message;
    const auto* row = find_failure(view);
    if (!row) row = &default_failure;
    message.what = std::string(row->what);
    message.why = std::string(row->why);
    message.next = std::string(row->next);
    message.action = std::string(row->action_id);
    message.details = std::string(details);
    return message;
}

std::vector<std::pair<std::string_view, std::string_view>> view_state_keys() {
    std::vector<std::pair<std::string_view, std::string_view>> keys;
    for (const auto& row : state_rows) keys.emplace_back(row.view, row.state);
    for (const auto& row : failure_rows) keys.emplace_back(row.view, "failed");
    return keys;
}

ViewState view_state_from(const CollectionSnapshot& snapshot, std::string_view view) {
    switch (snapshot.state) {
    case CollectionState::Ready: return ViewReady{};
    case CollectionState::Loading: return ViewLoading{snapshot.message};
    case CollectionState::Empty: return ViewEmpty{snapshot.message, snapshot.empty_action};
    case CollectionState::Error:
        return ViewFailed{snapshot.message.empty() ? view_failure(view) : UserMessage{snapshot.message},
            snapshot.empty_action};
    }
    return ViewReady{};
}

ViewStateText describe_view_state(std::string_view view, const ViewState& state) {
    ViewStateText out;
    const auto own_or_row = [&](const std::string& own, std::string_view name, std::string_view fallback) {
        if (!own.empty()) return own;
        const auto row = view_state_text(view, name);
        return std::string(row.empty() ? fallback : row);
    };
    std::visit([&](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, ViewReady>) {
            out.state = "ready";
        } else if constexpr (std::is_same_v<T, ViewLoading>) {
            out.state = "loading";
            out.busy = true;
            // A host's own sentence is shown as it is; otherwise the text follows the wait: blank until it is
            // long enough to label, the plain loading copy, then the message that offers a way out.
            out.text = own_or_row(value.text, "loading", default_loading);
            if (value.text.empty()) {
                if (value.wait == WaitTier::Instant || value.wait == WaitTier::Brief) out.text.clear();
                else if (value.wait == WaitTier::Long) {
                    const auto [noun, remedy] = long_wait_for(view, value.query);
                    out.text = long_wait_message(noun, remedy);
                }
            }
        } else if constexpr (std::is_same_v<T, ViewEmpty>) {
            out.state = "empty";
            out.text = own_or_row(value.reason, "empty", default_empty);
            out.action = value.action;
        } else if constexpr (std::is_same_v<T, ViewPartial>) {
            out.state = "partial";
            out.text = fill_counts(own_or_row({}, "partial", default_partial), value.shown, value.total);
            out.action = value.action ? value.action : view_state_action(view, "partial");
        } else if constexpr (std::is_same_v<T, ViewStale>) {
            out.state = "stale";
            out.text = own_or_row({}, "stale", default_stale);
        } else {
            out.state = "failed";
            out.alert = true;
            // A failure whose why and next are empty is a sentence its source supplied whole
            // (product code always composes all three parts). It is shown trimmed with no period
            // added, since appending to host text could corrupt a path or code at its end.
            auto message = value.message;
            if (trim(message.what).empty() && message.why.empty() && message.next.empty()) message = view_failure(view, message.details);
            out.text = message.why.empty() && message.next.empty() ? std::string(trim(message.what)) : format_user_message(message);
            out.details = message.details;
            out.action = value.action ? value.action : view_state_action(view, "failed");
        }
    }, state);
    return out;
}

}
