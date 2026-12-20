#pragma once

#include <rmlui_visual/text_engine.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

namespace rmlui_visual::imgui_text {

// The family, face descriptors and immutable buffers must outlive the atlas. Each
// registered weight owns its engine; no current-context or process-global cache.
struct FontBytes {
    const unsigned char* data;
    int length;
};
struct Face {
    FontBytes bytes;
    int weight = 0;
    int index = 0;
};
struct Family {
    const Face* faces;
    std::size_t count;
    float line_height_em;
};

namespace detail {

inline const Family& family(const ImFontConfig* source) {
    return *static_cast<const Family*>(source->FontData);
}

inline rv_text_engine* engine(const ImFontConfig* source) {
    return static_cast<rv_text_engine*>(source->FontLoaderData);
}

inline bool init_source(ImFontAtlas*, ImFontConfig* source) {
    const auto& fonts = family(source);
    auto* text = rv_text_create();
    if (!text) return false;
    for (std::size_t i = 0; i < fonts.count; ++i) {
        const auto& face = fonts.faces[i];
        if (!rv_text_face(text, face.bytes.data, face.bytes.length, face.weight, face.index)) {
            rv_text_destroy(text);
            return false;
        }
    }
    source->FontLoaderData = text;
    return true;
}

inline void destroy_source(ImFontAtlas*, ImFontConfig* source) {
    if (auto* text = engine(source)) rv_text_destroy(text);
    source->FontLoaderData = nullptr;
}

inline int glyph_index(ImFontAtlas*, ImFontConfig* source, ImWchar codepoint) {
    // ImGui's loader key represents a scalar, not a glyph ID local to one of the fallback faces.
    rv_text_glyph glyph;
    return rv_text_nominal(engine(source), 0, source->FontLoaderFlags, 0, codepoint, &glyph) ? int(codepoint) : 0;
}

struct Image {
    ImFontAtlasRectId rect = ImFontAtlasRectId_Invalid;
    int left = 0;
    int top = 0;
    bool attached = false;
};

struct Bake {
    rv_text_engine* text;
    int weight;
    int px;
    float baseline;
    std::unordered_map<std::uint64_t, Image> glyphs;
};

inline bool init_bake(ImFontAtlas*, ImFontConfig* source, ImFontBaked* baked, void* storage) {
    const float density = baked->RasterizerDensity;
    const float height = baked->Size * density;
    const int px = std::max(1, int(std::floor(height / family(source).line_height_em)));
    const int weight = int(source->FontLoaderFlags);
    const auto* metrics = rv_text_size(engine(source), 0, weight, px);
    if (!metrics) throw std::runtime_error("Cannot size ImGui font");
    const float baseline = (height + metrics->ascent - metrics->descent) * .5f;
    new (storage) Bake{engine(source), weight, px, baseline, {}};
    baked->Ascent = std::floor(baseline + .5f) / density;
    baked->Descent = baked->Ascent - baked->Size;
    return true;
}

inline void destroy_bake(ImFontAtlas* atlas, ImFontConfig*, ImFontBaked*, void* storage) {
    auto& bake = *static_cast<Bake*>(storage);
    for (const auto& entry : bake.glyphs) {
        const auto& image = entry.second;
        if (!image.attached && image.rect != ImFontAtlasRectId_Invalid)
            ImFontAtlasPackDiscardRect(atlas, image.rect);
    }
    bake.~Bake();
}

// Nominal ImGui glyphs and positioned HarfBuzz runs share the same rectangles.
// ImGui retires attached rectangles itself. Never give two aliases ownership of
// one rectangle, or cache UVs across an incremental atlas repack.
inline bool image_for(ImFontBaked* baked, Bake& bake, const rv_text_glyph& glyph, ImFontGlyph* native,
    Image& image, ImTextureRect*& rect) {
    auto* atlas = baked->OwnerFont->OwnerAtlas;
    const auto key = (std::uint64_t(glyph.face) << 32) | std::uint32_t(glyph.id);
    auto found = bake.glyphs.find(key);
    if (found != bake.glyphs.end() && (!native || !found->second.attached)) {
        auto& cached = found->second;
        // A native glyph can be replaced without discarding its bake. Resolve the
        // generation here, keeping a cached empty bitmap distinct from a stale ID.
        rect = ImFontAtlasPackGetRectSafe(atlas, cached.rect);
        if (rect || cached.rect == ImFontAtlasRectId_Invalid) {
            if (native) cached.attached = true;
            image = cached;
            return true;
        }
    }
    const auto* bitmap = rv_text_raster(bake.text, glyph.face, glyph.id, bake.px);
    if (!bitmap) return false;
    rect = nullptr;
    if (bitmap->width && bitmap->height) {
        image.rect = ImFontAtlasPackAddRect(atlas, bitmap->width, bitmap->height);
        if (image.rect == ImFontAtlasRectId_Invalid) return false;
        image.left = bitmap->left;
        image.top = bitmap->top;
        rect = ImFontAtlasPackGetRect(atlas, image.rect);
        ImFontGlyph scratch;
        ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, baked->OwnerFont->Sources[0], native ? native : &scratch,
            rect, bitmap->alpha, ImTextureFormat_Alpha8, bitmap->width);
    }
    image.attached = native != nullptr;
    if (found == bake.glyphs.end()) bake.glyphs.emplace(key, image);
    else found->second = image;
    return true;
}

inline bool load_glyph(ImFontAtlas*, ImFontConfig*, ImFontBaked* baked, void* storage,
    int codepoint, ImFontGlyph* output, float* advance) {
    auto& bake = *static_cast<Bake*>(storage);
    rv_text_glyph glyph;
    if (!rv_text_nominal(bake.text, 0, bake.weight, bake.px, codepoint, &glyph)) return false;
    const float density = baked->RasterizerDensity;
    if (advance) {
        *advance = glyph.advance / density;
        return true;
    }
    output->AdvanceX = glyph.advance / density;
    Image image;
    ImTextureRect* rect;
    if (!image_for(baked, bake, glyph, output, image, rect)) return false;
    if (!rect) return true;
    output->PackId = image.rect;
    output->Visible = true;
    output->X0 = image.left / density;
    output->X1 = (image.left + rect->w) / density;
    output->Y0 = baked->Ascent - image.top / density;
    output->Y1 = baked->Ascent + (rect->h - image.top) / density;
    return true;
}

inline const ImFontLoader* loader() {
    static const ImFontLoader instance = [] {
        ImFontLoader value;
        value.Name = "HarfBuzz + FreeType";
        value.FontSrcInit = init_source;
        value.FontSrcDestroy = destroy_source;
        value.FontSrcGetGlyphIndexFromCodepoint = glyph_index;
        value.FontBakedSrcLoaderDataSize = sizeof(Bake);
        value.FontBakedInit = init_bake;
        value.FontBakedDestroy = destroy_bake;
        value.FontBakedLoadGlyph = load_glyph;
        return value;
    }();
    return &instance;
}

inline Bake* active_bake() {
    auto* font = ImGui::GetFont();
    if (font->Sources.empty() || font->Sources[0]->FontLoader != loader()) return nullptr;
    return static_cast<Bake*>(ImGui::GetFontBaked()->FontLoaderDatas);
}

inline float snap(float x) { return std::floor(x + .5f); }

inline void draw_line(ImDrawList* draw, ImFontBaked* baked, Bake& bake, const rv_text_line& line,
    float origin, float baseline, ImU32 color, const ImVec4& clip) {
    auto* atlas = baked->OwnerFont->OwnerAtlas;
    const float density = baked->RasterizerDensity;
    for (int i = 0; i < line.count; ++i) {
        const auto& glyph = line.glyphs[i];
        Image image;
        ImTextureRect* rect;
        if (!image_for(baked, bake, glyph, nullptr, image, rect)) {
            const auto* fallback = baked->FindGlyph(baked->OwnerFont->FallbackChar);
            if (!fallback || !fallback->Visible) continue;
            rect = ImFontAtlasPackGetRectSafe(atlas, fallback->PackId);
            image.left = int(snap(fallback->X0 * density));
            image.top = int(snap((baked->Ascent - fallback->Y0) * density));
        }
        if (!rect) continue;
        const float x = origin + glyph.x + image.left;
        const float y = baseline + glyph.y - image.top;
        const float left = std::max(x, clip.x), top = std::max(y, clip.y);
        const float right = std::min(x + rect->w, clip.z), bottom = std::min(y + rect->h, clip.w);
        if (left >= right || top >= bottom) continue;
        const auto uv = atlas->TexUvScale;
        draw->AddImage(atlas->TexRef, {left / density, top / density}, {right / density, bottom / density},
            {(rect->x + left - x) * uv.x, (rect->y + top - y) * uv.y},
            {(rect->x + right - x) * uv.x, (rect->y + bottom - y) * uv.y}, color);
    }
}

inline ImVec2 layout(Bake& bake, std::string_view text, float width, int mode, ImDrawList* draw,
    ImVec2 pos, ImU32 color, const ImVec4* bounds) {
    auto* baked = ImGui::GetFontBaked();
    const float density = baked->RasterizerDensity;
    const int limit = width > 0 ? std::max(1, int(std::floor(width * density))) : 0;
    if (text.size() > std::size_t(std::numeric_limits<int>::max())) throw std::length_error("Text exceeds engine limit");
    ImVec4 clip;
    if (draw) {
        clip = draw->_CmdHeader.ClipRect;
        if (bounds) {
            clip.x = std::max(clip.x, bounds->x);
            clip.y = std::max(clip.y, bounds->y);
            clip.z = std::min(clip.z, bounds->z);
            clip.w = std::min(clip.w, bounds->w);
        }
        clip = {snap(clip.x * density), snap(clip.y * density), snap(clip.z * density), snap(clip.w * density)};
    }
    int widest = 0, lines = 0;
    while (!text.empty()) {
        const auto* line = rv_text_layout(bake.text, 0, bake.weight, bake.px, text.data(), int(text.size()), limit, mode, 0);
        if (!line) throw std::runtime_error("Cannot shape ImGui text");
        widest = std::max(widest, line->width);
        if (draw) {
            const float top = (pos.y + lines * baked->Size) * density;
            if (top < clip.w && top + baked->Size * density > clip.y)
                draw_line(draw, baked, bake, *line, snap(pos.x * density), snap(top + bake.baseline), color, clip);
        }
        ++lines;
        if (mode == RV_TEXT_ELLIPSIS || !line->consumed) break;
        text.remove_prefix(line->consumed);
    }
    return {widest / density, std::max(1, lines) * baked->Size};
}

inline void log(ImVec2 pos, std::string_view text) {
    if (!text.empty() && ImGui::GetCurrentContext()->LogEnabled)
        ImGui::LogRenderedText(&pos, text.data(), text.data() + text.size());
}

} // namespace detail

inline ImFont* add_font(ImFontAtlas& atlas, const Family& family, int weight, float line_height) {
    ImFontConfig source;
    source.FontLoader = detail::loader();
    source.FontLoaderFlags = weight;
    source.FontData = const_cast<Family*>(&family);
    source.FontDataSize = sizeof(Family);
    source.FontDataOwnedByAtlas = false;
    source.SizePixels = line_height;
    ImFormatString(source.Name, sizeof(source.Name), "%s %d", source.FontLoader->Name, weight);
    return atlas.AddFont(&source);
}

inline std::string_view range(const char* begin, const char* end) {
    return end ? std::string_view(begin, std::size_t(end - begin)) : std::string_view(begin);
}

inline ImVec2 measure(std::string_view text, float wrap = 0) {
    if (text.empty()) return {0, ImGui::GetFontSize()};
    if (auto* bake = detail::active_bake())
        return detail::layout(*bake, text, wrap, wrap > 0 ? RV_TEXT_WRAP : RV_TEXT_NATURAL, nullptr, {}, 0, nullptr);
    return ImGui::CalcTextSize(text.data(), text.data() + text.size(), false, wrap);
}

inline void draw(ImDrawList* list, ImVec2 pos, ImU32 color, std::string_view text, const ImVec4* clip = nullptr, float wrap = 0) {
    if (text.empty() || !(color & IM_COL32_A_MASK)) return;
    if (auto* bake = detail::active_bake())
        detail::layout(*bake, text, wrap, wrap > 0 ? RV_TEXT_WRAP : RV_TEXT_NATURAL, list, pos, color, clip);
    else
        list->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos, color, text.data(), text.data() + text.size(), wrap, clip);
}

// Preserve ImGui's byte offsets, caret, selection and IME position during edits. Idle fields can
// use the same full shaping as labels without changing the buffer, callback, ID or tab order.
inline bool input_text(const char* id, char* buffer, std::size_t size, ImGuiInputTextFlags flags = 0,
        ImGuiInputTextCallback callback = nullptr, void* user_data = nullptr) {
    const auto submit = [&] { return ImGui::InputText(id, buffer, size, flags, callback, user_data); };
    auto* window = ImGui::GetCurrentWindow();
    if (window->SkipItems || !*buffer || (flags & (ImGuiInputTextFlags_Password | ImGuiInputTextFlags_CallbackResize)) ||
            ImGui::FindRenderedTextEnd(id) != id || !detail::active_bake())
        return submit();
    const auto& context = *ImGui::GetCurrentContext();
    const ImGuiID widget = window->GetID(id);
    if (context.ActiveId == widget || context.NavActivateId == widget ||
            (context.NextItemData.HasFlags & ImGuiNextItemDataFlags_HasShortcut))
        return submit();
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const auto p = ImGui::GetCursorScreenPos();
        if (ImGui::IsMouseHoveringRect(p, {p.x + ImGui::CalcItemWidth(), p.y + ImGui::GetFrameHeight()}))
            return submit();
    }
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
    const bool changed = submit();
    ImGui::PopStyleColor();
    if (ImGui::IsItemVisible() && !(context.LastItemData.ItemFlags & ImGuiItemFlags_MixedValue)) {
        const auto& frame = context.LastItemData.NavRect;
        const auto& pad = context.Style.FramePadding;
        ImVec2 pos{frame.Min.x + pad.x, frame.Min.y + pad.y};
        const std::string_view value(buffer);
        if (flags & ImGuiInputTextFlags_ElideLeft)
            pos.x = std::min(pos.x, frame.Max.x - pad.x - measure(value).x);
        const auto clip = frame.AsVec4();
        draw(window->DrawList, pos, ImGui::GetColorU32(ImGuiCol_Text), value, &clip);
    }
    return changed;
}

inline void ellipsis(ImDrawList* list, ImVec2 pos, ImVec2 end, std::string_view text) {
    if (text.empty() || end.x <= pos.x) return;
    if (auto* bake = detail::active_bake()) {
        const ImVec4 clip{pos.x, pos.y, end.x, end.y};
        detail::layout(*bake, text, end.x - pos.x, RV_TEXT_ELLIPSIS, list, pos, ImGui::GetColorU32(ImGuiCol_Text), &clip);
        detail::log(pos, text);
    } else {
        ImGui::RenderTextEllipsis(list, pos, end, end.x, text.data(), text.data() + text.size(), nullptr);
    }
}

// Plain text is not an interactive widget. Shape and paint it in a single pass,
// then submit its full logical extents for ImGui layout, hover and logging.
inline void item(std::string_view text, bool wrapped = false, ImGuiCol role = ImGuiCol_Text) {
    auto* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return;
    const auto& dc = window->DC;
    const ImVec2 pos{dc.CursorPos.x, dc.CursorPos.y + dc.CurrLineTextBaseOffset};
    const float wrap = ImGui::CalcWrapWidthForPos(pos, wrapped ? std::max(0.f, dc.TextWrapPos) : dc.TextWrapPos);
    const auto color = ImGui::GetColorU32(role);
    auto* bake = detail::active_bake();
    const auto size = bake ? detail::layout(*bake, text, wrap, wrap > 0 ? RV_TEXT_WRAP : RV_TEXT_NATURAL, window->DrawList, pos, color, nullptr)
                           : measure(text, wrap);
    ImGui::ItemSize(size, 0);
    if (!ImGui::ItemAdd({pos, {pos.x + size.x, pos.y + size.y}}, 0)) return;
    if (!bake) draw(window->DrawList, pos, color, text, nullptr, wrap);
    detail::log(pos, text);
}

inline void item_v(const char* format, va_list args, bool wrapped = false, ImGuiCol role = ImGuiCol_Text) {
    if (ImGui::GetCurrentWindow()->SkipItems) return;
    const char *begin, *end;
    ImFormatStringToTempBufferV(&begin, &end, format, args);
    item(range(begin, end), wrapped, role);
}

// Keep the original labels (and therefore the IDs, shortcuts and text log) on
// native widgets. Only the visible ink and the content-sized extents change.
inline bool selectable(const char* label, bool selected, ImGuiSelectableFlags flags = 0, ImVec2 size = {}) {
    auto* window = ImGui::GetCurrentWindow();
    const auto text = range(label, ImGui::FindRenderedTextEnd(label));
    if (window->SkipItems || text.empty() || !detail::active_bake())
        return ImGui::Selectable(label, selected, flags, size);

    const auto extent = measure(text);
    if (size.x == 0) {
        size.x = extent.x;
        flags |= ImGuiSelectableFlags_SpanAvailWidth;
    }
    if (size.y == 0) size.y = extent.y;
    auto pos = window->DC.CursorPos;
    pos.y += window->DC.CurrLineTextBaseOffset;
    const auto& style = ImGui::GetStyle();
    const bool dim = (flags & ImGuiSelectableFlags_Disabled) && !(ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled);
    const auto color = ImGui::GetColorU32(ImGuiCol_Text, dim ? style.DisabledAlpha : 1.f);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0, 0, 0, 0));
    const bool pressed = ImGui::Selectable(label, selected, flags, size);
    ImGui::PopStyleColor();
    if (ImGui::IsItemVisible()) {
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const ImVec4 clip{min.x, min.y, max.x, max.y};
        const float room = window->WorkRect.Max.x - pos.x;
        const float width = flags & ImGuiSelectableFlags_SpanAvailWidth ? room : std::min(room, size.x);
        pos.x += std::max(0.f, width - extent.x) * style.SelectableTextAlign.x;
        pos.y += std::max(0.f, size.y - extent.y) * style.SelectableTextAlign.y;
        draw(window->DrawList, pos, color, text, &clip);
    }
    return pressed;
}

inline bool menu_entry(const char* label, const char* shortcut, bool selected, bool enabled, bool submenu) {
    auto* window = ImGui::GetCurrentWindow();
    auto* context = ImGui::GetCurrentContext();
    const auto native = [&] {
        return submenu ? ImGui::BeginMenu(label, enabled) : ImGui::MenuItem(label, shortcut, selected, enabled);
    };
    if (window->SkipItems || !detail::active_bake() ||
        (submenu && context->MenusIdSubmittedThisFrame.contains(window->GetID(label)))) return native();

    const auto& style = ImGui::GetStyle();
    const bool horizontal = window->DC.LayoutType == ImGuiLayoutType_Horizontal;
    const bool dim = !enabled && !(context->CurrentItemFlags & ImGuiItemFlags_Disabled);
    const float alpha = dim ? style.DisabledAlpha : 1.f;
    const auto ink = ImGui::GetColorU32(ImGuiCol_Text, alpha);
    const auto muted = ImGui::GetColorU32(ImGuiCol_TextDisabled, alpha);
    const auto text = range(label, ImGui::FindRenderedTextEnd(label));
    const float width = measure(text).x;
    const float line = ImGui::GetFontSize();
    auto pos = window->DC.CursorPos;
    pos.y += window->DC.CurrLineTextBaseOffset;
    auto& columns = window->DC.MenuColumns;
    const float available = ImGui::GetContentRegionAvail().x;
    if (horizontal) {
        // A menubar reserves two gaps plus ImGui's nominal advance. Preserve
        // its hit testing while sizing the slot to the shaped advance.
        const float nominal = ImGui::CalcTextSize(label, text.data() + text.size()).x;
        pos.x += std::floor(style.ItemSpacing.x * .5f);
        ImGui::PushStyleVarX(ImGuiStyleVar_ItemSpacing, std::max(0.f, style.ItemSpacing.x + (width - nominal) * .5f));
    } else {
        columns.DeclColumns(0, std::ceil(width), shortcut ? std::ceil(measure(shortcut).x) : 0, std::floor(line * 1.2f));
    }
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImVec4(0, 0, 0, 0));
    const bool result = native();
    ImGui::PopStyleColor(2);
    if (horizontal) ImGui::PopStyleVar();
    if (!ImGui::IsItemVisible()) return result;

    // BeginMenu may have switched to a popup. Always draw into the submitting window.
    auto* list = window->DrawList;
    draw(list, {pos.x + columns.OffsetLabel, pos.y}, ink, text);
    if (!horizontal) {
        const float extra = std::max(0.f, available - std::max(columns.TotalWidth, columns.NextTotalWidth));
        const float mark = pos.x + columns.OffsetMark + extra;
        if (shortcut) draw(list, {pos.x + columns.OffsetShortcut + extra, pos.y}, muted, shortcut);
        if (submenu) ImGui::RenderArrow(list, {mark + line * .30f, pos.y}, ink, ImGuiDir_Right);
        else if (selected) ImGui::RenderCheckMark(list, {mark + line * .40f, pos.y + line * .067f}, ink, line * .866f);
    }
    return result;
}

} // namespace rmlui_visual::imgui_text
