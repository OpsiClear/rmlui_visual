#pragma once

#include "canvas_harness.hpp"

#include <rmlui_visual/jobs_view_pane.hpp>
#include <rmlui_visual/table_view.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>
#include <lodepng.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual::parity::visual {

using Json = nlohmann::json;
using Pixels = std::vector<unsigned char>;

inline std::filesystem::path diff_dir() {
    if (const char* override = std::getenv("RMLUI_VISUAL_DIFF_DIR"); override && *override)
        return std::filesystem::u8path(override);
    return std::filesystem::temp_directory_path() / "rmlui-visual-workbench-diffs";
}

inline void publish(const char* name, const Pixels& image, unsigned width, unsigned height) {
    const auto dir = diff_dir();
    std::filesystem::create_directories(dir);
    const auto path = (dir / name).string();
    if (const auto error = lodepng::encode(path, image, width, height))
        throw std::runtime_error("Native C06: expected writable " + path + ", actual " + lodepng_error_text(error));
}

inline std::string load_png(const std::string& path, Pixels& pixels, unsigned& width, unsigned& height) {
    std::ifstream file(std::filesystem::u8path(path), std::ios::binary);
    if (!file) return "Cannot open " + path;
    const Pixels bytes{std::istreambuf_iterator<char>(file), {}};
    if (const auto error = lodepng::decode(pixels, width, height, bytes))
        return path + ": " + lodepng_error_text(error);
    return {};
}

inline std::string compare(const Pixels& actual, unsigned width, unsigned height, const Json& tolerance) {
    const std::string path = RMLUI_VISUAL_PARITY_DIR "/screenshots/native.png";
    Pixels expected;
    unsigned w = 0, h = 0;
    if (const auto error = load_png(path, expected, w, h); !error.empty()) return error;

    const int channel = tolerance.at("channel"), edge = tolerance.at("edge");
    const unsigned limit = tolerance.at("pixels");
    const auto columns = std::max(w, width), rows = std::max(h, height);
    std::vector<std::size_t> changed;
    for (unsigned y = 0; y < rows; ++y) {
        for (unsigned x = 0; x < columns; ++x) {
            bool different = x >= width || y >= height || x >= w || y >= h;
            for (unsigned c = 0; !different && c < 3; ++c) {
                const int a = actual[4 * (y * width + x) + c];
                const int b = expected[4 * (y * w + x) + c];
                if (std::abs(a - b) <= channel) continue;
                // MSAA coverage varies across GL drivers. Permit small differences only at an existing edge.
                int low = b, high = b;
                for (unsigned j = y ? y - 1 : 0; j <= std::min(h - 1, y + 1); ++j) {
                    for (unsigned i = x ? x - 1 : 0; i <= std::min(w - 1, x + 1); ++i) {
                        const int neighbor = expected[4 * (j * w + i) + c];
                        low = std::min(low, neighbor);
                        high = std::max(high, neighbor);
                    }
                }
                different = std::abs(a - b) > edge || a < low - channel || a > high + channel;
            }
            if (different) changed.push_back(y * columns + x);
        }
    }
    if (w == width && h == height && changed.size() <= limit) return {};
    Pixels diff(columns * rows * 4, 255);
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x)
            for (unsigned c = 0; c < 3; ++c)
                diff[4 * (y * columns + x) + c] = actual[4 * (y * width + x) + c] / 2;
    for (const auto index : changed) {
        diff[4 * index] = 255;
        diff[4 * index + 1] = 0;
        diff[4 * index + 2] = 128;
    }
    publish("native.diff.png", diff, columns, rows);
    return "Expected " + path + " " + std::to_string(w) + "x" + std::to_string(h) + " with <= " +
        std::to_string(limit) + " changed pixels, actual " + std::to_string(width) + "x" + std::to_string(height) +
        " with " + std::to_string(changed.size()) + " (first at " + std::to_string(changed.front() % columns) + "," +
        std::to_string(changed.front() / columns) + "); see native.diff.png";
}

inline double relative_luminance(const std::array<std::uint8_t, 4>& rgba) {
    const auto channel = [](std::uint8_t value) {
        const double s = double(value) / 255.0;
        return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(rgba[0]) + 0.7152 * channel(rgba[1]) + 0.0722 * channel(rgba[2]);
}

inline double contrast_ratio(const std::array<std::uint8_t, 4>& a, const std::array<std::uint8_t, 4>& b) {
    const double la = relative_luminance(a);
    const double lb = relative_luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

inline std::array<std::uint8_t, 4> effective_background(Rml::Element* element) {
    for (auto* current = element; current; current = current->GetParentNode()) {
        const auto color = current->GetComputedValues().background_color();
        if (color.alpha == 255) return {color.red, color.green, color.blue, color.alpha};
    }
    return {};
}

inline void check_tokens_and_contrast(CanvasHarness& h, const Json& regions, std::string& failures) {
    auto* context = Rml::GetContext("rmlui-visual-workbench");
    auto* chrome = context ? context->GetDocument("workspace") : nullptr;
    if (!chrome) return;
    for (const auto& region : regions) {
        const auto& name = region.at("name").get_ref<const std::string&>();
        auto& root = name == "title" || name == "rail" ? *chrome : h.body();
        auto* node = root.QuerySelector(region.at("native").get<std::string>());
        if (!node) continue;
        const auto& tokens = region.at("tokens");
        const auto bg_role = tokens.at("background").get<std::string>();
        const auto fg_role = tokens.at("foreground").get<std::string>();
        const auto expected_bg = h.theme_color(bg_role);
        const auto expected_fg = h.theme_color(fg_role);
        if (expected_bg[3] == 0 || expected_fg[3] == 0) {
            failures += "\n" + name + ": unresolved theme tokens " + bg_role + " / " + fg_role;
            continue;
        }
        const auto actual_bg = effective_background(node);
        if (actual_bg[3] == 0 || actual_bg[0] != expected_bg[0] ||
            actual_bg[1] != expected_bg[1] || actual_bg[2] != expected_bg[2]) {
            failures += "\n" + name + ": expected background " + bg_role + " " + Json(expected_bg).dump() +
                ", actual " + Json(actual_bg).dump();
        }
        const double min_contrast = region.at("minContrast").get<double>();
        const double ratio = contrast_ratio(expected_fg, expected_bg);
        if (ratio < min_contrast) {
            std::ostringstream out;
            out << std::fixed << std::setprecision(2) << ratio;
            failures += "\n" + name + ": contrast " + fg_role + " on " + bg_role + " is " + out.str() +
                ":1, expected >= " + std::to_string(min_contrast) + ":1";
        }
    }
}

inline void check_layout(CanvasHarness& h, const Json& regions, unsigned width, unsigned height, std::string& failures) {
    auto* context = Rml::GetContext("rmlui-visual-workbench");
    auto* chrome = context ? context->GetDocument("workspace") : nullptr;
    if (!chrome) {
        failures += "\nMissing workbench document";
        return;
    }
    std::size_t area = 0;
    for (const auto& region : regions) {
        const auto [left, top, right, bottom] = region.at("edges").get<std::array<unsigned, 4>>();
        area += std::size_t(right - left) * std::size_t(bottom - top);
        auto& root = region.at("name") == "title" || region.at("name") == "rail" ? *chrome : h.body();
        const auto measure = [&](const std::string& selector, const Json& boxes) {
            Rml::ElementList nodes;
            root.QuerySelectorAll(nodes, selector);
            if (nodes.size() != boxes.size()) {
                failures += "\n" + selector + ": expected " + std::to_string(boxes.size()) +
                    " boxes, actual " + std::to_string(nodes.size());
                return;
            }
            for (std::size_t i = 0; i < nodes.size(); ++i) {
                const auto pos = nodes[i]->GetAbsoluteOffset(Rml::BoxArea::Border);
                const auto size = nodes[i]->GetBox().GetSize(Rml::BoxArea::Border);
                const std::array<float, 4> edges{pos.x, pos.y, pos.x + size.x, pos.y + size.y};
                const auto& expected = boxes.at(i);
                bool match = nodes[i]->IsVisible(true) && size.x > 0 && size.y > 0;
                for (std::size_t j = 0; j < edges.size(); ++j) {
                    if (!expected.at(j).is_null() && std::abs(edges[j] - expected.at(j).get<float>()) > .5f)
                        match = false;
                }
                if (!match) failures += "\n" + selector + "[" + std::to_string(i) + "]: expected visible edges " +
                    expected.dump() + ", actual " + Json(edges).dump();
            }
        };
        measure(region.at("native"), Json::array({region.at("edges")}));
        for (const auto& control : region.at("controls")) measure(control.at("native"), control.at("edges"));
    }
    if (area != std::size_t(width) * std::size_t(height)) {
        failures += "\nC06 regions must cover the whole frame: expected " +
            std::to_string(std::size_t(width) * std::size_t(height)) + ", actual " + std::to_string(area);
    }
}

inline unsigned rgb_error(const Pixels& a, const Pixels& b, std::size_t i) {
    return std::abs(a[i] - b[i]) + std::abs(a[i + 1] - b[i + 1]) + std::abs(a[i + 2] - b[i + 2]);
}

inline void compare_renderers(const Pixels& actual, unsigned width, unsigned height, const Json& regions,
        bool export_images, std::string& failures) {
    const char* capture = std::getenv("RMLUI_VISUAL_WEB_PNG");
    const std::string path = capture ? capture : RMLUI_VISUAL_PARITY_DIR "/screenshots/web.png";
    Pixels web;
    unsigned w = 0, h = 0;
    if (const auto error = load_png(path, web, w, h); !error.empty()) {
        failures += "\n" + error;
        return;
    }
    if (w != width || h != height) {
        failures += "\nExpected " + std::to_string(width) + "x" + std::to_string(height) + ", " + path + " " +
            std::to_string(w) + "x" + std::to_string(h);
        return;
    }

    const auto each_pixel = [&](const Json& edges, auto visit) {
        const auto [left, top, right, bottom] = edges.get<std::array<unsigned, 4>>();
        if (left >= right || top >= bottom || right > width || bottom > height)
            throw std::runtime_error("Invalid C06 rectangle " + edges.dump());
        for (auto y = top; y < bottom; ++y)
            for (auto x = left; x < right; ++x) visit(y * width + x);
    };
    std::ostringstream report;
    report << "Native C06 vs " << path << " (raw RGB)\n" << std::fixed << std::setprecision(6);
    std::size_t total = 0, different = 0, error = 0;
    for (const auto& region : regions) {
        const auto& name = region.at("name").get_ref<const std::string&>();
        std::size_t pixels = 0, changed = 0, sum = 0;
        each_pixel(region.at("edges"), [&](unsigned index) {
            const auto delta = rgb_error(actual, web, index * 4);
            if (delta) ++changed;
            sum += delta;
            ++pixels;
        });
        total += pixels;
        different += changed;
        error += sum;
        const double mae = double(sum) / (3 * pixels);
        report << name << ": " << changed << "/" << pixels << " different, RGB MAE " << mae << '\n';
        if (changed > region.at("maxDifferentPixels").get<unsigned>() || mae > region.at("maxMae").get<double>())
            failures += "\n" + name + ": " + std::to_string(changed) + " different, RGB MAE " + std::to_string(mae) +
                "; limits " + region.at("maxDifferentPixels").dump() + " pixels, MAE " + region.at("maxMae").dump();
        for (const auto& probe : region.at("probes")) {
            auto first = width * height;
            each_pixel(probe, [&](unsigned index) {
                if (first == width * height && rgb_error(actual, web, index * 4)) first = index;
            });
            if (first < width * height) failures += "\n" + name + " probe " + probe.dump() + ": different at " +
                std::to_string(first % width) + "," + std::to_string(first / width);
        }
    }
    if (total != width * height) throw std::runtime_error("C06 regions must cover the whole frame");
    report << "frame: " << different << "/" << total << " different, RGB MAE " << double(error) / (3 * total) << '\n';
    std::cout << report.str();
    if (!export_images && failures.empty()) return;
    Pixels diff(actual.size(), 255);
    for (std::size_t i = 0; i < actual.size(); i += 4) {
        if (const auto delta = rgb_error(actual, web, i)) {
            diff[i] = static_cast<unsigned char>(std::min(255u, 48 + delta));
            diff[i + 1] = static_cast<unsigned char>(std::clamp(int(delta) - 207, 0, 255));
            diff[i + 2] = 0;
        } else {
            for (unsigned c = 0; c < 3; ++c) diff[i + c] = actual[i + c] / 3;
        }
    }
    publish("native-vs-web.diff.png", diff, width, height);
}

inline void check_visual(const nlohmann::json& fixture) {
    const int width = fixture.at("width"), height = fixture.at("height");
    CanvasHarness h{1, width, height};
    h.set_size(width, height);
    h.set_theme(BuiltinTheme::Dark2026);
    auto& wb = h.workbench();
    wb.set_toolbar_visible(false);
    TitleBarContent title;
    title.app_icon = "$(view_in_ar)";
    title.labels = {"Quick Open", "Search", "Command Palette", "Commands"};
    for (const auto& menu : fixture.at("menus"))
        title.menus.push_back({menu.at("id"), menu.at("title"), menu.at("surface")});
    const float top = wb.place_title_bar(title);
    std::vector<ActivityItem> items;
    for (const auto& item : fixture.at("activity"))
        items.push_back({item.at("id"), item.at("title"), "$(" + item.at("icon").get<std::string>() + ")",
            items.empty(), item.at("badge")});
    wb.set_activity(items);
    wb.place_rail(0, top, height - top);

    h.add_content_sheet(workbench_views_stylesheet);
    h.add_content_sheet("body { width: 100%; height: 100%; color: var(--vscode-foreground); "
        "background-color: var(--vscode-editor-background); }");
    const auto pane = [&](float left, float size) -> Rml::Element& {
        auto element = h.body().GetOwnerDocument()->CreateElement("div");
        element->SetProperty("position", "absolute");
        element->SetProperty("left", std::to_string(left) + "px");
        element->SetProperty("width", std::to_string(size) + "px");
        element->SetProperty("top", std::to_string(top) + "px");
        element->SetProperty("height", std::to_string(height - top) + "px");
        return *h.body().AppendChild(std::move(element));
    };
    const float rail = wb.rail_width(), table_width = fixture.at("tableWidth");
    TableView table(pane(rail, table_width), {});
    TableSnapshot data;
    data.view_id = "records";
    data.primary_id = data.anchor_id = fixture.at("selected").get<std::string>();
    data.selected_ids = {data.primary_id};
    for (const auto& column : fixture.at("columns"))
        data.columns.push_back({column.at("id"), column.at("label"), column.at("numeric"), column.at("sortable"),
            column.at("widthDp")});
    for (const auto& row : fixture.at("rows")) {
        TableRow record{row.at("id")};
        record.selected = record.id == data.primary_id;
        for (const auto& text : row.at("cells")) record.cells.push_back({text, {}});
        data.rows.push_back(std::move(record));
    }
    data.total_rows = data.total_unfiltered = data.rows.size();
    table.update(data);
    JobsViewPane jobs(pane(rail + table_width, width - rail - table_width), {});
    JobsSnapshot tasks{"tasks", 1, {}};
    for (const auto& job : fixture.at("jobs"))
        tasks.entries.push_back({job.at("id"), job.at("label"), job.at("phase"), job.at("error"), job.at("fraction"),
            job.at("running"), job.at("cancelled"), job.at("cancellable"), job.at("finished")});
    jobs.update(tasks);
    h.context().Update();
    table.layout();
    if (!table.focus()) throw std::runtime_error("Native C06: expected focused records, actual focus rejected");
    h.frame();
    const auto actual = h.pixels();
    const auto* flag = std::getenv("RMLUI_VISUAL_SCREENSHOTS");
    const bool export_images = flag && std::string_view(flag) == "1";
    const auto* raw_flag = std::getenv("RMLUI_VISUAL_RAW_RGB");
    const bool raw_rgb = raw_flag && std::string_view(raw_flag) == "1";
    auto failures = compare(actual, width, height, fixture.at("tolerance"));
    check_layout(h, fixture.at("regions"), width, height, failures);
    check_tokens_and_contrast(h, fixture.at("regions"), failures);
    if (raw_rgb) compare_renderers(actual, width, height, fixture.at("regions"), export_images, failures);
    if (export_images || !failures.empty()) publish("native.actual.png", actual, width, height);
    if (!failures.empty()) throw std::runtime_error("Native C06: " + failures + "\nSee " + diff_dir().string());
}

} // namespace rmlui_visual::parity::visual
