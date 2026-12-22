#pragma once

#include <RmlUi/Core/FontEngineInterface.h>

#include <memory>
#include <string_view>

namespace rmlui_visual {

std::unique_ptr<Rml::FontEngineInterface> make_text_font_engine();

// Whether a registered or an installed font has the letters of this language. True with a host's own font engine.
bool font_covers_language(std::string_view language);

}
