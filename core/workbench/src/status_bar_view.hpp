#pragma once

#include <rmlui_visual/status_bar.hpp>
#include "rml_document.hpp"

namespace rmlui_visual {

class StatusBarView {
    Rml::Element* root_ = nullptr;
    StatusBarSnapshot snapshot_;
    Rect slot_;
    std::vector<Rml::Element*> elements_;
    std::vector<float> widths_;
    std::vector<StatusInvocation> pending_;
    std::optional<StatusInvocation> pressed_;
    float fitted_scale_ = 0, placed_fb_scale_ = 0;
    bool blocked_ = false, presented_ = false, hidden_ = false;

    void rebuild();
    void fit();

public:
    static constexpr auto root_id = "rmlui-status-bar";
    void attach(Rml::ElementDocument&, const Frame&);
    void validate(const StatusBarSnapshot&, Rect) const;
    void present(const StatusBarSnapshot&, Rect, const Frame&);
    void invalidate_fit() { fitted_scale_ = 0; presented_ = false; }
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
    overflow: hidden; color: var(--vscode-statusBar-foreground); background-color: var(--vscode-statusBar-background);
    border-top: var(--border-width) var(--vscode-statusBar-border); pointer-events: auto;
    font-size: var(--font-small); }
.workbench-status .status-spacer { flex: 1; min-width: 0; pointer-events: none; }
.workbench-status .status-item { box-sizing: border-box; flex-shrink: 0; padding: 0 var(--space-status);
    margin: 0 var(--space-status-margin); border: var(--border-width) transparent; border-radius: 0;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; color: var(--vscode-statusBar-foreground);
    display: flex; align-items: center; height: 100%; font-size: var(--font-small); line-height: var(--line-tight); }
.workbench-status .status-text { display: block; flex: 0 1 auto; min-width: 0; overflow: hidden; text-overflow: ellipsis;
    white-space: nowrap; pointer-events: none; }
.workbench-status .icon { flex-shrink: 0; }
.workbench-status .icon + .status-text, .workbench-status .status-text + .icon { margin-left: var(--space-1); }
.workbench-status button { cursor: pointer; background-color: transparent; }
/* A fill covers the item's border, so the item is one rectangle. */
.workbench-status .status-alert { color: var(--vscode-statusBarItem-warningForeground);
    background-color: var(--vscode-statusBarItem-warningBackground);
    border-color: var(--vscode-statusBarItem-warningBackground); }
.workbench-status button:hover { color: var(--vscode-statusBarItem-hoverForeground);
    background-color: var(--vscode-statusBarItem-hoverBackground);
    border-color: var(--vscode-statusBarItem-hoverBackground); }
.workbench-status button:active { background-color: var(--vscode-statusBarItem-activeBackground);
    border-color: var(--vscode-statusBarItem-activeBackground); }
/* High-contrast themes keep the hover fill on a pressed item, as VS Code's do. */
body.contrast .workbench-status button:active { background-color: var(--vscode-statusBarItem-hoverBackground); }
.workbench-status button:disabled { cursor: default; opacity: 1; background-color: transparent;
    border-color: transparent; color: var(--workbench-contrast-status-muted); }
.keyboard-navigation .workbench-status button:focus { border-color: var(--vscode-statusBarItem-focusBorder); }
body.contrast.keyboard-navigation .workbench-status button:focus { border-color: var(--vscode-contrastActiveBorder); }
)rcss";

}
