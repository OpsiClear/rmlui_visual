#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/view_header.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/workbench_contracts.hpp>

#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace rmlui_visual {

class PaneRegionPart final : public IPaneRegionView {
    ViewArea area_;
    std::string_view mount_;
    ViewHeader header_;
    bool inline_bar_visible_ = false;
    bool external_strip_visible_ = false;

public:
    PaneRegionPart(ViewLayout& layout, ViewArea area, std::string_view mount,
        const ActionRegistry* actions = nullptr, std::string region_actions = {},
        std::function<ActionContext(std::string_view)> context = {})
        : area_(area),
          mount_(mount),
          header_(layout, area, actions, std::move(region_actions), std::move(context)) {}

    ViewArea area() const override { return area_; }
    std::string_view mount() const override { return mount_; }
    bool inline_bar_visible() const override { return inline_bar_visible_; }
    std::string_view content_view() const override { return header_.content_view(); }

    ViewHeader& header() { return header_; }
    const ViewHeader& header() const { return header_; }

    void set_bar_presentation(bool external_strip_visible, bool inline_bar_visible) {
        external_strip_visible_ = external_strip_visible;
        inline_bar_visible_ = inline_bar_visible;
        header_.set_activity_strip(external_strip_visible);
    }

    bool external_strip_visible() const { return external_strip_visible_; }
};

} // namespace rmlui_visual
