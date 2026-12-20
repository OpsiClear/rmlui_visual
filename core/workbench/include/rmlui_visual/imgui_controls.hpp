#pragma once

#include <rmlui_visual/corner_coverage.hpp>
#include <rmlui_visual/imgui_text.hpp>

#include <algorithm>
#include <cmath>
#include <string_view>

namespace rmlui_visual::imgui_controls {

// Use the native ImGui frame (radius zero) over unknown surfaces such as popups
// and translucent rows. Flat inspectors share their corner samples with CSS.
struct PanelFrame {
    float radius = 0;
    float border = 0;
    ImGuiCol edge = ImGuiCol_TextDisabled;
};

inline void draw_panel_frame(ImDrawList* draw, const ImGuiViewport* viewport, const ImRect& box,
        ImGuiCol role, PanelFrame frame) {
    const auto scale = viewport->FramebufferScale, origin = viewport->Pos;
    const float left = std::round((box.Min.x - origin.x) * scale.x);
    const float top = std::round((box.Min.y - origin.y) * scale.y);
    const int width = int(std::round((box.Max.x - origin.x) * scale.x) - left);
    const int height = int(std::round((box.Max.y - origin.y) * scale.y) - top);
    const auto density = std::max(scale.x, scale.y);
    const int radius = int(std::round(frame.radius * density));
    const int stroke = frame.border > 0 ? std::max(1, int(std::round(frame.border * density))) : 0;
    const auto back = ImGui::GetColorU32(ImGuiCol_WindowBg), fill = ImGui::GetColorU32(role);
    const auto edge = stroke ? ImGui::GetColorU32(frame.edge) : fill;
    rounded_box_spans(width, height, radius, stroke, [&](int x, int y, int w, int h, int outer, int inner) {
        ImU32 color = fill;
        if (inner < 64) {
            color = IM_COL32_A_MASK;
            for (int shift : {IM_COL32_R_SHIFT, IM_COL32_G_SHIFT, IM_COL32_B_SHIFT}) {
                const int channel = corner_channel((back >> shift) & 255, (edge >> shift) & 255,
                    (fill >> shift) & 255, outer, inner);
                color |= ImU32(channel) << shift;
            }
        }
        const ImVec2 lo{origin.x + (left + x) / scale.x, origin.y + (top + y) / scale.y};
        draw->PrimReserve(6, 4);
        draw->PrimRect(lo, {lo.x + w / scale.x, lo.y + h / scale.y}, color);
    });
}

template<class Submit>
bool panel_edit(PanelFrame frame, Submit&& submit) {
    if (frame.radius <= 0) return submit();
    // Obtain the final widget bounds first, but leave the caret, selection and navigation ring on top.
    auto* draw = ImGui::GetWindowDrawList();
    draw->ChannelsSplit(2);
    draw->ChannelsSetCurrent(1);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, 0u);
    const bool changed = submit();
    ImGui::PopStyleColor();
    draw->ChannelsSetCurrent(0);
    if (ImGui::IsItemVisible()) {
        const auto& context = *ImGui::GetCurrentContext();
        if (ImGui::IsItemActive() && !context.NavCursorVisible) {
            frame.edge = ImGuiCol_NavCursor;
            frame.border *= 2;
        }
        draw_panel_frame(draw, ImGui::GetWindowViewport(), context.LastItemData.NavRect, ImGuiCol_FrameBg, frame);
    }
    draw->ChannelsMerge();
    return changed;
}

// The caller supplies the visible, localized label and scopes the hidden widget ID.
// Keep both controls native: the range owns dragging; the adjacent number owns
// precise entry, selection, IME and undo. Neither paints through the other.
inline bool slider_float(const char* id, float* value, float minimum, float maximum, const char* format,
        ImGuiSliderFlags flags, PanelFrame frame, float track_height, float thumb_width) {
    auto* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;
    if (!format) format = ImGui::DataTypeGetInfo(ImGuiDataType_Float)->PrintFmt;
    const auto& context = *ImGui::GetCurrentContext();
    const auto height = ImGui::GetFrameHeight();
    const auto width = ImGui::CalcItemWidth();
    const auto gap = context.Style.ItemSpacing.x;
    const float number_width = std::min(width, 2 * height);
    const bool stacked = width < 4 * height + gap;
    const float track_width = stacked ? width : width - number_width - gap;
    const auto at = ImGui::GetCursorScreenPos();
    const auto slider = ImGui::GetID(id);
    const bool can_type = !(flags & ImGuiSliderFlags_NoInput);
    const auto activating = [&](ImGuiID widget, ImVec2 pos, float size) {
        return (context.NavActivateId == widget && (context.NavActivateFlags & ImGuiActivateFlags_PreferInput)) ||
            (context.IO.MouseClicked[ImGuiMouseButton_Left] &&
                ImGui::IsMouseHoveringRect(pos, {pos.x + size, pos.y + height}));
    };
    const bool typing = can_type && (ImGui::TempInputIsActive(slider) ||
        ((context.IO.KeyCtrl || context.NavActivateId == slider) && activating(slider, at, track_width)));
    auto* draw = window->DrawList;
    ImGui::BeginGroup();
    ImGui::SetNextItemWidth(track_width);
    if (!typing) {
        const float top = at.y + std::round((height - track_height) * .5f);
        draw->AddRectFilled({at.x, top}, {at.x + track_width, top + track_height},
            ImGui::GetColorU32(ImGuiCol_TextDisabled));
        for (const auto role : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive,
                ImGuiCol_Text, ImGuiCol_TextMixedValue}) ImGui::PushStyleColor(role, 0u);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, thumb_width);
    draw->PushDrawFlag(ImDrawFlags_AAFill, false);
    bool changed = ImGui::SliderFloat(id, value, minimum, maximum, format, flags | ImGuiSliderFlags_ClampOnInput);
    draw->PopDrawFlag();
    ImGui::PopStyleVar();
    if (!typing) ImGui::PopStyleColor(5);
    const bool focus_number = can_type && ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_F2);
    if (!stacked) ImGui::SameLine(0, gap);
    ImGui::PushID(id);
    constexpr auto number = "##number";
    const auto widget = ImGui::GetID(number);
    const bool paint = context.ActiveId != widget && !(context.CurrentItemFlags & ImGuiItemFlags_MixedValue) &&
        !activating(widget, ImGui::GetCursorScreenPos(), number_width);
    if (focus_number) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(number_width);
    if (paint) ImGui::PushStyleColor(ImGuiCol_Text, 0u);
    float next = *value;
    const bool edit = panel_edit(frame, [&] {
        return ImGui::InputFloat(number, &next, 0, 0, format, can_type ? 0 : ImGuiInputTextFlags_ReadOnly);
    });
    if (edit && std::isfinite(next)) {
        if (!(flags & ImGuiSliderFlags_NoRoundToFormat) && ImParseFormatPrecision(format, 3) == 0)
            next = std::round(next);
        next = std::clamp(next, std::min(minimum, maximum), std::max(minimum, maximum));
        changed |= *value != next;
        *value = next;
    }
    if (paint) {
        ImGui::PopStyleColor();
        if (ImGui::IsItemVisible()) {
            char buffer[64];
            const int length = ImGui::DataTypeFormatString(buffer, IM_COUNTOF(buffer), ImGuiDataType_Float, value, format);
            const std::string_view text(buffer, length);
            const auto size = imgui_text::measure(text);
            const auto& box = context.LastItemData.NavRect;
            const auto clip = box.AsVec4();
            const ImVec2 pos{box.Min.x + std::max(0.f, (box.GetWidth() - size.x) * .5f),
                box.Min.y + std::max(0.f, (box.GetHeight() - size.y) * .5f)};
            imgui_text::draw(draw, pos, ImGui::GetColorU32(ImGuiCol_Text), text, &clip);
        }
    }
    ImGui::PopID();
    ImGui::EndGroup();
    return changed;
}

} // namespace rmlui_visual::imgui_controls
