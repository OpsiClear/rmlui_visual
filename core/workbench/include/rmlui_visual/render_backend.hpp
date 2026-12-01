#pragma once

namespace Rml { class RenderInterface; }

namespace rmlui_visual {

// Draws the workbench's RmlUi output. The workbench installs render_interface() for the lifetime of the
// RmlUi runtime and brackets every render with begin_frame() and end_frame().
class RenderBackend {
public:
    virtual ~RenderBackend() = default;
    virtual Rml::RenderInterface& render_interface() = 0;
    // Framebuffer pixels.
    virtual void begin_frame(int width, int height) = 0;
    virtual void end_frame() = 0;
    // Clears the frame to opaque black, between begin_frame() and end_frame().
    virtual void clear() = 0;
    // Whether the backend implements RmlUi layers and filters. Without them the workbench's popups cast no shadow,
    // because RmlUi draws a filtered element, and everything inside it, into a layer.
    virtual bool supports_layers() const { return true; }
};

}
