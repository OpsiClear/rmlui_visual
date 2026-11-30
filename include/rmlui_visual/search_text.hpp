#pragma once

#include <string>
#include <string_view>

namespace rmlui_visual {

// For search keys only. Canonical decomposition, default full case folding,
// and composition retain accents. Unicode whitespace becomes ASCII space.
// Malformed UTF-8 bytes act as separators. The source bytes are still owned by
// the caller and remain the authority for identity, display and persistence.
std::string fold_search_text(std::string_view text);

}
