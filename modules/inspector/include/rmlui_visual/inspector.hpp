#pragma once

#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/property_panel.hpp>

#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

namespace rmlui_visual {

inline constexpr auto outliner_view = "inspector.outliner";
inline constexpr auto properties_view = "inspector.properties";

// One row per object in creation order, titled with its name and detailed with its type. Empty documents show
// "No objects yet." with an "Add Cube" empty action that runs object.add.
CollectionSnapshot outliner_snapshot(const Document& document);
// The object's Properties form, or nothing for a missing object. The form has the name, then location,
// rotation (degrees) and scale for X, Y and Z.
std::vector<PropertyField> property_fields(const Document& document, std::string_view object);
// Applies one committed form value through object.rename or object.set_transform. Returns false, changing
// nothing, for an invalid draft, an unknown field or a missing object.
bool commit_property(OperatorRegistry& operators, const Document& document, std::string_view object,
    std::string_view field, std::string_view draft);

// The Outliner in the primary side bar, and Properties in the secondary side bar. Properties needs
// ModuleContext::content; without it only the Outliner is contributed.
class InspectorModule final : public Module {
    class PropertiesPane;

    ModuleContext* context_ = nullptr;
    std::unique_ptr<PropertiesPane> pane_;
    std::shared_ptr<const CollectionSnapshot> outliner_;
    std::size_t subscription_ = 0;

public:
    InspectorModule();
    ~InspectorModule() override;
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
};

}
