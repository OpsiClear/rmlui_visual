#include "window_accessibility.hpp"

#ifdef _WIN32

#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <uiautomation.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <mutex>
#include <new>
#include <unordered_map>

namespace rmlui_visual {
namespace {

using Id = std::uint64_t;
constexpr std::size_t none = static_cast<std::size_t>(-1);

struct Entry {
    AccessibleControl control;
    Id token;
    std::size_t parent = none, first = none, last = none, next = none, previous = none;
};

struct Snapshot {
    std::vector<Entry> entries;
    std::unordered_map<std::string, std::size_t> ids;
    std::unordered_map<Id, std::size_t> tokens;
    std::size_t focused = 0;
    int width = 1, height = 1;
};

struct Pending {
    Id token;
    AccessibleAction action;
    std::string value;
};

struct State {
    std::atomic<HWND> window;
    std::atomic_bool observed{false};
    std::mutex mutex;
    std::shared_ptr<const Snapshot> snapshot;
    std::vector<Pending> requests;

    explicit State(HWND window) : window(window) {
        auto first = std::make_shared<Snapshot>();
        first->entries.push_back({{"", "", "", AccessibleRole::Viewer, {}}, 0});
        first->tokens.emplace(0, 0);
        snapshot = std::move(first);
    }

    std::shared_ptr<const Snapshot> read() {
        const std::lock_guard<std::mutex> lock(mutex);
        return snapshot;
    }
};

int control_type(AccessibleRole role) {
    switch (role) {
    case AccessibleRole::Toolbar: return UIA_ToolBarControlTypeId;
    case AccessibleRole::TabList: return UIA_TabControlTypeId;
    case AccessibleRole::Tab: return UIA_TabItemControlTypeId;
    case AccessibleRole::Button: return UIA_ButtonControlTypeId;
    case AccessibleRole::Edit: return UIA_EditControlTypeId;
    case AccessibleRole::List: return UIA_ListControlTypeId;
    case AccessibleRole::ListItem: return UIA_ListItemControlTypeId;
    case AccessibleRole::Tree: return UIA_TreeControlTypeId;
    case AccessibleRole::TreeItem: return UIA_TreeItemControlTypeId;
    case AccessibleRole::Text: return UIA_TextControlTypeId;
    case AccessibleRole::Status: return UIA_StatusBarControlTypeId;
    case AccessibleRole::Dialog: return UIA_PaneControlTypeId;
    case AccessibleRole::Viewer: return UIA_PaneControlTypeId;
    case AccessibleRole::Menu: return UIA_MenuControlTypeId;
    case AccessibleRole::MenuItem: return UIA_MenuItemControlTypeId;
    case AccessibleRole::ProgressBar: return UIA_ProgressBarControlTypeId;
    case AccessibleRole::CheckBox: return UIA_CheckBoxControlTypeId;
    case AccessibleRole::MenuBar: return UIA_MenuBarControlTypeId;
    case AccessibleRole::Group: return UIA_GroupControlTypeId;
    }
    return UIA_GroupControlTypeId;
}

bool selection_container(AccessibleRole role) {
    return role == AccessibleRole::List || role == AccessibleRole::Tree || role == AccessibleRole::TabList;
}

HRESULT copy_string(const std::string& value, BSTR* result) {
    const auto size = static_cast<int>(value.size());
    const int characters = MultiByteToWideChar(CP_UTF8, 0, value.data(), size, nullptr, 0);
    *result = SysAllocStringLen(nullptr, static_cast<UINT>(characters));
    if (!*result) return E_OUTOFMEMORY;
    if (characters) MultiByteToWideChar(CP_UTF8, 0, value.data(), size, *result, characters);
    return S_OK;
}

UiaRect screen_rect(HWND window, const Snapshot& frame, std::size_t index) {
    RECT client{};
    POINT origin{};
    if (!window || IsIconic(window) || !GetClientRect(window, &client) || !ClientToScreen(window, &origin)) return {};
    if (index == 0) return {double(origin.x), double(origin.y), double(client.right), double(client.bottom)};
    const auto& rect = frame.entries[index].control.bounds;
    const double sx = double(client.right) / frame.width;
    const double sy = double(client.bottom) / frame.height;
    return {origin.x + rect.x * sx, origin.y + rect.y * sy, rect.width * sx, rect.height * sy};
}

// COM callers read immutable frame data. Commands cross back to the render
// thread by token, so a provider retained by a client cannot target a new row.
class Provider final : public IRawElementProviderSimple, public IRawElementProviderFragment,
        public IRawElementProviderFragmentRoot, public IInvokeProvider, public IValueProvider,
        public ISelectionProvider, public ISelectionItemProvider, public IExpandCollapseProvider,
        public IRangeValueProvider, public IToggleProvider {
    std::atomic<ULONG> references_{1};
    std::shared_ptr<State> state_;
    Id token_;

    std::size_t index(const Snapshot& frame) const {
        const auto at = frame.tokens.find(token_);
        return at == frame.tokens.end() || !state_->window ? none : at->second;
    }

    template<class Interface>
    HRESULT related(const Snapshot& frame, std::size_t at, Interface** result) {
        *result = nullptr;
        if (at == none) return S_OK;
        auto* provider = new (std::nothrow) Provider(state_, frame.entries[at].token);
        if (!provider) return E_OUTOFMEMORY;
        *result = static_cast<Interface*>(provider);
        return S_OK;
    }

    HRESULT request(AccessibleAction action, std::string value = {}) {
        const auto window = state_->window.load();
        const std::lock_guard<std::mutex> lock(state_->mutex);
        const auto& frame = *state_->snapshot;
        const auto at = index(frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& entry = frame.entries[at];
        const auto& control = entry.control;
        if (!control.enabled) return UIA_E_ELEMENTNOTENABLED;
        const bool multiple = entry.parent != none && frame.entries[entry.parent].control.multiple;
        switch (action) {
        case AccessibleAction::Focus: if (!control.focusable && at) return UIA_E_INVALIDOPERATION; break;
        case AccessibleAction::Invoke: if (!control.invokable) return UIA_E_INVALIDOPERATION; break;
        case AccessibleAction::Select:
            if (!control.selected) return UIA_E_INVALIDOPERATION;
            // Invoking the current activity can hide it; selecting its tab is idempotent.
            if (control.role == AccessibleRole::Tab && *control.selected) return S_OK;
            break;
        case AccessibleAction::AddSelection:
        case AccessibleAction::RemoveSelection:
            if (!control.selected) return UIA_E_INVALIDOPERATION;
            if (*control.selected == (action == AccessibleAction::AddSelection)) return S_OK;
            if (!multiple) return UIA_E_INVALIDOPERATION;
            break;
        case AccessibleAction::Expand:
        case AccessibleAction::Collapse:
            if (!control.expanded) return UIA_E_INVALIDOPERATION;
            if (*control.expanded == (action == AccessibleAction::Expand)) return S_OK;
            if (action == AccessibleAction::Collapse && !control.can_collapse) return UIA_E_INVALIDOPERATION;
            break;
        case AccessibleAction::Toggle: if (!control.checked) return UIA_E_INVALIDOPERATION; break;
        case AccessibleAction::SetValue:
            if (control.role != AccessibleRole::Edit || control.read_only) return UIA_E_INVALIDOPERATION;
            if ((control.edit_bytes && value.size() > *control.edit_bytes) ||
                    (!control.multiline && value.find_first_of("\r\n\t") != std::string::npos))
                return E_INVALIDARG;
            break;
        }
        if (state_->requests.size() >= 64) return HRESULT_FROM_WIN32(ERROR_BUSY);
        try { state_->requests.push_back({token_, action, std::move(value)}); }
        catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
        PostMessageW(window, WM_NULL, 0, 0);
        return S_OK;
    }

public:
    Provider(std::shared_ptr<State> state, Id token) : state_(std::move(state)), token_(token) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (iid == IID_IUnknown || iid == __uuidof(IRawElementProviderSimple))
            *result = static_cast<IRawElementProviderSimple*>(this);
        else if (iid == __uuidof(IRawElementProviderFragment)) *result = static_cast<IRawElementProviderFragment*>(this);
        else if (iid == __uuidof(IRawElementProviderFragmentRoot) && !token_) *result = static_cast<IRawElementProviderFragmentRoot*>(this);
        else if (iid == __uuidof(IInvokeProvider)) *result = static_cast<IInvokeProvider*>(this);
        else if (iid == __uuidof(IValueProvider)) *result = static_cast<IValueProvider*>(this);
        else if (iid == __uuidof(IRangeValueProvider)) *result = static_cast<IRangeValueProvider*>(this);
        else if (iid == __uuidof(IToggleProvider)) *result = static_cast<IToggleProvider*>(this);
        else if (iid == __uuidof(ISelectionProvider)) *result = static_cast<ISelectionProvider*>(this);
        else if (iid == __uuidof(ISelectionItemProvider)) *result = static_cast<ISelectionItemProvider*>(this);
        else if (iid == __uuidof(IExpandCollapseProvider)) *result = static_cast<IExpandCollapseProvider*>(this);
        if (!*result) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto remaining = --references_;
        if (!remaining) delete this;
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* result) override {
        *result = ProviderOptions_ServerSideProvider;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** result) override {
        *result = nullptr;
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& c = frame->entries[at].control;
        if (pattern == UIA_InvokePatternId && c.invokable) *result = static_cast<IInvokeProvider*>(this);
        if (pattern == UIA_ValuePatternId && c.role == AccessibleRole::Edit) *result = static_cast<IValueProvider*>(this);
        if (pattern == UIA_RangeValuePatternId && c.range) *result = static_cast<IRangeValueProvider*>(this);
        if (pattern == UIA_TogglePatternId && c.checked) *result = static_cast<IToggleProvider*>(this);
        if (pattern == UIA_SelectionPatternId && selection_container(c.role)) *result = static_cast<ISelectionProvider*>(this);
        if (pattern == UIA_SelectionItemPatternId && c.selected) *result = static_cast<ISelectionItemProvider*>(this);
        if (pattern == UIA_ExpandCollapsePatternId && c.expanded) *result = static_cast<IExpandCollapseProvider*>(this);
        if (*result) AddRef();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT* value) override {
        VariantInit(value);
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& c = frame->entries[at].control;
        const auto boolean = [&](bool flag) { value->vt = VT_BOOL; value->boolVal = flag ? VARIANT_TRUE : VARIANT_FALSE; };
        const auto integer = [&](LONG n) { value->vt = VT_I4; value->lVal = n; };
        const auto string = [&](const std::string& s) { value->vt = VT_BSTR; return copy_string(s, &value->bstrVal); };
        switch (property) {
        case UIA_NamePropertyId: if (token_) return string(c.name); break;
        case UIA_AutomationIdPropertyId: if (token_) return string(c.id); break;
        case UIA_HelpTextPropertyId: if (token_) return string(c.help); break;
        case UIA_ControlTypePropertyId: if (token_) integer(control_type(c.role)); break;
        case UIA_IsControlElementPropertyId:
        case UIA_IsContentElementPropertyId: boolean(true); break;
        case UIA_IsEnabledPropertyId: boolean(c.enabled); break;
        case UIA_IsKeyboardFocusablePropertyId: boolean(!token_ || c.focusable); break;
        case UIA_HasKeyboardFocusPropertyId: boolean(at == frame->focused && GetForegroundWindow() == state_->window); break;
        case UIA_IsOffscreenPropertyId: {
            const auto bounds = screen_rect(state_->window, *frame, at);
            boolean(bounds.width <= 0 || bounds.height <= 0);
            break;
        }
        case UIA_LiveSettingPropertyId: integer(c.live ? 1 : 0); break; // Polite or Off
        case UIA_LevelPropertyId: if (c.level) integer(*c.level); break;
        case UIA_IsDialogPropertyId: if (c.role == AccessibleRole::Dialog) boolean(true); break;
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** result) override {
        *result = nullptr;
        const auto window = state_->window.load();
        if (!window) return UIA_E_ELEMENTNOTAVAILABLE;
        return token_ ? S_OK : UiaHostProviderFromHwnd(window, result);
    }

    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction, IRawElementProviderFragment** result) override {
        *result = nullptr;
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& entry = frame->entries[at];
        switch (direction) {
        case NavigateDirection_Parent: return related(*frame, entry.parent, result);
        case NavigateDirection_NextSibling: return related(*frame, entry.next, result);
        case NavigateDirection_PreviousSibling: return related(*frame, entry.previous, result);
        case NavigateDirection_FirstChild: return related(*frame, entry.first, result);
        case NavigateDirection_LastChild: return related(*frame, entry.last, result);
        }
        return E_INVALIDARG;
    }

    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** result) override {
        *result = nullptr;
        if (index(*state_->read()) == none) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!token_) return S_OK;
        auto* array = SafeArrayCreateVector(VT_I4, 0, 3);
        if (!array) return E_OUTOFMEMORY;
        LONG parts[]{UiaAppendRuntimeId, static_cast<LONG>(token_), static_cast<LONG>(token_ >> 32)};
        for (LONG n = 0; n < 3; ++n) SafeArrayPutElement(array, &n, &parts[n]);
        *result = array;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* result) override {
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        *result = screen_rect(state_->window, *frame, at);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** result) override { *result = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetFocus() override { return request(AccessibleAction::Focus); }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** result) override {
        return related(*state_->read(), state_->window ? 0 : none, result);
    }
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** result) override {
        const auto frame = state_->read();
        return related(*frame, state_->window && frame->focused ? frame->focused : none, result);
    }
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** result) override {
        const auto frame = state_->read();
        const auto window = state_->window.load();
        for (auto at = frame->entries.size(); at-- > 0;) {
            const auto box = screen_rect(window, *frame, at);
            if (x >= box.left && y >= box.top && x < box.left + box.width && y < box.top + box.height)
                return related(*frame, at, result);
        }
        *result = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Invoke() override { return request(AccessibleAction::Invoke); }
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR text) override {
        if (!text) return E_POINTER;
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& control = frame->entries[at].control;
        const auto limit = std::min<std::size_t>(control.edit_bytes.value_or(383), 1024 * 1024);
        std::size_t characters = 0;
        while (characters <= limit && text[characters]) ++characters;
        if (characters > limit) return E_INVALIDARG;
        const int length = static_cast<int>(characters);
        const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, length, nullptr, 0, nullptr, nullptr);
        if ((length && !size) || (control.edit_bytes && static_cast<std::size_t>(size) > limit)) return E_INVALIDARG;
        try {
            std::string value(size, '\0');
            if (length) WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, length, value.data(), size, nullptr, nullptr);
            return request(AccessibleAction::SetValue, std::move(value));
        } catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
    }
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* result) override {
        const auto frame = state_->read();
        const auto at = index(*frame);
        return at == none ? UIA_E_ELEMENTNOTAVAILABLE : copy_string(frame->entries[at].control.value, result);
    }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* result) override {
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& control = frame->entries[at].control;
        *result = !control.enabled || control.read_only || control.range.has_value();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetValue(double) override { return UIA_E_INVALIDOPERATION; }

    HRESULT range_value(double* result, double AccessibleRange::* member) {
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& range = frame->entries[at].control.range;
        if (!range) return UIA_E_INVALIDOPERATION;
        *result = member ? (*range).*member : 0.0;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_Value(double* result) override { return range_value(result, &AccessibleRange::value); }
    HRESULT STDMETHODCALLTYPE get_Maximum(double* result) override { return range_value(result, &AccessibleRange::maximum); }
    HRESULT STDMETHODCALLTYPE get_Minimum(double* result) override { return range_value(result, nullptr); }
    HRESULT STDMETHODCALLTYPE get_LargeChange(double* result) override { return range_value(result, nullptr); }
    HRESULT STDMETHODCALLTYPE get_SmallChange(double* result) override { return range_value(result, nullptr); }

    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** result) override {
        *result = nullptr;
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        ULONG count = 0;
        const auto first = frame->entries[at].first;
        for (auto i = first; i != none; i = frame->entries[i].next)
            if (frame->entries[i].control.selected.value_or(false)) ++count;
        auto* selected = SafeArrayCreateVector(VT_UNKNOWN, 0, count);
        if (!selected) return E_OUTOFMEMORY;
        LONG position = 0;
        for (auto i = first; i != none; i = frame->entries[i].next) {
            if (!frame->entries[i].control.selected.value_or(false)) continue;
            IRawElementProviderSimple* item = nullptr;
            auto hr = related(*frame, i, &item);
            if (SUCCEEDED(hr)) {
                hr = SafeArrayPutElement(selected, &position, item);
                item->Release();
            }
            if (FAILED(hr)) { SafeArrayDestroy(selected); return hr; }
            ++position;
        }
        *result = selected;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL* result) override {
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        *result = frame->entries[at].control.multiple;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL* result) override { *result = FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE Select() override { return request(AccessibleAction::Select); }
    HRESULT STDMETHODCALLTYPE AddToSelection() override { return request(AccessibleAction::AddSelection); }
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return request(AccessibleAction::RemoveSelection); }
    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* result) override {
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        *result = frame->entries[at].control.selected.value_or(false);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** result) override {
        *result = nullptr;
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        return related(*frame, frame->entries[at].parent, result);
    }
    HRESULT STDMETHODCALLTYPE Expand() override { return request(AccessibleAction::Expand); }
    HRESULT STDMETHODCALLTYPE Collapse() override { return request(AccessibleAction::Collapse); }
    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* result) override {
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto expanded = frame->entries[at].control.expanded;
        *result = expanded ? (*expanded ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed) : ExpandCollapseState_LeafNode;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Toggle() override { return request(AccessibleAction::Toggle); }
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* result) override {
        const auto frame = state_->read();
        const auto at = index(*frame);
        if (at == none) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto checked = frame->entries[at].control.checked;
        if (!checked) return UIA_E_INVALIDOPERATION;
        *result = *checked ? ToggleState_On : ToggleState_Off;
        return S_OK;
    }
};

}

struct WindowAccessibility::Impl {
    std::shared_ptr<State> state;
    Provider* root;
    Id next = 1;
    bool foreground = false;

    explicit Impl(HWND window) : state(std::make_shared<State>(window)), root(new Provider(state, 0)) {
        if (!SetWindowSubclass(window, procedure, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this)))
            state->window = nullptr;
    }
    ~Impl() {
        if (const auto window = state->window.load()) disconnect(window);
        root->Release();
    }
    void disconnect(HWND window) {
        state->window = nullptr;
        RemoveWindowSubclass(window, procedure, reinterpret_cast<UINT_PTR>(this));
        if (state->observed) UiaReturnRawElementProvider(window, 0, 0, nullptr);
    }
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR context) {
        auto& self = *reinterpret_cast<Impl*>(context);
        if (message == WM_GETOBJECT && static_cast<LONG>(l) == UiaRootObjectId) {
            self.state->observed = true;
            return UiaReturnRawElementProvider(window, w, l, self.root);
        }
        if (message == WM_NCDESTROY) self.disconnect(window);
        return DefSubclassProc(window, message, w, l);
    }

    static void notify_text(Provider* provider, PROPERTYID property, const std::string& old, const std::string& now) {
        VARIANT from{}, to{};
        from.vt = to.vt = VT_BSTR;
        if (SUCCEEDED(copy_string(old, &from.bstrVal)) && SUCCEEDED(copy_string(now, &to.bstrVal)))
            UiaRaiseAutomationPropertyChangedEvent(provider, property, from, to);
        VariantClear(&from);
        VariantClear(&to);
    }

    void notify(const Snapshot& before, const Snapshot& after) {
        if (!UiaClientsAreListening()) return;
        bool structure = before.entries.size() != after.entries.size();
        if (!structure) for (std::size_t i = 1; i < after.entries.size(); ++i) {
            if (before.entries[i].token != after.entries[i].token || before.entries[i].parent != after.entries[i].parent) {
                structure = true;
                break;
            }
        }
        if (structure) UiaRaiseStructureChangedEvent(root, StructureChangeType_ChildrenInvalidated, nullptr, 0);
        const bool focused = GetForegroundWindow() == state->window;
        if (focused && (!foreground || before.entries[before.focused].token != after.entries[after.focused].token)) {
            auto* control = new Provider(state, after.entries[after.focused].token);
            UiaRaiseAutomationEvent(control, UIA_AutomationFocusChangedEventId);
            control->Release();
        }
        foreground = focused;
        for (const auto& entry : after.entries) {
            const auto old = before.tokens.find(entry.token);
            const auto& c = entry.control;
            if (old == before.tokens.end()) {
                if (c.live) {
                    auto* provider = new Provider(state, entry.token);
                    UiaRaiseAutomationEvent(provider, UIA_LiveRegionChangedEventId);
                    provider->Release();
                }
                continue;
            }
            const auto& previous = before.entries[old->second].control;
            const bool selection = c.selected && previous.selected && c.selected != previous.selected;
            const bool expansion = c.expanded && previous.expanded && c.expanded != previous.expanded;
            const bool toggle = c.checked && previous.checked && c.checked != previous.checked;
            const bool name = c.name != previous.name, help = c.help != previous.help;
            const bool value = c.role == AccessibleRole::Edit && c.value != previous.value;
            const bool read_only = c.role == AccessibleRole::Edit &&
                (c.read_only || !c.enabled) != (previous.read_only || !previous.enabled);
            const bool range = c.range && previous.range && c.range->value != previous.range->value;
            const bool maximum = c.range && previous.range && c.range->maximum != previous.range->maximum;
            if (!name && !help && !selection && !expansion && !toggle && !value && !read_only && !range && !maximum &&
                    c.enabled == previous.enabled && c.focusable == previous.focusable && c.live == previous.live) continue;
            auto* provider = new Provider(state, entry.token);
            VARIANT from{}, to{};
            const auto boolean = [&](PROPERTYID property, bool old_flag, bool new_flag) {
                if (old_flag == new_flag) return;
                from.vt = to.vt = VT_BOOL;
                from.boolVal = old_flag ? VARIANT_TRUE : VARIANT_FALSE;
                to.boolVal = new_flag ? VARIANT_TRUE : VARIANT_FALSE;
                UiaRaiseAutomationPropertyChangedEvent(provider, property, from, to);
            };
            if (name) notify_text(provider, UIA_NamePropertyId, previous.name, c.name);
            if (help) notify_text(provider, UIA_HelpTextPropertyId, previous.help, c.help);
            if (value) notify_text(provider, UIA_ValueValuePropertyId, previous.value, c.value);
            if (read_only) boolean(UIA_ValueIsReadOnlyPropertyId, previous.read_only || !previous.enabled, c.read_only || !c.enabled);
            boolean(UIA_IsEnabledPropertyId, previous.enabled, c.enabled);
            boolean(UIA_IsKeyboardFocusablePropertyId, previous.focusable, c.focusable);
            if (selection) {
                boolean(UIA_SelectionItemIsSelectedPropertyId, *previous.selected, *c.selected);
                if (*c.selected && !after.entries[entry.parent].control.multiple)
                    UiaRaiseAutomationEvent(provider, UIA_SelectionItem_ElementSelectedEventId);
            }
            if (expansion) {
                from.vt = to.vt = VT_I4;
                from.lVal = *previous.expanded ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
                to.lVal = *c.expanded ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
                UiaRaiseAutomationPropertyChangedEvent(provider, UIA_ExpandCollapseExpandCollapseStatePropertyId, from, to);
            }
            if (toggle) {
                from.vt = to.vt = VT_I4;
                from.lVal = *previous.checked ? ToggleState_On : ToggleState_Off;
                to.lVal = *c.checked ? ToggleState_On : ToggleState_Off;
                UiaRaiseAutomationPropertyChangedEvent(provider, UIA_ToggleToggleStatePropertyId, from, to);
            }
            if (c.live != previous.live) {
                from.vt = to.vt = VT_I4;
                from.lVal = previous.live ? 1 : 0;
                to.lVal = c.live ? 1 : 0;
                UiaRaiseAutomationPropertyChangedEvent(provider, UIA_LiveSettingPropertyId, from, to);
            }
            if (maximum) {
                from.vt = to.vt = VT_R8;
                from.dblVal = previous.range->maximum;
                to.dblVal = c.range->maximum;
                UiaRaiseAutomationPropertyChangedEvent(provider, UIA_RangeValueMaximumPropertyId, from, to);
            }
            if (range) {
                from.vt = to.vt = VT_R8;
                from.dblVal = previous.range->value;
                to.dblVal = c.range->value;
                UiaRaiseAutomationPropertyChangedEvent(provider, UIA_RangeValueValuePropertyId, from, to);
            }
            if (c.live && (name || value || range || maximum))
                UiaRaiseAutomationEvent(provider, UIA_LiveRegionChangedEventId);
            provider->Release();
        }
    }

    void publish(AccessibilityFrame frame, int width, int height) {
        auto current = std::make_shared<Snapshot>();
        current->width = width > 0 ? width : 1;
        current->height = height > 0 ? height : 1;
        auto before = state->read();
        current->entries.reserve(frame.controls.size() + 1);
        current->entries.push_back(before->entries.front());
        current->entries.front().first = current->entries.front().last = none;
        current->tokens.emplace(0, 0);
        for (auto& control : frame.controls) {
            if (control.id.empty() || !current->ids.emplace(control.id, current->entries.size()).second) continue;
            const auto old = before->ids.find(control.id);
            // Moving a destination between regions can change its role and supported UIA patterns.
            const auto token = old == before->ids.end() || before->entries[old->second].control.role != control.role
                ? next++ : before->entries[old->second].token;
            current->tokens.emplace(token, current->entries.size());
            current->entries.push_back({std::move(control), token});
        }
        for (std::size_t i = 1; i < current->entries.size(); ++i) {
            auto& entry = current->entries[i];
            const auto parent = current->ids.find(entry.control.parent);
            // Host snapshots are in tree order. An invalid parent cannot create a cycle.
            entry.parent = parent != current->ids.end() && parent->second < i ? parent->second : 0;
            auto& owner = current->entries[entry.parent];
            entry.previous = owner.last;
            if (owner.last != none) current->entries[owner.last].next = i;
            else owner.first = i;
            owner.last = i;
        }
        if (const auto focused = current->ids.find(frame.focused); focused != current->ids.end())
            current->focused = focused->second;
        {
            const std::lock_guard<std::mutex> lock(state->mutex);
            state->snapshot = current;
        }
        notify(*before, *current);
    }
};

WindowAccessibility::WindowAccessibility(GLFWwindow* window) : impl_(std::make_unique<Impl>(glfwGetWin32Window(window))) {}
WindowAccessibility::~WindowAccessibility() = default;
bool WindowAccessibility::observed() const { return impl_->state->window && impl_->state->observed; }
void WindowAccessibility::publish(AccessibilityFrame frame, int width, int height) {
    if (observed()) impl_->publish(std::move(frame), width, height);
}
std::vector<AccessibilityRequest> WindowAccessibility::take_requests() {
    std::vector<Pending> pending;
    {
        const std::lock_guard<std::mutex> lock(impl_->state->mutex);
        pending.swap(impl_->state->requests);
    }
    std::vector<AccessibilityRequest> requests;
    const auto current = impl_->state->read();
    for (auto& item : pending) {
        const auto at = current->tokens.find(item.token);
        if (at == current->tokens.end()) continue;
        if (!item.token) {
            if (const auto window = impl_->state->window.load()) ::SetFocus(window);
            continue;
        }
        const auto& control = current->entries[at->second].control;
        if (control.enabled) requests.push_back({item.action, control.id, std::move(item.value)});
    }
    return requests;
}

}

#else

namespace rmlui_visual {
struct WindowAccessibility::Impl {};
WindowAccessibility::WindowAccessibility(GLFWwindow*) {}
WindowAccessibility::~WindowAccessibility() = default;
bool WindowAccessibility::observed() const { return false; }
void WindowAccessibility::publish(AccessibilityFrame, int, int) {}
std::vector<AccessibilityRequest> WindowAccessibility::take_requests() { return {}; }
}

#endif
