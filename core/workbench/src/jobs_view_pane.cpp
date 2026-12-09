#include <rmlui_visual/jobs_view_pane.hpp>

#include "view_elements.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmlui_visual {

struct JobsViewPane::Impl final : Rml::EventListener {
    view_elements::Root root;
    Command command;
    std::string view_id;
    std::uint64_t revision = 0;
    bool built = false;

    Impl(Rml::Element& parent, Command callback) : root(parent, "rv-jobs"), command(std::move(callback)) {
        root->AddEventListener("click", this);
    }

    void update(const JobsSnapshot& snapshot) {
        if (!root || (built && snapshot.view_id == view_id && snapshot.revision == revision)) return;
        built = true;
        revision = snapshot.revision;
        view_id = snapshot.view_id;
        view_elements::clear(*root);
        if (snapshot.entries.empty()) view_elements::append(*root, "div", nullptr, "No jobs");
        for (const auto& job : snapshot.entries) {
            auto& row = *view_elements::append(*root, "div", "rv-job");
            auto& heading = *view_elements::append(row, "div", "rv-job-heading");
            view_elements::append(heading, "strong", nullptr, job.label);
            const bool cancel = job.running && job.cancellable && !job.cancelled && !job.finished;
            const bool dismiss = !job.running && (job.finished || job.cancelled || !job.error.empty());
            if (cancel || dismiss) {
                auto* button = view_elements::append(heading, "button", "rv-view-button", cancel ? "Cancel" : "Dismiss");
                button->SetAttribute("data-job", job.id);
                button->SetAttribute("data-command", cancel ? "cancel" : "dismiss");
            }
            view_elements::append(row, "div", nullptr, job.phase);
            auto* progress = view_elements::append(row, "div", "rv-job-progress");
            auto* fill = view_elements::append(*progress, "div", "rv-job-fill");
            const auto fraction = std::isfinite(job.fraction) ? std::clamp(job.fraction, 0.0, 1.0) : 0.0;
            const double percent = fraction * 100;
            fill->SetProperty("width", std::to_string(percent) + "%");
            progress->SetAttribute("role", "progressbar");
            progress->SetAttribute("aria-label", job.label);
            progress->SetAttribute("aria-valuenow", std::to_string(percent));
            if (!job.error.empty()) view_elements::append(row, "div", "rv-job-error", job.error);
        }
    }

    void ProcessEvent(Rml::Event& event) override {
        auto* button = view_elements::find_target(event, root.get(), "data-command");
        if (!button || !command) return;
        const auto view = view_id;
        auto callback = command;
        callback(view, button->GetAttribute<Rml::String>("data-job", ""),
            button->GetAttribute<Rml::String>("data-command", ""));
    }
};

JobsViewPane::JobsViewPane(Rml::Element& parent, Command callback)
    : impl_(std::make_unique<Impl>(parent, std::move(callback))) {}
JobsViewPane::~JobsViewPane() = default;
void JobsViewPane::update(const JobsSnapshot& snapshot) { impl_->update(snapshot); }

}
