#pragma once

#include <RmlUi/Core/Decorator.h>

namespace rmlui_visual {

class RoundedBoxInstancer final : public Rml::DecoratorInstancer {
    Rml::PropertyId fill_, edge_, back_, track_;

public:
    RoundedBoxInstancer();
    Rml::SharedPtr<Rml::Decorator> InstanceDecorator(const Rml::String&, const Rml::PropertyDictionary& properties,
        const Rml::DecoratorInstancerInterface&) override;
};

}
