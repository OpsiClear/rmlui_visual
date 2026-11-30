#pragma once

#include <rmlui_visual/module.hpp>

#include <cstddef>
#include <string_view>

namespace rmlui_visual {

inline constexpr auto cube_object_type = "cube";
inline constexpr auto object_name_property = "name";            // std::string
inline constexpr auto object_transform_property = "transform";  // Transform
inline constexpr auto add_object_operator = "object.add";
inline constexpr auto delete_object_operator = "object.delete";
inline constexpr auto set_transform_operator = "object.set_transform";
inline constexpr auto rename_object_operator = "object.rename";

// Registers the object operators. An operator finds its object in the "object" parameter or, when it runs from
// a palette or menu, in ActionContext::item.
//   object.add            Creates cube-N, with the smallest unused N >= 1, named "Cube N", with an identity
//                         transform. A "name" parameter overrides the name.
//   object.delete         Removes the object. Disabled with "Select an object to delete." without a target.
//   object.set_transform  Parameters "object", "transform" (Transform) and an optional "gesture" (int64).
//                         Disabled without a transform. Commits that share a gesture merge into one undo step.
//   object.rename         Parameters "object" and "name". The name is trimmed; an empty one changes nothing.
// A transform or name equal to the stored one changes nothing, so it adds no undo step and keeps the redo steps.
// When the selected object stops existing, the selection becomes empty.
class SceneModule final : public Module {
    ModuleContext* context_ = nullptr;
    std::size_t subscription_ = 0;

public:
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
};

}
