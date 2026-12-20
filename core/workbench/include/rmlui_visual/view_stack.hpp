#pragma once

#include <rmlui_visual/workbench.hpp>

namespace rmlui_visual {

struct StackSection {
    std::string view, mount;
    Rect header, body, sash;
};

// One vertical container. The host draws each view in the returned body box.
// Workbench owns the common headers, input and the visible resize grips.
class ViewStack {
    ViewLayout& layout_;
    std::string id_;
    std::vector<StackSection> sections_;
    struct Resize {
        std::string first, second;
        float y, first_height, extra, minimum, original;
    };
    std::optional<Resize> resize_;
    float minimum_ = 0, scale_ = 1;
    bool blocked_ = false;

    std::optional<Resize> pair(std::size_t first, float y) const;
    bool resize(const Resize&, float offset);

public:
    ViewStack(ViewLayout& layout, std::string container);
    void select_container(Workbench&, std::string_view container);
    const std::vector<StackSection>& present(Workbench&, Rect bounds, float scale,
        const ViewHeader::Translate& translate = {}, bool blocked = false);
    void hide(Workbench&);
    const std::vector<StackSection>& sections() const { return sections_; }
    bool owns_pointer(float x, float y) const;
    bool resizing() const { return resize_.has_value(); }
    std::string_view focused_view(const Workbench&) const;
    std::string_view tab_to_body(const Workbench&) const;
    bool focus(Workbench&, std::string_view view) const;
    bool focus(Workbench&, std::string_view view, FocusOrigin origin) const;
    bool input(Workbench&, const Input&, int keyboard_resize = 0);
    void dispatch(Workbench&);
};

}
