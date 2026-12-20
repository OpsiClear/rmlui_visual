#include "canvas_text.hpp"

#include <rmlui_visual/detail/text_layout.hpp>

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/FontEngineInterface.h>
#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace rmlui_visual {

namespace {

Rml::StringView view_of(std::string_view text) { return {text.data(), text.data() + text.size()}; }

bool continuation(unsigned char byte) { return (byte & 0xC0) == 0x80; }

// The code point that starts at byte i, or 0 for a malformed sequence.
char32_t code_point_at(std::string_view text, std::size_t i) {
    const auto lead = static_cast<unsigned char>(text[i]);
    int length = 0;
    char32_t value = 0;
    if (lead < 0x80) return lead;
    if ((lead & 0xE0) == 0xC0) length = 2, value = lead & 0x1F;
    else if ((lead & 0xF0) == 0xE0) length = 3, value = lead & 0x0F;
    else if ((lead & 0xF8) == 0xF0) length = 4, value = lead & 0x07;
    else return 0;
    if (i + length > text.size()) return 0;
    for (int k = 1; k < length; ++k) {
        const auto byte = static_cast<unsigned char>(text[i + k]);
        if (!continuation(byte)) return 0;
        value = (value << 6) | (byte & 0x3F);
    }
    return value;
}

// Combining marks, variation selectors and the zero width joiner belong to the code point before them, so a cut never
// separates them from it.
bool attaches_to_previous(char32_t c) {
    return (c >= 0x0300 && c <= 0x036F) || (c >= 0x1AB0 && c <= 0x1AFF) || (c >= 0x1DC0 && c <= 0x1DFF) ||
        (c >= 0x20D0 && c <= 0x20FF) || (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0xFE20 && c <= 0xFE2F) || c == 0x200D;
}

}

std::vector<std::size_t> elision_cuts(std::string_view text) {
    std::vector<std::size_t> cuts{0};
    for (std::size_t i = 1; i < text.size(); ++i)
        if (!continuation(static_cast<unsigned char>(text[i])) && !attaches_to_previous(code_point_at(text, i)))
            cuts.push_back(i);
    return cuts;
}

bool CanvasText::use(Rml::Element& element, float ratio) {
    const auto& values = element.GetComputedValues();
    auto family = Rml::StringUtilities::ToLower(values.font_family());
    const bool language_changed = values.language() != language_;
    language_ = values.language();
    if (family == family_ && ratio == ratio_) return language_changed;
    family_ = std::move(family);
    ratio_ = ratio;
    sizes_.clear();
    return true;
}

void CanvasText::clear() { sizes_.clear(); }

int CanvasText::largest_px() const {
    int largest = 0;
    for (const auto& s : sizes_) largest = std::max(largest, s.px);
    return largest;
}

const CanvasText::Size* CanvasText::size(float size_dp, float ratio, CanvasStats& stats, bool bold) {
    // Clamped before rounding, so a huge size cannot overflow the integer.
    const double scaled = std::clamp(double(size_dp) * ratio, 0.0, double(canvas_max_text_px));
    const int px = std::clamp(int(std::lround(scaled)), canvas_min_text_px, canvas_max_text_px);
    const int key = px * 2 + (bold ? 1 : 0);
    for (const auto& s : sizes_)
        if (s.key == key) return &s;
    if (sizes_.size() == canvas_max_text_sizes) {
        ++stats.text_size_fallbacks;
        return &*std::min_element(sizes_.begin(), sizes_.end(), [px, bold](const Size& a, const Size& b) {
            const int da = (a.bold != bold ? 1000 : 0) + std::abs(a.px - px);
            const int db = (b.bold != bold ? 1000 : 0) + std::abs(b.px - px);
            return da < db;
        });
    }
    auto* engine = Rml::GetFontEngineInterface();
    const auto weight = bold ? Rml::Style::FontWeight::Bold : Rml::Style::FontWeight::Normal;
    const auto face = engine->GetFontFaceHandle(family_, Rml::Style::FontStyle::Normal, weight, px);
    if (!face) return nullptr;
    Size size;
    size.px = px;
    size.key = key;
    size.bold = bold;
    size.face = face;
    size.effects = engine->PrepareFontEffects(face, {});
    const auto& metrics = engine->GetFontMetrics(face);
    size.ascent = metrics.ascent;
    size.line_height = metrics.ascent + metrics.descent;
    size.version = engine->GetVersion(face);
    sizes_.reserve(canvas_max_text_sizes);
    sizes_.push_back(size);
    return &sizes_.back();
}

float CanvasText::width(const Size& size, std::string_view text) const {
    return static_cast<float>(Rml::GetFontEngineInterface()->GetStringWidth(size.face, view_of(text),
        Rml::TextShapingContext{language_}));
}

std::string CanvasText::elide(const Size& size, std::string_view text, float max_width) const {
    if (text.empty() || !(max_width > 0)) return {};
    if (width(size, text) <= max_width) return std::string(text);
    if (auto line = text_detail::elide(size.face, language_.c_str(), text, static_cast<int>(max_width)))
        return std::move(*line);
    const std::string_view mark =
        Rml::GetFontEngineInterface()->GetFontMetrics(size.face).has_ellipsis ? "\xE2\x80\xA6" : "...";
    const auto cuts = elision_cuts(text);
    std::string line;
    const auto fits = [&](std::size_t cut) {
        line.assign(text.substr(0, cut));
        while (!line.empty() && line.back() == ' ') line.pop_back();
        line += mark;
        return width(size, line) <= max_width;
    };
    if (!fits(0)) return {};
    // The widths grow with the prefix, except for kerning, so a binary search finds the longest prefix that fits.
    std::size_t low = 0, high = cuts.size() - 1;
    while (low < high) {
        const auto middle = (low + high + 1) / 2;
        if (fits(cuts[middle])) low = middle;
        else high = middle - 1;
    }
    fits(cuts[low]);
    return line;
}

void CanvasText::generate(Rml::RenderManager& rm, const Size& size, std::string_view text, Rml::Vector2f origin,
        Rml::ColourbPremultiplied color, std::vector<std::pair<Rml::Texture, Rml::Mesh>>& out, CanvasStats& stats) {
    Rml::TexturedMeshList meshes;
    Rml::GetFontEngineInterface()->GenerateString(rm, size.face, size.effects, view_of(text), origin, color, 1,
        Rml::TextShapingContext{language_}, meshes);
    ++stats.strings_generated;
    for (auto& textured : meshes) {
        auto& mesh = textured.mesh;
        if (mesh.vertices.empty()) continue;
        auto found = std::find_if(out.begin(), out.end(), [&](const auto& entry) {
            return entry.first == textured.texture;
        });
        if (found == out.end()) {
            out.emplace_back(textured.texture, std::move(mesh));
            continue;
        }
        auto& target = found->second;
        const auto base = static_cast<int>(target.vertices.size());
        target.vertices.insert(target.vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
        for (const int index : mesh.indices) target.indices.push_back(index + base);
    }
}

int CanvasText::version(int key) const {
    for (const auto& s : sizes_)
        if (s.key == key) return Rml::GetFontEngineInterface()->GetVersion(s.face);
    return 0;
}

std::vector<int> CanvasText::changed_versions() {
    std::vector<int> changed;
    auto* engine = Rml::GetFontEngineInterface();
    for (auto& s : sizes_) {
        const int now = engine->GetVersion(s.face);
        if (now == s.version) continue;
        s.version = now;
        changed.push_back(s.key);
    }
    return changed;
}

}
