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
    overflow: hidden; color: var(--color-fg); background-color: var(--color-surface-rail);
    border-top: var(--border-width) var(--color-border); pointer-events: auto; font-size: var(--font-small); }
.workbench-status .status-spacer { flex: 1; min-width: 0; pointer-events: none; }
.workbench-status .status-item { box-sizing: border-box; flex-shrink: 0; padding: 0 var(--space-status);
    margin: 0 var(--space-status-margin); border: var(--border-width) transparent; border-radius: 0; white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
    color: var(--color-fg); display: flex; align-items: center; height: 100%; font-size: var(--font-small); line-height: var(--line-tight); }
.workbench-status .status-text { display: block; flex: 0 1 auto; min-width: 0; overflow: hidden; text-overflow: ellipsis;
    white-space: nowrap; }
.workbench-status .icon { flex-shrink: 0; }
.workbench-status .icon + .status-text, .workbench-status .status-text + .icon { margin-left: var(--space-1); }
.workbench-status button { cursor: pointer; background-color: transparent; }
.workbench-status button:hover { background-color: var(--color-hover); }
.workbench-status .status-alert { color: var(--color-warning); }
.workbench-status button:disabled { cursor: default; opacity: var(--opacity-disabled); background-color: transparent; }
.keyboard-navigation .workbench-status button:focus { border-color: var(--color-accent); }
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
