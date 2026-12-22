#include "viewport_stats.hpp"

#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/locale.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace rmlui_visual::viewport_detail {
namespace {

template <typename T>
std::size_t distinct(std::vector<T>& handles) {
    std::sort(handles.begin(), handles.end(), std::less<>{});
    return std::unique(handles.begin(), handles.end()) - handles.begin();
}

std::string grouped(std::uint64_t count) {
    auto text = std::to_string(count);
    for (auto i = text.size(); i > 3; i -= 3) text.insert(i - 3, 1, ',');
    return text;
}

std::string milliseconds(std::chrono::duration<double, std::milli> elapsed) {
    char text[48];
    std::snprintf(text, sizeof text, "%.2f ms", elapsed.count());
    return text;
}

}

ViewportStats::ViewportStats(Rml::Element& surface) {
    auto* doc = surface.GetOwnerDocument();
    auto panel = doc->CreateElement("div");
    panel->SetClass("viewport-stats", true);
    panel->SetAttribute("role", "region");
    panel->SetProperty("display", "none");
    panel->SetProperty("pointer-events", "none");
    panel->SetProperty("position", "absolute");
    panel->SetProperty("box-sizing", "border-box");
    panel->SetProperty("top", "var(--stats-inset)");
    panel->SetProperty("right", "var(--stats-inset)");
    panel->SetProperty("overflow", "hidden");
    panel->SetProperty("white-space", "nowrap");
    panel->SetProperty("padding", "var(--stats-gap) var(--stats-inset)");
    panel->SetProperty("border", "var(--border-width) var(--vscode-editorWidget-border)");
    panel->SetProperty("border-radius", "var(--radius)");
    panel->SetProperty("color", "var(--vscode-editorWidget-foreground)");
    panel->SetProperty("background-color", "var(--vscode-editorWidget-background)");

    const auto row = [&](bool divider) {
        auto element = doc->CreateElement("div");
        element->SetProperty("display", "flex");
        element->SetProperty("flex-wrap", "wrap");
        element->SetProperty("justify-content", "space-between");
        element->SetProperty("column-gap", "var(--stats-column-gap)");
        if (divider) {
            element->SetProperty("margin-top", "var(--stats-gap)");
            element->SetProperty("padding-top", "var(--stats-gap)");
            element->SetProperty("border-top", "var(--border-width) var(--vscode-editorWidget-border)");
        }
        return panel->AppendChild(std::move(element));
    };
    const auto value = [&](Rml::Element* parent, const char* name) {
        auto span = doc->CreateElement("span");
        span->SetClass(std::string("viewport-stats-") + name, true);
        span->SetProperty("text-align", "right");
        auto* text = span->AppendChild(doc->CreateTextNode(""));
        parent->AppendChild(std::move(span));
        return static_cast<Rml::ElementText*>(text);
    };
    auto* header = row(false);
    fps_ = value(header, "fps");
    fps_->GetParentNode()->SetProperty("font-weight", "bold");
    ms_ = value(header, "ms");
    const auto metric = [&](Metric field, const char* name) {
        auto* line = row(field == Calls || field == Geometries);
        auto caption = doc->CreateElement("span");
        caption->SetProperty("color", "var(--vscode-descriptionForeground)");
        captions_[field] = static_cast<Rml::ElementText*>(caption->AppendChild(doc->CreateTextNode("")));
        line->AppendChild(std::move(caption));
        values_[field] = value(line, name);
    };
    metric(Calls, "calls");
    metric(Triangles, "triangles");
    metric(Points, "points");
    metric(Lines, "lines");
    metric(Geometries, "geometries");
    metric(Textures, "textures");
    panel_ = surface.AppendChild(std::move(panel))->GetObserverPtr();
    name();
}

void ViewportStats::name() {
    language_ = language_revision();
    panel_->SetAttribute("aria-label", std::string(localize("Rendering statistics")));
    panel_->SetAttribute("aria-description", std::string(
        localize("Frame rate and mean time between this view's submissions. The first frame shows CPU submission time. Counts include guides, two triangles per point or splat, and distinct geometries and textures used in the last frame.")));
    constexpr std::array<std::string_view, MetricCount> captions{message("Draw calls"), message("Triangles"),
        message("Points"), message("Lines"), message("Geometries"), message("Textures")};
    for (std::size_t i = 0; i < captions.size(); ++i) captions_[i]->SetText(std::string(localize(captions[i])));
}

ViewportStats::~ViewportStats() {
    if (panel_ && panel_->GetParentNode()) panel_->GetParentNode()->RemoveChild(panel_.get());
}

void ViewportStats::fit(int width, int height) {
    if (!panel_) return;
    if (language_ != language_revision()) name();
    auto& panel = *panel_.get();
    const float ratio = panel.GetContext()->GetDensityIndependentPixelRatio();
    const float w = width / ratio, h = height / ratio;
    const float line = design_metric(panel, "--line-tight");
    const float font = design_metric(panel, "--font-small");
    const float space = design_metric(panel, "--space-3");
    if (logical_width_ == w && logical_height_ == h &&
            cached_line_ == line && cached_font_ == font && cached_space_ == space)
        return;
    logical_width_ = w;
    logical_height_ = h;
    cached_line_ = line;
    cached_font_ = font;
    cached_space_ = space;
    // Use whole groups, in reading order. Reserve another line if timing can wrap.
    const float room = h - (w < 8 * line ? line : 0.f);
    const auto layout = w < 6 * line || room < 1.5f * line ? Layout::Hidden :
        room < 5.5f * line ? Layout::Timing :
        room < 7.5f * line ? Layout::Draws :
        std::min(w, h) < 10 * line ? Layout::Compact : Layout::Full;
    const bool compact = layout != Layout::Full;
    const float inset = design_metric(panel, compact ? "--space-2" : "--space-3");
    const float available = std::max(0.f, w - 2 * inset);
    const float preferred = 12 * design_metric(panel, compact ? "--font-caption" : "--font-small");
    // RmlUi resolves percentage max-width against zero during shrink-to-fit. Bound the intrinsic
    // width by the actual space instead, so the widest row (including its gap) sizes the panel.
    panel.SetProperty(Rml::PropertyId::MinWidth, Rml::Property(std::min(preferred, available), Rml::Unit::DP));
    panel.SetProperty(Rml::PropertyId::MaxWidth, Rml::Property(available, Rml::Unit::DP));
    panel.SetProperty(Rml::PropertyId::MaxHeight, Rml::Property(std::max(0.f, h - inset), Rml::Unit::DP));
    if (layout_ == layout) return;
    layout_ = layout;
    panel.SetProperty("visibility", layout == Layout::Hidden ? "hidden" : "visible");
    for (std::size_t i = 0; i < MetricCount; ++i) {
        const bool show = layout >= (i < Geometries ? Layout::Draws : Layout::Compact);
        values_[i]->GetParentNode()->GetParentNode()->SetProperty("display", show ? "flex" : "none");
    }
    panel.SetProperty("--stats-inset", compact ? "var(--space-2)" : "var(--space-3)");
    panel.SetProperty("--stats-gap", compact ? "var(--space-1)" : "var(--space-2)");
    panel.SetProperty("--stats-column-gap", compact ? "var(--space-2)" : "var(--space-4)");
    panel.SetProperty("font-size", compact ? "var(--font-caption)" : "var(--font-small)");
    panel.SetProperty("line-height", compact ? "var(--line-badge)" : "var(--line-tight)");
}

void ViewportStats::begin_frame() {
    if (!window_) first_start_ = Clock::now();
    frame_ = {};
    geometries_.clear();
    textures_.clear();
}

void ViewportStats::triangles(WGPUBuffer geometry, std::uint64_t count, WGPUBindGroup texture) {
    frame_[Triangles] += count;
    geometries_.push_back(geometry);
    if (texture) textures_.push_back(texture);
}

void ViewportStats::points(WGPUBuffer instances, std::uint32_t count) {
    frame_[Points] += count;
    triangles(instances, 2ull * count);
}

void ViewportStats::lines(WGPUBuffer geometry, std::uint32_t count) {
    frame_[Lines] += count;
    geometries_.push_back(geometry);
}

void ViewportStats::submitted() {
    if (!panel_) return;
    const auto now = Clock::now();
    const bool first = !window_;
    if (first) {
        fps_->SetText("CPU time");
        ms_->SetText(milliseconds(now - first_start_));
        window_ = now;
        intervals_ = 0;
        have_rate_ = false;
    } else {
        ++intervals_;
        const std::chrono::duration<double> elapsed = now - *window_;
        // Only actual submissions advance the clock. Use the full elapsed window even after a long idle.
        if (elapsed.count() >= 1 || (!have_rate_ && elapsed.count() > 0)) {
            const double rate = intervals_ / elapsed.count();
            fps_->SetText(rate < 1 ? "<1 FPS" : std::to_string(std::lround(rate)) + " FPS");
            ms_->SetText(milliseconds(elapsed / intervals_));
            have_rate_ = true;
            if (elapsed.count() >= 1) {
                window_ = now;
                intervals_ = 0;
            }
        }
    }

    // Each draw binds one defining vertex or instance buffer. One texture group identifies one uploaded image.
    // Deduplicate only the handles used here, not stale caches or resources of other views and capture passes.
    frame_[Calls] = geometries_.size();
    frame_[Geometries] = distinct(geometries_);
    frame_[Textures] = distinct(textures_);
    for (std::size_t i = 0; i < MetricCount; ++i) {
        if (!first && frame_[i] == shown_[i]) continue;
        values_[i]->SetText(grouped(frame_[i]));
        shown_[i] = frame_[i];
    }
    if (first) panel_->SetProperty("display", "block");
}

} // namespace rmlui_visual::viewport_detail
