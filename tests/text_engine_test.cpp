#include <rmlui_visual/text_engine.h>
#include <nlohmann/json.hpp>

#include "check.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <numeric>
#include <string>
#include <string_view>

namespace {

using Bytes = std::vector<unsigned char>;
using Json = nlohmann::json;

struct Font {
    const char* path;
    int weight;
};

constexpr Font fonts[] = {
    {"examples/notes/resources/IBMPlexSans-Regular.ttf", 400},
    {"examples/notes/resources/IBMPlexSans-Semibold.ttf", 600},
    {"third_party/material-symbols/MaterialSymbolsOutlined-subset.ttf", 0},
};

Bytes read_font(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    check(file && file.tellg() > 0, path);
    Bytes bytes(static_cast<std::size_t>(file.tellg()));
    file.seekg(0);
    check(static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), bytes.size())), path);
    return bytes;
}

// Keep binary rows intact across text-mode pipes on Windows. No hashes or lossy image encodings.
std::string hex(const unsigned char* bytes, std::size_t size) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result(size * 2, '0');
    for (std::size_t i = 0; i < size; ++i) {
        result[2 * i] = digits[bytes[i] >> 4];
        result[2 * i + 1] = digits[bytes[i] & 15];
    }
    return result;
}

Json fields(const rv_text_glyph& g) {
    return {g.face, g.id, g.cluster, g.x, g.y, g.advance};
}

struct Box {
    int width, height, x, baseline;
};

struct Paint {
    unsigned int ink, background;
};

constexpr int guard = 64;

struct Probe {
    rv_text_engine* engine;
    int px, weight;
    bool capture;

    rv_text_glyph nominal(unsigned int codepoint) const {
        rv_text_glyph glyph{};
        check(rv_text_nominal(engine, 0, weight, px, codepoint, &glyph) && glyph.id > 0, "Unmapped character");
        if (capture) {
            std::cout << Json{{"px", px}, {"weight", weight}, {"codepoint", codepoint}, {"glyph", fields(glyph)}} << '\n';
        }
        return glyph;
    }

    Bytes paint(const rv_text_line& line, Box box, Paint colors, Json& record) const {
        const int size = box.width * box.height * 4;
        Bytes buffer(size + 2 * guard, 0x95);
        auto* rgba = buffer.data() + guard;
        for (int i = 0; i < size; ++i)
            rgba[i] = static_cast<unsigned char>(colors.background >> (24 - (i % 4) * 8));
        check(rv_text_paint(engine, &line, px, rgba, box.width, box.height, box.x, box.baseline, colors.ink) == 1,
            "Painting a valid line failed");
        const auto untouched = [](unsigned char byte) { return byte == 0x95; };
        check(std::all_of(rgba - guard, rgba, untouched) && std::all_of(rgba + size, rgba + size + guard, untouched),
            "Painting escaped the destination");
        if (capture) {
            record["paints"].push_back({{"box", {box.width, box.height, box.x, box.baseline}}, {"ink", colors.ink},
                {"background", colors.background}, {"rgba", hex(rgba, size)}});
        }
        return buffer;
    }

    void check_clips(const rv_text_line& line, const rv_text_metrics& m, Json& record) const {
        const Box full{line.width + 2 * px, m.ascent + m.descent + 2 * px, px, m.ascent + px};
        const Box clip{line.width - px / 2, px / 2, -px / 4, px / 2 - 1};
        for (Paint colors : {Paint{0xccccccff, 0x1f1f1fff}, Paint{0x3b3b3bff, 0xf8f8f8ff}, Paint{0xe86d31a9, 0x3344665d}}) {
            const auto all = paint(line, full, colors, record);
            const auto crop = paint(line, clip, colors, record);
            for (int y = 0; y < clip.height; ++y) {
                const int src = (y + full.baseline - clip.baseline) * full.width + full.x - clip.x;
                check(std::memcmp(all.data() + guard + src * 4, crop.data() + guard + y * clip.width * 4,
                    clip.width * 4) == 0, "Clipped RGBA differs from the corresponding full-size crop");
            }
        }
        const auto outside = paint(line, {3, 2, -line.width - px, -px}, {0xfffffffe, 0}, record);
        check(std::all_of(outside.begin() + guard, outside.end() - guard, [](unsigned char c) { return c == 0; }),
            "Offscreen text touched the canvas");
    }

    void check_coverage(const rv_text_glyph& glyph, Box box, Paint colors, const unsigned char* rgba) const {
        const auto* bitmap = rv_text_raster(engine, glyph.face, glyph.id, px);
        check(bitmap && bitmap->alpha, "Expected visible single-glyph coverage");
        bool visible = false;
        for (int y = 0; y < box.height; ++y) {
            for (int x = 0; x < box.width; ++x) {
                const int u = x - box.x - glyph.x - bitmap->left;
                const int v = y - box.baseline - glyph.y + bitmap->top;
                const int coverage = u >= 0 && u < bitmap->width && v >= 0 && v < bitmap->height
                    ? bitmap->alpha[v * bitmap->width + u] : 0;
                visible |= coverage > 0;
                const int alpha = (coverage * static_cast<int>(colors.ink & 255) + 127) / 255;
                check(rgba[3] == (colors.background ? 255 : alpha), "Wrong coverage, bearing or baseline");
                for (int c = 0; c < 3; ++c) {
                    const int shift = 24 - c * 8;
                    const int src = (colors.ink >> shift) & 255;
                    const int dst = (colors.background >> shift) & 255;
                    const int expected = colors.background ? (src * alpha + dst * (255 - alpha) + 127) / 255
                        : (alpha ? src : 0);
                    check(rgba[c] == expected, "Incorrect source-over color");
                }
                rgba += 4;
            }
        }
        check(visible, "Single glyph has no visible ink");
    }

    const rv_text_line& layout(std::string_view text, int limit = 0, int mode = RV_TEXT_NATURAL, int spacing = 0,
        bool clips = false) const {
        const auto* m = rv_text_size(engine, 0, weight, px);
        check(m && m->ascent > m->x_height && m->x_height > 0 && m->descent > 0 && m->height >= m->ascent,
            "Unusable font metrics");
        const auto* line = rv_text_layout(engine, 0, weight, px, text.data(), static_cast<int>(text.size()), limit,
            mode, spacing);
        check(line && line->width >= 0 && line->count >= 0 && (!line->count || line->glyphs)
            && line->consumed >= 0 && static_cast<std::size_t>(line->consumed) <= text.size(), "Invalid text layout");
        Json record;
        if (capture) {
            record = {{"px", px}, {"weight", weight}, {"text", text}, {"limit", limit}, {"mode", mode},
                {"spacing", spacing}, {"metrics", {m->ascent, m->descent, m->height, m->x_height, m->underline, m->thickness}},
                {"line", {line->width, line->count, line->consumed}}, {"glyphs", Json::array()}, {"paints", Json::array()}};
        }
        for (int i = 0; i < line->count; ++i) {
            const auto& g = line->glyphs[i];
            check(g.id > 0 && g.cluster >= 0 && g.cluster <= line->consumed, "Missing glyph or invalid cluster");
            const auto* b = rv_text_raster(engine, g.face, g.id, px);
            check(b && b->width >= 0 && b->height >= 0 && (!b->width || !b->height || b->alpha), "Raster failed");
            if (capture) {
                record["glyphs"].push_back({{"glyph", fields(g)}, {"bounds", {b->left, b->top, b->width, b->height}},
                    {"alpha", hex(b->alpha, b->width * b->height)}});
            }
        }
        if (line->width) {
            const Box box{line->width, m->ascent + m->descent, 0, m->ascent};
            const Paint clear{0xb4692cff, 0}, opaque{0x392fa1b1, 0xe6b158ff};
            const auto pixels = paint(*line, box, clear, record);
            if (line->count == 1) {
                check_coverage(line->glyphs[0], box, clear, pixels.data() + guard);
                const auto blended = paint(*line, box, opaque, record);
                check_coverage(line->glyphs[0], box, opaque, blended.data() + guard);
            }
            if (clips) check_clips(*line, *m, record);
        }
        if (capture) std::cout << record << '\n';
        return *line;
    }
};

int exercise(const Probe& probe) {
    const int primary = probe.weight == 400 ? 1 : 2;
    const auto& empty = probe.layout("");
    check(!empty.width && !empty.count && !empty.consumed, "Empty text produced a run");
    const auto& kern = probe.layout("To");
    const auto t = probe.nominal('T');
    const auto o = probe.nominal('o');
    check(kern.count == 2 && kern.glyphs[0].id == t.id && kern.glyphs[1].id == o.id && kern.width < t.advance + o.advance,
        "Plex To kerning was not applied");
    const auto& fi = probe.layout("fi");
    check(fi.count == 1 && fi.consumed == 2 && fi.glyphs[0].id != probe.nominal('f').id,
        "Plex fi substitution was not applied");
    const int ligature = fi.glyphs[0].id;
    const auto& first = probe.layout("fiX", 1, RV_TEXT_WRAP);
    check(first.count == 1 && first.glyphs[0].id == ligature && first.consumed == 2, "Wrap split a ligature");
    const auto& icons = probe.layout("A\uEF7AZ");
    const auto search = probe.nominal(0xef7a);
    check(icons.count == 3 && icons.glyphs[0].face == primary && icons.glyphs[1].face == 3
        && icons.glyphs[1].id == search.id && icons.glyphs[2].face == primary && icons.glyphs[2].cluster == 4,
        "Wrong primary weight, fallback or UTF-8 cluster after fallback");
    constexpr std::string_view label = "Quick Open: To find \u00e9 100% \uEF7Aq";
    const auto& control = probe.layout(label, 1, RV_TEXT_NATURAL, 0, true);
    check(control.width > probe.px && control.consumed == static_cast<int>(label.size()),
        "Natural layout unexpectedly truncated a control");

    const auto& composed = probe.layout("\u00e9");
    check(composed.count == 1, "Expected a precomposed glyph");
    const int acute = composed.glyphs[0].id;
    const auto* raster = rv_text_raster(probe.engine, primary, acute, probe.px);
    check(raster && raster->alpha, "Missing accented letter");
    const auto* end = raster->alpha + raster->width * raster->height;
    check(std::any_of(raster->alpha, end, [](unsigned char a) { return a > 0 && a < 255; }), "Missing antialiasing");
    const int ink = std::accumulate(raster->alpha, end, 0);
    const auto& decomposed = probe.layout("e\u0301");
    check(decomposed.count == 1 && decomposed.glyphs[0].id == acute && decomposed.consumed == 3,
        "Canonical equivalents shaped differently");
    const auto& marked = probe.layout("q\u0301");
    check(marked.count == 2 && marked.glyphs[0].cluster == 0 && marked.glyphs[1].cluster == 0
        && !marked.glyphs[1].advance, "Combining mark escaped its cluster");
    const int q = marked.width;
    const int pair = probe.layout("q\u0301B").width;
    check(probe.layout("q\u0301B", 0, RV_TEXT_NATURAL, 2).width == pair + 2, "Spacing was not per cluster");
    const auto& fits = probe.layout("q\u0301B", pair, RV_TEXT_ELLIPSIS);
    check(fits.width == pair && fits.consumed == 4, "Exact fit incorrectly elided text");
    const auto& cut = probe.layout("q\u0301B", q, RV_TEXT_TRUNCATE);
    check(cut.width == q && cut.consumed == 3 && cut.count == 2, "Truncation split a cluster or exceeded its limit");
    const auto& tiny = probe.layout("q\u0301B", 1, RV_TEXT_TRUNCATE);
    check(!tiny.width && !tiny.count && !tiny.consumed, "Truncation retained an oversized cluster");
    const auto& marker = probe.layout("\u2026");
    check(marker.count == 1 && marker.width > 1, "Missing ellipsis marker");
    const int dots = marker.width, dot_id = marker.glyphs[0].id;
    const auto& elided = probe.layout("q\u0301MMMM", q + dots, RV_TEXT_ELLIPSIS);
    check(elided.width == q + dots && elided.consumed == 3 && elided.count == 3
        && elided.glyphs[2].id == dot_id && elided.glyphs[2].cluster == 3, "Wrong ellipsis or source prefix");
    const auto& only = probe.layout("MMMM", dots, RV_TEXT_ELLIPSIS);
    check(only.width == dots && !only.consumed && only.count == 1 && only.glyphs[0].id == dot_id,
        "Marker-only line consumed source text");
    const auto& no_room = probe.layout("MMMM", dots - 1, RV_TEXT_ELLIPSIS);
    check(!no_room.width && !no_room.count && !no_room.consumed, "A clipped ellipsis escaped its limit");
    const auto& oversize = probe.layout("q\u0301B", 1, RV_TEXT_WRAP);
    check(oversize.width == q && oversize.consumed == 3 && oversize.count == 2, "Wrap failed to advance a full cluster");
    const int file = probe.layout("file").width;
    std::string_view rest = "file   file\r\n\nfile";
    for (int consumed : {7, 6, 1, 4}) {
        const auto& row = probe.layout(rest, file, RV_TEXT_WRAP);
        check(row.width == (consumed == 1 ? 0 : file) && row.consumed == consumed, "Incorrect word or line break");
        rest.remove_prefix(row.consumed);
    }
    return ink;
}

void check_direction(const Probe& probe) {
    const auto& overridden = probe.layout("A\u202eBC\u202cD");
    check(overridden.count == 4 && overridden.glyphs[1].id == probe.nominal('C').id
        && overridden.glyphs[2].id == probe.nominal('B').id && overridden.glyphs[3].id == probe.nominal('D').id,
        "Right-to-left override did not end at PDF");

    const auto& isolated = probe.layout("A\u206712 B\u2069Z");
    check(isolated.count == 6 && isolated.glyphs[1].id == probe.nominal('B').id
        && isolated.glyphs[3].id == probe.nominal('1').id && isolated.glyphs[4].id == probe.nominal('2').id,
        "RTL isolate did not preserve the order of its digits");

    // After RLM the enclosed digits resolve both parentheses to RTL (N0).
    // The closing parenthesis must move before the digits and be mirrored.
    const auto& paired = probe.layout("A\u200f(12)Z");
    check(paired.count == 6 && paired.glyphs[1].cluster == 7 && paired.glyphs[1].id == probe.nominal('(').id
        && paired.glyphs[2].cluster == 5 && paired.glyphs[3].cluster == 6 && paired.glyphs[4].id == probe.nominal(')').id,
        "Mixed-direction bracket pair was split or not mirrored");

    for (std::string_view text : {"A\x1cZ", "A\x1dZ", "A\x1eZ"}) {
        const auto& row = probe.layout(text);
        check(row.count == 1 && row.consumed == 2 && row.glyphs[0].id == probe.nominal('A').id,
            "A paragraph separator leaked into the line");
    }
}

void invalid_inputs(rv_text_engine* engine) {
    const unsigned char corrupt[] = {0xff, 0, 0xff, 0};
    check(!rv_text_face(engine, corrupt, sizeof corrupt, 400, 0), "Invalid font accepted");
    check(!rv_text_size(engine, 999, 400, 13) && !rv_text_size(engine, 0, 400, 0), "Invalid face or size accepted");
    check(!rv_text_layout(engine, 0, 400, 13, "T", -1, 0, 0, 0)
        && !rv_text_layout(engine, 0, 400, 13, "T", 1, 0, 4, 0), "Invalid length or layout mode accepted");
    check(!rv_text_raster(engine, 999, 1, 13), "Invalid glyph face accepted");
    const auto* broken = rv_text_layout(engine, 0, 400, 13, "\xffT", 2, 0, 0, 0);
    check(broken && broken->count == 2 && broken->consumed == 2 && broken->glyphs[1].cluster == 1,
        "Invalid UTF-8 swallowed the next character");
    const int replacement = broken->glyphs[0].id;
    const auto* repaired = rv_text_layout(engine, 0, 400, 13, "\uFFFDT", 4, 0, 0, 0);
    check(repaired && repaired->count == 2 && repaired->glyphs[0].id == replacement, "Invalid UTF-8 was not replaced");
    const auto* line = rv_text_layout(engine, 0, 400, 13, "T", 1, 0, 0, 0);
    check(line && !rv_text_paint(engine, line, 13, nullptr, 3, 2, 0, 0, 0xffffffff), "Null paint target accepted");
    unsigned char rgba[4]{};
    check(!rv_text_paint(engine, line, 13, rgba, 1, 0, 0, 0, 0xffffffff), "Invalid paint extent accepted");
}

} // namespace

int main(int argc, char** argv) {
    try {
        const bool capture = argc == 2 && std::string_view(argv[1]) == "--capture";
        std::array<Bytes, std::size(fonts)> data;
        std::unique_ptr<rv_text_engine, decltype(&rv_text_destroy)> engine(rv_text_create(), rv_text_destroy);
        check(engine != nullptr, "Cannot create text engine");
        Json manifest = Json::array();
        for (std::size_t i = 0; i < data.size(); ++i) {
            data[i] = read_font(fonts[i].path);
            const int id = rv_text_face(engine.get(), data[i].data(), static_cast<int>(data[i].size()), fonts[i].weight, 0);
            check(id == static_cast<int>(i + 1), "Could not register test font");
            if (capture) manifest.push_back({{"path", fonts[i].path}, {"weight", fonts[i].weight}, {"id", id}});
        }
        if (capture) std::cout << manifest << '\n';
        invalid_inputs(engine.get());
        check_direction({engine.get(), 13, 400, capture});
        // 12, 13 and 14 logical pixels at 100% and 150%, alternating strikes and faces on one engine.
        int regular = 0, semibold = 0;
        for (int px : {12, 18, 13, 20, 14, 21}) {
            regular += exercise({engine.get(), px, 400, capture});
            semibold += exercise({engine.get(), px, 600, capture});
        }
        check(semibold > regular, "Semibold does not produce stronger coverage than regular");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "text_engine_test: " << error.what() << '\n';
        return 1;
    }
}
