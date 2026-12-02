#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/object_types.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/selection.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace Rml { class Element; }

namespace rmlui_visual {

class DawnBackend;
class GpuDevice;

using Translate = std::function<std::string(std::string_view)>;

// What the host lends its modules. Everything referenced outlives every attached module.
struct ModuleContext {
    OperatorRegistry& operators;
    // Read-only: modules change the document only through operators.
    const Document& document;
    Selection& selection;
    WorkbenchController& views;
    ViewLayout& layout;
    // The positioned element in the host's content document that module panes mount under, or null.
    Rml::Element* content = nullptr;
    // The frame the host is presenting. The host keeps it current before WorkbenchController::present().
    const Frame* frame = nullptr;
    // Null without a Dawn device. A module contributes nothing GPU-backed unless both are set.
    GpuDevice* gpu = nullptr;
    DawnBackend* renderer = nullptr;
    // Null when the host lends none. A module registers its non-undoable commands here and removes them on detach.
    // The host has the registry evaluate `when` and `enablement` against keys (ActionRegistry::use_context_keys).
    ActionRegistry* actions = nullptr;
    ContextKeyService* keys = nullptr;
    // Translates built-in English labels. Null leaves them in English.
    const Translate* translate = nullptr;
    // The object types that modules register on attach and remove on detach, which the host may also change between
    // frames. Null lists and selects every object and treats every type as spatial; the timeline requires one.
    ObjectTypes* types = nullptr;
    // Values as shown at the host's time. Null: each module reads through a pass-through view of its own. The host may
    // change the pointer between frames, and modules read it each time they need it. A lent view reads document,
    // because modules read both together: evaluated_view() throws std::logic_error for a view of another document.
    EvaluatedView* evaluated = nullptr;
};

// The context's view, or else fallback, created over context.document on first use. A module keeps fallback as a
// member and resets it on detach. Throws std::logic_error when the lent view reads another document. Modules call it
// from RmlUi event handlers, where that exception would cross RmlUi's event dispatch and reach the host, so such a
// handler guards the call.
inline const EvaluatedView& evaluated_view(const ModuleContext& context, std::unique_ptr<EvaluatedView>& fallback) {
    if (context.evaluated) {
        if (&context.evaluated->document() != &context.document)
            throw std::logic_error("The evaluated view reads another document");
        return *context.evaluated;
    }
    if (!fallback) fallback = std::make_unique<EvaluatedView>(context.document);
    return *fallback;
}

// A linked feature. attach() registers its contributions and detach() removes every one of them, so a module
// can attach again. Hosts attach modules after creating the workbench and detach them in reverse order before
// destroying it.
class Module {
public:
    virtual ~Module() = default;
    virtual std::string_view id() const = 0;
    virtual void attach(ModuleContext& context) = 0;
    virtual void detach(ModuleContext& context) = 0;
    // Hosts call it on attached modules only, once per frame after dispatching input. Inside it a module may change
    // the selection, run operators, publish context keys and request another frame by returning true. A module that
    // queued a refusal for its take_refusal() since its last tick returns true once, so a host that waits for events
    // draws the frame that shows it.
    virtual bool tick(ModuleContext&) { return false; }
};

}
