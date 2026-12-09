#pragma once

#include <rmlui_visual/dialog.hpp>

#include <functional>
#include <memory>

namespace Rml { class Element; }

namespace rmlui_visual {

class DialogOverlay {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    using Respond = std::function<void(const DialogResponse&)>;
    DialogOverlay(Rml::Element& parent, Respond on_response);
    ~DialogOverlay();
    void update(const DialogState& state);
};

}
