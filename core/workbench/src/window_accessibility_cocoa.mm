#include "window_accessibility.hpp"

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#define GLFW_INCLUDE_NONE
#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <string_view>
#include <unordered_map>

@class RVWorkbenchAX;
@class RVWorkbenchAXElement;

namespace {

using rmlui_visual::AccessibilityFrame;
using rmlui_visual::AccessibleAction;
using rmlui_visual::AccessibleControl;
using rmlui_visual::AccessibleRole;

constexpr std::size_t none = static_cast<std::size_t>(-1);
constexpr std::size_t request_limit = 64;
constexpr std::size_t edit_limit = 1024 * 1024;
char bridge_key;

struct Pending {
    RVWorkbenchAXElement* target;
    AccessibleAction action;
    std::string value;
    std::optional<bool> desired_check;
};

NSString* string(std::string_view text) {
    return [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
}

bool row(AccessibleRole role) {
    return role == AccessibleRole::ListItem || role == AccessibleRole::TreeItem;
}

bool list(AccessibleRole role) {
    return role == AccessibleRole::List || role == AccessibleRole::Tree;
}

bool selectable(const AccessibleControl& c) {
    return c.selected && (row(c.role) || c.role == AccessibleRole::Tab);
}

bool toggle(const AccessibleControl& c) {
    return c.checked && (c.role == AccessibleRole::CheckBox || c.role == AccessibleRole::Button);
}

bool same_kind(const AccessibleControl& a, const AccessibleControl& b) {
    return a.role == b.role && a.parent == b.parent && a.multiline == b.multiline && toggle(a) == toggle(b);
}

}

@interface RVWorkbenchAXElement : NSAccessibilityElement {
@public
    __weak RVWorkbenchAX* _owner;
    __weak id _parent;
    NSMutableArray<RVWorkbenchAXElement*>* _children;
    std::size_t _index, _previous;
    NSInteger _row, _rows, _previousRows;
    bool _selectionChanged;
}
@end

// AppKit dispatches AX queries on the main thread, alongside GLFW. Never call the
// workbench from an AX callback: its event loop drains requests by object identity.
@interface RVWorkbenchAX : NSObject {
@public
    __weak NSWindow* _window;
    __weak NSView* _view;
    Class _original, _installed;
    NSMutableArray<RVWorkbenchAXElement*>* _roots;
    NSMutableArray<RVWorkbenchAXElement*>* _nodes;
    RVWorkbenchAXElement* _focus;
    AccessibilityFrame _frame;
    std::vector<Pending> _pending;
    CGFloat _width, _height;
    bool _observed, _foreground;
}
- (BOOL)attached;
- (void)disconnect;
@end

namespace {

const AccessibleControl* current(RVWorkbenchAXElement* node) {
    RVWorkbenchAX* owner = node ? node->_owner : nil;
    if (![owner attached] || owner->_nodes[node->_index] != node) return nullptr;
    return &owner->_frame.controls[node->_index];
}

bool multiple(RVWorkbenchAXElement* node) {
    id parent = node->_parent;
    if (![parent isKindOfClass:RVWorkbenchAXElement.class]) return false;
    const auto* c = current(parent);
    return c && c->multiple;
}

bool allowed(RVWorkbenchAXElement* node, AccessibleAction action) {
    const auto* c = current(node);
    if (!c || !c->enabled) return false;
    switch (action) {
    case AccessibleAction::Focus: return c->focusable;
    case AccessibleAction::Invoke: return c->invokable;
    case AccessibleAction::Select: return selectable(*c);
    case AccessibleAction::AddSelection: return selectable(*c) && multiple(node) && !*c->selected;
    case AccessibleAction::RemoveSelection: return selectable(*c) && multiple(node) && *c->selected;
    case AccessibleAction::Expand: return c->expanded && !*c->expanded;
    case AccessibleAction::Collapse: return c->expanded && *c->expanded && c->can_collapse;
    case AccessibleAction::Toggle: return toggle(*c);
    case AccessibleAction::SetValue: return c->role == AccessibleRole::Edit && !c->read_only && !c->range;
    }
    return false;
}

bool valid(const Pending& request) {
    if (!allowed(request.target, request.action)) return false;
    const auto& c = *current(request.target);
    if (request.desired_check && c.checked == request.desired_check) return false;
    if (request.action == AccessibleAction::Select && c.role == AccessibleRole::Tab && *c.selected) return false;
    if (request.action != AccessibleAction::SetValue) return true;
    return request.value.size() <= std::min(c.edit_bytes.value_or(edit_limit), edit_limit) &&
        request.value.find('\0') == std::string::npos &&
        (c.multiline || request.value.find_first_of("\r\n\t") == std::string::npos);
}

bool enqueue(RVWorkbenchAXElement* node, AccessibleAction action, std::string value = {},
        std::optional<bool> desired_check = {}) {
    Pending request{node, action, std::move(value), desired_check};
    RVWorkbenchAX* owner = node->_owner;
    if (!owner) return false;
    auto& pending = owner->_pending;
    if (desired_check && allowed(node, AccessibleAction::Toggle)) {
        // An absolute AXValue supersedes earlier toggles, even when the last
        // assignment returns to the published value and no toggle is needed.
        pending.erase(std::remove_if(pending.begin(), pending.end(), [node](const Pending& old) {
            return old.target == node && old.action == AccessibleAction::Toggle;
        }), pending.end());
    }
    if (!valid(request)) return false;
    if (pending.size() == request_limit) return false;
    pending.push_back(std::move(request));
    if (pending.size() == 1) glfwPostEmptyEvent();
    return true;
}

std::optional<AccessibleAction> press(const AccessibleControl& c) {
    if (toggle(c)) return AccessibleAction::Toggle;
    // Invoking an active activity tab hides it. AXPress on a tab selects it.
    if (c.role == AccessibleRole::Tab && c.selected) return AccessibleAction::Select;
    if (c.invokable) return AccessibleAction::Invoke;
    if (selectable(c)) return AccessibleAction::Select;
    if (c.expanded && !*c.expanded) return AccessibleAction::Expand;
    if (c.expanded && c.can_collapse) return AccessibleAction::Collapse;
    return {};
}

bool foreground(RVWorkbenchAX* owner) {
    NSView* view = owner->_view;
    return view.window.isKeyWindow && view.window.firstResponder == view;
}

NSRect local_rect(RVWorkbenchAX* owner, const AccessibleControl& c) {
    NSView* view = owner->_view;
    const auto& box = c.bounds;
    if (!(box.width > 0 && box.height > 0)) return NSZeroRect;
    const NSRect bounds = view.bounds;
    const CGFloat sx = NSWidth(bounds) / owner->_width, sy = NSHeight(bounds) / owner->_height;
    const CGFloat y = view.isFlipped ? NSMinY(bounds) + box.y * sy : NSMaxY(bounds) - (box.y + box.height) * sy;
    return NSIntersectionRect(view.visibleRect, NSMakeRect(NSMinX(bounds) + box.x * sx, y, box.width * sx, box.height * sy));
}

NSArray* children(NSArray<RVWorkbenchAXElement*>* items, bool rows, bool selected, bool visible, bool tabs = false) {
    NSMutableArray* matches = [NSMutableArray array];
    for (RVWorkbenchAXElement* node in items) {
        const auto* c = current(node);
        if (!c || (rows && !row(c->role)) || (tabs && c->role != AccessibleRole::Tab)) continue;
        if (selected && !c->selected.value_or(false)) continue;
        if (visible && NSIsEmptyRect(node.accessibilityFrame)) continue;
        [matches addObject:node];
    }
    return matches;
}

bool selection_container(RVWorkbenchAXElement* node) {
    const auto* c = current(node);
    if (!c || !c->enabled || !(list(c->role) || c->role == AccessibleRole::TabList)) return false;
    for (RVWorkbenchAXElement* item in node->_children)
        if (allowed(item, AccessibleAction::Select)) return true;
    return false;
}

void select_children(RVWorkbenchAXElement* parent, NSArray* selection) {
    if (![selection isKindOfClass:NSArray.class] || !selection_container(parent)) return;
    const bool multi = current(parent)->multiple;
    if (!multi && selection.count != 1) return;
    for (id item in selection) {
        if (![item isKindOfClass:RVWorkbenchAXElement.class] || [item accessibilityParent] != parent ||
                !allowed(item, AccessibleAction::Select)) return;
    }
    if (!multi) {
        RVWorkbenchAXElement* item = selection.firstObject;
        if (!*current(item)->selected) enqueue(item, AccessibleAction::Select);
        return;
    }
    NSSet* wanted = [NSSet setWithArray:selection];
    RVWorkbenchAX* owner = parent->_owner;
    auto& pending = owner->_pending;
    const auto start = pending.size();
    for (RVWorkbenchAXElement* item in parent->_children) {
        const auto& c = *current(item);
        const bool select = [wanted containsObject:item];
        if (!selectable(c) || select == *c.selected) continue;
        if (!enqueue(item, select ? AccessibleAction::AddSelection : AccessibleAction::RemoveSelection)) {
            // An AXSelectedRows assignment must not apply a truncated selection.
            pending.erase(pending.begin() + start, pending.end());
            return;
        }
    }
}

}

@implementation RVWorkbenchAXElement

- (BOOL)isAccessibilityElement { return current(self) != nullptr; }
- (BOOL)accessibilityNotifiesWhenDestroyed { return YES; }
- (id)accessibilityParent { return _parent; }
- (NSArray*)accessibilityChildren { return _children; }
- (NSArray*)accessibilityChildrenInNavigationOrder { return _children; }
- (NSArray*)accessibilityVisibleChildren { return children(_children, false, false, true); }
- (id)accessibilityWindow {
    RVWorkbenchAX* owner = _owner;
    return owner ? owner->_view.window : nil;
}
- (id)accessibilityTopLevelUIElement { return self.accessibilityWindow; }
- (NSRect)accessibilityFrame {
    const auto* c = current(self);
    if (!c) return NSZeroRect;
    RVWorkbenchAX* owner = _owner;
    NSView* view = owner->_view;
    const NSRect rect = local_rect(owner, *c);
    if (NSIsEmptyRect(rect) || view.window.isMiniaturized || !view.window.isVisible) return NSZeroRect;
    return [view.window convertRectToScreen:[view convertRect:rect toView:nil]];
}
- (NSAccessibilityRole)accessibilityRole {
    const auto* c = current(self);
    if (!c) return NSAccessibilityUnknownRole;
    switch (c->role) {
    case AccessibleRole::Group: return NSAccessibilityGroupRole;
    case AccessibleRole::Toolbar: return NSAccessibilityToolbarRole;
    case AccessibleRole::TabList: return NSAccessibilityTabGroupRole;
    case AccessibleRole::Tab: return NSAccessibilityRadioButtonRole;
    case AccessibleRole::Button: return toggle(*c) ? NSAccessibilityCheckBoxRole : NSAccessibilityButtonRole;
    case AccessibleRole::Edit: return c->multiline ? NSAccessibilityTextAreaRole : NSAccessibilityTextFieldRole;
    case AccessibleRole::List: return NSAccessibilityListRole;
    case AccessibleRole::Tree: return NSAccessibilityOutlineRole;
    case AccessibleRole::ListItem:
    case AccessibleRole::TreeItem: return NSAccessibilityRowRole;
    case AccessibleRole::Text: return NSAccessibilityStaticTextRole;
    case AccessibleRole::Status: return _children.count ? NSAccessibilityGroupRole : NSAccessibilityStaticTextRole;
    case AccessibleRole::Dialog: return NSAccessibilitySheetRole;
    case AccessibleRole::Viewer: return NSAccessibilityLayoutAreaRole;
    case AccessibleRole::Menu: return NSAccessibilityMenuRole;
    case AccessibleRole::MenuItem:
        if (@available(macOS 10.12, *)) {
            if ([_parent isKindOfClass:RVWorkbenchAXElement.class] && current(_parent)->role == AccessibleRole::MenuBar)
                return NSAccessibilityMenuBarItemRole;
        }
        return NSAccessibilityMenuItemRole;
    case AccessibleRole::ProgressBar: return NSAccessibilityProgressIndicatorRole;
    case AccessibleRole::CheckBox: return NSAccessibilityCheckBoxRole;
    case AccessibleRole::MenuBar: return NSAccessibilityMenuBarRole;
    }
    return NSAccessibilityUnknownRole;
}
- (NSAccessibilitySubrole)accessibilitySubrole {
    const auto* c = current(self);
    if (!c) return nil;
    if (c->role == AccessibleRole::Dialog) return NSAccessibilityDialogSubrole;
    if (c->role == AccessibleRole::TreeItem) return NSAccessibilityOutlineRowSubrole;
    if (c->role == AccessibleRole::ListItem) return NSAccessibilityTableRowSubrole;
    if (c->role == AccessibleRole::Button && c->checked) return NSAccessibilityToggleSubrole;
    if (@available(macOS 10.13, *)) {
        if (c->role == AccessibleRole::Tab) return NSAccessibilityTabButtonSubrole;
    }
    return nil;
}
- (NSString*)accessibilityRoleDescription {
    return NSAccessibilityRoleDescription(self.accessibilityRole, self.accessibilitySubrole);
}
- (NSString*)accessibilityIdentifier {
    const auto* c = current(self);
    return c ? string(c->id) : nil;
}
- (NSString*)accessibilityLabel {
    const auto* c = current(self);
    return c && !c->name.empty() ? string(c->name) : nil;
}
- (NSString*)accessibilityTitle { return self.accessibilityLabel; }
- (NSString*)accessibilityHelp {
    const auto* c = current(self);
    return c && !c->help.empty() ? string(c->help) : nil;
}
- (BOOL)isAccessibilityEnabled {
    const auto* c = current(self);
    return c && c->enabled;
}
- (BOOL)isAccessibilityModal {
    RVWorkbenchAX* owner = _owner;
    return owner && owner->_frame.modal && _parent == owner->_view;
}
- (BOOL)isAccessibilityFocused {
    RVWorkbenchAX* owner = _owner;
    return owner && owner->_focus == self && foreground(owner);
}
- (void)setAccessibilityFocused:(BOOL)focused {
    if (!focused || !enqueue(self, AccessibleAction::Focus)) return;
    RVWorkbenchAX* owner = _owner;
    NSView* view = owner->_view;
    [view.window makeKeyWindow];
    [view.window makeFirstResponder:view];
}
- (id)accessibilityValue {
    const auto* c = current(self);
    if (!c) return nil;
    if (c->range) return @(c->range->value);
    if (c->checked) return @(*c->checked);
    if (c->role == AccessibleRole::TabList) return self.accessibilitySelectedChildren.firstObject;
    if (c->role == AccessibleRole::Edit || !c->value.empty()) return string(c->value);
    if (c->role == AccessibleRole::Text || (c->role == AccessibleRole::Status && !_children.count)) return string(c->name);
    if (c->selected && !row(c->role)) return @(*c->selected);
    return nil;
}
- (id)accessibilityMinValue {
    const auto* c = current(self);
    return c && c->range ? @0 : nil;
}
- (id)accessibilityMaxValue {
    const auto* c = current(self);
    return c && c->range ? @(c->range->maximum) : nil;
}
- (void)setAccessibilityValue:(id)value {
    const auto* c = current(self);
    if (!c || !c->enabled) return;
    if (c->role == AccessibleRole::TabList && [value isKindOfClass:RVWorkbenchAXElement.class]) {
        select_children(self, @[value]);
    } else if (toggle(*c) && [value isKindOfClass:NSNumber.class]) {
        if ([value isEqualToNumber:@0] || [value isEqualToNumber:@1])
            enqueue(self, AccessibleAction::Toggle, {}, bool([value boolValue]));
    } else if (allowed(self, AccessibleAction::SetValue) && [value isKindOfClass:NSString.class]) {
        NSString* text = value;
        if (text.length > std::min(c->edit_bytes.value_or(383), edit_limit)) return;
        const auto size = [text lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
        if (size > std::min(c->edit_bytes.value_or(edit_limit), edit_limit)) return;
        std::string utf8(size, '\0');
        if ([text getCString:utf8.data() maxLength:size + 1 encoding:NSUTF8StringEncoding])
            enqueue(self, AccessibleAction::SetValue, std::move(utf8));
    }
}
- (NSInteger)accessibilityNumberOfCharacters {
    const auto* c = current(self);
    return c && c->role == AccessibleRole::Edit ? string(c->value).length : 0;
}
- (NSString*)accessibilityStringForRange:(NSRange)range {
    const auto* c = current(self);
    if (!c || c->role != AccessibleRole::Edit) return nil;
    NSString* text = string(c->value);
    if (range.location > text.length || range.length > text.length - range.location) return nil;
    return [text substringWithRange:range];
}
- (NSAttributedString*)accessibilityAttributedStringForRange:(NSRange)range {
    NSString* text = [self accessibilityStringForRange:range];
    return text ? [[NSAttributedString alloc] initWithString:text] : nil;
}
- (BOOL)isAccessibilitySelected {
    const auto* c = current(self);
    return c && c->selected.value_or(false);
}
- (void)setAccessibilitySelected:(BOOL)selected {
    const auto* c = current(self);
    if (!c || !selectable(*c) || *c->selected == bool(selected)) return;
    if (multiple(self)) enqueue(self, selected ? AccessibleAction::AddSelection : AccessibleAction::RemoveSelection);
    else if (selected) enqueue(self, AccessibleAction::Select);
}
- (NSArray*)accessibilitySelectedChildren { return children(_children, false, true, false); }
- (void)setAccessibilitySelectedChildren:(NSArray*)items { select_children(self, items); }
- (NSArray*)accessibilityTabs { return children(_children, false, false, false, true); }
- (NSInteger)accessibilityRowCount { return _rows; }
- (NSInteger)accessibilityIndex { return _row; }
- (NSArray*)accessibilityRows { return children(_children, true, false, false); }
- (NSArray*)accessibilityVisibleRows { return children(_children, true, false, true); }
- (NSArray*)accessibilitySelectedRows { return children(_children, true, true, false); }
- (void)setAccessibilitySelectedRows:(NSArray*)items { select_children(self, items); }
- (NSInteger)accessibilityDisclosureLevel {
    const auto* c = current(self);
    return c && c->level ? std::max(1, *c->level) - 1 : 0;
}
- (BOOL)isAccessibilityExpanded {
    const auto* c = current(self);
    return c && c->expanded.value_or(false);
}
- (void)setAccessibilityExpanded:(BOOL)expanded {
    enqueue(self, expanded ? AccessibleAction::Expand : AccessibleAction::Collapse);
}
- (BOOL)isAccessibilityDisclosed { return self.isAccessibilityExpanded; }
- (void)setAccessibilityDisclosed:(BOOL)disclosed { [self setAccessibilityExpanded:disclosed]; }
- (BOOL)accessibilityPerformPress {
    const auto* c = current(self);
    if (!c || !c->enabled) return NO;
    if (c->role == AccessibleRole::Tab && c->selected.value_or(false)) return YES;
    const auto action = press(*c);
    return action && enqueue(self, *action);
}
- (BOOL)accessibilityPerformPick {
    const auto* c = current(self);
    if (!c || !c->enabled) return NO;
    if (c->role == AccessibleRole::MenuItem) return enqueue(self, AccessibleAction::Invoke);
    return selectable(*c) && ((*c->selected && !multiple(self)) || enqueue(self, AccessibleAction::Select));
}
- (BOOL)accessibilityPerformShowMenu {
    const auto* c = current(self);
    return c && c->role == AccessibleRole::MenuItem && c->expanded && !*c->expanded && enqueue(self, AccessibleAction::Invoke);
}
- (BOOL)isAccessibilitySelectorAllowed:(SEL)selector {
    const auto* c = current(self);
    if (!c) return NO;
    if (selector == @selector(setAccessibilityFocused:)) return c->enabled && c->focusable;
    if (selector == @selector(accessibilityPerformPress)) return c->enabled && press(*c).has_value();
    if (selector == @selector(accessibilityPerformPick))
        return c->enabled && (selectable(*c) || (c->role == AccessibleRole::MenuItem && c->invokable));
    if (selector == @selector(accessibilityPerformShowMenu))
        return c->enabled && c->invokable && c->role == AccessibleRole::MenuItem && c->expanded && !*c->expanded;
    if (selector == @selector(setAccessibilityValue:))
        return allowed(self, AccessibleAction::SetValue) || allowed(self, AccessibleAction::Toggle) ||
            (c->role == AccessibleRole::TabList && selection_container(self));
    if (selector == @selector(accessibilityNumberOfCharacters) || selector == @selector(accessibilityStringForRange:) ||
            selector == @selector(accessibilityAttributedStringForRange:)) return c->role == AccessibleRole::Edit;
    if (selector == @selector(isAccessibilitySelected)) return c->selected.has_value();
    if (selector == @selector(setAccessibilitySelected:)) return c->enabled && selectable(*c);
    if (selector == @selector(accessibilitySelectedChildren)) return list(c->role) || c->role == AccessibleRole::TabList;
    if (selector == @selector(setAccessibilitySelectedChildren:)) return selection_container(self);
    if (selector == @selector(accessibilityTabs)) return c->role == AccessibleRole::TabList;
    if (selector == @selector(accessibilityRowCount) || selector == @selector(accessibilityRows) ||
            selector == @selector(accessibilityVisibleRows) || selector == @selector(accessibilitySelectedRows)) return list(c->role);
    if (selector == @selector(setAccessibilitySelectedRows:)) return list(c->role) && selection_container(self);
    if (selector == @selector(accessibilityIndex)) return row(c->role);
    if (selector == @selector(accessibilityDisclosureLevel)) return c->level.has_value();
    if (selector == @selector(isAccessibilityDisclosed)) return c->role == AccessibleRole::TreeItem && c->expanded.has_value();
    if (selector == @selector(isAccessibilityExpanded)) return c->expanded.has_value();
    if (selector == @selector(setAccessibilityExpanded:) || selector == @selector(setAccessibilityDisclosed:))
        return (selector == @selector(setAccessibilityExpanded:) || c->role == AccessibleRole::TreeItem) &&
            c->enabled && c->expanded && (!*c->expanded || c->can_collapse);
    return [super isAccessibilitySelectorAllowed:selector];
}

@end

namespace {

RVWorkbenchAX* observe(NSView* view) {
    RVWorkbenchAX* owner = objc_getAssociatedObject(view, &bridge_key);
    if (![owner attached]) return nil;
    if (!owner->_observed) {
        owner->_observed = true;
        glfwPostEmptyEvent();
    }
    return owner;
}

}

// GLFW must keep its content view as the OpenGL surface and first responder.
// Override only AX queries on that instance, never the shared GLFW view class.
@interface RVWorkbenchAXView : NSView
@end

@implementation RVWorkbenchAXView

- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityGroupRole; }
- (NSArray*)accessibilityChildren {
    RVWorkbenchAX* owner = observe(self);
    return owner ? owner->_roots : nil;
}
- (NSArray*)accessibilityChildrenInNavigationOrder { return self.accessibilityChildren; }
- (NSArray*)accessibilityVisibleChildren { return children(self.accessibilityChildren, false, false, true); }
- (id)accessibilityFocusedUIElement {
    RVWorkbenchAX* owner = observe(self);
    return owner && owner->_focus && foreground(owner) ? (id)owner->_focus : self;
}
- (id)accessibilityApplicationFocusedUIElement { return self.accessibilityFocusedUIElement; }
- (BOOL)isAccessibilityFocused {
    RVWorkbenchAX* owner = observe(self);
    return owner && !owner->_focus && foreground(owner);
}
- (id)accessibilityHitTest:(NSPoint)point {
    RVWorkbenchAX* owner = observe(self);
    if (!owner || !self.window.isVisible || self.window.isMiniaturized) return nil;
    const NSPoint local = [self convertPoint:[self.window convertPointFromScreen:point] fromView:nil];
    if (!NSPointInRect(local, self.visibleRect)) return nil;
    for (RVWorkbenchAXElement* node in owner->_nodes.reverseObjectEnumerator) {
        if (NSPointInRect(local, local_rect(owner, owner->_frame.controls[node->_index]))) return node;
    }
    return self;
}

@end

namespace {

Class accessibility_class(Class base) {
    const auto name = std::string("RVWorkbenchAX_") + class_getName(base);
    if (Class existing = objc_lookUpClass(name.c_str())) return existing;
    Class subclass = objc_allocateClassPair(base, name.c_str(), 0);
    for (SEL selector : {@selector(isAccessibilityElement), @selector(accessibilityRole), @selector(accessibilityChildren),
            @selector(accessibilityChildrenInNavigationOrder), @selector(accessibilityVisibleChildren),
            @selector(accessibilityFocusedUIElement), @selector(accessibilityApplicationFocusedUIElement),
            @selector(isAccessibilityFocused), @selector(accessibilityHitTest:)}) {
        Method method = class_getInstanceMethod(RVWorkbenchAXView.class, selector);
        class_addMethod(subclass, selector, method_getImplementation(method), method_getTypeEncoding(method));
    }
    objc_registerClassPair(subclass);
    return subclass;
}

void destroy_removed(NSArray<RVWorkbenchAXElement*>* previous) {
    for (RVWorkbenchAXElement* node in previous) {
        if (node->_owner) continue;
        node->_parent = nil;
        node->_children = nil;
        NSAccessibilityPostNotification(node, NSAccessibilityUIElementDestroyedNotification);
    }
}

}

@implementation RVWorkbenchAX

- (BOOL)attached {
    NSView* view = _view;
    NSWindow* window = _window;
    return view && view.window == window && window.contentView == view;
}
- (void)windowWillClose:(NSNotification*)notification { [self disconnect]; }
- (void)disconnect {
    [[NSNotificationCenter defaultCenter] removeObserver:self];
    NSView* view = _view;
    _window = nil;
    _view = nil;
    if (view && objc_getAssociatedObject(view, &bridge_key) == self) {
        if (object_getClass(view) == _installed) object_setClass(view, _original);
        objc_setAssociatedObject(view, &bridge_key, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    _pending.clear();
    _focus = nil;
    _roots = nil;
    for (RVWorkbenchAXElement* node in _nodes) node->_owner = nil;
    destroy_removed(_nodes);
    _nodes = nil;
    _frame = {};
}

@end

namespace {

bool same_structure(const AccessibilityFrame& before, const AccessibilityFrame& after) {
    return before.modal == after.modal && before.controls.size() == after.controls.size() &&
        std::equal(before.controls.begin(), before.controls.end(), after.controls.begin(),
            [](const auto& a, const auto& b) { return a.id == b.id && same_kind(a, b); });
}

NSArray<RVWorkbenchAXElement*>* rebuild(RVWorkbenchAX* owner, AccessibilityFrame& next) {
    NSArray<RVWorkbenchAXElement*>* previous = owner->_nodes;
    const auto& before = owner->_frame;
    const bool same_scope = before.modal == next.modal && (!next.modal || (!before.controls.empty() &&
        !next.controls.empty() && before.controls.front().id == next.controls.front().id));
    std::unordered_map<std::string_view, RVWorkbenchAXElement*> old, mounted;
    if (same_scope) old.reserve(previous.count);
    for (RVWorkbenchAXElement* node in previous) {
        if (same_scope) old.emplace(before.controls[node->_index].id, node);
        node->_owner = nil;
        node->_children = nil;
    }
    owner->_roots = [NSMutableArray array];
    owner->_nodes = [NSMutableArray arrayWithCapacity:next.controls.size()];
    mounted.reserve(next.controls.size());
    for (auto& input : next.controls) {
        if (input.id.empty() || mounted.count(input.id)) continue;
        const auto index = owner->_nodes.count;
        auto& c = next.controls[index];
        if (&input != &c) c = std::move(input);
        const auto at = mounted.find(c.parent);
        RVWorkbenchAXElement* parent = at == mounted.end() ? nil : at->second;
        id container = parent ? (id)parent : owner->_view;
        const auto found = old.find(c.id);
        RVWorkbenchAXElement* node = found == old.end() ? nil : found->second;
        // A replaced ancestor also retires its descendants, even if a new
        // dialog immediately publishes controls with identical IDs.
        if (!node || node->_parent != container || !same_kind(before.controls[node->_index], c)) {
            node = [RVWorkbenchAXElement new];
            node->_previous = none;
        } else node->_previous = node->_index;
        node->_owner = owner;
        node->_index = index;
        node->_parent = container;
        node->_previousRows = node->_rows;
        node->_rows = 0;
        if (parent) {
            if (!parent->_children) parent->_children = [NSMutableArray array];
            [parent->_children addObject:node];
            if (row(c.role)) node->_row = parent->_rows++;
        } else [owner->_roots addObject:node];
        mounted.emplace(c.id, node);
        [owner->_nodes addObject:node];
    }
    next.controls.erase(next.controls.begin() + owner->_nodes.count, next.controls.end());
    for (RVWorkbenchAXElement* node in previous) {
        if (node->_owner || !before.controls[node->_index].selected.value_or(false)) continue;
        id parent = node->_parent;
        if ([parent isKindOfClass:RVWorkbenchAXElement.class]) ((RVWorkbenchAXElement*)parent)->_selectionChanged = true;
    }
    return previous;
}

void announce(const AccessibleControl& c) {
    NSString* message = string(c.name);
    if (c.range && c.range->maximum > 0) {
        NSString* percent = [NSNumberFormatter localizedStringFromNumber:@(c.range->value / c.range->maximum)
            numberStyle:NSNumberFormatterPercentStyle];
        message = message.length ? [message stringByAppendingFormat:@": %@", percent] : percent;
    } else if (!c.value.empty() && c.value != c.name) {
        NSString* value = string(c.value);
        message = message.length ? [message stringByAppendingFormat:@": %@", value] : value;
    }
    if (message.length) NSAccessibilityPostNotificationWithUserInfo(NSApp, NSAccessibilityAnnouncementRequestedNotification,
        @{NSAccessibilityAnnouncementKey: message, NSAccessibilityPriorityKey: @(NSAccessibilityPriorityLow)});
}

void publish(RVWorkbenchAX* owner, AccessibilityFrame next, int width, int height) {
    const bool changed = !same_structure(owner->_frame, next);
    NSArray<RVWorkbenchAXElement*>* previous = changed ? rebuild(owner, next) : nil;
    const auto before = std::move(owner->_frame);
    owner->_frame = std::move(next);
    const auto& frame = owner->_frame;
    owner->_width = std::max(width, 1);
    owner->_height = std::max(height, 1);
    RVWorkbenchAXElement* old_focus = owner->_focus;
    owner->_focus = nil;
    const bool active = foreground(owner);
    for (RVWorkbenchAXElement* node in owner->_nodes) {
        const auto& c = frame.controls[node->_index];
        if (c.id == frame.focused) owner->_focus = node;
        const auto old = changed ? node->_previous : node->_index;
        if (c.selected.value_or(false) != (old != none && before.controls[old].selected.value_or(false))) {
            id parent = node->_parent;
            if ([parent isKindOfClass:RVWorkbenchAXElement.class]) ((RVWorkbenchAXElement*)parent)->_selectionChanged = true;
        }
    }
    if (!owner->_focus && frame.modal) owner->_focus = owner->_roots.firstObject;
    destroy_removed(previous);
    NSMutableArray* layout = nil;
    NSView* view = owner->_view;
    for (RVWorkbenchAXElement* node in owner->_nodes) {
        const auto& c = frame.controls[node->_index];
        const auto old = changed ? node->_previous : node->_index;
        const auto* prior = old == none ? nullptr : &before.controls[old];
        const bool title = !prior || c.name != prior->name;
        const bool range = !prior || bool(c.range) != bool(prior->range) || (c.range &&
            (c.range->value != prior->range->value || c.range->maximum != prior->range->maximum));
        if (!prior || c.enabled != prior->enabled || c.help != prior->help || c.read_only != prior->read_only ||
                c.bounds.x != prior->bounds.x || c.bounds.y != prior->bounds.y ||
                c.bounds.width != prior->bounds.width || c.bounds.height != prior->bounds.height) {
            if (!layout) layout = [NSMutableArray array];
            [layout addObject:node];
        }
        if (!prior && c.role == AccessibleRole::Dialog) NSAccessibilityPostNotification(node, NSAccessibilitySheetCreatedNotification);
        if (prior && title) NSAccessibilityPostNotification(node, NSAccessibilityTitleChangedNotification);
        if (prior && (range || c.value != prior->value || c.checked != prior->checked || c.selected != prior->selected ||
                c.expanded != prior->expanded || (title && (c.role == AccessibleRole::Status || c.role == AccessibleRole::Text))))
            NSAccessibilityPostNotification(node, NSAccessibilityValueChangedNotification);
        if (prior && c.role == AccessibleRole::TreeItem && c.expanded && c.expanded != prior->expanded)
            NSAccessibilityPostNotification(node, *c.expanded ? NSAccessibilityRowExpandedNotification : NSAccessibilityRowCollapsedNotification);
        if (changed && list(c.role) && node->_rows != node->_previousRows)
            NSAccessibilityPostNotification(node, NSAccessibilityRowCountChangedNotification);
        if (node->_selectionChanged) {
            node->_selectionChanged = false;
            NSAccessibilityPostNotification(node, NSAccessibilitySelectedChildrenChangedNotification);
            if (list(c.role)) NSAccessibilityPostNotification(node, NSAccessibilitySelectedRowsChangedNotification);
            if (c.role == AccessibleRole::TabList) NSAccessibilityPostNotification(node, NSAccessibilityValueChangedNotification);
        }
        if (active && c.live && (!prior || !prior->live || title || range || c.value != prior->value)) announce(c);
    }
    if (changed || layout) {
        if (!layout) layout = [NSMutableArray array];
        if (changed) [layout addObject:view];
        NSAccessibilityPostNotificationWithUserInfo(view, NSAccessibilityLayoutChangedNotification, @{NSAccessibilityUIElementsKey: layout});
    }
    if (active && (!owner->_foreground || old_focus != owner->_focus || before.modal != frame.modal))
        NSAccessibilityPostNotification(owner->_focus ? (id)owner->_focus : view, NSAccessibilityFocusedUIElementChangedNotification);
    owner->_foreground = active;
}

}

namespace rmlui_visual {

struct WindowAccessibility::Impl {
    RVWorkbenchAX* owner = [RVWorkbenchAX new];

    explicit Impl(NSWindow* window) {
        NSView* view = window.contentView;
        if (!view || objc_getAssociatedObject(view, &bridge_key)) return;
        owner->_original = object_getClass(view);
        owner->_installed = accessibility_class(owner->_original);
        owner->_window = window;
        owner->_view = view;
        if (@available(macOS 10.13, *)) owner->_observed = NSWorkspace.sharedWorkspace.isVoiceOverEnabled;
        objc_setAssociatedObject(view, &bridge_key, owner, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        object_setClass(view, owner->_installed);
        [[NSNotificationCenter defaultCenter] addObserver:owner selector:@selector(windowWillClose:)
            name:NSWindowWillCloseNotification object:window];
    }
    ~Impl() { @autoreleasepool { [owner disconnect]; } }
};

WindowAccessibility::WindowAccessibility(GLFWwindow* window) {
    @autoreleasepool { impl_ = std::make_unique<Impl>(glfwGetCocoaWindow(window)); }
}
WindowAccessibility::~WindowAccessibility() = default;
bool WindowAccessibility::observed() const { return impl_->owner->_observed && [impl_->owner attached]; }
void WindowAccessibility::publish(AccessibilityFrame frame, int width, int height) {
    if (!observed()) return;
    @autoreleasepool { ::publish(impl_->owner, std::move(frame), width, height); }
}
std::vector<AccessibilityRequest> WindowAccessibility::take_requests() {
    std::vector<AccessibilityRequest> result;
    auto& pending = impl_->owner->_pending;
    result.reserve(pending.size());
    for (auto& item : pending) {
        if (valid(item)) result.push_back({item.action, current(item.target)->id, std::move(item.value)});
    }
    pending.clear();
    return result;
}

}
