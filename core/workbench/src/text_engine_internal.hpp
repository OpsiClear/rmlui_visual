#pragma once

#include <rmlui_visual/text_engine.h>

namespace rmlui_visual {

// Invalidates layout and bitmap views but keeps registered faces and size metrics.
void text_release_glyphs(rv_text_engine* engine);

// Direction selects the paragraph base: 0 auto, 1 LTR, 2 RTL.
const rv_text_line* text_layout(rv_text_engine* engine, int face, int weight, int px, const char* utf8, int length,
    int max_width, int mode, int spacing, bool kerning, const char* language, int direction);

}
