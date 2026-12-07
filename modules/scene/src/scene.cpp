#include <rmlui_visual/scene.hpp>

namespace rmlui_visual {

std::string_view SceneModule::id() const { return "scene"; }

void SceneModule::attach(ModuleContext& context) {
    controller_.attach({&context.document, &context.operators, &context.selection, context.actions, context.types,
        [&context] { return context.types; }, context.keys, context.translate});
}

void SceneModule::detach(ModuleContext&) { controller_.detach(); }

bool SceneModule::tick(ModuleContext&) { return controller_.tick(); }

} // namespace rmlui_visual
