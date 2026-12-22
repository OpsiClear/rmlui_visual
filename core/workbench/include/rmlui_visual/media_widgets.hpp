#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/locale.hpp>
#include <cstdint>
#include <memory>
#include <string>

namespace Rml { class Element; class RenderInterface; }

namespace rmlui_visual {

// Fit a texture inside the slot using its original aspect ratio.
Rect aspect_fit(Rect slot, int texture_width, int texture_height);

// Draw a host-owned texture from an element's OnRender. Rectangles use
// framebuffer pixels relative to the element's content box. The texture can
// change every frame without rebuilding geometry or transferring pixel data.
// Reset or destroy the viewport before its renderer or GL context ends.
class TextureViewport {
    struct State;
    std::unique_ptr<State> state_;

public:
    TextureViewport();
    ~TextureViewport();
    TextureViewport(const TextureViewport&) = delete;
    TextureViewport& operator=(const TextureViewport&) = delete;

    void reset();

    // Uses the workbench's RmlUi render interface. Pass an explicit interface for
    // a host context that was configured with a different renderer.
    bool render(Rml::Element& element, std::uintptr_t texture, Rect destination, Rect clip,
        bool flip_y = false);
    bool render(Rml::RenderInterface& renderer, Rml::Element& element, std::uintptr_t texture,
        Rect destination, Rect clip, bool flip_y = false);
    bool render_fitted(Rml::Element& element, std::uintptr_t texture, int texture_width,
        int texture_height, bool flip_y = false);
};

// An axis of count frames whose last boundary is exclusive. An editor can
// share this mapping for its playhead, ticks, and inclusive trim selection.
struct TimelineAxis {
    float left = 0, right = 0;
    int count = 0;

    float x(int slot) const;
    int frameAt(float position) const;
    int boundaryAt(float position) const;
};

// Stores an inclusive seek range and position. Setters return true when the
// position changes.
class TimelineScrubber {
    int first_ = 0, last_ = 0, position_ = 0;

public:
    int first() const { return first_; }
    int last() const { return last_; }
    int position() const { return position_; }

    bool set_range(int first, int last);
    bool set_position(int position);
    bool seek_fraction(double fraction);
    bool move(int steps);
};

struct TimelineScrubberOptions {
    int count = 0;
    int first = 0;
    int last = -1; // Negative uses the final frame.
    int position = 0;
    bool enabled = true;
    std::string label = message("Timeline position");  // Shown in the selected language.
};

// The parent owns the element. User seeks dispatch a bubbling timeline-seek
// event with an integer position parameter. Option updates are silent.
Rml::Element* append_timeline_scrubber(Rml::Element& parent, TimelineScrubberOptions options = {});
bool update_timeline_scrubber(Rml::Element& element, TimelineScrubberOptions options);

}
