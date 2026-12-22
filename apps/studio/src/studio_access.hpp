#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace rmlui_visual {

struct AccessibilityFrame;
struct AccessibilityRequest;
struct GlfwInputOptions;
struct Studio;
struct StudioHost;
class StudioReader;

enum class StudioSignal { Progress, Error };

class StudioAccess {
public:
    StudioAccess();
    ~StudioAccess();
    void install(StudioHost& studio, GlfwInputOptions& routing);
    void notify(StudioHost& studio, std::string_view message, bool error);
    // The message is English, and is translated where it is read.
    void progress(StudioHost& studio, std::string_view message);
    void describe(StudioHost& studio, AccessibilityFrame& frame);
    void render(StudioHost& studio, int width, int height);
    bool open() const;
    double next_update_delay() const;
    bool route(const AccessibilityRequest& request);

    std::function<void(StudioSignal)> play;

private:
    void show(StudioHost& studio, std::string_view command);
    std::unique_ptr<StudioReader> reader_;
    std::string progress_;
};

namespace studio_check {
void check_access(Studio& studio);
}

}
