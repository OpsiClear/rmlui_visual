#pragma once

#include <rmlui_visual/agent_pane.hpp>
#include <rmlui_visual/agent_session.hpp>
#include <rmlui_visual/jobs.hpp>
#include <rmlui_visual/views.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace rmlui_visual {

struct Studio;
struct StudioHost;

class StudioAgent {
    struct ProjectRender {
        std::string call;
        std::uint64_t revision = 0;
        JobHandle job;
        std::optional<JobResult<std::string>> result;
    };

    StudioHost& studio_;
    const AgentDangerousAccess dangerous_access_;
    std::unique_ptr<AgentPane> pane_;
    std::optional<ProjectRender> render_;
    std::string previous_view_;
    ViewArea previous_area_ = ViewArea::SecondarySideBar;
    bool collapsed_ = false, placed_ = false, focus_ = false, attaching_ = false;

    void place(const Rect& bounds);
    const std::string& draft_conversation() const;
    void pick_image();

public:
    StudioAgent(StudioHost& studio, AgentDangerousAccess dangerous_access)
        : studio_(studio), dangerous_access_(dangerous_access) {}
    AgentPane* pane() const { return pane_.get(); }
    bool visible() const;
    void enable();
    void toggle();
    void update();
    void service_viewport(bool frame_ready);
    void shutdown();
};

namespace studio_check {
void check_agent(Studio& studio);
}

} // namespace rmlui_visual
