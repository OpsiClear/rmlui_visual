#include "opengl_backend.hpp"

#include <GLFW/glfw3.h>
#include <RmlUi_Renderer_GL3.h>

#include <stdexcept>

namespace rmlui_visual {

struct OpenGlBackend::Impl {
    RenderInterface_GL3 renderer;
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
