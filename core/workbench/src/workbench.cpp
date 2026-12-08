#include "workbench_impl.hpp"

#include "contrast_stylesheet.hpp"
#include "default_stylesheet.hpp"
#include "opengl_backend.hpp"
#include "title_bar_stylesheet.hpp"

#include <RmlUi/Core.h>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {

Workbench::Workbench(GLFWwindow* window, Options options)
    : impl_(Impl::create(window, std::move(options))) {
    auto& p = *impl_;
    validate_options(p.options);
    start(nullptr);
}

Workbench::Workbench(GLFWwindow* window, Options options, std::unique_ptr<RenderBackend> backend)
    : impl_(Impl::create(window, std::move(options))) {
    validate_options(impl_->options);
    if (!backend) throw std::invalid_argument("A render backend is required");
    start(std::move(backend));
}

void Workbench::start(std::unique_ptr<RenderBackend> backend) {
    auto& p = *impl_;
    if (runtime_in_use.exchange(true)) throw std::logic_error("A workbench already owns the RmlUi runtime");
    p.claimed = true;
    if (p.options.title_bar == TitleBar::Custom) p.title_frame = std::make_unique<TitleBarFrame>(p.window);
    p.backend = backend ? std::move(backend) : std::make_unique<OpenGlBackend>();
    // The constructor resolved the theme before the backend existed, and the backend decides the shadow tokens.
    p.use_theme(p.frame);
    Rml::SetSystemInterface(&p.system);
    Rml::SetRenderInterface(&p.backend->render_interface());
    if (!Rml::Initialise()) throw std::runtime_error("RmlUi initialization failed");
    p.initialized = true;
    if (p.options.build_icon)
        Rml::Factory::RegisterElementInstancer(p.options.icon_element, &p.icon_instancer);
    for (const auto& font : p.options.fonts) {
        const auto weight = font.bold ? Rml::Style::FontWeight::Bold : Rml::Style::FontWeight::Normal;
        if (!font.data || !Rml::LoadFontFace({font.data, font.size}, font.family,
                Rml::Style::FontStyle::Normal, weight, font.fallback))
            throw std::runtime_error("Cannot load workbench font: " + font.family);
    }
    const auto symbols = icon_font();
    if (!Rml::LoadFontFace({symbols.data, symbols.size}, symbols.family, Rml::Style::FontStyle::Normal,
            Rml::Style::FontWeight::Normal, false))
        throw std::runtime_error("Cannot load workbench icon font");
    p.context = Rml::CreateContext("rmlui-visual-workbench", {1, 1});
    if (!p.context) throw std::runtime_error("Cannot create RmlUi workbench context");
    if (!reload()) throw std::runtime_error(p.error);
}

Workbench::~Workbench() = default;

bool Workbench::reload() {
    auto& p = *impl_;
    const std::string previous_focus(focused_control());
    const bool keyboard = p.keyboard_navigation;
    Rml::ElementDocument* candidate = nullptr;
    try {
        const auto& files = p.options.document;
        auto markup = files ? read_resource(files->markup) : default_markup(p.options);
        std::string css = files ? read_resource(files->stylesheet) : default_stylesheet;
        if (files && files->resolve_stylesheet) css = files->resolve_stylesheet(std::move(css));
        const auto head = markup.find("</head>");
        if (head == std::string::npos) throw std::runtime_error("Workspace RML requires a head");
        auto document_head = markup.substr(0, head);
        markup.insert(head, workbench_style(p.theme_sheet, css));
        p.system.diagnostic.clear();
        p.system.loading = true;
        // Both files are read natively. A virtual URL avoids drive letters
        // being treated as protocol names by RmlUi.
        candidate = p.context->LoadDocumentFromMemory(markup, "rmlui_visual/workspace.rml");
        p.system.loading = false;
        if (!candidate || !p.system.diagnostic.empty())
            throw std::runtime_error("Invalid UI resources: " + p.system.diagnostic);
        const auto schema_text = candidate->GetAttribute<Rml::String>("schema", "");
        unsigned schema = 0;
        const auto parsed = std::from_chars(schema_text.data(), schema_text.data() + schema_text.size(), schema);
        if (candidate->GetId() != "workspace" || schema == 0 ||
            schema > (files ? files->latest_schema : 1) || parsed.ec != std::errc{} ||
            schema_text != std::to_string(schema))
            throw std::runtime_error("Unsupported workspace resource schema");

        auto element = [&](const char* id) {
            auto* found = candidate->GetElementById(id);
            if (!found) throw std::runtime_error(std::string("Workspace element missing: ") + id);
            return found;
        };
        auto* rail = element("activity");
        auto* toolbar = element("toolbar");
        auto* tooltip = element("tooltip");
        if (candidate->GetElementById("rmlui-view-header"))
            throw std::runtime_error("The workbench reserves the rmlui-view-header element");
        if (candidate->GetElementById(CollectionView::root_id))
            throw std::runtime_error("The workbench reserves the rmlui-collection element");
        auto headers = p.headers;
        for (auto& [mount, header] : headers) header.attach(*candidate, mount, p.frame);
        auto title_bar = p.title_bar;
        title_bar.attach(*candidate, p.options, p.states, p.frame.framebuffer_scale);
        auto* activity_slot = rail->GetElementById("activity-views");
        if (!activity_slot) {
            Rml::ElementList slots;
            rail->GetElementsByClassName(slots, "activity-views");
            if (!slots.empty()) activity_slot = slots.front();
        }
        std::vector<Rml::Element*> activity_buttons;
        if (p.activity_supplied) {
            if (!activity_slot) throw std::runtime_error("Workspace activity slot is missing");
            activity_buttons = render_activity(activity_slot, p.activities, p.options);
            for (std::size_t i = 0; i < p.activities.size(); ++i)
                apply_state(activity_buttons[i], {}, {p.activities[i].title, !p.frame.blocked, p.activities[i].selected, true}, true);
        }
        std::vector<Rml::Element*> buttons;
        buttons.reserve(p.options.controls.size());
        for (const auto& control : p.options.controls) {
            auto* button = candidate->GetElementById(control.id);
            if (!button && schema < control.required_since) {
                buttons.push_back(nullptr);
                continue;
            }
            const auto* parent = control.section == Section::Toolbar ? toolbar : rail;
            if (!button || button->GetTagName() != "button" || !belongs_to(button, parent))
                throw std::runtime_error("Workspace button missing or misplaced: " + control.id);
            if (!button->HasChildNodes() && !control.glyph.empty()) {
                button->SetInnerRML(glyph_markup(control.glyph));
                if (glyph_is_icon(control.glyph)) button->SetClass("has-icon", true);
            }
            const auto& state = p.states[buttons.size()];
            apply_state(button, state, {state.label, state.enabled, state.selected, state.visible}, true);
            buttons.push_back(button);
        }
        apply_theme_type(*candidate, p.theme_type);
        if (p.frame.contrast) apply_contrast(*candidate, p.frame.contrast);
        if (candidate->GetElementById(toolbar_title_id) || candidate->GetElementById(toolbar_overflow_id))
            throw std::runtime_error("Workspace uses a reserved toolbar ID");
        auto title = candidate->CreateElement("span");
        title->SetId(toolbar_title_id);
        title->SetClass("toolbar-title", true);
        title->SetProperty("display", "none");
        auto* toolbar_title = toolbar->InsertBefore(std::move(title), toolbar->GetFirstChild());
        auto more = candidate->CreateElement("button");
        more->SetId(toolbar_overflow_id);
        more->SetClass("toolbar-more", true);
        more->SetClass("has-icon", true);
        more->SetInnerRML("<span class=\"focus-ring\" />" + glyph_markup("$(more_horiz)"));
        more->SetProperty("display", "none");
        auto* toolbar_more = toolbar->AppendChild(std::move(more));
        auto collections = p.collections;
        for (auto& [mount, collection] : collections) collection.attach(*candidate, mount, p.frame);
        auto status = p.status;
        auto breadcrumbs = p.breadcrumbs;
        for (auto& [mount, bc] : breadcrumbs) bc.attach(*candidate, mount, p.frame);
        auto overlays = p.overlays;
        for (auto& [oid, ov] : overlays) ov.attach(*candidate, oid, p.frame);
        auto action_bars = p.action_bars;
        for (auto& [mount, bar] : action_bars) bar.attach(*candidate, mount, p.frame);
        rail->SetClass("top", p.activity_position == ActivityBarPosition::Top);
        rail->SetClass("right", p.activity_position == ActivityBarPosition::Side && p.sidebar_position == SideBarPosition::Right);
        rail->SetClass("hidden", p.activity_position == ActivityBarPosition::Hidden);
        place(rail, p.rail, p.frame.framebuffer_scale);
        if (!p.rail_visible) rail->SetProperty("display", "none");
        place(toolbar, p.toolbar, p.frame.framebuffer_scale);
        if (!p.toolbar_visible) toolbar->SetProperty("display", "none");
        for (const char* event : {"click", "mousedown", "mouseover", "mouseout", "focus", "blur"})
            candidate->AddEventListener(event, &p);
        candidate->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        status.attach(*candidate, p.frame);
        p.context->Update();

        auto* old = std::exchange(p.document, candidate);
        candidate = nullptr;
        p.rail_element = rail;
        p.toolbar_element = toolbar;
        p.toolbar_title = toolbar_title;
        p.toolbar_more = toolbar_more;
        p.toolbar_fit_dirty = true;
        p.tooltip = tooltip;
        p.activity_element = activity_slot;
        p.buttons = std::move(buttons);
        p.activity_buttons = std::move(activity_buttons);
        p.headers = std::move(headers);
        p.title_bar = std::move(title_bar);
        p.sashes.clear();
        p.interactive_sashes.clear();
        p.last_sash_active_id.clear();
        p.last_sash_hovered_id.clear();
        p.sash_pointer = {};
        p.rail_placed_scale = 0;
        p.collections = std::move(collections);
        p.status = std::move(status);
        p.breadcrumbs = std::move(breadcrumbs);
        p.overlays = std::move(overlays);
        p.action_bars = std::move(action_bars);
        p.drop_marker = nullptr;
        p.drop_indicator = {};
        if (p.view_drag) p.view_drag->cancelled = true;
        if (p.container_drag) p.container_drag->cancelled = true;
        p.sash_controller.clear_active();
        p.hover = nullptr;
        p.focused = p.keyboard_navigation = false;
        p.commands.clear();
        if (old) old->Close();
        p.context->Update();
        bool labels_fitted = false;
        for (auto& [mount, header] : p.headers) labels_fitted |= header.fit_labels(p.frame.scale * p.frame.framebuffer_scale);
        if (labels_fitted) p.context->Update();
        p.fit_toolbar();
        p.sync_collection_rows();
        p.restore_button(previous_focus, keyboard, false);
        if (quick_pick_open()) p.document->SetClass("keyboard-navigation", false);
        p.document_head = std::move(document_head);
        p.stylesheet = std::move(css);
        p.error.clear();
        ++p.generation;
        return true;
    } catch (const std::exception& e) {
        p.system.loading = false;
        if (candidate) candidate->Close();
        p.context->Update();
        p.error = e.what();
        return false;
    }
}

void Workbench::update(const Frame& frame, const std::vector<ControlState>& states) {
    auto& p = *impl_;
    if (states.size() != p.states.size()) throw std::invalid_argument("Expected one state per workbench control");
    // A handoff whose menu did not open by the next frame ends the session.
    ++p.frames;
    if (p.menu_handoff && p.frames > *p.menu_handoff + 1 && !p.active_menu()) {
        p.menu_handoff.reset();
        p.leave_menu_bar();
    }
    const double width = double(frame.width) * frame.framebuffer_scale;
    const double height = double(frame.height) * frame.framebuffer_scale;
    const auto scale = frame.scale * frame.framebuffer_scale;
    if (frame.width < 0 || frame.height < 0 || frame.framebuffer_scale <= 0 || scale <= 0 ||
        !std::isfinite(scale) || std::max(width, height) > std::numeric_limits<int>::max())
        throw std::invalid_argument("Invalid workbench frame dimensions or scale");

    if (p.frame.light != frame.light || p.frame.contrast != frame.contrast) p.use_theme(frame);
    if (p.frame.contrast != frame.contrast) apply_contrast(*p.document, frame.contrast);
    if (p.frame.scale != frame.scale || p.frame.framebuffer_scale != frame.framebuffer_scale ||
        p.frame.blocked != frame.blocked || p.frame.light != frame.light ||
        p.frame.contrast != frame.contrast) p.toolbar_fit_dirty = true;
    if (p.frame.light != frame.light || p.frame.contrast != frame.contrast)
        for (auto& [mount, header] : p.headers) header.measured_scale = 0;
    if (p.frame.width != frame.width || p.frame.height != frame.height ||
        p.frame.scale != frame.scale || p.frame.framebuffer_scale != frame.framebuffer_scale ||
        p.frame.light != frame.light || p.frame.contrast != frame.contrast) {
        for (auto& [mount, header] : p.headers) header.placed_scale = 0;
        for (auto& [mount, bc] : p.breadcrumbs) bc.placed_scale = 0;
        for (auto& [id, ov] : p.overlays) ov.placed_scale = 0;
        for (auto& [mount, bar] : p.action_bars) bar.placed_scale = 0;
    }
    if (p.frame.framebuffer_scale != frame.framebuffer_scale) {
        place(p.rail_element, p.rail, frame.framebuffer_scale);
        place(p.toolbar_element, p.toolbar, frame.framebuffer_scale);
        for (auto& [mount, header] : p.headers) header.position(frame.framebuffer_scale);
    }
    if (p.frame.blocked != frame.blocked) {
        for (auto& [mount, collection] : p.collections) collection.set_blocked(frame.blocked);
        p.status.set_blocked(frame.blocked);
        p.sync_activity(frame.blocked);
        for (auto& [mount, header] : p.headers) header.sync(frame.blocked);
        for (auto& [mount, bc] : p.breadcrumbs) bc.sync(frame.blocked);
        for (auto& [oid, ov] : p.overlays) ov.sync(frame.blocked);
        for (auto& [mount, bar] : p.action_bars) bar.sync(frame.blocked);
    }
    p.frame = frame;
    p.context->SetDimensions({std::max(1, static_cast<int>(width)), std::max(1, static_cast<int>(height))});
    if (p.context->GetDensityIndependentPixelRatio() != scale) {
        p.context->SetDensityIndependentPixelRatio(scale);
        refresh_design_metrics(*p.document);
    }
    for (auto& [mount, collection] : p.collections) {
        collection.submitted = false;
        collection.position(frame.framebuffer_scale);
    }
    for (std::size_t i = 0; i < states.size(); ++i) {
        auto next = states[i];
        next.enabled = next.enabled && !frame.blocked;
        auto& last = p.states[i];
        auto* button = p.buttons[i];
        if (p.options.controls[i].section == Section::Toolbar &&
            (last.visible != next.visible || last.selected != next.selected)) p.toolbar_fit_dirty = true;
        apply_state(button, last, next);
        if (last.visible && !next.visible && button && p.context->GetFocusElement() == button) clear_focus();
        last.label = next.label;
        last.enabled = next.enabled;
        last.selected = next.selected;
        last.visible = next.visible;
    }
    p.context->Update();
    p.sync_collection_rows();
}


void Workbench::set_color_theme(std::shared_ptr<const ColorTheme> theme) {
    auto& p = *impl_;
    p.color_theme = std::move(theme);
    if (p.use_theme(p.frame)) p.context->Update();
}

void Workbench::set_color_customizations(ColorCustomizations colors) {
    auto& p = *impl_;
    p.color_customizations = std::move(colors);
    if (p.use_theme(p.frame)) p.context->Update();
}

std::optional<ThemeColor> Workbench::theme_color(std::string_view id) const {
    const auto& colors = impl_->theme_colors;
    const auto found = colors.find(id);
    if (found == colors.end() || !vscode_color_registry().contains(id)) return {};
    return found->second;
}

const std::string& Workbench::theme_stylesheet() const { return impl_->content_sheet; }
ColorThemeType Workbench::theme_type() const { return impl_->theme_type; }

const std::string& Workbench::error() const { return impl_->error; }
unsigned Workbench::generation() const { return impl_->generation; }

double Workbench::next_update_delay() const {
    // The Quick Pick has its own context, which holds the search field's caret.
    const double delay = impl_->context->GetNextUpdateDelay();
    return quick_pick_open() ? std::min(delay, impl_->quick_pick->next_update_delay()) : delay;
}

void Workbench::render(int width, int height) {
    auto& p = *impl_;
    p.sync_list_focus();
    // A class or property set after the frame's last update, such as select_collection_rows() sets, is drawn now.
    p.context->Update();
    render_frame(*p.backend, width, height, [&] { p.context->Render(); });
}

void Workbench::render(int width, int height, Rml::Context& content) {
    auto& p = *impl_;
    p.sync_list_focus();
    p.context->Update();
    render_frame(*p.backend, width, height, [&] {
        p.backend->clear();
        if (!p.frame.blocked) content.Render();
        p.context->Render();
        if (p.frame.blocked) content.Render();
    });
}


} // namespace rmlui_visual
