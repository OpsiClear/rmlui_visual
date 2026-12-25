#pragma once

#include "collection_view.hpp"
#include "rml_document.hpp"
#include "rounded_box.hpp"
#include "status_bar_view.hpp"
#include "window_accessibility.hpp"
#include "workbench_mounts.hpp"
#include "workbench_runtime.hpp"

#include <RmlUi/Core/EventListener.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace Rml { class FontEngineInterface; }

namespace rmlui_visual {

class MountedPane;
class QuickPickView;
class TitleBarFrame;

struct Workbench::Impl final : Rml::EventListener {
    Impl(GLFWwindow* window, Options configuration);
    static std::unique_ptr<Impl> create(GLFWwindow* window, Options options);
    ~Impl() override;

    Options options;
    GLFWwindow* window;
    std::unique_ptr<TitleBarFrame> title_frame;
    TitleBarMount title_bar;
    Frame frame;
    WorkbenchSystem system;
    WindowAccessibility accessibility;
    IconInstancer icon_instancer;
    std::optional<RoundedBoxInstancer> rounded_box_instancer;
    std::vector<std::vector<unsigned char>> owned_fonts;
    std::unique_ptr<RenderBackend> backend;
    std::unique_ptr<Rml::FontEngineInterface> font_engine;
    Rml::Context* context = nullptr;
    Rml::ElementDocument* document = nullptr;
    bool claimed = false, initialized = false;
    std::string error;
    unsigned generation = 0;
    void render(int width, int height, Rml::Context* content);
    std::optional<Rect> logical_caret() const;

    Rml::Context* pane_context = nullptr;
    std::vector<MountedPane*> mounted_panes;
    MountedPane* pane_keyboard_handed_to = nullptr;
    // The open pane that covers the window, and the focus it took from the pane below.
    MountedPane* modal_pane() const;
    Rml::ObserverPtr<Rml::Element> covered_focus;
    void cover_panes();
    void uncover_panes();
    // Something above the chrome takes the input: ends what the pointer was doing there, its hover and its tooltip.
    void release_chrome();
    // A modal pane is drawn above the chrome and its tooltip.
    Rml::Element* pane_tooltip = nullptr;
    Rml::ElementDocument& pane_document();
    void style_panes(Rml::ElementDocument& body) const;
    void remove_pane(MountedPane* pane);
    Rml::Context* visible_panes() const;

    Rml::Element *rail_element = nullptr, *toolbar_element = nullptr, *tooltip = nullptr, *activity_element = nullptr;
    Rml::Element *toolbar_title = nullptr, *toolbar_more = nullptr, *toolbar_mode = nullptr;
    std::string toolbar_caption, toolbar_more_label, toolbar_active_label;
    bool toolbar_extra_actions = false;
    std::vector<std::string> overflowed_tools;
    bool toolbar_fit_dirty = true;
    std::vector<Rml::Element*> buttons;
    std::vector<State> states;
    std::vector<std::string> commands;
    Rect rail, toolbar, docked_editor;
    float dock_start_px = 0, dock_end_px = 0;
    bool editor_toolbar = false;
    float top_bar_bottom = 0;
    bool toolbar_visible = true, rail_visible = true;
    void fit_toolbar();

    float rail_placed_scale = 0;
    ActivityBarPosition activity_position = ActivityBarPosition::Side;
    SideBarPosition sidebar_position = SideBarPosition::Left;
    bool compact_activity = false;
    std::vector<ActivityItem> activities;
    std::vector<Rml::Element*> activity_buttons;
    bool activity_supplied = false;
    void style_rail(Rml::Element& element) const;
    void reveal_activity() const;
    void sync_activity(bool blocked);
    void navigate_activity(CollectionNavigation direction);
    Rml::Element* activity_at(float x, float y) const;

    std::map<std::string, HeaderMount, std::less<>> headers;
    StatusBarView status;
    std::map<std::string, BreadcrumbsMount, std::less<>> breadcrumbs;
    std::map<std::string, OverlayMount, std::less<>> overlays;
    std::optional<OverlayEvent> pending_overlay_event;
    std::map<std::string, ActionBarMount, std::less<>> action_bars;

    std::map<std::string, std::vector<Rml::Element*>, std::less<>> sashes;
    SashController sash_controller;
    struct SashMount {
        std::vector<Rml::Element*> elements;
        float scale = 0;
    };
    std::map<std::string, SashMount, std::less<>> interactive_sashes;
    std::string last_sash_active_id, last_sash_hovered_id;
    std::pair<float, float> last_pointer{};
    SashCursor applied_sash_cursor = SashCursor::Default;
    bool view_sash_hovered_or_active = false;
    bool sync_sash_classes(bool force = false);
    void sync_sash_cursor();

    struct HeaderHit {
        const ViewHeaderItem* item = nullptr;
        Rect bounds;
        std::string_view mount;
        Rml::Element* element = nullptr;
        std::optional<ViewArea> area;
        std::string_view dock_container(const ViewLayout& layout) const;
        std::string_view drag_view(const ViewLayout& layout) const;
    };
    HeaderHit header_at(const Rml::Element* target) const;
    HeaderHit header_at(float x, float y, bool include_disabled = false) const;

    enum class DropSurface { Area, Header, Activity };
    struct DockDrop {
        std::variant<ViewPlacement, ContainerPlacement> placement;
        Rect marker;
        ViewArea area;
        DropSurface surface = DropSurface::Area;
    };
    struct DockDrag {
        const ViewLayout* owner;
        std::size_t revision;
        Rml::ObserverPtr<Rml::Element> source;
        ViewArea area;
        std::string container, view;  // An empty view moves the whole container.
        std::optional<DockDrop> preview;
    };
    struct EditorDrag {
        std::string view, mount;
        bool pinned;
    };
    struct Drag {
        std::variant<DockDrag, EditorDrag> source;
        float x, y;
        std::string previous_focus;
        bool moved = false;
    };
    std::optional<Drag> drag;
    DockDrag* dock_drag() { return drag ? std::get_if<DockDrag>(&drag->source) : nullptr; }
    std::optional<ViewPlacement> pending_placement;
    std::optional<ContainerPlacement> pending_container_placement;
    std::vector<ViewDropZone> view_drop_zones;
    std::vector<ContainerDropZone> container_drop_zones;
    std::vector<EditorDropZone> editor_drop_zones;
    std::vector<EditorTabGesture> editor_gestures;
    std::optional<std::pair<std::string, std::string>> middle_tab_press;
    Rect drop_indicator;
    Rml::Element* drop_marker = nullptr;
    bool editor_drag_valid(const EditorDrag& editor) const;
    bool dock_drag_valid(const DockDrag& dock, const ViewLayout* layout) const;
    bool dock_drop_valid(const DockDrop& drop, const ViewLayout& layout) const;
    std::optional<DockDrop> dock_drop_at(const DockDrag& dock, const ViewLayout& layout, float x, float y) const;
    void invalidate_dock_surface(Rml::Element* root);
    void clear_dock_preview();
    void cancel_drag(bool restore_focus = false);
    void indicate_drop(Rect box);

    std::map<std::string, CollectionView, std::less<>> collections;
    std::vector<AccessibilityRequest> collection_requests;
    // An accessible request has left something for the host's next dispatch, and no input follows to wake it.
    bool dispatch_due = false;
    CollectionView& collection_mount(std::string_view mount);
    void sync_collection_rows();
    void submit_collection_accessibility(CollectionView& view);
    void sync_list_focus();

    std::unique_ptr<QuickPickView> quick_pick;
    std::uint64_t picker_session = 0;
    unsigned picker_generation = 0;
    bool centered_picker = false;
    std::vector<AccessibilityRequest> picker_requests;
    // The text for announce(), and whether a frame has carried it. Its number makes each one a new control.
    std::string announcement;
    std::uint64_t announcement_number = 0;
    bool announced = false;
    void describe(AccessibilityFrame& host) const;
    bool picker_open() const;
    void open_picker(QuickPickPrompt prompt, bool keyboard);
    Rect place_choices(const std::vector<CommandContribution>& items, const Rect& limits,
        std::optional<Rect> anchor = {});

    // A Menu Quick Pick opened in the frame its menu bar request was taken belongs to the menu bar.
    struct MenuSession {
        std::size_t menu = 0;
        std::uint64_t session = 0;
        std::string id, surface;
        bool escape = false;
        std::optional<std::pair<float, float>> pointer;
    };
    std::optional<MenuBarRequest> menu_request;
    std::optional<MenuSession> menu_session;
    // The focus focus_menu_bar() found, restored when the bar is left: a workbench control, or the host's focus.
    std::optional<std::string> menu_return;
    bool menu_bar_return = false;
    // The frame in which a menu bar menu gave way to another, by a switch or a choice in the collapsed menu. Until
    // the next menu opens the session goes on: closing the old menu keeps the bar and the focus to return.
    std::optional<std::uint64_t> menu_handoff;
    std::uint64_t frames = 0;
    MenuSession* active_menu();
    void request_menu(std::size_t index, bool keyboard);
    std::optional<std::size_t> focused_menu() const;
    bool menu_bar_key(const Input& input);
    void leave_menu_bar();

    // The header whose view menu holds the Quick Pick, and the picker session it opened.
    struct ViewMenu {
        std::string mount;
        std::uint64_t session = 0;
        // The menu lists what the header's overflow omits, and its host keeps no state for it.
        bool overflow = false;
    };
    std::optional<ViewMenu> view_menu;
    bool view_menu_live() const;
    void release_stale_view_menu();
    bool place_overflow(Workbench& self, std::string_view mount, const HeaderMount& header);
    void sync_view_menu(Workbench& self, std::string_view mount, HeaderMount& header);

    // The live document's head up to its style element, and the host stylesheet in that element.
    std::string document_head, stylesheet;
    std::shared_ptr<const ColorTheme> color_theme;
    ColorCustomizations color_customizations;
    ResolvedColors theme_colors;
    ColorThemeType theme_type = ColorThemeType::Dark;
    std::string theme_label;
    // The design tokens, and what hosts put first in their content documents: the tokens and the icon rule.
    std::string theme_sheet, content_sheet;
    bool use_theme(const Frame& next);
    void invalidate_placement(bool remeasure);

    Rml::Element* hover = nullptr;
    Rml::ObserverPtr<Rml::Element> dismissed_tooltip;
    Rml::ObserverPtr<Rml::Element> hover_tooltip_target;
    bool pane_tooltip_active = false;
    std::chrono::steady_clock::time_point hover_tooltip_since{};
    bool focused = false, keyboard_navigation = false;
    bool visible(std::size_t index) const;
    std::optional<std::size_t> find_control(std::string_view id) const;
    Rml::Element* find_button(std::string_view id) const;
    Rect element_bounds(Rml::Element* element) const {
        return element_rect(element, frame.framebuffer_scale);
    }
    Rect button_bounds(Rml::Element* button) const;
    void sync_navigation();
    void show_keyboard_navigation(bool keyboard);
    bool focus_button(Rml::Element* button, bool keyboard = true);
    bool restore_button(std::string_view id, bool keyboard, bool reveal_collection = true);
    void act_on_window(Rml::Element* button);
    void ProcessEvent(Rml::Event& event) override;
    // The row under the pointer, if it has a hint. Rows come and go with their data, so nothing remembers it.
    Rml::Element* hinted_row() const;
    // The keyboard-focused button, or else what is under the pointer. A row never shows its hint for keyboard focus.
    Rml::Element* tooltip_control() const;
    void update_tooltip(bool dismiss, bool pane_pass = false);
};

} // namespace rmlui_visual
