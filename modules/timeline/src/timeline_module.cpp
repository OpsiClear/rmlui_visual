#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/refusal_queue.hpp>
#include <rmlui_visual/scene.hpp>

#include "timeline_operators.hpp"

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

namespace {

struct TypeEntry {
    const char* type;
    const char* label;
    bool shown;
};

constexpr TypeEntry timeline_types[] = {{sequence_type, "Sequence", true}, {track_type, "Track", false},
    {clip_type, "Clip", false}, {channel_type, "Channel", false}, {key_type, "Key", false}};

// The first root of type "sequence" in document order, or empty. Costs the roots before it.
std::string first_sequence(const Document& document) {
    for (const auto& root : document.roots())
        if (document.type(root) == sequence_type) return root;
    return {};
}

// Whether the change can make another sequence the first root sequence: it creates, removes or moves the current one,
// creates or moves a root sequence, or replaces the document. It reads only what the change touched.
bool picks_again(const Document& document, const DocumentChange& change, const std::string& current) {
    if (change.replaced) return true;
    for (const auto& touched : change.changes) {
        if (touched.id == current && (touched.created || touched.removed || touched.moved)) return true;
        if ((touched.created || touched.moved) && document.contains(touched.id) &&
                document.type(touched.id) == sequence_type && document.parent(touched.id).empty())
            return true;
    }
    return false;
}

}

struct TimelineModule::Impl {
    TimelineOptions options;
    ModuleContext* context = nullptr;
    // The registry attach added the types to, and the view it added the provider to.
    ObjectTypes* types = nullptr;
    EvaluatedView* view = nullptr;
    // The module's own view when the host lends none.
    std::unique_ptr<EvaluatedView> fallback;
    std::shared_ptr<AnimationIndex> index;
    std::string provider;
    std::vector<std::string> operators;
    std::size_t subscription = 0;
    RefusalQueue refusals;
    Selection selection;
    const std::string none;
};

TimelineModule::TimelineModule(TimelineOptions options) : impl_(std::make_unique<Impl>()) {
    impl_->options = std::move(options);
}

TimelineModule::~TimelineModule() = default;

std::string_view TimelineModule::id() const { return timeline_module_id; }

void TimelineModule::attach(ModuleContext& context) {
    auto& impl = *impl_;
    if (impl.context) throw std::logic_error("Module is already attached: timeline");
    if (context.evaluated && &context.evaluated->document() != &context.document)
        throw std::logic_error("The evaluated view reads another document");
    const auto text = [&context](std::string_view english) {
        return context.translate && *context.translate ? (*context.translate)(english) : std::string(english);
    };
    std::size_t added_types = 0;
    try {
        if (context.types) {
            for (const auto& entry : timeline_types) {
                context.types->add(entry.type, {text(entry.label), entry.shown, false});
                ++added_types;
            }
        }
        // The index subscribes before the module's listener, so a pick of another sequence follows the index's own
        // update of the change, and the listener never reads the index.
        impl.index = std::make_shared<AnimationIndex>(context.document, first_sequence(context.document));
        auto provider = animation_provider(impl.index);
        provider.commit_operator = [](std::string_view property) {
            if (property == object_transform_property) return std::string(animated_transform_operator);
            if (property == object_color_property) return std::string(animated_color_operator);
            return std::string();
        };
        provider.key_operator = key_property_operator;
        impl.provider = provider.id;
        auto* view = context.evaluated;
        if (!view) {
            impl.fallback = std::make_unique<EvaluatedView>(context.document);
            view = impl.fallback.get();
        }
        view->add_provider(std::move(provider));
        impl.view = view;
        impl.operators = add_timeline_operators(context, impl.index, impl.selection);
        impl.subscription = context.document.subscribe([&impl, &document = context.document](
                const DocumentChange& change) {
            if (picks_again(document, change, impl.index->sequence()))
                impl.index->set_sequence(first_sequence(document));
            if (change.replaced) impl.selection.clear();
            else impl.selection.prune(document, change);
        });
    } catch (...) {
        for (const auto& id : impl.operators) context.operators.remove(id);
        impl.operators.clear();
        if (impl.view) impl.view->remove_provider(impl.provider);
        impl.view = nullptr;
        impl.fallback.reset();
        impl.index.reset();
        for (std::size_t i = 0; i < added_types; ++i) context.types->remove(timeline_types[i].type);
        throw;
    }
    impl.types = context.types;
    impl.context = &context;
}

void TimelineModule::detach(ModuleContext& context) {
    auto& impl = *impl_;
    if (!impl.context) return;
    context.document.unsubscribe(impl.subscription);
    for (const auto& id : impl.operators) context.operators.remove(id);
    impl.operators.clear();
    impl.view->remove_provider(impl.provider);
    impl.view = nullptr;
    impl.fallback.reset();
    impl.index.reset();
    if (impl.types)
        for (const auto& entry : timeline_types) impl.types->remove(entry.type);
    impl.types = nullptr;
    impl.refusals.clear();
    impl.selection.clear();
    impl.context = nullptr;
}

bool TimelineModule::tick(ModuleContext&) { return false; }

const std::string& TimelineModule::sequence() const {
    return impl_->index ? impl_->index->sequence() : impl_->none;
}

Selection& TimelineModule::selection() { return impl_->selection; }

const Selection& TimelineModule::selection() const { return impl_->selection; }

std::optional<OperatorResult> TimelineModule::take_refusal() { return impl_->refusals.take(); }

}
