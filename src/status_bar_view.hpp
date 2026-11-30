#pragma once

#include <rmlui_visual/status_bar.hpp>
#include "rml_document.hpp"

namespace rmlui_visual {

class StatusBarView {
    Rml::Element* root_ = nullptr;
    StatusBarSnapshot snapshot_;
    Rect slot_;
    std::vector<Rml::Element*> elements_;
    std::vector<StatusInvocation> pending_;
    std::optional<StatusInvocation> pressed_;
    float fitted_scale_ = 0;
    bool blocked_ = false;

    void rebuild();
    void fit();

public:
    static constexpr auto root_id = "rmlui-status-bar";
    void attach(Rml::ElementDocument&, const Frame&);
    void present(const StatusBarSnapshot&, Rect, const Frame&);
    void set_blocked(bool);
    bool same_structure(const StatusBarSnapshot&) const;
    bool owns(const Rml::Element* element) const { return root_ && belongs_to(element, root_); }
    Rect bounds(float ratio) const;
    Rml::Element* element(std::string_view id, bool actions_only = false) const;
    Rml::Element* accessible_button(std::string_view id) const;
    Rml::Element* handle(const Rml::Event&);
    Rml::Element* first_action() const;
    Rml::Element* adjacent_action(const Rml::Element* current, CollectionNavigation) const;
    void release_pointer() { pressed_.reset(); }
    std::vector<StatusInvocation> take_actions();
    void describe(AccessibilityFrame&, float ratio, const Rml::Element* focus) const;
};

inline constexpr char status_bar_stylesheet[] = R"rcss(
.workbench-status { position: absolute; box-sizing: border-box; display: flex; align-items: stretch;
    overflow: hidden; color: #e6e7e9; background-color: #181818; border-top: 1dp #2b2d30;
    pointer-events: auto; font-size: 12dp; }
.workbench-status .status-spacer { flex: 1; min-width: 0; pointer-events: none; }
.workbench-status .status-item { box-sizing: border-box; flex-shrink: 0; padding: 2dp 7dp;
    border: 1dp transparent; border-radius: 0; white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
    color: #e6e7e9; display: block; height: 100%; font-size: 12dp; line-height: 15dp; }
.workbench-status button { cursor: pointer; background-color: transparent; }
.workbench-status button:hover { background-color: #2a2d2e; }
.workbench-status .status-alert { color: #ffcd86; }
.workbench-status button:disabled { cursor: default; opacity: .65; background-color: transparent; }
.keyboard-navigation .workbench-status button:focus { border-color: #58a6ff; }
.light .workbench-status { color: #1f2328; background-color: #f8f8f8; border-top-color: #e2e5e9; }
.light .workbench-status .status-item { color: #1f2328; }
.light .workbench-status button:hover { background-color: #e8eaed; }
.light .workbench-status button:disabled:hover { background-color: transparent; }
.light .workbench-status .status-alert { color: #873c16; }
.light.keyboard-navigation .workbench-status button:focus { border-color: #005a9e; }
body.contrast .workbench-status { color: var(--workbench-contrast-text);
    background-color: var(--workbench-contrast-window); border-top-color: var(--workbench-contrast-text); }
body.contrast .workbench-status .status-item { color: var(--workbench-contrast-text); }
body.contrast .workbench-status button:hover { color: var(--workbench-contrast-highlight-text);
    background-color: var(--workbench-contrast-highlight); }
body.contrast.keyboard-navigation .workbench-status button:focus { border-color: var(--workbench-contrast-text); }
body.contrast.keyboard-navigation .workbench-status button:hover:focus { border-color: var(--workbench-contrast-highlight-text); }
body.contrast .workbench-status button:disabled, body.contrast .workbench-status button:disabled:hover {
    color: var(--workbench-contrast-disabled); opacity: 1; background-color: transparent; }
)rcss";

}
