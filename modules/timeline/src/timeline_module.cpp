#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/locale.hpp>

#include "timeline_view.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {

namespace {

constexpr auto no_row_reason = message("Open the menu on an object or property row.");

ActionStatus disabled(std::string reason) {
    ActionStatus status;
    status.enabled = false;
    status.disabled_reason = std::move(reason);
    return status;
}

} // namespace

struct TimelineModule::Impl final : TimelineViewHost {
    TimelineOptions options;
    ModuleContext* context = nullptr;
    TimelineController controller;
    std::vector<std::string> menu_actions;
    std::unique_ptr<TimelineView> pane;
    // The menu's actions, run in the next tick.
    std::vector<std::function<void()>> menu_runs;
    bool view_registered = false;

    std::string text(std::string_view english) const {
        const auto* translate = context ? context->translate : nullptr;
        return translate && *translate ? (*translate)(english) : std::string(english);
    }

    void add_menu_actions(ActionRegistry& registry) {
        const auto category = text(message("Timeline"));
        const auto add = [&](const char* id, const char* title, int group, int order, ActionRegistry::Handler invoke,
                ActionRegistry::Availability status) {
            registry.add_contextual({id, text(title), category, "", "", {{timeline_context_surface, group, order}}},
                std::move(invoke), std::move(status));
            menu_actions.push_back(id);
        };
        const std::pair<const char*, const char*> interpolations[] = {{"constant", message("Constant Interpolation")},
            {"linear", message("Linear Interpolation")}, {"bezier", message("Bezier Interpolation")}};
        const char* ids[] = {constant_interpolation_action, linear_interpolation_action, bezier_interpolation_action};
        for (int i = 0; i < 3; ++i) {
            const std::string name = interpolations[i].first;
            add(ids[i], interpolations[i].second, 0, i, [this, name](const ActionContext& run) {
                menu_runs.push_back([this, name, run] { set_interpolation(name, run); });
            }, [this, name](const ActionContext& run) {
                const auto polled = context->operators.poll(set_key_interpolation_operator,
                    {{"interpolation", name}}, run);
                auto status = polled ? ActionStatus() : disabled(polled.reason);
                status.checked = shared_interpolation(run) == name;
                return status;
            });
        }
        add(insert_key_here_action, message("Insert Key Here"), 2, 0, [this](const ActionContext& run) {
            const auto* target = menu_target(run);
            if (!target) return;
            menu_runs.push_back([this, target = *target] { insert_keys(target); });
        }, [this](const ActionContext& run) {
            const auto* target = menu_target(run);
            if (!target) return disabled(text(no_row_reason));
            for (const auto& params : key_runs(*target)) {
                const auto polled = context->operators.poll(key_property_operator, params);
                if (!polled) return disabled(polled.reason);
            }
            return ActionStatus();
        });
    }

    // The interpolation every key a run with the context acts on has, as key.set_interpolation chooses them: the
    // context item alone while the selection does not hold it, else the selected keys. Empty when they differ or there
    // is none.
    std::string shared_interpolation(const ActionContext& run) const {
        const auto& document = context->document;
        const auto of = [&](const std::string& key) -> std::string {
            const auto* value = document.get(key, interpolation_property);
            const auto* name = value ? std::get_if<std::string>(value) : nullptr;
            const auto interpolation = name ? parse_interpolation(*name).value_or(Interpolation::Linear) :
                Interpolation::Linear;
            return interpolation == Interpolation::Constant ? "constant" :
                interpolation == Interpolation::Bezier ? "bezier" : "linear";
        };
        const auto is_key = [&](const std::string& id) {
            return document.contains(id) && document.type(id) == key_type;
        };
        if (!run.item.empty() && !controller.selection().contains(run.item))
            return is_key(run.item) ? of(run.item) : std::string();
        std::string shared;
        for (const auto& id : controller.selection().objects()) {
            if (!is_key(id)) continue;
            const auto name = of(id);
            if (shared.empty()) shared = name;
            else if (shared != name) return {};
        }
        return shared;
    }

    // The target of the last menu request, when the run comes from that menu and its row animates something.
    const TimelineMenuTarget* menu_target(const ActionContext& run) const {
        const auto* target = pane ? pane->menu_target() : nullptr;
        return target && target->context == run && !target->components.empty() ? target : nullptr;
    }

    static std::vector<OperatorParams> key_runs(const TimelineMenuTarget& target) {
        std::vector<OperatorParams> runs;
        for (const auto& component : target.components) {
            OperatorParams params{{"object", component.object}, {"property", component.property},
                {"time", target.time}};
            if (!component.component.empty()) params["component"] = component.component;
            runs.push_back(std::move(params));
        }
        return runs;
    }

    void set_interpolation(const std::string& name, const ActionContext& run) {
        auto& operators = context->operators;
        report(run_guarded(operators, [&] {
            return operators.run(set_key_interpolation_operator, {{"interpolation", name}}, run);
        }, context->translate));
    }

    // Every run is polled before the first one, so the step never holds part of the keys; the keys the runs create are
    // then selected.
    void insert_keys(const TimelineMenuTarget& target) {
        auto& operators = context->operators;
        const auto runs = key_runs(target);
        for (const auto& params : runs) {
            auto polled = operators.poll(key_property_operator, params);
            if (!polled) {
                polled.reason = localize(polled.reason);
                return report(std::move(polled));
            }
        }
        std::vector<std::string> created;
        OperatorResult last;
        {
            std::optional<OperatorGroup> group;
            if (runs.size() > 1) group.emplace(operators, text(message("Insert Key Here")));
            for (const auto& params : runs) {
                last = run_guarded(operators, [&] { return operators.run(key_property_operator, params); },
                    context->translate);
                if (!last) break;
                for (const auto& id : last.created)
                    if (context->document.contains(id) && context->document.type(id) == key_type) created.push_back(id);
            }
        }
        if (!created.empty()) controller.selection().replace(std::move(created));
        report(std::move(last));
    }

    const std::string& current_sequence() const override { return controller.sequence(); }

    void choose_sequence(const std::string& sequence) override { controller.choose_sequence(sequence); }

    const Transport& playback() const override { return controller.transport(); }

    void seek(Time time, bool snap) override { controller.seek(time, snap); }

    bool run_action(std::string_view id) override { return controller.run_action(id); }

    void run_shortcut(std::string_view id) override {
        if (!options.use_default_shortcut || options.use_default_shortcut(id)) controller.run_action(id);
    }

    ActionStatus action_status(std::string_view id) const override { return controller.action_status(id); }

    Selection& timeline_selection() override { return controller.selection(); }

    void report(OperatorResult result) override { controller.report(std::move(result)); }

    void set_focused(bool now) override { controller.set_focused(now); }

    void add_view(ModuleContext& host) {
        pane = std::make_unique<TimelineView>(host, *this);
        ViewPaneDescriptor descriptor;
        descriptor.id = timeline_view;
        descriptor.title = text(message("Timeline"));
        descriptor.default_area = ViewArea::Panel;
        descriptor.on_layout = [this](const Rect& bounds) {
            if (pane) pane->place(bounds);
        };
        descriptor.on_visibility_changed = [this](bool visible) {
            if (!visible && pane) pane->hide();
        };
        descriptor.on_focus = [this] { return pane && pane->focus(); };
        host.views.register_view(std::move(descriptor));
        view_registered = true;
    }

    void remove_view(ModuleContext& host) {
        // Every pending draft commits as a blur would, while the operators are still registered: the focused one, the
        // ones a blur or Enter queued and the ones a hide held.
        if (pane) pane->commit_draft();
        // A registration that threw leaves another owner's view of that ID alone.
        if (std::exchange(view_registered, false)) {
            host.views.unregister_view(timeline_view);
            host.layout.remove_container(timeline_view);
        }
        pane.reset();
    }
};

TimelineModule::TimelineModule(TimelineOptions options) : impl_(std::make_unique<Impl>()) {
    impl_->options = std::move(options);
}

TimelineModule::~TimelineModule() = default;

std::string_view TimelineModule::id() const { return timeline_module_id; }

void TimelineModule::attach(ModuleContext& context) {
    auto& impl = *impl_;
    if (impl.context) throw std::logic_error("Module is already attached: timeline");
    impl.context = &context;
    try {
        impl.controller.attach({&context.document, &context.operators, &context.selection, context.types,
            context.evaluated, context.actions, context.keys, context.translate, impl.options.clock,
            [&impl](const Document& document, const DocumentChange& change) {
                if (change.replaced) impl.menu_runs.clear();
                if (impl.pane) impl.pane->document_changed(document, change);
            }});
        if (context.actions) impl.add_menu_actions(*context.actions);
        if (context.content) impl.add_view(context);
    } catch (...) {
        impl.remove_view(context);
        if (context.actions)
            for (const auto& id : impl.menu_actions) context.actions->remove(id);
        impl.menu_actions.clear();
        impl.menu_runs.clear();
        impl.controller.detach();
        impl.context = nullptr;
        throw;
    }
}

void TimelineModule::detach(ModuleContext& context) {
    auto& impl = *impl_;
    if (!impl.context) return;
    impl.remove_view(context);
    if (context.actions)
        for (const auto& id : impl.menu_actions) context.actions->remove(id);
    impl.menu_actions.clear();
    impl.menu_runs.clear();
    impl.controller.detach();
    impl.context = nullptr;
}

bool TimelineModule::tick(ModuleContext&) {
    auto& impl = *impl_;
    if (!impl.context) return false;
    // A run that replaces the document drops the runs queued after it.
    const bool ran = !impl.menu_runs.empty();
    while (!impl.menu_runs.empty()) {
        auto run = std::move(impl.menu_runs.front());
        impl.menu_runs.erase(impl.menu_runs.begin());
        run();
    }
    // The pane's input applies before the clock advances, so a pause typed or clicked while a frame showed stops on
    // that frame, as Play/Pause run between frames does.
    if (impl.pane) impl.pane->apply_input();
    impl.controller.advance();
    const bool shown_changed = impl.pane && impl.pane->tick();
    impl.controller.publish();
    return impl.controller.take_pushed_refusal() || impl.controller.transport().playing() || shown_changed || ran;
}

TimelineController& TimelineModule::controller() { return impl_->controller; }

const std::string& TimelineModule::sequence() const { return impl_->controller.sequence(); }

Selection& TimelineModule::selection() { return impl_->controller.selection(); }

const Selection& TimelineModule::selection() const { return impl_->controller.selection(); }

const Transport& TimelineModule::transport() const { return impl_->controller.transport(); }

bool TimelineModule::seek(Time time, bool snap) { return impl_->controller.seek(time, snap); }

bool TimelineModule::set_playing(bool playing) { return impl_->controller.set_playing(playing); }

void TimelineModule::set_loop(bool loop) { impl_->controller.set_loop(loop); }

std::optional<OperatorResult> TimelineModule::take_refusal() { return impl_->controller.take_refusal(); }

std::string TimelineModule::commit_draft() { return impl_->pane ? impl_->pane->commit_draft() : std::string(); }

std::optional<TimelineMenuRequest> TimelineModule::take_menu_request() {
    return impl_->pane ? impl_->pane->take_menu_request() : std::nullopt;
}

void TimelineModule::describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const {
    if (impl_->pane) impl_->pane->describe_accessibility(frame, framebuffer_scale);
}

bool TimelineModule::handle_accessibility(const AccessibilityRequest& request) {
    return impl_->pane && impl_->pane->handle_accessibility(request);
}

Canvas* TimelineModule::canvas() { return impl_->pane ? impl_->pane->canvas() : nullptr; }

Canvas* TimelineModule::ruler() { return impl_->pane ? impl_->pane->ruler() : nullptr; }

} // namespace rmlui_visual
