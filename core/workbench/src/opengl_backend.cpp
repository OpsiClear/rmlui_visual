#include "opengl_backend.hpp"

#include <GLFW/glfw3.h>
#include <RmlUi_Renderer_GL3.h>

#include <stdexcept>

namespace rmlui_visual {
namespace {

constexpr GLenum multisample = 0x809D;  // GL_MULTISAMPLE, which the OpenGL header of Windows lacks.

// RmlUi opens an element's layer with the clipping region of what it drew before, and clears only that part of it.
// The rest would keep pixels of an earlier frame, which show in a shadow that is larger than the region.
struct Renderer final : RenderInterface_GL3 {
    Rml::LayerHandle PushLayer() override {
        const bool clipped = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST);
        const auto layer = RenderInterface_GL3::PushLayer();
        if (clipped) glEnable(GL_SCISSOR_TEST);
        return layer;
    }

    // Mesa's software renderer clips each sample by itself, which lets half of those next to the region through. There
    // the work buffers still hold an earlier frame. A full-screen quad has no edges to smooth, so it needs no samples.
    void CompositeLayers(Rml::LayerHandle source, Rml::LayerHandle destination, Rml::BlendMode blend_mode,
            Rml::Span<const Rml::CompiledFilterHandle> filters) override {
        const bool enabled = glIsEnabled(multisample);
        glDisable(multisample);
        RenderInterface_GL3::CompositeLayers(source, destination, blend_mode, filters);
        if (enabled) glEnable(multisample);
    }
};

}

struct OpenGlBackend::Impl {
    Renderer renderer;
};

OpenGlBackend::OpenGlBackend() {
    if (!RmlGL3::Initialize()) throw std::runtime_error("RmlUi OpenGL initialization failed");
    impl_ = std::make_unique<Impl>();
    if (!impl_->renderer) {
        impl_.reset();
        RmlGL3::Shutdown();
        throw std::runtime_error("RmlUi renderer initialization failed");
    }
}

OpenGlBackend::~OpenGlBackend() {
    impl_.reset();
    RmlGL3::Shutdown();
}

Rml::RenderInterface& OpenGlBackend::render_interface() { return impl_->renderer; }

void OpenGlBackend::begin_frame(int width, int height) {
    impl_->renderer.SetViewport(width, height);
    impl_->renderer.BeginFrame();
}

void OpenGlBackend::end_frame() { impl_->renderer.EndFrame(); }
void OpenGlBackend::clear() {
    impl_->renderer.Clear();
    glClearColor(0.f, 0.f, 0.f, 0.f);
}

}
