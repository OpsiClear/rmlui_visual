#pragma once

#include <rmlui_visual/document.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>

#include <string>
#include <string_view>

namespace Rml { class Element; }

namespace rmlui_visual {

class DawnBackend;
class GpuDevice;

// View state that modules share. It is never undoable and never stored in the Document.
struct Selection {
    std::string object;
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
};

}
