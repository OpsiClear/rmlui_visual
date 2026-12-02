#pragma once

#include <rmlui_visual/canvas.hpp>

#include <cstddef>

namespace rmlui_visual {

// A fixed scene of many clips that exercises every kind of canvas item: the example's canvas check and the canvas
// tests draw it to hold the canvas to its picture, hits, culling and cost on both backends.
struct CanvasDiagnostics {
    std::size_t clips = 1000;      // rounded rectangles in rows of 40, each labelled "Clip <n>"
    double frames_per_clip = 24;   // content x units per clip slot
};

// Sets the layers "ruler" (0), "clips" (1), "keys" (2), "links" (3) and "playhead" (4) on the canvas: a ruler with
// major and minor ticks and frame labels, the clips with names, two key diamonds per clip, a bezier link between the
// first two clips, a playhead line, and a widget item on clip 0. Colors: editorRuler.foreground,
// charts.blue/green/purple, list.activeSelectionBackground, focusBorder, editor.foreground.
// Content x is frames and content y is dp at scale_y 1; the view is the host's. With f = frames_per_clip, clip n sits
// in row r = n / 40 and slot c = n % 40, with y = 32 + 34 * r: the RoundedRect "clip.<n>" from (c * f + 1, y) to
// ((c + 1) * f - 1, y + 28) with a 4 dp radius, accessible as "Clip <n>", in charts.blue and, selected,
// list.activeSelectionBackground; the Text "label.<n>", "Clip <n>" at 11 dp in editor.foreground, from (c * f + 2,
// y + 12) to ((c + 1) * f - 2, y + 26), a frame clear of the clip's feathered edges; and the 8 dp charts.green Markers
// "key.<n>.0" and "key.<n>.1" at (c * f + f / 4, y + 6) and (c * f + 3 * f / 4, y + 6). The ruler spans the 40 slots
// from y 0 to 24: per slot a major tick "ruler.major.<c>" at its start from y 14, minor ticks "ruler.minor.<c>.<k>"
// at its quarters from y 19, each one device pixel wide, and the Text "ruler.label.<c>" with the slot's first frame
// at 11 dp, from (c * f + 1, 0) to (c * f + f / 2, 14). Every text is 11 dp, so the scene uses one text size. The link
// "link" is a 1.5 dp charts.purple Bezier from clip 0's bottom right to clip 1's bottom left, dipping 3 dp into the
// gap below the row. The widget item "widget" covers clip 0 between its keys from y 34 to 42 and draws nothing.
// Labels, the ruler, the widget item and the playhead are not hit-testable. The playhead is
// set_diagnostic_playhead(canvas, 2.5 * f).
// Throws std::invalid_argument when frames_per_clip is not positive and finite.
void show_canvas_diagnostics(Canvas& canvas, const CanvasDiagnostics& diagnostics = {});
// The playhead layer alone, so a check can move it without rebuilding the clips: a focusBorder line "playhead" one
// device pixel wide at the frame, from y 0 to 1,000,000, past the last row of any diagnostics. Throws
// std::invalid_argument for a frame that is not finite.
void set_diagnostic_playhead(Canvas& canvas, double frame);

}
