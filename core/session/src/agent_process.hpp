#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rmlui_visual {

std::filesystem::path default_agent_runtime();

// The session thread owns the process. Wake may run on a worker and must only post to the event loop.
class AgentProcess {
public:
    explicit AgentProcess(std::function<void()> wake);
    ~AgentProcess();
    AgentProcess(const AgentProcess&) = delete;
    AgentProcess& operator=(const AgentProcess&) = delete;

    void start(const std::filesystem::path& runtime);
    void send(std::string line);
    std::vector<std::string> drain();
    void stop();

private:
    struct Run;
    std::function<void()> wake_;
    std::unique_ptr<Run> run_;
};

}
