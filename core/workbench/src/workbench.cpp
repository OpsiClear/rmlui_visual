#include "workbench_impl.hpp"

#include "contrast_stylesheet.hpp"
#include "default_stylesheet.hpp"
#include "mounted_pane.hpp"
#include "opengl_backend.hpp"
#include "quick_pick_view.hpp"
#include "rml_document.hpp"
#include "text_font_engine.hpp"
#include "title_bar_frame.hpp"
#include "view_elements.hpp"

#include <rmlui_visual/icons.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>

#include <RmlUi/Core.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

void append_view_button(std::string& markup, std::string_view action, std::string_view label,
        bool primary, std::string_view key, std::string_view extra_class) {
    if (key.empty() || key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") != key.npos)
        throw std::invalid_argument("Invalid button data key");
    const auto caption = escaped(label);
    markup += "<button class=\"rv-view-button";
    if (primary) markup += " primary";
    if (!extra_class.empty()) {
        markup += ' ';
        markup += escaped(extra_class);
    }
    markup += "\" data-";
    markup += key;
    markup += "=\"";
    markup += escaped(action);
    markup += "\" aria-label=\"";
    markup += caption;
    markup += "\"><span class=\"action-label\">";
    markup += caption;
    markup += "</span></button>";
}

Workbench::Impl::Impl(GLFWwindow* window, Options configuration)
    : options(std::move(configuration)), window(window), system(window, options.log), accessibility(window),
      icon_instancer(options.build_icon, frame.icon_revision), states(options.controls.size()) {
    use_theme(frame);
}

std::unique_ptr<Workbench::Impl> Workbench::Impl::create(GLFWwindow* window, Options options) {
    if (!window) throw std::invalid_argument("A GLFW window is required");
    return std::make_unique<Impl>(window, std::move(options));
}

Workbench::Impl::~Impl() {
    // Restoring the native frame resizes the window, and GLFW's size callbacks must not reach a half-destroyed
    // workbench.
    title_frame.reset();
    quick_pick.reset();
    if (initialized) Rml::Shutdown();
    else if (font_engine) Rml::SetFontEngineInterface(nullptr);
    font_engine.reset();
    backend.reset();
    if (claimed) {
        Rml::SetRenderInterface(nullptr);
        Rml::SetSystemInterface(nullptr);
        runtime_in_use = false;
    }
}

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
    if (!Rml::GetFontEngineInterface()) {
        p.font_engine = make_text_font_engine();
        Rml::SetFontEngineInterface(p.font_engine.get());
    }
    if (!Rml::Initialise()) throw std::runtime_error("RmlUi initialization failed");
    p.initialized = true;
    Rml::Factory::RegisterDecoratorInstancer("rv-rounded-box", &p.rounded_box_instancer.emplace());
    static const IconBuilder symbols_builder = icon_mesh;
    static const std::uint64_t symbols_revision = 0;
    static IconInstancer symbols_instancer(symbols_builder, symbols_revision);
    Rml::Factory::RegisterElementInstancer("rv-symbol", &symbols_instancer);
    if (p.options.build_icon)
        Rml::Factory::RegisterElementInstancer(p.options.icon_element, &p.icon_instancer);
    p.owned_fonts.clear();
    p.owned_fonts.reserve(p.options.fonts.size());
    for (const auto& font : p.options.fonts) {
        const auto weight = font.bold ? Rml::Style::FontWeight::Bold : Rml::Style::FontWeight::Normal;
        if (!font.data) throw std::runtime_error("Cannot load workbench font: " + font.family);
        auto& copy = p.owned_fonts.emplace_back(font.data, font.data + font.size);
        if (!Rml::LoadFontFace({copy.data(), copy.size()}, font.family,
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

Workbench::~Workbench() {
    while (!impl_->mounted_panes.empty()) impl_->mounted_panes.back()->detach();
}

std::optional<Rect> Workbench::Impl::logical_caret() const {
    if (!system.caret) return {};
    const auto& caret = *system.caret;
    const float ratio = frame.framebuffer_scale;
    return Rect{caret.x / ratio, caret.y / ratio, 0, caret.height / ratio};
}

namespace {
constexpr auto pane_context_name = "rmlui-visual-panes";
}

void Workbench::Impl::style_panes(Rml::ElementDocument& body) const {
    auto styles = Rml::Factory::InstanceStyleSheetString(content_sheet + workbench_views_stylesheet);
    if (!styles) throw std::runtime_error("Cannot load the workbench pane stylesheet");
    body.SetStyleSheetContainer(std::move(styles));
    apply_theme_type(body, theme_type);
}

Rml::ElementDocument& Workbench::Impl::pane_document() {
    // Keep live controls, focus and drafts independent of workspace resource reloads and chrome input.
    if (pane_context) return *pane_context->GetDocument(0);
    auto* layer = Rml::CreateContext(pane_context_name, context->GetDimensions());
    if (!layer) throw std::runtime_error("Cannot create the workbench pane context");
    try {
        layer->SetDensityIndependentPixelRatio(context->GetDensityIndependentPixelRatio());
        set_reduced_motion(*layer, frame.appearance.reduced_motion);
        auto* body = layer->CreateDocument();
        if (!body) throw std::runtime_error("Cannot create the workbench pane document");
        if (!options.fonts.empty()) body->SetProperty("font-family", options.fonts.front().family);
        body->SetProperty("width", "100%");
        body->SetProperty("height", "100%");
        body->SetProperty("pointer-events", "none");
        style_panes(*body);
        if (frame.contrast) apply_contrast(*body, frame.contrast);
        body->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        pane_tooltip = view_elements::append(*body, "div", "rv-pane-tooltip");
        pane_context = layer;
        return *body;
    } catch (...) {
        Rml::RemoveContext(pane_context_name);
        throw;
    }
}

Rml::Context* Workbench::Impl::visible_panes() const {
    for (auto* pane : mounted_panes)
        if (pane->visible) return pane_context;
    return nullptr;
}

MountedPane* Workbench::Impl::modal_pane() const {
    for (auto* pane : mounted_panes)
        if (pane->visible && pane->modal()) return pane;
    return nullptr;
}

void Workbench::Impl::cover_panes() {
    auto* focus = pane_context->GetFocusElement();
    covered_focus = focus && focus->GetOwnerDocument() != focus ? focus->GetObserverPtr() :
        Rml::ObserverPtr<Rml::Element>{};
}

void Workbench::Impl::uncover_panes() {
    pane_tooltip->SetProperty("display", "none");
    sync_navigation();
    sync_list_focus();
    auto* target = covered_focus.get();
    covered_focus.reset();
    if (target && !focused) target->Focus(keyboard_navigation);
}

void Workbench::Impl::release_chrome() {
    cancel_drag();
    if (sash_controller.active() || !sash_controller.hovered_id().empty()) {
        sash_controller.clear_active();
        sync_sash_classes(true);
    }
    for (auto& [mount, collection] : collections) collection.release_pointer();
    status.release_pointer();
    hover = nullptr;
    tooltip->SetProperty("display", "none");
    sync_navigation();
    sync_list_focus();
}

void Workbench::Impl::remove_pane(MountedPane* pane) {
    if (pane_keyboard_handed_to == pane) pane_keyboard_handed_to = nullptr;
    mounted_panes.erase(std::find(mounted_panes.begin(), mounted_panes.end(), pane));
    if (mounted_panes.empty()) {
        Rml::RemoveContext(pane_context_name);
        pane_context = nullptr;
        pane_tooltip = nullptr;
    }
}

void Workbench::Impl::invalidate_placement(bool remeasure) {
    for (auto& [mount, header] : headers) {
        header.placed_scale = 0;
        if (remeasure) header.measured_scale = 0;
    }
    for (auto& [mount, bc] : breadcrumbs) bc.placed_scale = 0;
    for (auto& [id, ov] : overlays) ov.placed_scale = 0;
    for (auto& [mount, bar] : action_bars) bar.placed_scale = 0;
}

// Replace the leading theme sheet in place. The Quick Pick takes it when next presented.
bool Workbench::Impl::use_theme(const Frame& next) {
    auto active = active_theme(color_theme.get(), color_customizations, next);
    auto sheet = design_tokens_stylesheet(active.colors, active.type, !backend || backend->supports_layers(),
        next.appearance);
    const bool changed = sheet != theme_sheet || active.type != theme_type;
    if (changed && document)
        replace_style_sheets(*document, document_head + workbench_style(sheet, stylesheet) + "</head>");
    theme_colors = std::move(active.colors);
    // Distinct themes can share all workbench colors, e.g. Dark+ and Dark (Visual Studio).
    if (theme_label != active.label) theme_label = active.label;
    if (!changed) return false;
    theme_sheet = std::move(sheet);
    content_sheet = theme_sheet + icon_stylesheet;
    theme_type = active.type;
    if (!document) return true;
    apply_theme_type(*document, theme_type);
    if (pane_context) style_panes(*pane_context->GetDocument(0));
    // Font and density changes invalidate measurements even at an unchanged framebuffer ratio.
    toolbar_fit_dirty = true;
    title_bar.expanded_scale = 0;
    status.invalidate_fit();
    invalidate_placement(true);
    return true;
}

void Workbench::Impl::fit_toolbar() {
    if (!toolbar_fit_dirty || !toolbar_visible) return;
    toolbar_fit_dirty = false;
    const bool compact = !toolbar_more_label.empty();
    auto* focus = context->GetFocusElement();
    toolbar_element->SetClass("compact-toolbar", compact);
    if (!options.document) {
        const float inset = editor_toolbar ? design_metric(*toolbar_element, "--space-2") * frame.scale * frame.framebuffer_scale : 0.f;
        const auto pad = [&](const char* side, float line) {
            if (editor_toolbar && line > 0) set_px(toolbar_element, side, std::max(0.f, inset - line));
            else toolbar_element->RemoveProperty(side);
        };
        pad("padding-left", dock_start_px);
        pad("padding-right", dock_end_px);
    }
    overflowed_tools.clear();
    toolbar_title->SetProperty("display", "none");
    toolbar_more->SetProperty("display", "none");
    toolbar_mode->SetProperty("display", "none");
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (!buttons[i] || options.controls[i].section != Section::Toolbar) continue;
        buttons[i]->SetClass("overflowed", false);
        buttons[i]->GetParentNode()->SetClass("group-start", false);
    }
    if (!compact) { context->Update(); return; }

    if (!toolbar_caption.empty()) {
        toolbar_title->SetInnerRML(escaped(toolbar_caption));
        toolbar_title->SetAttribute("aria-label", toolbar_caption);
        toolbar_title->RemoveProperty("display");
    }
    apply_state(toolbar_more, {}, {toolbar_more_label, !frame.blocked}, true);
    toolbar_more->RemoveProperty("width");
    context->Update();
    const float available = toolbar_element->GetBox().GetSize(Rml::BoxArea::Content).x;
    const float title_room = std::min(available * .32f, toolbar_title_max_dp * frame.scale * frame.framebuffer_scale);
    const float title_width = toolbar_caption.empty() ? 0.f : std::min(title_room,
        static_cast<float>(Rml::ElementUtilities::GetStringWidth(toolbar_title, toolbar_caption)) +
            design_metric(*toolbar_title, "--space-3") * frame.scale * frame.framebuffer_scale);
    set_px(toolbar_title, "width", std::max(1.f, title_width));
    const float more_width = toolbar_more->GetBox().GetSize(Rml::BoxArea::Margin).x;

    const float gap = design_metric(*toolbar_element, "--space-3") * frame.scale * frame.framebuffer_scale;
    std::vector<std::size_t> candidates;
    float required = title_width;
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (options.controls[i].section != Section::Toolbar || !visible(i)) continue;
        candidates.push_back(i);
        required += buttons[i]->GetBox().GetSize(Rml::BoxArea::Margin).x;
    }
    // The registration order may predate the visual grouping. Charge the
    // separator once per surviving section, not once per original section.
    const auto group = [&](auto i) { return options.controls[i].group; };
    std::stable_sort(candidates.begin(), candidates.end(), [&](auto a, auto b) { return group(a) < group(b); });
    for (std::size_t i = 1; i < candidates.size(); ++i)
        if (group(candidates[i]) != group(candidates[i - 1])) required += gap;
    const bool more = required > available || toolbar_extra_actions;
    float remaining = available - required - (more ? more_width : 0);
    if (more) {
        if (available < title_width + more_width) toolbar_title->SetProperty("display", "none");
        if (more_width > available) set_px(toolbar_more, "width", std::max(1.f, available));
    } else toolbar_more->SetProperty("display", "none");
    if (remaining < 0) {
        auto ranked = candidates;
        const auto rank = [&](auto i) {
            const auto& control = options.controls[i];
            const auto active = states[i].selected ? (control.toolbar.role == ToolbarRole::Toggle ? 1 : 0) :
                (states[i].enabled ? 2 : 3);
            return std::pair{active, control.overflow_priority};
        };
        std::stable_sort(ranked.begin(), ranked.end(), [&](auto a, auto b) { return rank(a) < rank(b); });
        remaining = available - title_width - more_width;
        std::vector<unsigned> kept;
        for (const auto i : ranked) {
            const bool first = std::find(kept.begin(), kept.end(), group(i)) == kept.end();
            const float width = buttons[i]->GetBox().GetSize(Rml::BoxArea::Margin).x +
                (first && !kept.empty() ? gap : 0.f);
            if (width > remaining) {
                buttons[i]->SetClass("overflowed", true);
            } else {
                if (first) kept.push_back(group(i));
                remaining -= width;
            }
        }
    }
    std::optional<unsigned> previous;
    for (const auto i : candidates) {
        if (buttons[i]->IsClassSet("overflowed")) {
            overflowed_tools.push_back(options.controls[i].id);
            continue;
        }
        if (previous && *previous != group(i)) buttons[i]->GetParentNode()->SetClass("group-start", true);
        previous = group(i);
    }
    if (!toolbar_active_label.empty() && remaining >= 4 * more_width) {
        toolbar_mode->SetInnerRML(escaped(toolbar_active_label));
        toolbar_mode->SetProperty("display", "block");
    }
    context->Update();
    if (focused && belongs_to(focus, toolbar_element) && !focus->IsVisible(true)) {
        if (!focus_button(toolbar_more, keyboard_navigation))
            for (auto* button : buttons)
                if (belongs_to(button, toolbar_element) && focus_button(button, keyboard_navigation)) break;
    }
}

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
                apply_activity_item(activity_buttons[i], p.activities[i], p.frame.blocked);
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
            if (control.section == Section::Toolbar) {
                prepare_toolbar_button(*button, control.toolbar);
            } else {
                // Add decorations after populating empty host buttons, so glyph injection still works.
                const auto decorate = [&](const char* name) {
                    if (child_with_class(button, name)) return;
                    auto span = candidate->CreateElement("span");
                    span->SetClass(name, true);
                    span->SetAttribute("aria-hidden", "true");
                    button->AppendChild(std::move(span));
                };
                if (control.section == Section::Activity) {
                    activity_buttons.push_back(button);
                    apply_activity_role(*button, state.selected, state.expanded);
                    if (p.options.activity_bar_labels) {
                        decorate("activity-label");
                        child_with_class(button, "activity-label")->SetInnerRML(escaped(state.label));
                    }
                }
                if (control.section == Section::Activity || control.toolbar.role == ToolbarRole::Toggle)
                    decorate("active-indicator");
                decorate("focus-ring");
            }
            apply_state(button, state, {state.label, state.enabled, state.selected, state.visible, state.expanded, {}, state.help},
                true, control.toolbar.role);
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
        auto mode = candidate->CreateElement("span");
        mode->SetClass("toolbar-mode", true);
        mode->SetAttribute("aria-hidden", true);
        auto* toolbar_mode = toolbar->AppendChild(std::move(mode));
        auto collections = p.collections;
        for (auto& [mount, collection] : collections) collection.attach(*candidate, mount, p.frame);
        auto status = p.status;
        auto breadcrumbs = p.breadcrumbs;
        for (auto& [mount, bc] : breadcrumbs) bc.attach(*candidate, mount, p.frame);
        auto overlays = p.overlays;
        for (auto& [oid, ov] : overlays) ov.attach(*candidate, oid, p.frame);
        auto action_bars = p.action_bars;
        for (auto& [mount, bar] : action_bars) bar.attach(*candidate, mount, p.frame);
        p.style_rail(*rail);
        place(rail, p.rail, p.frame.framebuffer_scale);
        if (p.activity_position == ActivityBarPosition::Side) rail->RemoveProperty("width");
        if (!p.rail_visible) rail->SetProperty("display", "none");
        place(toolbar, p.toolbar, p.frame.framebuffer_scale);
        if (!p.toolbar_visible) toolbar->SetProperty("display", "none");
        for (const char* event : {"click", "dblclick", "mousedown", "mouseover", "mouseout", "focus", "blur", "keydown"})
            candidate->AddEventListener(event, &p);
        candidate->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        status.attach(*candidate, p.frame);
        p.context->Update();

        p.cancel_drag();
        auto* old = std::exchange(p.document, candidate);
        candidate = nullptr;
        p.rail_element = rail;
        p.toolbar_element = toolbar;
        p.toolbar_title = toolbar_title;
        p.toolbar_more = toolbar_more;
        p.toolbar_mode = toolbar_mode;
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
        p.last_pointer = {};
        p.rail_placed_scale = 0;
        p.collections = std::move(collections);
        p.status = std::move(status);
        p.breadcrumbs = std::move(breadcrumbs);
        p.overlays = std::move(overlays);
        p.action_bars = std::move(action_bars);
        p.drop_marker = nullptr;
        p.drop_indicator = {};
        p.sash_controller.clear_active();
        p.hover = nullptr;
        p.focused = false;
        p.commands.clear();
        if (old) old->Close();
        p.context->Update();
        bool labels_fitted = false;
        for (auto& [mount, header] : p.headers) labels_fitted |= header.fit_labels(p.frame.scale * p.frame.framebuffer_scale);
        if (labels_fitted) p.context->Update();
        p.fit_toolbar();
        p.sync_collection_rows();
        p.restore_button(previous_focus, keyboard, false);
        p.reveal_activity();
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
    // One frame is enough, even if nobody takes the interaction.
    p.dispatch_due = false;
    p.pane_keyboard_handed_to = nullptr;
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

    const auto& previous = p.frame.appearance;
    const bool metrics_changed = previous.compact != frame.appearance.compact ||
        previous.text_size != frame.appearance.text_size;
    const bool motion_changed = previous.reduced_motion != frame.appearance.reduced_motion;
    const bool contrast_changed = p.frame.contrast != frame.contrast;
    const bool colors_changed = p.frame.light != frame.light || contrast_changed;
    const bool scale_changed = p.frame.scale != frame.scale || p.frame.framebuffer_scale != frame.framebuffer_scale;
    const bool blocking_changed = p.frame.blocked != frame.blocked;
    if (frame.blocked || !frame.width || !frame.height) p.cancel_drag();
    const bool sheet_changed = (colors_changed || metrics_changed || motion_changed) && p.use_theme(frame);
    if (scale_changed || blocking_changed || colors_changed) p.toolbar_fit_dirty = true;
    const bool resized = p.frame.width != frame.width || p.frame.height != frame.height;
    if (!sheet_changed && (resized || scale_changed || colors_changed)) p.invalidate_placement(colors_changed);
    if (p.frame.framebuffer_scale != frame.framebuffer_scale) {
        place(p.rail_element, p.rail, frame.framebuffer_scale);
        if (p.activity_position == ActivityBarPosition::Side) p.rail_element->RemoveProperty("width");
        place(p.toolbar_element, p.toolbar, frame.framebuffer_scale);
        for (auto& [mount, header] : p.headers) header.position(frame);
    }
    if (blocking_changed) {
        for (auto& [mount, collection] : p.collections) collection.set_blocked(frame.blocked);
        p.status.set_blocked(frame.blocked);
        p.sync_activity(frame.blocked);
        for (auto& [mount, header] : p.headers) header.sync(frame.blocked);
        for (auto& [mount, bc] : p.breadcrumbs) bc.sync(frame.blocked);
        for (auto& [oid, ov] : p.overlays) ov.sync(frame.blocked);
        for (auto& [mount, bar] : p.action_bars) bar.sync(frame.blocked);
    }
    p.frame = frame;
    if (blocking_changed) p.sync_navigation();
    const auto update_context = [&](Rml::Context& context, Rml::ElementDocument& body) {
        if (motion_changed) set_reduced_motion(context, frame.appearance.reduced_motion);
        if (contrast_changed) apply_contrast(body, frame.contrast);
        context.SetDimensions({std::max(1, static_cast<int>(width)), std::max(1, static_cast<int>(height))});
        if (context.GetDensityIndependentPixelRatio() != scale) {
            context.SetDensityIndependentPixelRatio(scale);
            refresh_design_metrics(body);
        }
        if (metrics_changed) body.UpdateDocument();
    };
    update_context(*p.context, *p.document);
    if (p.pane_context) update_context(*p.pane_context, *p.pane_context->GetDocument(0));
    for (auto& [mount, collection] : p.collections) {
        collection.submitted = false;
        collection.position(frame.framebuffer_scale);
    }
    bool activity_claimed = false;
    bool reveal_activity = metrics_changed || scale_changed;
    std::string_view active_mode;
    for (std::size_t i = 0; i < states.size(); ++i) {
        auto next = states[i];
        next.enabled = next.enabled && !frame.blocked;
        const auto& toolbar = p.options.controls[i].toolbar;
        if (toolbar.role == ToolbarRole::Command) next.selected = false;
        if (toolbar.role == ToolbarRole::Choice && next.selected) {
            // Resolve the whole strip in registration order, before fitting can send a choice to More.
            next.selected = next.visible && p.buttons[i];
            for (std::size_t j = 0; j < i && next.selected; ++j)
                if (p.states[j].selected && p.options.controls[j].toolbar.group == toolbar.group)
                    next.selected = false;
        }
        auto& last = p.states[i];
        auto* button = p.buttons[i];
        if (p.options.controls[i].section == Section::Activity) {
            next.selected = claim_activity(activity_claimed, button && next.visible && next.selected, next.expanded);
            if (button && (last.selected != next.selected || last.expanded != next.expanded))
                apply_activity_role(*button, next.selected, next.expanded);
            if (p.options.activity_bar_labels && button && last.label != next.label)
                child_with_class(button, "activity-label")->SetInnerRML(escaped(next.label));
            reveal_activity |= last.selected != next.selected || last.visible != next.visible;
            last.expanded = next.expanded;
        }
        if (p.options.controls[i].section == Section::Toolbar) {
            if (last.visible != next.visible || last.selected != next.selected || last.enabled != next.enabled)
                p.toolbar_fit_dirty = true;
            if (next.selected && active_mode.empty()) active_mode = next.active_label;
        }
        apply_state(button, last, next, false, toolbar.role);
        last.help = next.help;
        last.title_dock = next.title_dock;
        if (last.visible && !next.visible && button && p.context->GetFocusElement() == button) clear_focus();
        last.label = next.label;
        last.enabled = next.enabled;
        last.selected = next.selected;
        last.visible = next.visible;
    }
    if (active_mode != p.toolbar_active_label) {
        p.toolbar_active_label = active_mode;
        p.toolbar_fit_dirty = true;
    }
    if (auto* control = p.tooltip_control(); control && (p.options.tooltip_delay_ms > 0 ||
            (p.options.activity_tooltip_delay_ms > 0 && belongs_to(control, p.rail_element))))
        p.update_tooltip(false);
    p.context->Update();
    if (reveal_activity) p.reveal_activity();
    p.sync_collection_rows();
}


void Workbench::set_color_theme(std::shared_ptr<const ColorTheme> theme) {
    auto& p = *impl_;
    if (theme == p.color_theme) return;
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
std::string_view Workbench::theme_label() const { return impl_->theme_label; }

const std::string& Workbench::error() const { return impl_->error; }
unsigned Workbench::generation() const { return impl_->generation; }

double Workbench::next_update_delay() const {
    if (impl_->dispatch_due) return 0;
    double delay = impl_->context->GetNextUpdateDelay();
    if (auto* panes = impl_->visible_panes()) delay = std::min(delay, panes->GetNextUpdateDelay());
    return quick_pick_open() ? std::min(delay, impl_->quick_pick->next_update_delay()) : delay;
}

void Workbench::Impl::render(int width, int height, Rml::Context* content) {
    sync_list_focus();
    auto* panes = visible_panes();
    if (panes) panes->Update();
    // The native select widget can extend over adjacent chrome, and is hit-tested above it while open.
    const bool dropdown = panes && std::any_of(mounted_panes.begin(), mounted_panes.end(),
        [](const auto* pane) { return pane->dropdown_open(); });
    const bool above = dropdown || modal_pane();
    if (panes || pane_tooltip_active) update_tooltip(dropdown || picker_open(), true);
    // The host places its regions after update(), so a rebuild can have just removed the tooltip's control.
    if (!pane_tooltip_active && !tooltip_control() && tooltip->IsVisible()) tooltip->SetProperty("display", "none");
    // A class or property set after the frame's last update, such as select_collection_rows() sets, is drawn now.
    context->Update();
    render_frame(*backend, width, height, [&] {
        if (content) {
            backend->clear();
            if (!frame.blocked) content->Render();
        }
        if (panes && !above) panes->Render();
        context->Render();
        if (above) panes->Render();
        if (content && frame.blocked) content->Render();
    });
}

void Workbench::render(int width, int height) { impl_->render(width, height, nullptr); }

void Workbench::render(int width, int height, Rml::Context& content) {
    impl_->render(width, height, &content);
}


} // namespace rmlui_visual
