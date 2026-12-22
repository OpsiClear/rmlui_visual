#include <rmlui_visual/viewport2d.hpp>
#include <rmlui_visual/locale.hpp>

#include <utility>

namespace rmlui_visual {

Viewport2DModule::Viewport2DModule(std::function<void()> on_wake) : wake_(std::move(on_wake)) {}
Viewport2DModule::~Viewport2DModule() {
    if (context_) detach(*context_);
}

std::string_view Viewport2DModule::id() const { return "viewport2d"; }

void Viewport2DModule::attach(ModuleContext& context) {
    if (context_) throw std::logic_error("Module is already attached: viewport2d");
    if (!context.gpu || !context.renderer || !context.content) return;
    auto renderer = std::make_unique<Viewport2DRenderer>(*context.gpu, nullptr, wake_);
    auto view = std::make_unique<Viewport2DView>(*context.gpu, *context.renderer, *renderer);
    Viewport2DState state;
    state.view_id = id();
    view->set_state(std::move(state));
    view->mount(*context.content, std::string(id()));
    ViewPaneDescriptor pane;
    pane.id = id();
    pane.title = context.translate && *context.translate ? (*context.translate)(message("2D Viewport")) :
        std::string(message("2D Viewport"));
    pane.default_area = ViewArea::Editor;
    pane.on_layout = [surface = view.get(), &context](const Rect& bounds) {
        surface->place(bounds, context.frame ? context.frame->framebuffer_scale : 1.f);
    };
    pane.on_visibility_changed = [surface = view.get()](bool visible) { if (!visible) surface->hide(); };
    pane.on_focus = [surface = view.get()] { surface->focus(); return true; };
    context.views.register_view(std::move(pane));
    context_ = &context;
    renderer_ = std::move(renderer);
    view_ = std::move(view);
}

void Viewport2DModule::detach(ModuleContext&) {
    if (!context_) return;
    context_->views.unregister_view(std::string(id()));
    view_.reset();
    renderer_.reset();
    context_ = nullptr;
}

bool Viewport2DModule::tick(ModuleContext&) { return view_ && view_->needs_render(); }
Viewport2DView* Viewport2DModule::view() { return view_.get(); }
Viewport2DRenderer* Viewport2DModule::renderer() { return renderer_.get(); }

}

