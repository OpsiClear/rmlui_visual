#ifndef RMLUI_VISUAL_TEXT_ENGINE_H
#define RMLUI_VISUAL_TEXT_ENGINE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Use one engine per render thread. All dimensions are physical pixels.
 * Pointer results belong to the engine; null or zero indicates failure. */
typedef struct rv_text_engine rv_text_engine;

typedef struct rv_text_metrics {
    int ascent, descent, height, x_height, underline, thickness;
} rv_text_metrics;

typedef struct rv_text_glyph {
    /* UTF-8 byte cluster; position relative to baseline origin, y down.
     * Glyph id 0 is the selected face's missing-glyph image. */
    int face, id, cluster, x, y, advance;
} rv_text_glyph;

typedef struct rv_text_line {
    int width, count, consumed;
    const rv_text_glyph* glyphs;
} rv_text_line;

typedef struct rv_text_bitmap {
    /* Top is positive above the baseline. Alpha is packed, row-major. */
    int left, top, width, height;
    const unsigned char* alpha;
} rv_text_bitmap;

enum rv_text_mode {
    RV_TEXT_NATURAL = 0,
    RV_TEXT_TRUNCATE = 1,
    RV_TEXT_ELLIPSIS = 2,
    RV_TEXT_WRAP = 3
};

rv_text_engine* rv_text_create(void);
void rv_text_destroy(rv_text_engine* engine);

/* The caller retains the font bytes until destroy. Returns a one-based face
 * id. Positive weights register primaries, zero registers ordered fallback.
 * The index selects the collection face and optional named instance. */
int rv_text_face(rv_text_engine* engine, const unsigned char* data, int length, int weight, int index);

/* Face zero selects the closest primary weight, ties in registration order.
 * Size is positive, capped at 1024px. Descent is a positive magnitude;
 * underline is positive below the baseline. Valid until the next size call. */
const rv_text_metrics* rv_text_size(rv_text_engine* engine, int face, int weight, int px);

/* Maps one codepoint without shaping or invalidating the current line.
 * Use px zero for coverage only (returns zero advance). */
int rv_text_nominal(rv_text_engine* engine, int face, int weight, int px, unsigned int codepoint, rv_text_glyph* out);

/* Shapes one line from at most 1 MiB of UTF-8. Invalid bytes become U+FFFD.
 * A nonpositive max_width is unlimited. Spacing between clusters is clamped
 * to +/-1024. Consumed counts source bytes, including any line break or spaces
 * skipped when wrapping, excluding a synthetic ellipsis. A wrap always takes
 * at least one cluster. Valid until the next layout call. */
const rv_text_line* rv_text_layout(rv_text_engine* engine, int face, int weight, int px, const char* utf8, int length,
    int max_width, int mode, int spacing);

/* Valid until the next raster or paint call. */
const rv_text_bitmap* rv_text_raster(rv_text_engine* engine, int face, int id, int px);

/* Source-over 0xRRGGBBAA onto tightly packed straight RGBA, clipped to
 * width x height (at most 16 Mi pixels). Does not invalidate the line. */
int rv_text_paint(rv_text_engine* engine, const rv_text_line* line, int px, unsigned char* rgba, int width, int height,
    int x, int baseline, unsigned int color);

#ifdef __cplusplus
}
#endif

#endif
