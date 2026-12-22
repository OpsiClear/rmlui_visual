#include "text_font_engine.hpp"

#include "system_fonts.hpp"
#include "text_engine_internal.hpp"
#include <rmlui_visual/detail/text_layout.hpp>
#include <rmlui_visual/icons.hpp>
#include <rmlui_visual/locale.hpp>

#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/FontEffect.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/RenderManager.h>
#include <RmlUi/Core/StringUtilities.h>

#include <ft2build.h>
#include <freetype/freetype.h>
#include <freetype/ftmm.h>
#include <freetype/tttables.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

using Rml::Style::FontStyle;
using Rml::Style::FontWeight;

// Registration keeps this face only for color fonts. Shaping, advances and coverage masks still come from the
// shared engine, whose packed alpha ABI cannot carry premultiplied color.
struct FontInfo {
    FT_Library library = nullptr;
    FT_Face face = nullptr;
    FT_MM_Var* variations = nullptr;
    int px = 0, strike = 0;

    FontInfo(Rml::Span<const Rml::byte> bytes, int index) {
        if (FT_Init_FreeType(&library) || FT_New_Memory_Face(library, bytes.data(), static_cast<FT_Long>(bytes.size()),
                index, &face)) return;
        if (index < 0x10000 && FT_HAS_MULTIPLE_MASTERS(face)) FT_Get_MM_Var(face, &variations);
    }

    FontInfo(FontInfo&& other) noexcept : library(std::exchange(other.library, nullptr)),
        face(std::exchange(other.face, nullptr)), variations(std::exchange(other.variations, nullptr)),
        px(other.px), strike(other.strike) {}

    ~FontInfo() {
        if (variations) FT_Done_MM_Var(library, variations);
        if (face) FT_Done_Face(face);
        if (library) FT_Done_FreeType(library);
    }

    int weight() const {
        const auto* os2 = static_cast<const TT_OS2*>(FT_Get_Sfnt_Table(face, FT_SFNT_OS2));
        if (os2 && os2->usWeightClass) return os2->usWeightClass;
        return static_cast<int>(face->style_flags & FT_STYLE_FLAG_BOLD ? FontWeight::Bold : FontWeight::Normal);
    }

    struct Instance { int index, width_distance; };

    std::map<int, Instance> weights(int index, FontWeight requested) const {
        std::map<int, Instance> result;
        if (variations) {
            for (unsigned i = 0; i < variations->num_namedstyles; ++i) {
                int wght = 0, wdth = 100;
                for (unsigned a = 0; a < variations->num_axis; ++a) {
                    const auto tag = variations->axis[a].tag;
                    const int value = static_cast<int>(variations->namedstyle[i].coords[a] >> 16);
                    if (tag == FT_MAKE_TAG('w', 'g', 'h', 't')) wght = value;
                    if (tag == FT_MAKE_TAG('w', 'd', 't', 'h')) wdth = value;
                }
                if (wght <= 0) continue;
                const Instance instance{index | static_cast<int>((i + 1) << 16), std::abs(wdth - 100)};
                auto [it, inserted] = result.try_emplace(wght, instance);
                if (!inserted && instance.width_distance < it->second.width_distance) it->second = instance;
            }
        }
        if (result.empty()) result[requested == FontWeight::Auto ? weight() : static_cast<int>(requested)] = {index, 0};
        return result;
    }

    bool set_size(int size) {
        if (px == size) return true;
        px = strike = 0;
        if (FT_Set_Char_Size(face, 0, size * 64, 0, 0)) {
            // Mirror the shared engine's strike choice: smallest at least as large as the em, else largest.
            const auto ppem = [&](int i) { return int((face->available_sizes[i].y_ppem + 32) / 64); };
            int best = -1, distance = INT_MAX;
            for (int i = 0; i < face->num_fixed_sizes; ++i) {
                const int delta = ppem(i) - size;
                const int score = delta < 0 ? INT_MAX / 2 - delta : delta;
                if (score < distance) {
                    best = i;
                    distance = score;
                }
            }
            if (best < 0 || FT_Select_Size(face, best)) return false;
            if (ppem(best) > size) strike = ppem(best);
        }
        px = size;
        return true;
    }

    const FT_Bitmap* color_bitmap(int id, int size, Rml::FontGlyph& data) {
        if (!set_size(std::min(size, 1024)) || FT_Load_Glyph(face, id, FT_LOAD_COLOR)) return nullptr;
        const auto slot = face->glyph;
        if (slot->metrics.width > 4096 * 64 || slot->metrics.height > 4096 * 64 ||
                FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL)) return nullptr;
        const auto& bitmap = slot->bitmap;
        if (bitmap.pixel_mode != FT_PIXEL_MODE_BGRA || !bitmap.buffer || bitmap.width > 4096 || bitmap.rows > 4096)
            return nullptr;
        const auto scale = [&](std::int64_t units) { return int(strike ? units * px / strike : units); };
        data.bearing = {scale(slot->bitmap_left), scale(slot->bitmap_top)};
        data.bitmap_dimensions = {scale(bitmap.width), scale(bitmap.rows)};
        data.color_format = Rml::ColorFormat::RGBA8;
        return &bitmap;
    }
};

struct Face {
    Rml::String family;  // Empty for an installed font, which no style can name.
    FontStyle style;
    bool can_slant;
    int weight, id;
    std::unique_ptr<FontInfo> color;
    // Icons and fixed-width text keep their face, whichever letters it lacks.
    bool plain_text = false;
    std::string language{};  // The one that lacks_letters is about.
    bool lacks_letters = false;
};

// An installed font, opened the first time that text needs it.
struct SystemFace {
    std::optional<MappedFile> file;
    int index = 0;
    std::unique_ptr<FontInfo> info;  // Null when the font is not installed.
};

// The installed fonts in use for one shape of Han characters and one weight class.
struct SystemFaces {
    std::vector<int> ids;  // In the order they are tried.
    int text = 0;  // The system's own text face among them.
    std::set<const SystemFont*> used;
    std::set<unsigned> missing;  // Characters that no installed font has.
};

void copy_color(const FT_Bitmap& bitmap, Rml::Vector2i size, Rml::byte* out, int stride) {
    const int w = int(bitmap.width), h = int(bitmap.rows);
    const auto row = [&](int y) {
        return bitmap.buffer + (bitmap.pitch < 0 ? y + 1 - h : y) * bitmap.pitch;
    };
    if (w == size.x && h == size.y) {
        for (int y = 0; y < h; ++y) {
            const auto* src = row(y);
            auto* dst = out + y * stride;
            for (int x = 0; x < w; ++x, src += 4, dst += 4) {
                dst[0] = src[2];
                dst[1] = src[1];
                dst[2] = src[0];
                dst[3] = src[3];
            }
        }
        return;
    }
    // Filter all four premultiplied channels with the same integer area weights as the shared coverage mask.
    const unsigned area = w * h;
    for (int y = 0; y < size.y; ++y) {
        auto* dst = out + y * stride;
        for (int x = 0; x < size.x; ++x, dst += 4) {
            unsigned sum[4]{};
            for (int sy = y * h / size.y; sy * size.y < (y + 1) * h; ++sy) {
                const auto* src = row(sy);
                const int dy = std::min((sy + 1) * size.y, (y + 1) * h) - std::max(sy * size.y, y * h);
                for (int sx = x * w / size.x; sx * size.x < (x + 1) * w; ++sx) {
                    const int dx = std::min((sx + 1) * size.x, (x + 1) * w) - std::max(sx * size.x, x * w);
                    const unsigned weight = dx * dy;
                    for (int c = 0; c < 4; ++c) sum[c] += src[4 * sx + c] * weight;
                }
            }
            std::swap(sum[0], sum[2]);
            for (int c = 0; c < 4; ++c) dst[c] = static_cast<Rml::byte>((sum[c] + area / 2) / area);
        }
    }
}

struct Page {
    int side;
    int x = 1, y = 1, row = 0;
    bool uploaded = false;
    std::uint64_t last_used_frame = 0;
    std::vector<Rml::byte> pixels;
    Rml::CallbackTextureSource texture;

    explicit Page(int side) : side(side), pixels(4 * side * side), texture(source()) {}

    Rml::CallbackTextureSource source() {
        return Rml::CallbackTextureSource([this](const Rml::CallbackTextureInterface& target) {
            uploaded = true;
            return target.GenerateTexture({pixels.data(), pixels.size()}, {side, side});
        });
    }

    bool place(Rml::Vector2i size, Rml::Vector2i& at) {
        // One transparent texel separates neighboring glyphs under linear filtering.
        if (size.x + 2 > side) return false;
        if (x + size.x >= side) {
            x = 1;
            y += row + 1;
            row = 0;
        }
        if (y + size.y >= side) return false;
        at = {x, y};
        x += size.x + 1;
        row = std::max(row, size.y);
        return true;
    }

    void replace(Rml::RenderManager& manager, Rml::TexturedMeshList& meshes) {
        // RmlUi takes texture views, not leases. Retarget earlier lines of this very element before dropping the old
        // binding; already retained elements and canvas tiles will pick up the new binding through GetVersion.
        auto next = source();
        if (!meshes.empty()) {
            const auto old = texture.GetTexture(manager);
            for (auto& mesh : meshes)
                if (mesh.texture == old) mesh.texture = next.GetTexture(manager);
        }
        texture = std::move(next);
        uploaded = false;
    }
};

struct GlyphBox {
    Page* page = nullptr;
    Rml::Vector2f offset, dimensions, uv0, uv1;
    float baseline = 0;
    bool color = false;
};

using GlyphMap = std::unordered_map<std::uint64_t, GlyphBox>;

std::uint64_t glyph_key(const rv_text_glyph& glyph) {
    return (static_cast<std::uint64_t>(glyph.face) << 32) | static_cast<unsigned>(glyph.id);
}

struct FontSize {
    // Both handles live in the same stable map entry and share shaping, atlas pages and invalidation.
    struct Handle { FontSize& size; bool oblique; };
    Handle native{*this, false}, synthetic{*this, true};
    int face, weight, version;
    Rml::FontMetrics metrics;
    std::vector<std::unique_ptr<Page>> pages;
    GlyphMap glyphs;
    std::map<const Rml::FontEffect*, GlyphMap> effects;
    std::vector<rv_text_glyph> pending;

    // Batch the glyphs encountered during layout into the first texture upload, without rasterizing in width queries.
    void queue(const rv_text_line& line) {
        for (int i = 0; i < line.count && pending.size() < 256; ++i) {
            const auto& glyph = line.glyphs[i];
            if (glyphs.try_emplace(glyph_key(glyph)).second) pending.push_back(glyph);
        }
    }
};

const FontSize::Handle& font_handle(Rml::FontFaceHandle handle) {
    return *reinterpret_cast<const FontSize::Handle*>(handle);
}

struct Draw {
    rv_text_engine* engine;
    const std::vector<Face>& faces;
    std::map<std::pair<int, int>, FontSize>& sizes;
    FontSize& size;
    bool oblique;
    int& revision;
    std::size_t& atlas_bytes;
    std::uint64_t frame;
    Rml::RenderManager& manager;
    Rml::TexturedMeshList& meshes;

    void trim_atlases() {
        static constexpr std::size_t max_atlas_bytes = 64u * 1024 * 1024;
        if (atlas_bytes <= max_atlas_bytes) return;
        for (auto& entry : sizes) {
            auto& other = entry.second;
            if (&other == &size || (other.pages.empty() && other.glyphs.empty() && other.effects.empty())) continue;
            for (const auto& page : other.pages) atlas_bytes -= page->pixels.size();
            other.pages.clear();
            GlyphMap{}.swap(other.glyphs);
            other.effects.clear();
            other.pending.clear();
            other.version = ++revision;
            if (atlas_bytes <= max_atlas_bytes) break;
        }
        if (atlas_bytes <= max_atlas_bytes) return;
        bool evicted = false;
        for (auto it = size.pages.begin(); it != size.pages.end() && atlas_bytes > max_atlas_bytes;) {
            if ((*it)->last_used_frame >= frame) {
                ++it;
                continue;
            }
            const Page* dead_page = it->get();
            for (auto g = size.glyphs.begin(); g != size.glyphs.end();) {
                if (g->second.page == dead_page) g = size.glyphs.erase(g);
                else ++g;
            }
            for (auto& [eff, map] : size.effects) {
                (void)eff;
                for (auto g = map.begin(); g != map.end();) {
                    if (g->second.page == dead_page) g = map.erase(g);
                    else ++g;
                }
            }
            atlas_bytes -= std::min(atlas_bytes, dead_page->pixels.size());
            it = size.pages.erase(it);
            evicted = true;
        }
        if (evicted) size.version = ++revision;
    }

    GlyphBox raster(const rv_text_glyph& glyph, const Rml::FontEffect* effect = nullptr) {
        Rml::FontGlyph data;
        data.advance = glyph.advance;
        const auto& source = faces[glyph.face - 1].color;
        const auto* bgra = source ? source->color_bitmap(glyph.id, size.metrics.size, data) : nullptr;
        if (!bgra) {
            const auto* bitmap = rv_text_raster(engine, glyph.face, glyph.id, size.metrics.size);
            if (!bitmap || !bitmap->alpha) return {};
            data.bearing = {bitmap->left, bitmap->top};
            data.bitmap_data = bitmap->alpha;
            data.bitmap_dimensions = {bitmap->width, bitmap->height};
        }
        auto dimensions = data.bitmap_dimensions;
        if (!dimensions.x || !dimensions.y) return {};
        Rml::Vector2i offset{};
        if (effect) {
            if (bgra) {
                // Effects receive packed RGBA, while the base layer writes directly into its atlas.
                data.bitmap_owned_data.reset(new Rml::byte[4 * dimensions.x * dimensions.y]);
                copy_color(*bgra, dimensions, data.bitmap_owned_data.get(), 4 * dimensions.x);
                data.bitmap_data = data.bitmap_owned_data.get();
            }
            if (!effect->GetGlyphMetrics(offset, dimensions, data)) return {};
            if (!effect->HasUniqueTexture()) {
                auto box = base(glyph);
                box.offset += Rml::Vector2f(offset);
                return box;
            }
        }
        if (dimensions.x <= 0 || dimensions.y <= 0 || dimensions.x > 4094 || dimensions.y > 4094) return {};
        Rml::Vector2i at;
        if (size.pages.empty() || !size.pages.back()->place(dimensions, at)) {
            int side = size.metrics.size <= 12 ? 128 : 256;
            while (side < std::max(dimensions.x, dimensions.y) + 2) side *= 2;
            size.pages.push_back(std::make_unique<Page>(side));
            size.pages.back()->last_used_frame = frame;
            atlas_bytes += size.pages.back()->pixels.size();
            trim_atlases();
            size.pages.back()->place(dimensions, at);
        }
        auto& page = *size.pages.back();
        page.last_used_frame = frame;
        if (page.uploaded) {
            page.replace(manager, meshes);
            size.version = ++revision;
        }
        auto* target = page.pixels.data() + 4 * (at.y * page.side + at.x);
        if (effect) {
            effect->GenerateGlyphTexture(target, dimensions, page.side * 4, data);
        } else if (bgra) {
            copy_color(*bgra, dimensions, target, page.side * 4);
        } else {
            const auto* alpha = data.bitmap_data;
            for (int y = 0; y < dimensions.y; ++y) {
                auto* row = target + 4 * y * page.side;
                for (int x = 0; x < dimensions.x; ++x, row += 4)
                    row[0] = row[1] = row[2] = row[3] = *alpha++;
            }
        }
        offset += Rml::Vector2i(data.bearing.x, -data.bearing.y);
        // Include symmetric effect padding, but leave the shadow or glow translation outside the shear.
        const float baseline = data.bearing.y + .5f * (dimensions.y - data.bitmap_dimensions.y);
        const float scale = 1.f / page.side;
        return {&page, Rml::Vector2f(offset), Rml::Vector2f(dimensions), Rml::Vector2f(at) * scale,
            Rml::Vector2f(at + dimensions) * scale, baseline, bgra != nullptr};
    }

    const GlyphBox& base(const rv_text_glyph& glyph) {
        auto [it, inserted] = size.glyphs.try_emplace(glyph_key(glyph));
        if (inserted) it->second = raster(glyph);
        return it->second;
    }

    void prepare() {
        const bool first = size.pages.empty();
        for (const auto& glyph : size.pending) size.glyphs.at(glyph_key(glyph)) = raster(glyph);
        size.pending.clear();
        // Like RmlUi's default engine, seed printable ASCII so independently drawn controls can share the first
        // upload without invalidating one another. Only do this at UI sizes where a 10-by-10 em grid fits.
        if (!first || size.pages.size() != 1 || size.metrics.size > size.pages.front()->side / 10 ||
                faces[size.face - 1].color) return;
        for (unsigned c = '!'; c <= '~'; ++c) {
            rv_text_glyph glyph;
            if (rv_text_nominal(engine, size.face, size.weight, 0, c, &glyph) && glyph.face == size.face)
                base(glyph);
        }
    }

    void layer(const rv_text_line& line, Rml::Vector2f position, Rml::ColourbPremultiplied color,
            const Rml::FontEffect* effect) {
        auto& glyphs = effect ? size.effects[effect] : size.glyphs;
        Page* current = nullptr;
        for (int i = 0; i < line.count; ++i) {
            const auto& glyph = line.glyphs[i];
            auto [it, inserted] = glyphs.try_emplace(glyph_key(glyph));
            if (inserted) it->second = raster(glyph, effect);
            const auto& box = it->second;
            if (!box.page) continue;
            if (current != box.page) {
                current = box.page;
                current->last_used_frame = frame;
                const auto texture = current->texture.GetTexture(manager);
                if (meshes.empty() || !(meshes.back().texture == texture)) {
                    auto& next = meshes.emplace_back();
                    next.texture = texture;
                    if (size.pages.size() == 1) {
                        next.mesh.vertices.reserve(4 * line.count);
                        next.mesh.indices.reserve(6 * line.count);
                    }
                }
            }
            const auto origin = position + Rml::Vector2f(float(glyph.x), float(glyph.y)) + box.offset;
            const auto ink = box.color && !effect ? Rml::ColourbPremultiplied(color.alpha, color.alpha) : color;
            auto& mesh = meshes.back().mesh;
            const auto first = mesh.vertices.size();
            Rml::MeshUtilities::GenerateQuad(mesh, origin, box.dimensions, ink, box.uv0, box.uv1);
            if (oblique && !box.color && faces[glyph.face - 1].can_slant) {
                // Approximate CSS's 14-degree oblique about the line baseline, including positioned marks.
                const float baseline = origin.y + box.baseline - glyph.y;
                for (auto j = first; j < mesh.vertices.size(); ++j) {
                    auto& point = mesh.vertices[j].position;
                    point.x += .25f * (baseline - point.y);
                }
            }
        }
    }
};

struct CachedRun {
    const FontSize* size = nullptr;
    Rml::String text, language;
    int spacing = 0, direction = 0, width = 0;
    bool kerning = false;
    std::vector<rv_text_glyph> glyphs;
};

class TextFontEngine final : public Rml::FontEngineInterface {
    std::deque<Rml::String> files_;
    std::map<std::pair<const SystemFont*, bool>, SystemFace> system_files_;
    std::unique_ptr<rv_text_engine, decltype(&rv_text_destroy)> engine_{rv_text_create(), rv_text_destroy};
    std::vector<Face> faces_;
    std::map<std::pair<int, int>, FontSize> sizes_;
    std::vector<Rml::FontEffectList> effects_;
    std::unordered_map<std::size_t, std::vector<std::size_t>> effect_buckets_;
    std::array<CachedRun, 512> runs_;
    Rml::String joined_;
    std::size_t atlas_bytes_ = 0;
    std::uint64_t frame_ = 0;
    int revision_ = 0;
    std::map<std::pair<std::string_view, bool>, SystemFaces> system_faces_;
    const SystemFaces* active_ = nullptr;
    // For Han characters in an interface whose own language has none.
    std::string_view home_region_;
    std::map<std::string, bool, std::less<>> covered_languages_;
    Rml::String interface_language_;
    std::optional<std::uint64_t> language_revision_;

    const Face* match(const Rml::String& family, FontStyle style, int weight) const {
        const Face* best = nullptr;
        for (const auto& face : faces_) {
            if (face.style != style || face.family.empty() ||
                    !Rml::StringUtilities::StringCompareCaseInsensitive(family, face.family)) continue;
            if (face.weight == weight) return &face;
            if (!best || std::abs(face.weight - weight) < std::abs(best->weight - weight)) best = &face;
        }
        return best;
    }

    bool covers(int face, unsigned int codepoint) const {
        rv_text_glyph glyph;
        return rv_text_nominal(engine_.get(), face, 0, 0, codepoint, &glyph) != 0;
    }

    // Text without a lang attribute is in the interface language, which decides the shape of some of its letters.
    const Rml::String& language_of(const Rml::String& marked) {
        if (language_revision_ != language_revision()) {
            language_revision_ = language_revision();
            const auto current = current_language();
            const Rml::String language(current == "en" || current == pseudo_language ? std::string_view() : current);
            if (language != interface_language_) {
                interface_language_ = language;
                for (auto& entry : sizes_) entry.second.version = ++revision_;
            }
        }
        return marked.empty() ? interface_language_ : marked;
    }

    const SystemFace& open_system_font(const SystemFont& font, bool strong) {
        const auto [entry, inserted] = system_files_.try_emplace({&font, strong});
        auto& face = entry->second;
        if (!inserted) return face;
        auto path = find_system_font(strong && font.strong ? font.strong : font.regular);
        if (path.empty() && strong) path = find_system_font(font.regular);
        if (path.empty()) return face;
        const auto& file = face.file.emplace(path);
        if (!file.data() || file.size() > INT_MAX) return face;
        const Rml::Span<const Rml::byte> bytes(file.data(), file.size());
        const int wanted = strong ? 600 : 400;
        int best = INT_MAX;
        for (int i = 0, count = 1; i < count; ++i) {
            const FontInfo info(bytes, i);
            if (!info.face) break;
            if (font.family) {
                count = static_cast<int>(info.face->num_faces);
                if (!info.face->family_name || std::string_view(info.face->family_name) != font.family) continue;
            }
            for (const auto& [weight, instance] : info.weights(i, FontWeight::Auto)) {
                const int distance = std::abs(weight - wanted);
                if (distance >= best) continue;
                best = distance;
                face.index = instance.index;
            }
        }
        if (best == INT_MAX) return face;
        auto info = std::make_unique<FontInfo>(bytes, face.index);
        if (info->face) face.info = std::move(info);
        return face;
    }

    void use_system_faces(const SystemFaces* faces) {
        if (active_ == faces) return;
        for (const auto* set : {active_, faces})
            if (set)
                for (const int id : set->ids) text_use_fallback(engine_.get(), id, set == faces);
        active_ = faces;
    }

    // Registers the font with the faces in use.
    int add_system_face(SystemFaces& faces, const SystemFont& font, bool strong) {
        const auto& source = open_system_font(font, strong);
        if (!source.info) return 0;
        const int id = rv_text_face(engine_.get(), source.file->data(), static_cast<int>(source.file->size()), 0,
            source.index);
        if (!id) return 0;
        faces_.push_back({{}, FontStyle::Normal, true, strong ? 600 : 400, id, nullptr});
        faces.ids.push_back(id);
        faces.used.insert(&font);
        return id;
    }

    SystemFaces& system_faces(std::string_view region, bool strong) {
        const auto [entry, inserted] = system_faces_.try_emplace({region, strong});
        auto& faces = entry->second;
        use_system_faces(&faces);
        if (!inserted) return faces;
        const auto fonts = system_fonts(region);
        const auto add_first = [&](std::string_view language) {
            for (const auto* font : fonts)
                if (font->language == language)
                    if (const int id = add_system_face(faces, *font, strong)) return id;
            return 0;
        };
        faces.text = add_first({});
        if (!region.empty()) add_first(region);
        return faces;
    }

    // Finds an installed font for each character that neither this face nor its fallbacks have. Returns whether there
    // was one.
    bool load_missing(int first, bool strong, std::string_view text, std::string_view region) {
        const auto known = faces_.size();
        auto& faces = system_faces(region, strong);
        for (Rml::StringIteratorU8 it(text.data(), text.data(), text.data() + text.size()); it; ++it) {
            const auto character = static_cast<unsigned>(*it);
            // ASCII and private characters belong to the face that the style names, such as an icon font.
            if (character < 0x80 || (character >= 0xe000 && character < 0xf900) || character >= 0xf0000 ||
                    faces.missing.count(character) || covers(first, character)) continue;
            const auto fonts = system_fonts(region);
            const bool found = std::any_of(fonts.begin(), fonts.end(), [&](const auto* font) {
                if (faces.used.count(font)) return false;
                const auto& source = open_system_font(*font, strong);
                return source.info && FT_Get_Char_Index(source.info->face, character) &&
                    add_system_face(faces, *font, strong) != 0;
            });
            if (!found) faces.missing.insert(character);
        }
        return faces_.size() != known;
    }

    bool lacks_letters(Face& face, const Rml::String& language) {
        if (face.language != language) {
            face.language = language;
            use_system_faces(nullptr);
            const auto letters = language_letters(language);
            face.lacks_letters = std::any_of(letters.begin(), letters.end(),
                [&](char32_t letter) { return !covers(face.id, letter); });
        }
        return face.lacks_letters;
    }

    const rv_text_line* layout(const FontSize& size, std::string_view text, const Rml::String& language, int width,
            int mode, int spacing, bool kerning, int direction) {
        const bool strong = size.weight >= 600;
        const auto own_region = han_region(language);
        const auto region = own_region.empty() ? home_region_ : own_region;
        int first = size.face;
        // Two fonts in one word look wrong, so a language that uses more letters than the face has is set in the
        // system's text face as a whole. Han characters are a separate font beside any Latin one.
        if (auto& face = faces_[size.face - 1]; own_region.empty() && face.plain_text && lacks_letters(face, language)) {
            if (const int system = system_faces(region, strong).text) first = system;
        } else {
            const auto known = system_faces_.find({region, strong});
            use_system_faces(known == system_faces_.end() ? nullptr : &known->second);
        }
        const auto run = [&] {
            return text_layout(engine_.get(), first, size.weight, size.metrics.size, text.data(),
                static_cast<int>(text.size()), width, mode, spacing, kerning, language.c_str(), direction);
        };
        const auto* line = run();
        const auto incomplete = [](const rv_text_line& shaped) {
            return std::any_of(shaped.glyphs, shaped.glyphs + shaped.count, [](const auto& glyph) { return !glyph.id; });
        };
        while (line && incomplete(*line) && load_missing(first, strong, text, region)) line = run();
        return line;
    }

    rv_text_line shape(FontSize& size, Rml::StringView text, const Rml::TextShapingContext& context) {
        if (text.empty() || text.size() > INT_MAX) return {};
        const auto& language = language_of(context.language);
        const int spacing = static_cast<int>(context.letter_spacing);
        const bool kerning = context.font_kerning != Rml::Style::FontKerning::None;
        const int direction = static_cast<int>(context.text_direction);
        const int length = static_cast<int>(text.size());
        CachedRun* run = nullptr;
        if (length <= 256 && language.size() <= 64) {
            const auto hash = std::hash<std::string_view>{}({text.begin(), text.size()});
            run = &runs_[(hash + 31u * size.metrics.size + size.face) % runs_.size()];
            if (run->size == &size && run->spacing == spacing && run->kerning == kerning && run->direction == direction &&
                    text == run->text && run->language == language)
                return {run->width, static_cast<int>(run->glyphs.size()), length, run->glyphs.data()};
        }
        const auto* line = layout(size, {text.begin(), text.size()}, language, 0, RV_TEXT_NATURAL, spacing, kerning,
            direction);
        if (!line) return {};
        if (run && line->count <= 256) {
            run->size = &size;
            run->text.assign(text.begin(), text.size());
            run->language = language;
            run->spacing = spacing;
            run->kerning = kerning;
            run->direction = direction;
            run->width = line->width;
            if (line->count) run->glyphs.assign(line->glyphs, line->glyphs + line->count);
            else run->glyphs.clear();
            size.queue(*line);
        }
        return *line;
    }

public:
    TextFontEngine() {
        if (!engine_) throw std::runtime_error("Cannot initialize the workbench text engine");
        for (const auto& language : system_languages())
            if (home_region_ = han_region(language); !home_region_.empty()) break;
    }

    bool covers_language(std::string_view language) {
        const auto known = covered_languages_.find(language);
        if (known != covered_languages_.end()) return known->second;
        return covered_languages_.emplace(language, find_language_font(language)).first->second;
    }

    bool find_language_font(std::string_view language) {
        const auto letters = language_letters(language);
        const auto covered = [&](auto has) { return std::all_of(letters.begin(), letters.end(), has); };
        if (!faces_.empty()) {
            use_system_faces(nullptr);
            if (covered([&](char32_t letter) { return covers(faces_.front().id, letter); })) return true;
        }
        const auto fonts = system_fonts(han_region(language));
        return std::any_of(fonts.begin(), fonts.end(), [&](const auto* font) {
            const auto& source = open_system_font(*font, false);
            return source.info && covered([&](char32_t letter) { return FT_Get_Char_Index(source.info->face, letter) != 0; });
        });
    }

    bool LoadFontFace(const Rml::String& path, int index, bool fallback, FontWeight weight) override {
        return LoadFontFace(path, index, {}, FontStyle::Normal, weight, fallback);
    }

    bool LoadFontFace(const Rml::String& path, int index, const Rml::String& family, FontStyle style, FontWeight weight,
            bool fallback) override {
        const auto count = faces_.size();
        auto& bytes = files_.emplace_back();
        const bool loaded = Rml::GetFileInterface()->LoadFile(path, bytes) &&
            LoadFontFace({reinterpret_cast<const Rml::byte*>(bytes.data()), bytes.size()}, index, family, style, weight,
                fallback);
        if (count == faces_.size()) files_.pop_back();
        return loaded;
    }

    bool LoadFontFace(Rml::Span<const Rml::byte> bytes, int index, const Rml::String& family, FontStyle style,
            FontWeight weight, bool fallback) override {
        if (bytes.empty() || bytes.size() > INT_MAX || index < 0) return false;
        FontInfo info(bytes, index);
        if (!info.face || (family.empty() && !info.face->family_name)) return false;
        Rml::String name = family;
        if (name.empty()) {
            name = info.face->family_name;
            style = info.face->style_flags & FT_STYLE_FLAG_ITALIC ? FontStyle::Italic : FontStyle::Normal;
        }
        const bool has_color = FT_HAS_COLOR(info.face);
        const bool can_slant = style == FontStyle::Normal && name != icon_font_family;
        const bool plain_text = name != icon_font_family && !FT_IS_FIXED_WIDTH(info.face);
        const auto weights = info.weights(index, weight);
        if (weight != FontWeight::Auto && !weights.count(static_cast<int>(weight))) return false;
        for (const auto& [w, instance] : weights) {
            if (weight != FontWeight::Auto && static_cast<int>(weight) != w) continue;
            const auto* existing = match(name, style, w);
            if (existing && existing->weight == w) continue;
            std::unique_ptr<FontInfo> color;
            if (has_color) {
                color = instance.index == index ? std::make_unique<FontInfo>(std::move(info)) :
                    std::make_unique<FontInfo>(bytes, instance.index);
                if (!color->face) return false;
            }
            const int id = rv_text_face(engine_.get(), bytes.data(), static_cast<int>(bytes.size()), fallback ? 0 : w,
                instance.index);
            if (!id) return false;
            faces_.push_back({name, style, can_slant, w, id, std::move(color), plain_text});
            if (fallback) {
                covered_languages_.clear();
                for (auto& face : faces_) {
                    face.language.clear();
                    face.lacks_letters = false;
                }
            }
            if (fallback && !sizes_.empty()) {
                for (auto& run : runs_) run.size = nullptr;
                for (auto& entry : sizes_) {
                    auto& size = entry.second;
                    size.metrics.has_ellipsis = covers(size.face, 0x2026);
                    size.version = ++revision_;
                }
            }
        }
        return true;
    }

    Rml::FontFaceHandle GetFontFaceHandle(const Rml::String& family, FontStyle style, FontWeight weight, int px) override {
        const auto* face = match(family, style, static_cast<int>(weight));
        if (!face && style == FontStyle::Italic) face = match(family, FontStyle::Normal, static_cast<int>(weight));
        if (!face || px <= 0) return 0;
        px = std::min(px, 1024);
        auto [it, inserted] = sizes_.try_emplace(std::make_pair(face->id, px));
        auto& size = it->second;
        if (inserted) {
            const auto* m = rv_text_size(engine_.get(), face->id, face->weight, px);
            if (!m) {
                sizes_.erase(it);
                return 0;
            }
            size.face = face->id;
            size.weight = face->weight;
            size.version = ++revision_;
            size.metrics = {px, float(m->ascent), float(m->descent), float(m->height), float(m->x_height),
                float(m->underline), float(m->thickness), false};
            size.metrics.has_ellipsis = covers(size.face, 0x2026);
        }
        return reinterpret_cast<Rml::FontFaceHandle>(face->style == style ? &size.native : &size.synthetic);
    }

    const Rml::FontMetrics& GetFontMetrics(Rml::FontFaceHandle handle) override { return font_handle(handle).size.metrics; }
    int GetVersion(Rml::FontFaceHandle handle) override {
        language_of({});
        return font_handle(handle).size.version;
    }

    Rml::FontEffectsHandle PrepareFontEffects(Rml::FontFaceHandle, const Rml::FontEffectList& effects) override {
        constexpr std::size_t max_effects = 4096;
        if (effects.empty()) return 0;
        const auto same = [](const auto& a, const auto& b) {
            return a == b || (a->GetFingerprint() && a->GetFingerprint() == b->GetFingerprint() &&
                a->GetLayer() == b->GetLayer() && a->GetColour() == b->GetColour());
        };
        std::size_t hash = effects.size();
        for (const auto& effect : effects) {
            hash ^= effect->GetFingerprint() * 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
            hash ^= static_cast<std::size_t>(effect->GetLayer()) + 0x517cc1b727220a95ULL;
            const auto c = effect->GetColour();
            const std::size_t rgba = (std::size_t(c.red) << 24) | (std::size_t(c.green) << 16) |
                (std::size_t(c.blue) << 8) | std::size_t(c.alpha);
            hash ^= rgba + (hash << 6) + (hash >> 2);
        }
        auto& bucket = effect_buckets_[hash];
        for (const std::size_t i : bucket)
            if (std::equal(effects.begin(), effects.end(), effects_[i].begin(), effects_[i].end(), same)) return i + 1;
        const std::size_t index = effects_.size();
        if (index >= max_effects) return 0;
        effects_.push_back(effects);
        bucket.push_back(index);
        return index + 1;
    }

    int GetStringWidth(Rml::FontFaceHandle handle, Rml::StringView text, const Rml::TextShapingContext& context,
            Rml::Character prior) override {
        auto& size = font_handle(handle).size;
        if (prior == Rml::Character::Null || text.empty()) return shape(size, text, context).width;
        // RmlUi measures adjacent tokens separately and also uses this difference to position selection boundaries.
        const auto prefix = Rml::StringUtilities::ToUTF8(prior);
        const int before = shape(size, prefix, context).width;
        joined_.assign(prefix);
        joined_.append(text.begin(), text.size());
        return std::max(0, shape(size, joined_, context).width - before);
    }

    int GenerateString(Rml::RenderManager& manager, Rml::FontFaceHandle handle, Rml::FontEffectsHandle effects,
            Rml::StringView text, Rml::Vector2f position, Rml::ColourbPremultiplied color, float opacity,
            const Rml::TextShapingContext& context, Rml::TexturedMeshList& meshes) override {
        const auto& font = font_handle(handle);
        const auto line = shape(font.size, text, context);
        if (!line.count) return line.width;
        Draw draw{engine_.get(), faces_, sizes_, font.size, font.oblique, revision_, atlas_bytes_, ++frame_, manager,
            meshes};
        draw.prepare();
        position = position.Round();
        const auto draw_effects = [&](Rml::FontEffect::Layer layer) {
            if (!effects || effects > effects_.size()) return;
            for (const auto& effect : effects_[effects - 1])
                if (effect->GetLayer() == layer)
                    draw.layer(line, position, effect->GetColour().ToPremultiplied(opacity), effect.get());
        };
        draw_effects(Rml::FontEffect::Layer::Back);
        draw.layer(line, position, color, nullptr);
        draw_effects(Rml::FontEffect::Layer::Front);
        return line.width;
    }

    std::string elide(FontSize& size, const Rml::String& language, std::string_view text, int width) {
        if (width <= 0 || text.size() > INT_MAX) return {};
        const auto* line = layout(size, text, language_of(language), width, RV_TEXT_ELLIPSIS, 0, true, 0);
        if (!line || !line->count) return {};
        std::string result(text.substr(0, line->consumed));
        if (result.size() < text.size()) {
            if (size.metrics.has_ellipsis) result += "\xE2\x80\xA6";
            else if (covers(size.face, '.')) result += "...";
        }
        return result;
    }

    void ReleaseFontResources() override {
        sizes_.clear();
        effects_.clear();
        effect_buckets_.clear();
        atlas_bytes_ = 0;
        for (auto& run : runs_) run = {};
        Rml::String().swap(joined_);
        text_release_glyphs(engine_.get());
    }

    // RmlUi destroys its render managers immediately after this callback, before returning to the workbench.
    void Shutdown() override { ReleaseFontResources(); }
};

}

std::unique_ptr<Rml::FontEngineInterface> make_text_font_engine() { return std::make_unique<TextFontEngine>(); }

bool font_covers_language(std::string_view language) {
    auto* engine = dynamic_cast<TextFontEngine*>(Rml::GetFontEngineInterface());
    return !engine || engine->covers_language(language);
}

std::optional<std::string> text_detail::elide(std::uintptr_t face, const char* language, std::string_view text, int width) {
    auto* engine = dynamic_cast<TextFontEngine*>(Rml::GetFontEngineInterface());
    if (!engine) return std::nullopt;
    return engine->elide(font_handle(face).size, language ? language : "", text, width);
}

}
