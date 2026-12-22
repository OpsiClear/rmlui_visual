#include "text_engine_internal.hpp"

#include <ft2build.h>
#include <freetype/freetype.h>
#include <freetype/ftmodapi.h>
#include <hb.h>
#include <hb-ot.h>
#include <SheenBidi/SBAlgorithm.h>
#include <utf8proc.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <vector>

namespace {

constexpr int max_px = 1024;
constexpr int max_text = 1 << 20;
constexpr int max_area = 16 << 20;
constexpr int bitmap_budget = 8 << 20;
constexpr int max_bitmap_side = 4096;

int pixels(std::int64_t units) {
    const auto rounded = (units + (units < 0 ? -32 : 32)) / 64;
    return static_cast<int>(std::clamp<std::int64_t>(rounded, INT_MIN, INT_MAX));
}

struct Advance {
    unsigned int id;
    int px, width;
};

struct Face {
    FT_Face ft = nullptr;
    hb_font_t* font = nullptr;
    int id = 0, weight = 0, px = 0, strike = 0, metrics_px = 0;
    rv_text_metrics metrics{};
    std::array<Advance, 512> advances{};
    bool load_failed = false;

    ~Face() {
        if (font) hb_font_destroy(font);
        if (ft) FT_Done_Face(ft);
    }

    bool set_size(int size) {
        if (px == size) return true;
        px = strike = 0;
        if (FT_Set_Char_Size(ft, 0, size * 64, 0, 0)) {
            int best = -1, distance = INT_MAX;
            for (int i = 0; i < ft->num_fixed_sizes; ++i) {
                const int delta = pixels(ft->available_sizes[i].y_ppem) - size;
                const int score = delta < 0 ? INT_MAX / 2 - delta : delta;
                if (score < distance) {
                    best = i;
                    distance = score;
                }
            }
            if (best < 0 || FT_Select_Size(ft, best)) return false;
            const int ppem = pixels(ft->available_sizes[best].y_ppem);
            if (ppem > size) strike = ppem;
        }
        px = size;
        hb_font_set_scale(hb_font_get_parent(font), px * 64, px * 64);
        hb_font_set_scale(font, px * 64, px * 64);
        hb_font_set_ppem(font, px, px);
        return true;
    }

    int scale(std::int64_t value) const {
        return static_cast<int>(strike ? value * px / strike : value);
    }

    int nominal(hb_codepoint_t cp) const {
        hb_codepoint_t glyph = 0;
        return hb_font_get_nominal_glyph(font, cp, &glyph) ? static_cast<int>(glyph) : 0;
    }

    int advance(unsigned int glyph) {
        auto& slot = advances[(glyph + 131u * px) % advances.size()];
        if (slot.id != glyph || slot.px != px) {
            if (FT_Load_Glyph(ft, glyph, FT_LOAD_DEFAULT)) {
                load_failed = true;
                return 0;
            }
            slot = {glyph, px, scale(ft->glyph->metrics.horiAdvance / 64)};
        }
        return slot.width;
    }
};

// Override only the nominal advance. HarfBuzz then applies GPOS, kerning,
// contextual substitutions and mark attachment to the hinted pixel grid.
hb_position_t hinted_advance(hb_font_t*, void* data, hb_codepoint_t glyph, void*) {
    return static_cast<Face*>(data)->advance(glyph) * 64;
}

struct Bitmap {
    int face = 0, id = 0, px = 0;
    rv_text_bitmap image{};
    std::unique_ptr<unsigned char[]> data;
};

struct Cluster {
    int byte, first, face;
    hb_script_t script;
    unsigned char level = 0;
    bool reset_at_break = false;
    bool shaped = false;
    std::int64_t advance = 0;
};

struct Run {
    int begin, end;
};

struct Options {
    int px, spacing;
    bool kerning;
    hb_language_t language;
};

}

struct rv_text_engine {
    FT_MemoryRec_ memory{nullptr,
        [](FT_Memory, long size) { return std::malloc(static_cast<std::size_t>(size)); },
        [](FT_Memory, void* ptr) { std::free(ptr); },
        [](FT_Memory, long, long size, void* ptr) { return std::realloc(ptr, static_cast<std::size_t>(size)); }};
    FT_Library library = nullptr;
    hb_font_funcs_t* functions = hb_font_funcs_create();
    hb_buffer_t* buffer = hb_buffer_create();
    std::array<std::unique_ptr<Face>, 256> faces;
    int face_count = 0;
    bool has_fallback = false;
    std::array<Bitmap, 2048> cache;
    int cache_bytes = 0;
    unsigned int eviction = 0;
    std::vector<hb_codepoint_t> text;
    std::vector<Cluster> clusters;
    std::vector<Run> runs;
    std::vector<rv_text_glyph> glyphs;
    rv_text_line line{};

    ~rv_text_engine() {
        while (face_count) faces[--face_count].reset();
        hb_buffer_destroy(buffer);
        hb_font_funcs_destroy(functions);
        if (library) FT_Done_Library(library);
    }

    Face* primary(int face, int weight) const {
        if (face) return face > 0 && face <= face_count ? faces[face - 1].get() : nullptr;
        Face* best = nullptr;
        if (weight <= 0) weight = 400;
        for (int i = 0; i < face_count; ++i) {
            auto* candidate = faces[i].get();
            if (!candidate->weight) continue;
            if (candidate->weight == weight) return candidate;
            if (!best || std::abs(candidate->weight - weight) < std::abs(best->weight - weight)) best = candidate;
        }
        return best;
    }

    template <class Covers>
    Face* choose(Face& first, Covers covers) const {
        if (covers(first)) return &first;
        for (int i = 0; i < face_count; ++i) {
            Face& face = *faces[i];
            if (!face.weight && &face != &first && covers(face)) return &face;
        }
        return nullptr;
    }
};

rv_text_engine* rv_text_create(void) {
    std::unique_ptr<rv_text_engine> engine(new (std::nothrow) rv_text_engine);
    if (!engine || engine->buffer == hb_buffer_get_empty() || engine->functions == hb_font_funcs_get_empty()) return nullptr;
    // Install the compiled defaults, never the host's FREETYPE_PROPERTIES.
    if (FT_New_Library(&engine->memory, &engine->library)) return nullptr;
    FT_Add_Default_Modules(engine->library);
    hb_font_funcs_set_glyph_h_advance_func(engine->functions, hinted_advance, nullptr, nullptr);
    hb_font_funcs_make_immutable(engine->functions);
    return engine.release();
}

void rv_text_destroy(rv_text_engine* engine) {
    delete engine;
}

int rv_text_face(rv_text_engine* engine, const unsigned char* data, int length, int weight, int index) {
    if (!engine || !data || length <= 0 || weight < 0 || index < 0 || engine->face_count == int(engine->faces.size())) return 0;
    std::unique_ptr<Face> face(new (std::nothrow) Face);
    if (!face || FT_New_Memory_Face(engine->library, data, length, index, &face->ft)) return 0;
    auto* blob = hb_blob_create(reinterpret_cast<const char*>(data), length, HB_MEMORY_MODE_READONLY, nullptr, nullptr);
    auto* source = hb_face_create(blob, index);
    hb_blob_destroy(blob);
    auto* ot_font = hb_font_create(source);
    hb_face_destroy(source);
    face->font = hb_font_create_sub_font(ot_font);
    hb_font_destroy(ot_font);
    if (!hb_face_get_glyph_count(hb_font_get_face(face->font))) return 0;
    hb_font_set_funcs(face->font, engine->functions, face.get(), nullptr);
    face->weight = weight;
    if (!weight) engine->has_fallback = true;
    face->id = engine->face_count + 1;
    engine->faces[engine->face_count] = std::move(face);
    return ++engine->face_count;
}

const rv_text_metrics* rv_text_size(rv_text_engine* engine, int face, int weight, int px) {
    Face* selected = engine ? engine->primary(face, weight) : nullptr;
    if (!selected || px <= 0) return nullptr;
    px = std::min(px, max_px);
    if (selected->metrics_px == px) return &selected->metrics;
    if (!selected->set_size(px)) return nullptr;
    const auto ft = selected->ft;
    const auto& size = ft->size->metrics;
    auto scaled = [&](std::int64_t units) { return pixels(selected->scale(units)); };
    auto& result = selected->metrics;
    result.ascent = std::max(0, scaled(size.ascender));
    result.descent = std::max(0, scaled(-std::int64_t(size.descender)));
    result.height = std::max(1, scaled(size.height));
    result.underline = scaled(FT_MulFix(-ft->underline_position, size.y_scale));
    result.thickness = std::max(1, scaled(FT_MulFix(ft->underline_thickness, size.y_scale)));
    const auto x = FT_Get_Char_Index(ft, 'x');
    result.x_height = x && !FT_Load_Glyph(ft, x, FT_LOAD_DEFAULT) ? scaled(ft->glyph->metrics.height) : (result.height + 1) / 2;
    selected->metrics_px = px;
    return &result;
}

int rv_text_nominal(rv_text_engine* engine, int face, int weight, int px, unsigned int codepoint, rv_text_glyph* out) {
    Face* first = engine ? engine->primary(face, weight) : nullptr;
    if (!first || !out || px < 0 || !utf8proc_codepoint_valid(static_cast<utf8proc_int32_t>(codepoint))) return 0;
    int id = 0;
    Face* selected = engine->choose(*first, [&](Face& f) { return (id = f.nominal(codepoint)) != 0; });
    if (!selected || (px && !selected->set_size(std::min(px, max_px)))) return 0;
    selected->load_failed = false;
    const int width = px ? selected->advance(id) : 0;
    if (selected->load_failed) return 0;
    *out = {selected->id, id, 0, 0, 0, width};
    return 1;
}

namespace {

bool covers_decomposition(const Face& face, hb_codepoint_t cp) {
    hb_codepoint_t a, b;
    if (!hb_unicode_decompose(hb_unicode_funcs_get_default(), cp, &a, &b)) return false;
    return (face.nominal(a) || covers_decomposition(face, a)) && (!b || face.nominal(b));
}

bool covers(const Face& face, const hb_codepoint_t* begin, const hb_codepoint_t* end, bool& exact) {
    hb_codepoint_t base = *begin;
    for (auto cp = begin; cp != end; ++cp) {
        if (cp != begin && ((*cp >= 0xfe00 && *cp <= 0xfe0f) || (*cp >= 0xe0100 && *cp <= 0xe01ef))) {
            hb_codepoint_t id;
            if (!hb_font_get_variation_glyph(face.font, cp[-1], *cp, &id)) exact = false;
            continue;
        }
        if (face.nominal(*cp)) continue;
        if (*cp < 0x80) return false;
        if (utf8proc_get_property(*cp)->ignorable || covers_decomposition(face, *cp)) continue;
        // A subset may contain the composed character but not a separate mark.
        if (cp == begin || !hb_unicode_compose(hb_unicode_funcs_get_default(), base, *cp, &base) || !face.nominal(base)) return false;
    }
    return true;
}

int decode(rv_text_engine& engine, Face& first, const char* utf8, int length, bool& bidi) {
    auto& text = engine.text;
    auto& clusters = engine.clusters;
    text.clear();
    clusters.clear();
    utf8proc_int32_t previous = 0, state = 0;
    int offset = 0, newline = 0;
    while (offset < length) {
        const auto* bytes = reinterpret_cast<const unsigned char*>(utf8 + offset);
        utf8proc_int32_t cp = *bytes;
        int size = cp < 128 ? 1 : static_cast<int>(utf8proc_iterate(bytes, length - offset, &cp));
        if (size < 0) {
            cp = 0xfffd;
            size = 1;
        }
        if (cp < ' ' || cp >= 128) {
            const auto type = SBCodepointGetBidiType(cp);
            if (type == SBBidiTypeB || cp == 0x2028) {
                newline = size + (cp == '\r' && offset + 1 < length && utf8[offset + 1] == '\n');
                break;
            }
            if (type == SBBidiTypeR || type == SBBidiTypeAL || type == SBBidiTypeAN || SBBidiTypeIsFormat(type)) bidi = true;
            if (cp == '\t') cp = ' ';
        }
        if (text.empty() || utf8proc_grapheme_break_stateful(previous, cp, &state)) {
            clusters.push_back({offset, int(text.size()), first.id, hb_unicode_script(hb_unicode_funcs_get_default(), cp)});
        }
        text.push_back(cp);
        previous = cp;
        offset += size;
    }
    clusters.push_back({offset, int(text.size()), 0, HB_SCRIPT_INVALID});
    if (engine.has_fallback) {
        for (std::size_t i = 0; i + 1 < clusters.size(); ++i) {
            auto& cluster = clusters[i];
            const Face* nominal = nullptr;
            const Face* chosen = engine.choose(first, [&](const Face& candidate) {
                bool exact = true;
                if (!covers(candidate, text.data() + cluster.first, text.data() + clusters[i + 1].first, exact)) return false;
                if (!nominal) nominal = &candidate;
                return exact;
            });
            if (chosen || nominal) cluster.face = (chosen ? chosen : nominal)->id;
        }
    }
    return offset + newline;
}

// Apply L1 at the actual line edge. Fitting may shorten the prefix, but the
// paragraph levels must keep their original context across the break.
void reset_line_end(Cluster* clusters, int count, SBLevel base) {
    while (count && clusters[count - 1].reset_at_break) clusters[--count].level = base;
}

SBLevel resolve_direction(rv_text_engine& engine, int count, int direction, bool bidi) {
    auto* clusters = engine.clusters.data();
    hb_script_t script = HB_SCRIPT_INVALID;
    for (int i = 0; i < count; ++i) {
        auto& c = clusters[i];
        if (c.script == HB_SCRIPT_COMMON || c.script == HB_SCRIPT_INHERITED || c.script == HB_SCRIPT_UNKNOWN) c.script = script;
        else script = c.script;
    }
    int leading = 0;
    while (leading < count && clusters[leading].script == HB_SCRIPT_INVALID) ++leading;
    script = leading < count ? clusters[leading].script : HB_SCRIPT_LATIN;
    for (int i = 0; i < leading; ++i) clusters[i].script = script;
    if (!bidi || !count) return 0;

    const SBCodepointSequence sequence{SBStringEncodingUTF32, engine.text.data(), engine.text.size()};
    auto algorithm = SBAlgorithmCreate(&sequence);
    if (!algorithm) return SBLevelInvalid;
    const SBLevel requested = direction ? (direction == 2) : SBLevelDefaultLTR;
    auto paragraph = SBAlgorithmCreateParagraph(algorithm, 0, sequence.stringLength, requested);
    if (!paragraph) {
        SBAlgorithmRelease(algorithm);
        return SBLevelInvalid;
    }

    // Keep graphemes intact and in logical order until the line is fitted.
    // visual_runs applies L2 after splitting by font and script.
    const auto base = SBParagraphGetBaseLevel(paragraph);
    const auto* levels = SBParagraphGetLevelsPtr(paragraph);
    const auto* types = SBAlgorithmGetBidiTypesPtr(algorithm);
    for (int i = 0; i < count; ++i) {
        auto& c = clusters[i];
        c.level = levels[c.first];
        if (types[c.first] == SBBidiTypeS) {
            c.level = base;
            reset_line_end(clusters, i, base);
        }
        c.reset_at_break = std::all_of(types + c.first, types + clusters[i + 1].first, [](SBBidiType type) {
            return type == SBBidiTypeWS || type == SBBidiTypeBN || SBBidiTypeIsFormat(type);
        });
    }
    reset_line_end(clusters, count, base);
    SBParagraphRelease(paragraph);
    SBAlgorithmRelease(algorithm);
    return base;
}

void visual_runs(rv_text_engine& engine, int count) {
    auto& runs = engine.runs;
    const auto& clusters = engine.clusters;
    runs.clear();
    int highest = 0;
    for (int i = 0; i < count;) {
        const int begin = i++;
        const auto& c = clusters[begin];
        while (i < count && clusters[i].face == c.face && clusters[i].script == c.script && clusters[i].level == c.level) ++i;
        runs.push_back({begin, i});
        highest = std::max(highest, int(c.level));
    }
    for (int level = highest; level > 0; --level) {
        for (auto it = runs.begin(); it != runs.end();) {
            if (clusters[it->begin].level < level) {
                ++it;
                continue;
            }
            const auto first = it++;
            while (it != runs.end() && clusters[it->begin].level >= level) ++it;
            std::reverse(first, it);
        }
    }
}

bool shape(rv_text_engine& engine, const Options& options, int count, bool collect_widths) {
    auto& clusters = engine.clusters;
    auto& glyphs = engine.glyphs;
    auto* buffer = engine.buffer;
    visual_runs(engine, count);
    glyphs.clear();
    std::int64_t pen = 0;
    int previous = -1;
    for (const auto& run : engine.runs) {
        const auto& first = clusters[run.begin];
        auto& face = *engine.faces[first.face - 1];
        if (!face.set_size(options.px)) return false;
        hb_buffer_reset(buffer);
        hb_buffer_set_direction(buffer, first.level % 2 ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        hb_buffer_set_script(buffer, first.script);
        hb_buffer_set_language(buffer, options.language);
        int flags = HB_BUFFER_FLAG_REMOVE_DEFAULT_IGNORABLES;
        if (run.begin == 0) flags |= HB_BUFFER_FLAG_BOT;
        if (run.end == count) flags |= HB_BUFFER_FLAG_EOT;
        hb_buffer_set_flags(buffer, static_cast<hb_buffer_flags_t>(flags));
        hb_buffer_add_codepoints(buffer, engine.text.data(), clusters[count].first, first.first, clusters[run.end].first - first.first);
        if (!hb_buffer_allocation_successful(buffer)) return false;
        // Supply adjoining text for joining, but keep the same UAX #29
        // boundaries for fallback, spacing and clipping, including emoji ZWJ.
        if (clusters[run.end].first != run.end) {
            auto* input = hb_buffer_get_glyph_infos(buffer, nullptr);
            for (int i = run.begin; i < run.end; ++i) {
                for (int j = clusters[i].first; j < clusters[i + 1].first; ++j) input[j - first.first].cluster = i;
            }
        }
        constexpr hb_feature_t no_kern{HB_TAG('k','e','r','n'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END};
        face.load_failed = false;
        if (!hb_shape_full(face.font, buffer, options.kerning ? nullptr : &no_kern, options.kerning ? 0 : 1, nullptr) ||
            face.load_failed || !hb_buffer_allocation_successful(buffer)) return false;
        unsigned int size = 0;
        const auto* info = hb_buffer_get_glyph_infos(buffer, &size);
        const auto* positions = hb_buffer_get_glyph_positions(buffer, nullptr);
        if (glyphs.size() + size > max_text) return false;
        for (unsigned int i = 0; i < size; ++i) {
            const int index = static_cast<int>(info[i].cluster);
            auto& cluster = clusters[index];
            const auto& pos = positions[i];
            if (previous != index && previous >= 0) {
                pen += options.spacing * 64;
                glyphs.back().advance += options.spacing;
            }
            if (collect_widths) {
                cluster.advance += pos.x_advance;
                cluster.shaped = true;
            }
            const int advance = pixels(pen + pos.x_advance) - pixels(pen);
            glyphs.push_back({face.id, int(info[i].codepoint), cluster.byte, pixels(pen + pos.x_offset),
                pixels(-std::int64_t(pos.y_offset)), advance});
            pen += pos.x_advance;
            previous = index;
        }
    }
    engine.line.width = std::max(0, pixels(pen));
    return true;
}

bool breaking_space(hb_codepoint_t cp) {
    return cp == ' ' || cp == 0x200b || (cp >= 0x1680 && cp != 0x2007 && cp != 0x202f && utf8proc_category(cp) == UTF8PROC_CATEGORY_ZS);
}

bool ideographic(hb_script_t script) {
    return script == HB_SCRIPT_HAN || script == HB_SCRIPT_HIRAGANA || script == HB_SCRIPT_KATAKANA || script == HB_SCRIPT_HANGUL;
}

int prefix_length(const rv_text_engine& engine, int count, int limit, int spacing, bool wrap) {
    const auto& clusters = engine.clusters;
    std::int64_t width = 0;
    int word = 0;
    bool seen = false;
    for (int i = 0; i < count; ++i) {
        const auto& c = clusters[i];
        if (wrap && i) {
            const auto prev = engine.text[clusters[i - 1].first];
            const auto cp = engine.text[c.first];
            if (breaking_space(cp)) {
                if (!breaking_space(prev)) word = i;
            } else if (c.shaped && !breaking_space(prev) && (prev == '-' || prev == 0x2010 ||
                ideographic(clusters[i - 1].script) || ideographic(c.script))) word = i;
        }
        if (!c.shaped) continue;
        width += c.advance + (seen ? spacing * 64 : 0);
        if (pixels(width) > limit) {
            if (wrap && word) return word;
            if (seen) return i;
            if (!wrap) return 0;
            do { ++i; } while (i < count && !clusters[i].shaped);
            return i;
        }
        seen = true;
    }
    return count;
}

void append_marker(rv_text_engine& engine, int visible, int face, int copies, bool rtl) {
    auto& clusters = engine.clusters;
    const int first = clusters[visible].first, byte = clusters[visible].byte;
    const auto script = visible ? clusters[visible - 1].script : HB_SCRIPT_LATIN;
    engine.text.resize(first);
    engine.text.insert(engine.text.end(), copies, copies == 1 ? 0x2026 : '.');
    clusters.resize(visible);
    clusters.push_back({byte, first, face, script, static_cast<unsigned char>(rtl)});
    clusters.push_back({byte, first + copies, 0, HB_SCRIPT_INVALID});
}

const rv_text_line* layout(rv_text_engine& engine, Face& first, const Options& options, const char* utf8, int length,
        int max_width, int mode, int direction) {
    auto& line = engine.line;
    bool bidi = direction == 2;
    line.consumed = decode(engine, first, utf8, length, bidi);
    const int count = int(engine.clusters.size()) - 1;
    const auto base = resolve_direction(engine, count, direction, bidi);
    if (base == SBLevelInvalid) return nullptr;
    const bool constrained = mode != RV_TEXT_NATURAL && max_width > 0;
    if (!shape(engine, options, count, constrained)) return nullptr;
    if (constrained && line.width > max_width) {
        const bool wrap = mode == RV_TEXT_WRAP;
        rv_text_glyph marker{};
        int copies = 0;
        if (mode == RV_TEXT_ELLIPSIS) {
            if (rv_text_nominal(&engine, first.id, 0, options.px, 0x2026, &marker)) copies = 1;
            else if (rv_text_nominal(&engine, first.id, 0, options.px, '.', &marker)) copies = 3;
            if (copies * marker.advance > max_width) {
                line = {};
                return &line;
            }
        }
        const int extra = copies ? std::max(0, copies * marker.advance + options.spacing) : 0;
        int visible = prefix_length(engine, count, max_width - extra, options.spacing, wrap);
        // Re-shape at the real line edge: a kern pair may have been cut,
        // or an Arabic joining form may have changed its advance.
        for (;;) {
            if (bidi) reset_line_end(engine.clusters.data(), visible, base);
            if (copies) append_marker(engine, visible, marker.face, copies, base != 0);
            if (!shape(engine, options, visible + (copies != 0), false)) return nullptr;
            if (!visible || line.width <= max_width) break;
            int previous = visible - 1;
            while (previous && !engine.clusters[previous].shaped) --previous;
            if (!previous && wrap) break;
            visible = previous;
        }
        int consumed = visible;
        if (wrap) {
            while (consumed < count && breaking_space(engine.text[engine.clusters[consumed].first])) ++consumed;
        }
        if (consumed < count) line.consumed = engine.clusters[consumed].byte;
    }
    line.count = static_cast<int>(engine.glyphs.size());
    line.glyphs = engine.glyphs.data();
    return &line;
}

}

const rv_text_line* rmlui_visual::text_layout(rv_text_engine* engine, int face, int weight, int px, const char* utf8, int length,
        int max_width, int mode, int spacing, bool kerning, const char* language, int direction) {
    Face* first = engine ? engine->primary(face, weight) : nullptr;
    if (!first || px <= 0 || length < 0 || length > max_text || (!utf8 && length) || mode < RV_TEXT_NATURAL || mode > RV_TEXT_WRAP) return nullptr;
    const Options options{std::min(px, max_px), std::clamp(spacing, -max_px, max_px), kerning,
        hb_language_from_string(language && *language ? language : "und", -1)};
#if defined(__cpp_exceptions)
    try {
#endif
        return layout(*engine, *first, options, utf8, length, max_width, mode, direction);
#if defined(__cpp_exceptions)
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
#endif
}

const rv_text_line* rv_text_layout(rv_text_engine* engine, int face, int weight, int px, const char* utf8, int length,
        int max_width, int mode, int spacing) {
    return rmlui_visual::text_layout(engine, face, weight, px, utf8, length, max_width, mode, spacing, true, nullptr, 0);
}

namespace {

const unsigned char* bitmap_row(const FT_Bitmap& bitmap, int y) {
    return bitmap.pitch < 0 ? bitmap.buffer + (int(bitmap.rows) - y - 1) * -bitmap.pitch : bitmap.buffer + y * bitmap.pitch;
}

unsigned int coverage(const unsigned char* row, int x, unsigned char mode) {
    switch (mode) {
    case FT_PIXEL_MODE_MONO: return (row[x / 8] >> (7 - x % 8) & 1) * 255;
    case FT_PIXEL_MODE_GRAY2: return (row[x / 4] >> (6 - 2 * (x % 4)) & 3) * 85;
    case FT_PIXEL_MODE_GRAY4: return (row[x / 2] >> (4 - 4 * (x % 2)) & 15) * 17;
    case FT_PIXEL_MODE_BGRA: return row[x * 4 + 3];
    default: return row[x];
    }
}

bool copy_alpha(const FT_Bitmap& source, unsigned char* data, int width, int height) {
    const int sw = int(source.width), sh = int(source.rows);
    if (!width || !height) return true;
    if (!source.buffer || source.pixel_mode == FT_PIXEL_MODE_NONE || source.pixel_mode == FT_PIXEL_MODE_LCD ||
        source.pixel_mode == FT_PIXEL_MODE_LCD_V) return false;
    if (sw == width && sh == height) {
        if (source.pixel_mode == FT_PIXEL_MODE_GRAY && source.pitch == width) {
            std::memcpy(data, source.buffer, width * height);
            return true;
        }
        for (int y = 0; y < height; ++y) {
            const auto* row = bitmap_row(source, y);
            for (int x = 0; x < width; ++x) *data++ = static_cast<unsigned char>(coverage(row, x, source.pixel_mode));
        }
        return true;
    }
    // A bitmap-only strike can exceed the requested em. Use integer area
    // weights so the box filter gives identical bytes on both targets.
    const unsigned int area = sw * sh;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            unsigned int sum = 0;
            for (int sy = y * sh / height; sy * height < (y + 1) * sh; ++sy) {
                const auto* row = bitmap_row(source, sy);
                const int dy = std::min((sy + 1) * height, (y + 1) * sh) - std::max(sy * height, y * sh);
                for (int sx = x * sw / width; sx * width < (x + 1) * sw; ++sx) {
                    const int dx = std::min((sx + 1) * width, (x + 1) * sw) - std::max(sx * width, x * sw);
                    sum += coverage(row, sx, source.pixel_mode) * dx * dy;
                }
            }
            *data++ = static_cast<unsigned char>((sum + area / 2) / area);
        }
    }
    return true;
}

void discard(rv_text_engine& engine, Bitmap& entry) {
    engine.cache_bytes -= entry.image.width * entry.image.height;
    entry = {};
}

void composite(unsigned char* dest, const unsigned char* rgb, unsigned int alpha) {
    if (!alpha) return;
    if (alpha == 255 || !dest[3]) {
        std::memcpy(dest, rgb, 3);
        dest[3] = static_cast<unsigned char>(alpha);
        return;
    }
    if (dest[3] == 255) {
        for (int channel = 0; channel < 3; ++channel) {
            dest[channel] = static_cast<unsigned char>((rgb[channel] * alpha + dest[channel] * (255 - alpha) + 127) / 255);
        }
        return;
    }
    const unsigned int front = alpha * 255;
    const unsigned int back = dest[3] * (255 - alpha);
    const unsigned int total = front + back;
    for (int channel = 0; channel < 3; ++channel) {
        dest[channel] = static_cast<unsigned char>((rgb[channel] * front + dest[channel] * back + total / 2) / total);
    }
    dest[3] = static_cast<unsigned char>((total + 127) / 255);
}

}

void rmlui_visual::text_release_glyphs(rv_text_engine* engine) {
    if (!engine) return;
    for (auto& slot : engine->cache) discard(*engine, slot);
    engine->eviction = 0;
    engine->line = {};
    std::vector<rv_text_glyph>().swap(engine->glyphs);
    std::vector<Run>().swap(engine->runs);
    std::vector<Cluster>().swap(engine->clusters);
    std::vector<hb_codepoint_t>().swap(engine->text);
    // Resetting an HB buffer alone retains the largest line's allocations.
    if (auto* fresh = hb_buffer_create(); fresh != hb_buffer_get_empty()) {
        hb_buffer_destroy(engine->buffer);
        engine->buffer = fresh;
    }
}

void rmlui_visual::text_use_fallback(rv_text_engine* engine, int face, bool used) {
    // Only weight 0 joins the fallback order, and callers name their primary face by its number.
    engine->faces[face - 1]->weight = used ? 0 : 400;
}

const rv_text_bitmap* rv_text_raster(rv_text_engine* engine, int face, int id, int px) {
    if (!engine || face <= 0 || face > engine->face_count || id < 0 || px <= 0) return nullptr;
    px = std::min(px, max_px);
    const auto key = (id * 2654435761u) ^ (face * 2246822519u) ^ (px * 16777619u);
    auto& slot = engine->cache[key % engine->cache.size()];
    if (slot.face == face && slot.id == id && slot.px == px) return &slot.image;
    auto& selected = *engine->faces[face - 1];
    const auto ft = selected.ft;
    if (id >= ft->num_glyphs || !selected.set_size(px) || FT_Load_Glyph(ft, id, FT_LOAD_DEFAULT)) return nullptr;
    const auto glyph = ft->glyph;
    if (glyph->metrics.width > max_bitmap_side * 64 || glyph->metrics.height > max_bitmap_side * 64 ||
        FT_Render_Glyph(glyph, FT_RENDER_MODE_NORMAL)) return nullptr;
    const auto& bitmap = glyph->bitmap;
    if (bitmap.width > max_bitmap_side || bitmap.rows > max_bitmap_side) return nullptr;
    const int width = selected.scale(bitmap.width), height = selected.scale(bitmap.rows);
    const int bytes = width * height;
    if (bytes > bitmap_budget / 2) return nullptr;
    discard(*engine, slot);
    while (engine->cache_bytes + bytes > bitmap_budget) discard(*engine, engine->cache[engine->eviction++ % engine->cache.size()]);
    if (bytes) {
        slot.data.reset(new (std::nothrow) unsigned char[bytes]);
        if (!slot.data || !copy_alpha(bitmap, slot.data.get(), width, height)) {
            slot.data.reset();
            return nullptr;
        }
    }
    slot.face = face;
    slot.id = id;
    slot.px = px;
    slot.image = {selected.scale(glyph->bitmap_left), selected.scale(glyph->bitmap_top), width, height, slot.data.get()};
    engine->cache_bytes += bytes;
    return &slot.image;
}

int rv_text_paint(rv_text_engine* engine, const rv_text_line* line, int px, unsigned char* rgba, int width, int height,
        int x, int baseline, unsigned int color) {
    if (!engine || !line || line->count < 0 || line->count > max_text || (!line->glyphs && line->count) || px <= 0 ||
        !rgba || width <= 0 || height <= 0 || width > max_area / height) return 0;
    const unsigned char rgb[] = {static_cast<unsigned char>(color >> 24), static_cast<unsigned char>(color >> 16),
        static_cast<unsigned char>(color >> 8)};
    const unsigned int opacity = color & 255;
    if (!opacity) return 1;
    for (int i = 0; i < line->count; ++i) {
        const auto& glyph = line->glyphs[i];
        const auto* bitmap = rv_text_raster(engine, glyph.face, glyph.id, px);
        if (!bitmap) return 0;
        const auto dx = std::int64_t(x) + glyph.x + bitmap->left;
        const auto dy = std::int64_t(baseline) + glyph.y - bitmap->top;
        if (dx >= width || dy >= height || dx + bitmap->width <= 0 || dy + bitmap->height <= 0 || !bitmap->alpha) continue;
        const int x0 = std::max(0, -int(dx)), y0 = std::max(0, -int(dy));
        const int x1 = std::min(bitmap->width, width - int(dx)), y1 = std::min(bitmap->height, height - int(dy));
        for (int row = y0; row < y1; ++row) {
            const auto* alpha = bitmap->alpha + row * bitmap->width;
            auto* dest = rgba + ((int(dy) + row) * width + int(dx) + x0) * 4;
            for (int col = x0; col < x1; ++col, dest += 4) composite(dest, rgb, (alpha[col] * opacity + 127) / 255);
        }
    }
    return 1;
}
