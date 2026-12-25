#include <rmlui_visual/rml_panes.hpp>
#include "contrast_stylesheet.hpp"
#include "rml_document.hpp"
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>
#include <RmlUi/Core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

using Rml::Element;
using Rml::Property;
using Rml::PropertyId;

constexpr std::array managed_properties{
    PropertyId::Position, PropertyId::BoxSizing, PropertyId::OverflowX, PropertyId::OverflowY,
    PropertyId::Left, PropertyId::Top, PropertyId::Width, PropertyId::Height,
};
constexpr std::array bounds_properties{
    PropertyId::Left, PropertyId::Top, PropertyId::Width, PropertyId::Height,
};

std::optional<Property> inline_property(Element& element, PropertyId id) {
    const auto* property = element.GetLocalProperty(id);
    // GetLocalProperty falls back to the stylesheet. CSS rules carry their
    // parser source and must remain in the cascade rather than become inline.
    return property && !property->source ? std::optional<Property>(*property) : std::nullopt;
}

void restore_property(Element& element, PropertyId id, const std::optional<Property>& property) {
    if (property) element.SetProperty(id, *property);
    else element.RemoveProperty(id);
}

// RmlUi derives Tab order from siblings. A sidebar may have been mounted since the last editor.
Element* insert_editor(Element& parent, Rml::ElementPtr pane, Element* before = nullptr) {
    if (before && before->GetParentNode() == &parent && before->HasAttribute("data-editor"))
        return parent.InsertBefore(std::move(pane), before);
    for (int i = parent.GetNumChildren() - 1; i >= 0; --i) {
        if (parent.GetChild(i)->HasAttribute("data-editor"))
            return parent.InsertBefore(std::move(pane), parent.GetChild(i)->GetNextSibling());
    }
    return parent.AppendChild(std::move(pane));
}

struct Pane {
    Rml::ObserverPtr<Element> element;
    std::array<std::optional<Property>, managed_properties.size()> inline_before_mount;
    std::optional<Property> display_before_hide;
    bool owned = false;
    bool hidden = false;
};

}

struct RmlPanes::Impl {
    std::map<std::string, Pane, std::less<>> panes;

    bool attach(std::string_view id, Element& element, PaneOverflow overflow, bool owned) {
        if (id.empty()) return false;
        const auto existing = panes.find(id);
        if (existing != panes.end()) {
            if (existing->second.element) return false;
            panes.erase(existing);
        }
        for (const auto& [other_id, pane] : panes) {
            if (pane.element == &element) return false;
        }

        Pane pane;
        pane.element = element.GetObserverPtr();
        pane.owned = owned;
        for (std::size_t i = 0; i < managed_properties.size(); ++i)
            pane.inline_before_mount[i] = inline_property(element, managed_properties[i]);

        panes.emplace(id, std::move(pane));
        element.SetProperty("position", "absolute");
        element.SetProperty("box-sizing", "border-box");
        const auto* overflow_x = overflow == PaneOverflow::Visible ? "visible" : "hidden";
        const auto* overflow_y = overflow == PaneOverflow::Auto ? "auto"
            : (overflow == PaneOverflow::Clip ? "hidden" : "visible");
        element.SetProperty("overflow-x", overflow_x);
        element.SetProperty("overflow-y", overflow_y);
        return true;
    }

    Rml::ElementPtr create(std::string_view id, Element& parent, PaneOverflow overflow) {
        auto* document = parent.GetOwnerDocument();
        if (!document) return {};
        auto subtree = document->CreateElement("div");
        if (!subtree || !attach(id, *subtree, overflow, true)) return {};
        return subtree;
    }
};

RmlPanes::RmlPanes() : impl_(std::make_unique<Impl>()) {}
RmlPanes::~RmlPanes() { clear(); }

bool RmlPanes::mount(std::string id, Element& element, PaneOverflow overflow) {
    return impl_->attach(id, element, overflow, false);
}

Element* RmlPanes::create(std::string id, Element& parent, std::string_view markup, PaneOverflow overflow) {
    auto subtree = impl_->create(id, parent, overflow);
    if (!subtree) return nullptr;
    auto* element = parent.AppendChild(std::move(subtree));
    if (!markup.empty()) element->SetInnerRML(Rml::String(markup));
    return element;
}

Element* RmlPanes::create_editor(std::string_view id, Element& parent) {
    auto subtree = impl_->create(id, parent, PaneOverflow::Clip);
    if (!subtree) return nullptr;
    subtree->SetAttribute("data-editor", Rml::String(id));
    return insert_editor(parent, std::move(subtree));
}

void RmlPanes::reparent_editor(Element& pane, Element& parent, Element* before) {
    insert_editor(parent, pane.GetParentNode()->RemoveChild(&pane), before);
}

bool RmlPanes::place(std::string_view id, Rect bounds, float framebuffer_scale) {
    auto* target = element(id);
    if (!target || !std::isfinite(framebuffer_scale) || framebuffer_scale <= 0 ||
        bounds.width < 0 || bounds.height < 0) return false;
    const std::array pixels{
        bounds.x * framebuffer_scale, bounds.y * framebuffer_scale,
        bounds.width * framebuffer_scale, bounds.height * framebuffer_scale,
    };
    for (float value : pixels)
        if (!std::isfinite(value)) return false;

    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const auto* property = target->GetLocalProperty(bounds_properties[i]);
        if (!property || property->source || property->unit != Rml::Unit::PX ||
            property->value.Get<float>() != pixels[i])
            target->SetProperty(bounds_properties[i], Property(pixels[i], Rml::Unit::PX));
    }
    return true;
}

bool RmlPanes::set_visible(std::string_view id, bool visible) {
    const auto found = impl_->panes.find(id);
    if (found == impl_->panes.end() || !found->second.element) return false;
    auto& pane = found->second;
    if (pane.hidden == !visible) return true;
    auto* target = pane.element.get();
    pane.hidden = !visible;
    if (visible) {
        restore_property(*target, PropertyId::Display, pane.display_before_hide);
        pane.display_before_hide.reset();
        return true;
    }

    pane.display_before_hide = inline_property(*target, PropertyId::Display);
    target->SetProperty("display", "none");
    if (auto* context = target->GetContext(); context && belongs_to(context->GetFocusElement(), target)) {
        for (auto* ancestor = target->GetParentNode(); ancestor; ancestor = ancestor->GetParentNode()) {
            if (ancestor->Focus()) break;
        }
    }
    return true;
}

Element* RmlPanes::element(std::string_view id) const {
    const auto found = impl_->panes.find(id);
    return found == impl_->panes.end() ? nullptr : found->second.element.get();
}

bool RmlPanes::unmount(std::string_view id) {
    const auto found = impl_->panes.find(id);
    if (found == impl_->panes.end()) return false;
    const auto node = impl_->panes.extract(found);
    const auto& pane = node.mapped();
    auto* target = pane.element.get();
    if (!target) return true;

    if (pane.owned) {
        if (auto* parent = target->GetParentNode()) parent->RemoveChild(target);
    } else {
        for (std::size_t i = 0; i < managed_properties.size(); ++i)
            restore_property(*target, managed_properties[i], pane.inline_before_mount[i]);
        if (pane.hidden) restore_property(*target, PropertyId::Display, pane.display_before_hide);
    }
    return true;
}

void RmlPanes::bind(ViewPaneDescriptor& view, const Workbench& workbench, const float& framebuffer_scale) {
    const std::string id = view.id;
    view.on_layout = [this, id, &framebuffer_scale](const Rect& bounds) {
        place(id, bounds, framebuffer_scale);
        set_visible(id, true);
    };
    view.on_visibility_changed = [this, id](bool visible) {
        if (!visible) set_visible(id, false);
    };
    view.on_focus = [this, id, &workbench] {
        auto* target = element(id);
        if (!target) return false;
        target->GetOwnerDocument()->UpdateDocument();
        return target->Focus(workbench.focus_origin() == FocusOrigin::Keyboard);
    };
}

void RmlPanes::clear() {
    while (!impl_->panes.empty()) unmount(impl_->panes.begin()->first);
}

bool sync_host_document(const Workbench& workbench, const Frame& frame,
        Rml::Context& content, Rml::ElementDocument& document,
        std::string_view host_rcss, std::string& applied_theme,
        int pixel_width, int pixel_height, bool include_views_stylesheet) {
    const int width = pixel_width > 0
        ? pixel_width
        : std::max(1, static_cast<int>(std::lround(frame.width * frame.framebuffer_scale)));
    const int height = pixel_height > 0
        ? pixel_height
        : std::max(1, static_cast<int>(std::lround(frame.height * frame.framebuffer_scale)));
    content.SetDimensions({width, height});
    const float density = frame.scale * frame.framebuffer_scale;
    if (content.GetDensityIndependentPixelRatio() != density) {
        content.SetDensityIndependentPixelRatio(density);
        refresh_design_metrics(document);
    }
    set_reduced_motion(content, frame.appearance.reduced_motion);

    const auto& sheet = workbench.theme_stylesheet();
    if (sheet == applied_theme) return false;
    std::string combined = sheet;
    if (include_views_stylesheet) combined += workbench_views_stylesheet;
    combined += host_rcss;
    auto styles = Rml::Factory::InstanceStyleSheetString(combined);
    if (!styles) throw std::runtime_error("Cannot compile host stylesheet");
    apply_theme_type(document, workbench.theme_type());
    document.SetStyleSheetContainer(std::move(styles));
    if (std::exchange(applied_theme, sheet).empty())
        document.Show(Rml::ModalFlag::None, Rml::FocusFlag::Document);
    return true;
}

}
