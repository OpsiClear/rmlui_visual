#pragma once

#include <rmlui_visual/render_backend.hpp>

#include <memory>

namespace rmlui_visual {

// Wraps RmlUi's GL3 renderer. The window's OpenGL context must be current during creation, use and destruction.
class OpenGlBackend final : public RenderBackend {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    OpenGlBackend();
    ~OpenGlBackend() override;
    Rml::RenderInterface& render_interface() override;
    void begin_frame(int width, int height) override;
    void end_frame() override;
    void clear() override;
};

}
