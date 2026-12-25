#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/font_advances.hpp>
#include <rmlui_visual/visual_layout.hpp>
#include <nlohmann/json.hpp>

#include "check.hpp"

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>

namespace {

using namespace rmlui_visual::design;
using Json = nlohmann::json;

// Each capture pairs the actual arguments with the result, for replay in the browser implementation.
double measure(Json* out, std::string_view text, double size, bool strong = false) {
    const double width = text_width(text, size, strong);
    if (out) (*out)["text_width"].push_back({{text, size, strong}, width});
    return width;
}

void labels(Json* out) {
    const double size = projection(1).micro;
    const auto fit = [&](std::string_view text, double available, std::string_view expected) {
        const auto fitted = fit_text(text, available, size);
        check(fitted == expected, "Elision lost a fitting label or split a grapheme");
        if (out) (*out)["fit_text"].push_back({{text, available, size}, fitted});
    };
    const double narrow = measure(out, "iiiiii", size);
    check(measure(out, "WWWWWW", size) > narrow, "Equal character counts hid proportional advances");
    fit("iiiiii", narrow, "iiiiii");
    fit("WWWWWW", measure(out, "W…", size) + 0.25, "W…");
    fit("WWWWWW", 0, "");
    const double regular = measure(out, "Reader", size);
    check(measure(out, "Reader", size, true) != regular, "Title weight was ignored");
    const double base = measure(out, "e", size);
    check(measure(out, "e\u0301", size) == base, "A combining mark added an advance");
    for (const std::string prefix : {"e\u0301", "讀", "\U0001F469\u200D\U0001F4BB"}) {
        if (prefix != "e\u0301") check(measure(out, prefix, size) == size, "Wide cluster did not occupy one em");
        const auto shortened = prefix + "…";
        fit(prefix + "WWWW", measure(out, shortened, size) + 0.25, shortened);
    }
}

void reader(Json* out) {
    const auto normal = projection(1);
    const double title = measure(out, "Reader", normal.title, true);
    const double spacing = base_length("--space-3");
    double support = measure(out, "Busy 5.8 ms · 21% E2E", normal.micro);
    struct Row { const char* label; const char* value; };
    constexpr Row rows[] = {{"Process", "4.8 ms"}, {"I/O", "0.98 ms"}, {"Overlap", "5.7 ms"}};
    for (const auto& row : rows) {
        const double label = measure(out, row.label, normal.micro);
        const double value = measure(out, row.value, normal.micro);
        support = std::max(support, label + spacing + value);
        const auto pair = metric(support, label, value, spacing);
        check(pair.label_width >= label && pair.value_width >= value && pair.value_left >= label,
            "A Reader metric was clipped or overlapped despite sufficient space");
        if (out) (*out)["metric"].push_back({{support, label, value, spacing},
            {pair.label_width, pair.value_left, pair.value_width}});
    }
    constexpr int count = std::size(rows);
    const auto box = card_size(title, support, count, true, true, true);
    if (out) (*out)["card_size"].push_back({{title, support, count, true, true, true}, {box.width, box.height}});
    const auto plan = [&](double zoom, double height) {
        const auto p = projection(zoom);
        const double inner = box.width - 2 * p.padding;
        const auto card = plan_card(zoom, inner, height, count, true, true, true);
        if (out) {
            (*out)["projection"].push_back({{zoom}, {p.title, p.micro, p.padding, p.title_height,
                p.line_height, p.section_gap, p.level}});
            (*out)["plan_card"].push_back({{zoom, inner, height, count, true, true, true},
                {card.show_title, card.show_subtitle, card.show_tag, card.capacity, card.top,
                    card.title_height, card.line_height, card.section_gap}});
        }
        return card;
    };
    const auto full = plan(1, box.height);
    check(full.show_title && full.show_subtitle && full.show_tag && full.capacity == count,
        "The intrinsic Reader card hid content at 1x");
    // At 1x, minimum lines use ink plus leading. Allow one gap for the rule and one shared by both margins.
    const double untagged = card_stack(normal.title + leading, normal.micro + leading, gap,
        count, false, true, 0) + gap;
    const auto tight = plan(1, untagged);
    check(tight.show_title && tight.show_subtitle && !tight.show_tag && tight.capacity == count,
        "All Reader metrics should fit at the minimum untagged height");
    const auto short_card = plan(1, untagged - stroke);
    check(short_card.show_title && short_card.show_subtitle && !short_card.show_tag && short_card.capacity == count - 1,
        "A shorter card must give up detail before its summary at the same zoom");
    check(plan(0.25, box.height).capacity < count, "Overview retained unreadable detail");
    check(plan(1.5, box.height).capacity == count, "Magnification hid Reader metrics");
}

void inspector_vectors(Json* out) {
    const double caption = base_length("--font-caption");
    const double row = base_length("--size-row");
    const double axis_gap = base_length("--space-1");
    const double padding = base_length("--space-2");
    const auto fits = [&](double available, double axis, double target, bool keyed) {
        const double edit = field_width(axis, axis_gap, padding, stroke, target);
        check(edit - axis - axis_gap - 2 * (padding + stroke) >= target,
            "The inline axis consumed the edit's minimum hit target");
        const double component = edit + (keyed ? target : 0);
        const bool single_row = vector_fits(available, 3, component, axis_gap);
        if (out) {
            (*out)["field_width"].push_back({{axis, axis_gap, padding, stroke, target}, edit});
            (*out)["vector_fits"].push_back({{available, 3, component, axis_gap}, single_row});
        }
        return single_row;
    };
    // At the 4dp/15dp/28dp token scale, 3 keyed XYZ controls fit on a single row at ~312dp (was 256dp at 22dp row).
    check(fits(320, caption, row, true), "Keyed XYZ controls stacked in a desktop inspector");
    check(fits(220, caption, row, false) && !fits(220, caption, row, true),
        "The inspector did not reserve the key buttons when deciding whether to stack XYZ");
    check(!fits(320, 1.5 * caption, row, true) && !fits(320, caption, touch_target, true),
        "Enlarged text or touch targets crowded the XYZ edits");
}

void density(Json* out) {
    const auto length = [&](const char* name, bool compact, double scale) {
        const double base = base_length(name);
        const double value = resolve_length(name, base, compact, scale);
        if (out) {
            (*out)["base_length"].push_back({{name}, base});
            (*out)["resolve_length"].push_back({{name, base, compact, scale}, value});
        }
        return value;
    };
    const double row = length("--size-row", false, 1);
    const double compact = length("--size-row", true, 1);
    check(compact < row && length("--size-row", true, 1.3) > compact, "Compact rows ignored text enlargement");
    check(length("--size-row", false, 0.9) == row, "Smaller type shrank the row hit target");
    for (const auto* name : {"--size-row", "--size-menu-item", "--size-input", "--size-control"}) {
        check(length(name, true, 0.9) >= pointer_target, "Compact control fell below the pointer target");
    }
    check(length("--size-control", true, 1) < length("--size-control", false, 1), "Compact controls did not shrink");
    check(length("--size-divided-row", true, 1) - stroke >= pointer_target &&
        length("--size-command-center", true, 1) - 2 * stroke >= pointer_target,
        "Parent borders consumed the pointer target");
    const double spacing = length("--space-3", false, 1);
    check(length("--space-3", true, 1) < spacing, "Compact gaps did not contract");
    const double body = length("--font-body", false, 1);
    const double enlarged = length("--font-body", false, 1.1);
    check(enlarged > body && length("--font-body", true, 1.1) == enlarged, "Density changed text scaling");
}

} // namespace

int main(int argc, char** argv) {
    try {
        Json records;
        Json* out = argc == 2 && std::string_view(argv[1]) == "--capture" ? &records : nullptr;
        labels(out);
        reader(out);
        inspector_vectors(out);
        density(out);
        if (out) std::cout << records << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "visual_layout_test: " << error.what() << '\n';
        return 1;
    }
}
