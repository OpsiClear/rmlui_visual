#pragma once

#include <rmlui_visual/views.hpp>

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace rmlui_visual {

inline constexpr std::size_t dock_area_count = 3;
inline constexpr std::array<ViewArea, dock_area_count> dock_areas{
    ViewArea::PrimarySideBar,
    ViewArea::SecondarySideBar,
    ViewArea::Panel,
};

constexpr std::size_t dock_area_index(ViewArea area) {
    switch (area) {
    case ViewArea::PrimarySideBar: return 0;
    case ViewArea::SecondarySideBar: return 1;
    case ViewArea::Panel: return 2;
    default: return dock_area_count;
    }
}

enum class HorizontalActivityBarMode {
    ExternalStrip,
    InlineHeader,
};

class IViewRegistry {
public:
    virtual ~IViewRegistry() = default;
    virtual std::vector<std::string_view> containers(ViewArea area) const = 0;
    virtual std::vector<std::string_view> views(std::string_view container) const = 0;
    virtual std::optional<ViewArea> container_area(std::string_view id) const = 0;
    virtual std::string_view selected_container(ViewArea area) const = 0;
    virtual std::string_view selected(ViewArea area) const = 0;
    virtual std::string_view preferred(ViewArea area) const = 0;
    virtual bool collapsed(ViewArea area) const = 0;
    virtual bool open(std::string_view id) const = 0;
    virtual bool visible(std::string_view id) const = 0;
};

class ILayoutStateView {
public:
    virtual ~ILayoutStateView() = default;
    virtual ActivityBarPosition activity_bar_position() const = 0;
    virtual ActivityBarPosition remembered_activity_bar_position() const = 0;
    virtual SideBarPosition sidebar_position() const = 0;
    virtual PanelPosition panel_position() const = 0;
    virtual PanelAlignment panel_alignment() const = 0;
    virtual bool zen_mode() const = 0;
    virtual bool chrome_suppressed() const = 0;
};

class IPaneRegionView {
public:
    virtual ~IPaneRegionView() = default;
    virtual ViewArea area() const = 0;
    virtual std::string_view mount() const = 0;
    virtual bool inline_bar_visible() const = 0;
    virtual std::string_view content_view() const = 0;
};

class ViewLayoutRegistryView final : public IViewRegistry {
    const ViewLayout& layout_;

public:
    explicit ViewLayoutRegistryView(const ViewLayout& layout) : layout_(layout) {}

    std::vector<std::string_view> containers(ViewArea area) const override {
        return layout_.containers(area);
    }
    std::vector<std::string_view> views(std::string_view container) const override {
        return layout_.views(container);
    }
    std::optional<ViewArea> container_area(std::string_view id) const override {
        return layout_.container_area(id);
    }
    std::string_view selected_container(ViewArea area) const override {
        return layout_.selected_container(area);
    }
    std::string_view selected(ViewArea area) const override {
        return layout_.selected(area);
    }
    std::string_view preferred(ViewArea area) const override {
        return layout_.preferred(area);
    }
    bool collapsed(ViewArea area) const override {
        return layout_.collapsed(area);
    }
    bool open(std::string_view id) const override {
        return layout_.open(id);
    }
    bool visible(std::string_view id) const override {
        return layout_.visible(id);
    }
};

} // namespace rmlui_visual
