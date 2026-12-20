#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/jobs_view.hpp>

#include <functional>
#include <memory>
#include <string_view>

namespace Rml { class Element; }

namespace rmlui_visual {

class JobsViewPane {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    using Command = std::function<void(std::string_view view_id, std::string_view job_id, std::string_view command)>;
    JobsViewPane(Rml::Element& parent, Command on_command);
    ~JobsViewPane();
    void update(const JobsSnapshot& snapshot);
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
    bool accessibility_request(const AccessibilityRequest& request);
};

}
