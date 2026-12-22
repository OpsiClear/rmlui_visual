#include <rmlui_visual/jobs_view_pane.hpp>
#include <rmlui_visual/locale.hpp>

#include "icon_markup.hpp"
#include "view_elements.hpp"

#include <RmlUi/Core/ElementText.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <utility>

namespace rmlui_visual {

struct JobsViewPane::Impl final : Rml::EventListener {
    struct Row {
        std::string id;
        Rml::Element *item, *heading, *icon, *detail, *progress, *fill, *button = nullptr, *error = nullptr;
        std::string_view indicator;
        Rml::ElementText *label, *phase, *percent;
        double fraction = -1;
        int value = 0;
        std::uint64_t language = 0;

        static Rml::ElementText* text(Rml::Element* parent) {
            return static_cast<Rml::ElementText*>(parent->AppendChild(parent->GetOwnerDocument()->CreateTextNode("")));
        }

        Row(Rml::Element& root, const JobEntry& job) : id(job.id) {
            item = view_elements::append(root, "div", "rv-job");
            heading = view_elements::append(*item, "div", "rv-job-heading");
            icon = view_elements::append(*heading, "div", "rv-job-icon");
            label = text(view_elements::append(*heading, "strong"));
            detail = view_elements::append(*item, "div", "rv-job-detail");
            detail->SetAttribute("role", "status");
            phase = text(view_elements::append(*detail, "div", "rv-job-phase"));
            percent = text(view_elements::append(*detail, "div", "rv-job-percent"));
            progress = view_elements::append(*item, "div", "rv-job-progress");
            fill = view_elements::append(*progress, "div", "rv-job-fill");
            progress->SetAttribute("role", "progressbar");
            progress->SetAttribute("aria-valuemin", "0");
            progress->SetAttribute("aria-valuemax", "100");
        }

        void update(const JobEntry& job) {
            const bool renamed = fraction < 0 || label->GetText() != job.label;
            if (renamed) {
                label->SetText(job.label);
                label->GetParentNode()->SetAttribute("title", job.label);
                progress->SetAttribute("aria-label", job.label);
            }
            const bool translated = std::exchange(language, language_revision()) != language_revision();
            const bool terminal = job.finished || job.cancelled || !job.error.empty();
            const bool cancel = job.running && job.cancellable && !job.cancelled && !job.finished;
            const bool dismiss = !job.running && terminal;
            const bool queued = !job.running && !terminal;
            item->SetClass("queued", queued);
            const char* action = cancel ? "cancel" : dismiss ? "dismiss" : "";
            const bool had_focus = button && button->GetOwnerDocument() &&
                button->GetOwnerDocument()->GetContext()->GetFocusElement() == button;
            bool action_changed = false;
            // Never turn a queued Cancel activation into Dismiss.
            if (button && button->GetAttribute<Rml::String>("data-command", "") != action) {
                heading->RemoveChild(button);
                button = nullptr;
                action_changed = true;
            }
            if (*action && (!button || renamed || translated)) {
                const std::string caption(cancel ? localize("Cancel") : localize("Dismiss"));
                if (!button) {
                    button = view_elements::append_button(*heading, caption);
                    button->SetAttribute("data-job", id);
                    button->SetAttribute("data-command", action);
                } else static_cast<Rml::ElementText*>(button->GetLastChild()->GetFirstChild())->SetText(caption);
                button->SetAttribute("aria-label", cancel ? localize("Cancel {job}", {{"job", job.label}}) :
                    localize("Dismiss {job}", {{"job", job.label}}));
                if (had_focus && !action_changed) button->Focus(true);
            }
            set_pending(false, false);
            const auto next = queued ? fraction : std::isfinite(job.fraction) ? std::clamp(job.fraction, 0.0, 1.0) : 0.0;
            if (next != fraction) {
                fraction = next;
                value = static_cast<int>(std::lround(fraction * 100));
                const auto number = std::to_string(value);
                percent->SetText(number + "%");
                progress->SetAttribute("aria-valuenow", number);
                fill->SetProperty("width", std::to_string(fraction * 100) + "%");
                fill->SetClass("full", fraction == 1);
            }
            const std::string_view state = !job.error.empty() ? message("Failed") :
                job.cancelled ? message("Cancelled") : job.finished ? message("Completed") :
                job.running ? message("Running") : message("Queued");
            const std::string status(localize(state));
            const std::string_view glyph = !job.error.empty() ? "$(error)" : job.cancelled ? "$(stop)" :
                job.finished ? "$(check_circle)" : "";
            if (indicator != glyph || translated) {
                indicator = glyph;
                icon->SetClass("failed", !job.error.empty());
                icon->SetClass("cancelled", job.error.empty() && job.cancelled);
                icon->SetClass("completed", job.error.empty() && !job.cancelled && job.finished);
                if (glyph.empty()) {
                    view_elements::clear(*icon);
                    icon->RemoveAttribute("title");
                } else {
                    icon->SetInnerRML(glyph_markup(glyph));
                    icon->SetAttribute("title", status);
                }
            }
            // The phase is the host's text. Only the state is ours to translate.
            if (job.phase.empty() || job.phase == state) phase->SetText(status);
            else if (terminal || queued) phase->SetText(job.phase + " - " + status);
            else phase->SetText(job.phase);
            phase->GetParentNode()->SetAttribute("title", phase->GetText());
            if (!job.error.empty()) {
                if (!error) {
                    error = view_elements::append(*item, "div", "rv-job-error");
                    error->SetAttribute("role", "alert");
                    text(error);
                }
                static_cast<Rml::ElementText*>(error->GetFirstChild())->SetText(job.error);
            } else if (error) {
                item->RemoveChild(error);
                error = nullptr;
            }
        }

        std::string button_id(const std::string& owner) const {
            return owner + "/" + button->GetAttribute<Rml::String>("data-command", "") + "/" + id;
        }

        void set_pending(bool disabled, bool apply = true) {
            if (!button || !apply) return;
            if (disabled) {
                button->SetAttribute("disabled", "");
                button->SetPseudoClass("disabled", true);
            } else {
                button->RemoveAttribute("disabled");
                button->SetPseudoClass("disabled", false);
            }
        }

        std::string active_command() const {
            return button ? button->GetAttribute<Rml::String>("data-command", "") : std::string{};
        }
    };

    struct PendingCommand {
        std::string command;
        std::chrono::steady_clock::time_point at;
    };

    std::vector<Row> rows;
    std::unordered_map<std::string, PendingCommand> pending;
    view_elements::Root root;
    Command command;
    std::string view_id;
    std::uint64_t revision = 0;
    bool built = false;
    std::uint64_t language = language_revision();

    Impl(Rml::Element& parent, Command callback) : root(parent, "rv-jobs"), command(std::move(callback)) {
        root->AddEventListener("click", this);
        root->SetAttribute("aria-busy", "true");
        auto* loading = view_elements::append(*root, "div", "rv-jobs-empty", std::string(localize("Loading jobs...")));
        loading->SetClass("loading", true);
        loading->SetAttribute("role", "status");
        // No bound view ID exists until the first snapshot. Two loading panes must not alias.
        loading->SetId("jobs-loading-" + std::to_string(view_elements::next_overlay_session()));
    }

    void update(const JobsSnapshot& snapshot) {
        if (!root) return;
        const auto now = std::chrono::steady_clock::now();
        bool expired = false;
        for (auto it = pending.begin(); it != pending.end();) {
            if (now - it->second.at >= std::chrono::seconds(5)) {
                it = pending.erase(it);
                expired = true;
            } else {
                ++it;
            }
        }
        const bool translated = std::exchange(language, language_revision()) != language_revision();
        if (built && snapshot.view_id == view_id && snapshot.revision == revision && !translated) {
            if (expired) {
                for (auto& row : rows) row.set_pending(pending.count(row.id) > 0);
            }
            return;
        }
        const bool same_view = built && snapshot.view_id == view_id;
        if (!same_view) pending.clear();
        const bool rebuild = !same_view || (translated && rows.empty()) || !std::equal(rows.begin(), rows.end(), snapshot.entries.begin(),
            snapshot.entries.end(), [](const Row& row, const JobEntry& job) { return row.id == job.id; });
        std::string focused_job, focused_command;
        if (rebuild && same_view) {
            const auto* focused = root->GetContext()->GetFocusElement();
            if (belongs_to(focused, root.get())) {
                focused_job = focused->GetAttribute<Rml::String>("data-job", "");
                focused_command = focused->GetAttribute<Rml::String>("data-command", "");
            }
        }
        revision = snapshot.revision;
        if (rebuild) {
            built = true;
            view_id = snapshot.view_id;
            rows.clear();
            rows.reserve(snapshot.entries.size());
            view_elements::clear(*root);
            root->SetAttribute("aria-busy", "false");
            if (snapshot.entries.empty())
                view_elements::append(*root, "div", "rv-jobs-empty", std::string(localize("No jobs.")))->SetAttribute("role", "status");
        }
        for (std::size_t i = 0; i < snapshot.entries.size(); ++i) {
            const auto& job = snapshot.entries[i];
            auto& row = rebuild ? rows.emplace_back(*root, job) : rows[i];
            row.update(job);
            const auto active = row.active_command();
            const auto match = pending.find(job.id);
            const bool is_pending = match != pending.end() && !active.empty() && match->second.command == active;
            if (match != pending.end() && !is_pending) pending.erase(match);
            row.set_pending(is_pending);
            if (rebuild && row.button && focused_job == job.id &&
                    focused_command == active)
                row.button->Focus(true);
        }
    }

    void ProcessEvent(Rml::Event& event) override {
        auto* button = view_elements::find_target(event, root.get(), "data-command");
        if (!button || !command || button->HasAttribute("disabled")) return;
        const auto view = view_id;
        const auto job = button->GetAttribute<Rml::String>("data-job", "");
        const auto cmd = button->GetAttribute<Rml::String>("data-command", "");
        pending[job] = {cmd, std::chrono::steady_clock::now()};
        button->SetAttribute("disabled", "");
        button->SetPseudoClass("disabled", true);
        auto callback = command;
        const auto button_ref = button->GetObserverPtr();
        try {
            callback(view, job, cmd);
        } catch (...) {
            pending.erase(job);
            if (button_ref) {
                button_ref->RemoveAttribute("disabled");
                button_ref->SetPseudoClass("disabled", false);
            }
            throw;
        }
    }
};

JobsViewPane::JobsViewPane(Rml::Element& parent, Command callback)
    : impl_(std::make_unique<Impl>(parent, std::move(callback))) {}
JobsViewPane::~JobsViewPane() = default;
void JobsViewPane::update(const JobsSnapshot& snapshot) { impl_->update(snapshot); }

void JobsViewPane::describe_accessibility(AccessibilityFrame& frame, float ratio) const {
    const auto& p = *impl_;
    if (frame.modal || !p.root || !p.root->IsVisible(true)) return;
    const auto clip = element_rect(p.root.get(), ratio);
    if (!p.built) {
        frame.controls.emplace_back("host/" + p.root->GetFirstChild()->GetId(), "", std::string(localize("Loading jobs...")),
            AccessibleRole::Status, clip).live = true;
        return;
    }
    const auto owner = "host/jobs/" + p.view_id;
    frame.controls.emplace_back(owner, "", std::string(localize("Jobs")), AccessibleRole::List, clip);
    if (p.rows.empty())
        frame.controls.emplace_back(owner + "/empty", owner, std::string(localize("No jobs.")), AccessibleRole::Status,
            clip).live = true;
    const auto bounds = [&](Rml::Element* element) { return intersect(element_rect(element, ratio), clip); };
    for (const auto& row : p.rows) {
        const auto id = owner + "/item/" + row.id;
        const auto& label = row.label->GetText();
        frame.controls.emplace_back(id, owner, label, AccessibleRole::ListItem, bounds(row.item));
        auto status = label + ": " + row.phase->GetText();
        if (!row.item->IsClassSet("queued")) {
            auto& progress = frame.controls.emplace_back(owner + "/progress/" + row.id, id, label,
                AccessibleRole::ProgressBar, bounds(row.progress));
            progress.range = AccessibleRange{double(row.value), 100};
            status += ", " + row.percent->GetText();
        }
        frame.controls.emplace_back(owner + "/status/" + row.id, id, std::move(status),
            AccessibleRole::Status, bounds(row.detail)).live = true;
        if (row.error)
            frame.controls.emplace_back(owner + "/error/" + row.id, id,
                static_cast<Rml::ElementText*>(row.error->GetFirstChild())->GetText(),
                AccessibleRole::Status, bounds(row.error)).live = true;
        if (row.button) {
            const bool disabled = row.button->HasAttribute("disabled");
            auto& button = frame.controls.emplace_back(row.button_id(owner), id,
                row.button->GetAttribute<Rml::String>("aria-label", ""), AccessibleRole::Button, bounds(row.button));
            button.focusable = button.invokable = button.enabled = bool(p.command) && !disabled;
            if (p.root->GetContext()->GetFocusElement() == row.button) frame.focused = button.id;
        }
    }
}

bool JobsViewPane::accessibility_request(const AccessibilityRequest& request) {
    const auto& p = *impl_;
    if (!p.command || !p.root || !p.root->IsVisible(true)) return false;
    const auto owner = "host/jobs/" + p.view_id;
    for (const auto& row : p.rows) {
        if (!row.button || request.id != row.button_id(owner)) continue;
        if (row.button->HasAttribute("disabled")) return false;
        if (request.action == AccessibleAction::Focus) {
            row.button->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
            return row.button->Focus(true);
        }
        if (request.action != AccessibleAction::Invoke) return false;
        row.button->DispatchEvent("click", {});
        return true;
    }
    return false;
}

}
