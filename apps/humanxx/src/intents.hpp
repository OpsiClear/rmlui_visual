#pragma once

#include "studio.hpp"

#include <rmlui_visual/action_stories.hpp>
#include <rmlui_visual/context_keys.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace hx {

// Whether gestures act on the 3D view, which includes the wait for its first image.
bool targets_volume(const Display& display);

// Follows what the user is trying to do and suggests the next step in Display::guidance. Belongs to the UI thread.
// It records action kinds and outcomes in memory only, never settings, the subject or probe readings.
class IntentMap {
    rmlui_visual::ContextKeyService keys_;  // The recorder refers to it.
    rmlui_visual::ActionRecorder recorder_;
    std::weak_ptr<const Image> live_, reference_;
    std::optional<std::size_t> probe_;
    double image_revision_ = 0, reference_revision_ = 0, probe_revision_ = 0;

    void publish(const Display& display);
    void guide(Display& display) const;

public:
    IntentMap();
    // Call after an asynchronous result changes the display.
    void refresh(Display& display);
    // Runs dispatch, which commits the action to the display.
    void perform(const std::string& action, Display& display, const std::function<void()>& dispatch);
};

}
