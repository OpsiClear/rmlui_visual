#include "intents.hpp"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <vector>

namespace hx {
namespace {

using rmlui_visual::ActionStepState;
using rmlui_visual::ActionStoryCatalog;
using rmlui_visual::ActionTrigger;

constexpr std::string_view host = "desktop";

const std::vector<std::string>& commands() {
    static const std::vector<std::string> ids{"explore", "scan", "compare", "inspect", "mode", "plane", "direction",
        "window", "realism", "layer", "navigate", "protocol", "focus", "fit", "pin", "clear", "region", "case",
        "confirm", "cancel", "refresh"};
    return ids;
}

ActionStoryCatalog make_catalog() {
    ActionStoryCatalog catalog;
    catalog.interactions = {
        {"orbit", "Orbit the 3D view", {}},
        {"dolly", "Zoom the 3D view", {}},
        {"identify", "Pick a structure in 3D", {}},
        {"pan", "Pan the slice", {}},
        {"zoom", "Zoom the slice", {}},
        {"probe", "Pick a point on the slice", {}},
    };
    catalog.stories = {
        {"explore", "viewer", "explore the anatomy in 3D", "I can recognize a structure in its surroundings", {}, {}, {
            {{"explore"}, {}, "The 3D view is current", "intent == explore && imageCurrent && imageVolume", {}},
            {{"orbit", "dolly", "layer"}, {}, "The new viewpoint or layer is shown", "imageCurrent && imageVolume",
                {"imageRevision"}, true},
            {{"identify"}, {}, "The structure is identified", "imageVolume && probeLocated", {"probeRevision"}},
        }},
        {"scan", "viewer", "find tissue on a slice", "I can read its simulated properties", {}, {}, {
            {{"scan", "focus", "mode", "plane", "navigate", "pan", "zoom"}, {}, "The requested slice is shown",
                "imageCurrent && !imageVolume", {"imageRevision"}},
            {{"probe"}, {}, "The tissue at the point is reported", "probeLocated && !imageVolume", {"probeRevision"}},
        }},
        {"focus", "viewer", "scan the point I selected", "I can see that tissue in cross-section", {}, {}, {
            {{"identify", "probe"}, {}, "The point is on tissue", "probeLocated", {"probeRevision"}},
            {{"focus"}, {}, "The focused slice is shown", "imageCurrent && !imageVolume", {"imageRevision"}},
        }},
        {"compare", "viewer", "see one position in two sequences", "I can tell how their contrast differs", {}, {}, {
            {{"compare"}, {}, "The live slice matches the reference position",
                "intent == compare && imageCurrent && !imageVolume && aligned", {}},
            {{"mode"}, {}, "Another sequence is shown at that position",
                "imageCurrent && !imageVolume && aligned && contrasting", {"imageRevision"}, true},
            {{"probe"}, {}, "The tissue at the point is reported", "intent == compare && probeLocated",
                {"probeRevision"}},
        }},
        {"inspect", "viewer", "inspect a point", "I can read the details behind the image", {}, {}, {
            {{"inspect"}, {}, "The current image stays in view", "intent == inspect && imageCurrent", {}},
            {{"probe", "identify"}, {}, "The details of the point are shown", "intent == inspect && probeLocated",
                {"probeRevision"}},
        }},
        {"replace", "viewer", "study another subject or region", "I can start from fresh anatomy", {}, {}, {
            {{"region", "case"}, {}, "The app asks before it discards the subject", "confirming", {}},
            {{"confirm"}, {}, "The new subject is shown", "imageCurrent && !confirming", {"subjectRevision"}},
        }},
        {"keep", "viewer", "back out of a replacement", "I keep the current subject", {}, {}, {
            {{"region", "case"}, {}, "The app asks before it discards the subject", "confirming", {}},
            {{"cancel"}, {}, "The request is withdrawn", "!confirming", {"confirming"}},
        }},
        {"acquire", "viewer", "change how the slice is acquired", "I can see the effect on the image", {}, {}, {
            {{"mode", "plane", "direction", "window", "realism", "protocol"}, {}, "The new acquisition is shown",
                "imageCurrent && !imageVolume", {"imageRevision"}},
        }},
        {"pin", "viewer", "pin the live slice", "later changes have a new reference", {}, {}, {
            {{"pin"}, {}, "The live slice is the reference", "aligned", {"referenceRevision"}},
        }},
        {"reframe", "viewer", "reset the view", "I can find the anatomy again", {}, {}, {
            {{"fit"}, {}, "The whole view is shown", "imageCurrent", {"imageRevision"}},
        }},
        {"clear", "viewer", "clear the inspected point", "the image is unmarked", {}, {}, {
            {{"clear"}, {}, "No point is selected", "!probeReady", {}},
        }},
        {"sync", "viewer", "refresh the workstation", "it matches the running studio", {}, {}, {
            {{"refresh"}, {}, "The studio is connected and the image is current", "imageCurrent", {}},
        }},
    };
    const auto problems = rmlui_visual::action_story_problems(catalog, commands(), host);
    if (!problems.empty()) throw std::logic_error("Invalid HumanXX stories: " + problems.front());
    return catalog;
}

// Drops the parameter, and names a gesture by the view it moves.
std::string_view action_kind(std::string_view action, bool volume) {
    if (action == "drag") return volume ? "orbit" : "pan";
    if (action == "wheel") return volume ? "dolly" : "zoom";
    if (action == "point") return volume ? "identify" : "probe";
    const auto colon = action.find(':');
    const auto name = action.substr(0, colon);
    if (name != "adjust" && name != "set") return name;
    const auto field = colon == std::string_view::npos ? std::string_view{} : action.substr(colon + 1);
    return field == "slice" || field == "zoom" || field == "panX" || field == "panY" ? "navigate" : "protocol";
}

auto position(const Controls& c) { return std::tie(c.plane, c.slice, c.zoom, c.panX, c.panY); }

auto protocol(const Controls& c) {
    return std::tie(c.mode, c.direction, c.window, c.realism, c.thickness, c.tr, c.te, c.ti, c.bValue, c.noise,
        c.energy, c.photons, c.frequency, c.range, c.time);
}

// Session drops the images and the probe when the anatomy changes, so they always show the current subject.
bool shows_request(const Display& display) {
    if (!display.live || !display.connected || display.busy || !display.error.empty()) return false;
    const auto& image = *display.live;
    if (image.volume) return image.controls.layer == display.controls.layer;
    return position(image.controls) == position(display.controls) &&
        protocol(image.controls) == protocol(display.controls);
}

bool replaced(std::weak_ptr<const Image>& seen, const std::shared_ptr<const Image>& image) {
    if (!image || seen.lock() == image) return false;
    seen = image;
    return true;
}

std::string_view intent_name(Intent intent) {
    switch (intent) {
    case Intent::Explore: return "explore";
    case Intent::Scan: return "scan";
    case Intent::Compare: return "compare";
    case Intent::Inspect: return "inspect";
    }
    return {};
}

}

bool targets_volume(const Display& display) {
    return display.intent == Intent::Explore || (display.live && display.live->volume);
}

IntentMap::IntentMap() : recorder_(make_catalog(), host, keys_) {}

void IntentMap::publish(const Display& display) {
    keys_.set_string("intent", intent_name(display.intent));
    keys_.set("confirming", !display.confirmation.empty());
    keys_.set("imageVolume", display.live && display.live->volume);
    keys_.set("imageCurrent", shows_request(display));
    if (replaced(live_, display.live)) keys_.set("imageRevision", ++image_revision_);

    // These describe the requested slice. The stories also require that the image shows it.
    const auto* reference = display.reference.get();
    keys_.set("aligned", reference && !reference->volume &&
        position(reference->controls) == position(display.controls));
    keys_.set("contrasting", reference && reference->controls.mode != display.controls.mode);
    if (replaced(reference_, display.reference)) keys_.set("referenceRevision", ++reference_revision_);

    // Slices report "inside" and 3D picks report "hit", which also covers hair and clothing.
    const auto& probe = display.probe;
    const bool ready = probe.is_object() && !probe.empty();
    keys_.set("probeReady", ready);
    keys_.set("probeLocated", ready && probe.value("inside", probe.value("hit", false)) &&
        !probe.value("auxiliary", false));
    if (!ready) {
        probe_.reset();
    } else if (const auto hash = std::hash<Json>{}(probe); probe_ != hash) {
        probe_ = hash;
        keys_.set("probeRevision", ++probe_revision_);
    }

    if (const auto stats = display.state.find("stats"); stats != display.state.end())
        keys_.set("subjectRevision", stats->value("sceneRevision", 0.0));

    // Each intent has a story of the same name, and the hints come from that one.
    if (const auto story = intent_name(display.intent); recorder_.followed() != story) recorder_.follow(story);
}

void IntentMap::guide(Display& display) const {
    // A pending step counts, so that the text does not flicker while the image follows a drag.
    const auto tried = [&](std::string_view id, std::size_t step) {
        const auto& stories = recorder_.progress();
        const auto story = std::find_if(stories.begin(), stories.end(), [&](const auto& s) { return s.story == id; });
        return story->steps[step] == ActionStepState::Pending || story->steps[step] == ActionStepState::Met;
    };
    const auto next = [&]() -> std::string_view {
        if (!display.confirmation.empty()) return "Confirm to replace this subject, or Cancel to keep it";
        // The status line already explains these.
        if (!display.connected || !display.error.empty()) return {};
        if (!display.live) return display.busy ? "" : "Refresh to load an image";

        const bool located = keys_.truthy("probeLocated");
        if (keys_.truthy("probeReady") && !located) return "No tissue at that point. Click on the anatomy";
        switch (display.intent) {
        case Intent::Explore:
            if (located) return "Choose Scan here to see this structure in cross-section";
            return tried("explore", 1) ? "Click a structure to identify it" :
                "Drag to orbit, scroll to zoom, or choose a layer";
        case Intent::Scan:
            if (located) return "Open Compare to see this position in another sequence";
            return tried("scan", 0) ? "Click the image to identify tissue" :
                "Choose a sequence, or use the arrow keys to change slice";
        case Intent::Compare:
            if (!display.reference) return "Pin a slice to use it as the reference";
            if (!keys_.truthy("aligned")) return "The views differ in position. Pin to match the reference";
            if (!keys_.truthy("contrasting")) return "Choose another sequence to compare at this position";
            return located ? "Change slice to look elsewhere, or pin a new reference" :
                "Click the live image to inspect this position";
        case Intent::Inspect:
            return located ? "Choose Scan here for a focused slice, or click another point" :
                "Click the image to inspect a point";
        }
        return {};
    };
    display.guidance = next();
}

void IntentMap::refresh(Display& display) {
    publish(display);
    recorder_.refresh();
    guide(display);
}

void IntentMap::perform(const std::string& action, Display& display, const std::function<void()>& dispatch) {
    publish(display);
    const auto run = [&] {
        dispatch();
        publish(display);
    };
    const auto kind = action_kind(action, targets_volume(display));
    const auto& gestures = recorder_.catalog().interactions;
    if (std::any_of(gestures.begin(), gestures.end(), [&](const auto& gesture) { return gesture.id == kind; }))
        recorder_.perform(kind, ActionTrigger::Gesture, run);
    else if (std::find(commands().begin(), commands().end(), kind) != commands().end())
        // Session::command() does not say whether a key or a click sent it. The stories accept either.
        recorder_.perform(kind, ActionTrigger::Click, run);
    else
        run();
    guide(display);
}

}
