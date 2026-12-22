#pragma once

#include <rmlui_visual/text_engine.h>

namespace rmlui_visual {

// Invalidates layout and bitmap views but keeps registered faces and size metrics.
void text_release_glyphs(rv_text_engine* engine);

// Takes a registered fallback out of use, or puts it back at its place in the order. Its glyphs stay valid.
void text_use_fallback(rv_text_engine* engine, int face, bool used);

// Direction selects the paragraph base: 0 auto, 1 LTR, 2 RTL.
const rv_text_line* text_layout(rv_text_engine* engine, int face, int weight, int px, const char* utf8, int length,
    int max_width, int mode, int spacing, bool kerning, const char* language, int direction);

}
