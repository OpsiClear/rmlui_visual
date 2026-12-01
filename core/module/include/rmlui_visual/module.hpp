#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>

#include <algorithm>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Rml { class Element; }

namespace rmlui_visual {

class DawnBackend;
class GpuDevice;

using Translate = std::function<std::string(std::string_view)>;

// View state that modules share. It is never undoable and never stored in the Document.
struct Selection {
    std::vector<std::string> objects;   // each ID once, in the order chosen
    std::string primary;                // empty, or the last-chosen member of objects

    bool contains(std::string_view id) const {
        return std::find(objects.begin(), objects.end(), id) != objects.end();
    }
    bool empty() const { return objects.empty(); }
    // Just this one. An empty ID clears.
    void select(std::string id) {
        clear();
        add(std::move(id));
    }
    // Ctrl+click. A removed primary passes to the last remaining ID.
    void toggle(std::string id) {
        if (id.empty()) return;
        const auto found = std::find(objects.begin(), objects.end(), id);
        if (found == objects.end()) return add(std::move(id));
        objects.erase(found);
        if (primary == id) primary = objects.empty() ? std::string() : objects.back();
    }
    // The ID becomes the primary and moves to the end of the order chosen.
    void add(std::string id) {
        if (id.empty()) return;
        const auto found = std::find(objects.begin(), objects.end(), id);
        if (found != objects.end()) objects.erase(found);
        objects.push_back(id);
        primary = std::move(id);
    }
    void clear() {
        objects.clear();
        primary.clear();
    }
    // Drops IDs the document no longer holds. A removed or missing primary passes to the last remaining ID.
    // Returns whether anything changed.
    bool prune(const Document& document) {
        const auto before = objects.size();
        objects.erase(std::remove_if(objects.begin(), objects.end(),
            [&](const std::string& id) { return !document.contains(id); }), objects.end());
        bool changed = objects.size() != before;
        if (primary.empty() ? !objects.empty() : !contains(primary)) {
            primary = objects.empty() ? std::string() : objects.back();
            changed = true;
        }
        return changed;
    }
    bool operator==(const Selection& other) const { return objects == other.objects && primary == other.primary; }
    bool operator!=(const Selection& other) const { return !(*this == other); }
};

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
};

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
    // the selection, run operators, publish context keys and request another frame by returning true.
    virtual bool tick(ModuleContext&) { return false; }
};

}
