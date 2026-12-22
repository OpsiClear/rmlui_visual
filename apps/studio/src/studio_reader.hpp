#pragma once

#include <rmlui_visual/accessibility.hpp>

#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/ObserverPtr.h>

#include <cstdint>
#include <string>

namespace Rml {
class Context;
class Element;
class ElementDocument;
}

namespace rmlui_visual {

struct StudioHost;
class DawnBackend;

enum class ReaderMode { View, Help, Hover };

// A separate focus scope preserves both unfinished property edits and a picker's search and selection.
class StudioReader final : private Rml::EventListener {
    StudioHost& studio_;
    Rml::Context* context_;
    Rml::ElementDocument* document_;
    Rml::Element *panel_, *title_, *text_, *hint_, *action_, *close_;
    Rml::ObserverPtr<Rml::Element> return_content_;
    std::string return_control_, sheet_, message_, id_;
    std::uint64_t serial_ = 0, language_ = 0;
    Rect anchor_;
    ReaderMode mode_ = ReaderMode::View;
    bool visible_ = false, from_hover_ = false;
    float hover_scroll_ = 0;

    void present(ReaderMode mode, Rml::Element* focus);
    void write_labels();
    void layout();
    void dismiss();
    void activate(Rml::Element* button);
    void ProcessEvent(Rml::Event& event) override;

public:
    explicit StudioReader(StudioHost& studio);
    ~StudioReader() override;
    StudioReader(const StudioReader&) = delete;
    StudioReader& operator=(const StudioReader&) = delete;

    Rml::Context* active_context() const { return visible_ ? context_ : nullptr; }
    void open(ReaderMode mode, std::string message, Rect anchor);
    void describe(AccessibilityFrame& frame);
    bool route(const AccessibilityRequest& request);
    void render(DawnBackend& backend, int width, int height);
};

}
