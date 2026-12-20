#pragma once

#include <RmlUi/Core/FontEngineInterface.h>

#include <memory>

namespace rmlui_visual {

std::unique_ptr<Rml::FontEngineInterface> make_text_font_engine();

}
