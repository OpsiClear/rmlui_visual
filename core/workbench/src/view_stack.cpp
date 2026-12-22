#include <rmlui_visual/view_stack.hpp>
#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/translate.hpp>

#include <algorithm>
#include <cmath>

namespace rmlui_visual {
namespace {

bool hit(const Rect& box, float x, float y) {
    return x >= box.x && y >= box.y && x < box.x + box.width && y < box.y + box.height;
}

}

ViewStack::ViewStack(ViewLayout& layout, std::string container)
    : layout_(layout), id_(std::move(container)) {}

void ViewStack::select_container(Workbench& workbench, std::string_view container) {
    if (id_ == container) return;
    hide(workbench);
    id_ = container;
}

const std::vector<StackSection>& ViewStack::present(Workbench& workbench, Rect bounds, float scale,
        const ViewHeader::Translate& translate, bool blocked) {
    auto members = layout_.views(id_);
    members.erase(std::remove_if(members.begin(), members.end(), [&](auto view) {
        return !layout_.visible(view);
    }), members.end());
    if (!layout_.stacked(id_) || members.empty() || !(bounds.width > 0 && bounds.height > 0 && scale > 0) ||
            !std::isfinite(bounds.x + bounds.y + bounds.width + bounds.height + scale)) {
        hide(workbench);
        return sections_;
    }
    blocked_ = blocked;
    scale_ = scale;
    for (const auto& old : sections_)
        if (std::find(members.begin(), members.end(), old.view) == members.end()) workbench.hide_view_header(old.mount);
    sections_.clear();
    const auto expanded = [&](std::string_view view) { return !layout_.view_collapsed(view); };
    const auto count = std::count_if(members.begin(), members.end(), expanded);
    const auto label = [&](std::string_view value) { return translated(translate, value); };
    const auto section_items = [&](std::size_t i) {
        const auto view = members[i];
        const bool open = expanded(view);
        std::vector<ViewHeaderItem> items{{ViewHeaderAction::StackSection, view, label(layout_.view_title(view)), 0,
            false, !blocked}};
        items.front().glyph = open ? "$(expand_more)" : "$(chevron_right)";
        items.front().expanded = open;
        items.front().first_section = i == 0;
        if (i > 0)
            items.emplace_back(ViewHeaderAction::Earlier, view, label(message("Move view earlier")), 0, false, !blocked).glyph =
                "$(arrow_upward)";
        if (i + 1 < members.size())
            items.emplace_back(ViewHeaderAction::Later, view, label(message("Move view later")), 0, false, !blocked).glyph =
                "$(arrow_downward)";
        return items;
    };
    // The first header measures the height that every section header takes from the stylesheet.
    const float header = workbench.place_view_header(section_items(0), bounds.x, bounds.y, bounds.width,
        bounds.height / static_cast<float>(members.size()), "stack." + id_ + "." + std::string(members.front()), true);
    const float room = std::max(0.f, bounds.height - header * static_cast<float>(members.size()));
    const float gaps = static_cast<float>(std::max<std::ptrdiff_t>(0, count - 1));
    const float sash = gaps > 0 ? std::min(float(design::sash_hit) * scale, room / (2 * gaps)) : 0.f;
    // Each expanded section reserves one usable content row below its header.
    const float row = std::max(header, float(design::pointer_target) * scale);
    minimum_ = count ? std::min(row, room / static_cast<float>(count)) : 0.f;
    const float extra = std::max(0.f, room - minimum_ * static_cast<float>(count));
    float weights = 0, y = bounds.y;
    for (auto view : members) if (expanded(view)) weights += layout_.stack_weight(view);
    auto remaining = count;
    std::vector<Rect> sashes;
    for (std::size_t i = 0; i < members.size(); ++i) {
        const auto view = members[i];
        const bool open = expanded(view);
        auto& section = sections_.emplace_back();
        section.view = view;
        section.mount = "stack." + id_ + "." + section.view;
        section.header = {bounds.x, y, bounds.width, header};
        y += header;
        const float height = open ? minimum_ + extra * layout_.stack_weight(view) / weights : 0;
        section.body = {bounds.x, y, bounds.width, height};
        y += height;
        if (open && --remaining > 0 && sash > 0) {
            section.sash = {bounds.x, y - sash * .5f, bounds.width, sash};
            const float line = std::min(sash, scale);
            sashes.push_back({bounds.x, y, bounds.width, line});
        }
        if (i > 0)
            workbench.place_view_header(section_items(i), section.header.x, section.header.y, section.header.width,
                section.header.height, section.mount, true);
    }
    workbench.place_view_sashes(id_, sashes);
    return sections_;
}

void ViewStack::hide(Workbench& workbench) {
    if (resize_) layout_.resize_stack_pair(resize_->first, resize_->second, resize_->original);
    resize_.reset();
    if (sections_.empty()) return;
    for (const auto& section : sections_) workbench.hide_view_header(section.mount);
    workbench.place_view_sashes(id_, {});
    sections_.clear();
}

bool ViewStack::owns_pointer(float x, float y) const {
    return resize_ || std::any_of(sections_.begin(), sections_.end(), [&](const auto& section) {
        return hit(section.header, x, y) || hit(section.sash, x, y);
    });
}

std::string_view ViewStack::focused_view(const Workbench& workbench) const {
    for (const auto& section : sections_) if (workbench.view_header_focused(section.mount) ||
            workbench.collection_focused(section.view)) return section.view;
    return {};
}

std::string_view ViewStack::tab_to_body(const Workbench& workbench) const {
    for (const auto& section : sections_) {
        if (section.body.height <= 0 || !workbench.view_header_focused(section.mount)) continue;
        for (const auto action : {ViewHeaderAction::Later, ViewHeaderAction::Earlier, ViewHeaderAction::StackSection}) {
            const auto control = view_mount_control_id(section.mount, view_header_id(action, section.view));
            if (workbench.bounds(control).width > 0) return workbench.focused_control() == control ? section.view : std::string_view{};
        }
    }
    return {};
}

bool ViewStack::focus(Workbench& workbench, std::string_view view) const {
    return focus(workbench, view, FocusOrigin::Keyboard);
}

bool ViewStack::focus(Workbench& workbench, std::string_view view, FocusOrigin origin) const {
    for (const auto& section : sections_) if (section.view == view)
        return workbench.focus_control(view_mount_control_id(section.mount,
            view_header_id(ViewHeaderAction::StackSection, view)), origin);
    return false;
}

std::optional<ViewStack::Resize> ViewStack::pair(std::size_t first, float y) const {
    const auto& a = sections_.at(first);
    const auto b = std::find_if(sections_.begin() + first + 1, sections_.end(),
        [](const auto& section) { return section.body.height > 0; });
    if (b == sections_.end() || a.sash.height <= 0 || a.body.height + b->body.height <= 2 * minimum_) return {};
    const auto weight = layout_.stack_weight(a.view);
    return Resize{a.view, b->view, y, a.body.height, a.body.height + b->body.height - 2 * minimum_,
        minimum_, weight / (weight + layout_.stack_weight(b->view))};
}

bool ViewStack::resize(const Resize& pair, float offset) {
    return layout_.resize_stack_pair(pair.first, pair.second, (pair.first_height - pair.minimum + offset) / pair.extra);
}

bool ViewStack::input(Workbench& workbench, const Input& input, int keyboard_resize) {
    const bool blocked = blocked_ || workbench.modal_open();
    if (blocked || (resize_ && (input.cancel_view_drag || input.escape))) {
        workbench.set_view_sash_state(id_, {}, {});
        if (resize_) {
            layout_.resize_stack_pair(resize_->first, resize_->second, resize_->original);
            resize_.reset();
            return true;
        }
        return false;
    }
    std::optional<std::size_t> hovered, active;
    std::size_t sash = 0;
    for (std::size_t i = 0; i < sections_.size(); ++i) {
        const auto& section = sections_[i];
        if (section.sash.height <= 0) continue;
        if (hit(section.sash, input.x, input.y)) {
            if (auto candidate = pair(i, input.y)) {
                hovered = sash;
                if (input.down) resize_ = std::move(candidate);
            }
        }
        if (resize_ && resize_->first == section.view) active = sash;
        ++sash;
    }
    const bool resizing = resize_.has_value();
    if (resizing) {
        if (input.down) workbench.set_focus_origin(FocusOrigin::Pointer);
        if ((std::isfinite(input.y) && input.y >= 0 && !resize(*resize_, input.y - resize_->y)) || input.up)
            resize_.reset();
    }
    workbench.set_view_sash_state(id_, hovered, resize_ ? active : std::nullopt);
    if (resizing) return true;
    if (keyboard_resize) {
        const auto view = focused_view(workbench);
        for (std::size_t i = 0; i < sections_.size(); ++i) if (const auto at = pair(i, 0)) {
            if (at->first != view && at->second != view) continue;
            workbench.set_focus_origin(FocusOrigin::Keyboard);
            const int direction = at->first == view ? keyboard_resize : -keyboard_resize;
            if (!resize(*at, static_cast<float>(direction) * float(design::text_line) * scale_)) return false;
            layout_.prefer(view);
            return true;
        }
    }
    return false;
}

void ViewStack::dispatch(Workbench& workbench) {
    // Pressing a section takes RmlUi focus before it is known to be a click or a drag.
    if (!blocked_ && !workbench.modal_open() && !workbench.view_drag_active())
        if (const auto view = focused_view(workbench); !view.empty() && layout_.visible(view) &&
                (workbench.focus_origin() == FocusOrigin::Keyboard || workbench.collection_focused(view)) &&
                layout_.selected_container(layout_.area(view)) == id_)
            layout_.prefer(view);
    bool handled = false;
    for (std::size_t i = 0; i < sections_.size(); ++i) {
        const auto& section = sections_[i];
        for (const auto& action : workbench.take_view_commands(section.mount)) {
            if (handled || blocked_ || workbench.modal_open() || layout_.container(section.view) != id_ ||
                !layout_.visible(section.view) || layout_.selected_container(layout_.area(section.view)) != id_) continue;
            if (action == view_header_id(ViewHeaderAction::StackSection, section.view)) {
                layout_.set_view_collapsed(section.view, !layout_.view_collapsed(section.view));
                layout_.prefer(section.view);
            } else if (i > 0 && action == view_header_id(ViewHeaderAction::Earlier, section.view)) {
                if (!layout_.place_view({section.view, id_, sections_[i - 1].view, false})) continue;
            } else if (i + 1 < sections_.size() && action == view_header_id(ViewHeaderAction::Later, section.view)) {
                if (!layout_.place_view({section.view, id_, sections_[i + 1].view, true})) continue;
            } else continue;
            focus(workbench, section.view, workbench.focus_origin());
            handled = true;
        }
    }
}

}
