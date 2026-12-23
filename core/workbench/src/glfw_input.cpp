#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>
#include <rmlui_visual/workbench_layout.hpp>

#include "mounted_pane.hpp"
#include "quick_pick_view.hpp"
#include "workbench_impl.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/ObserverPtr.h>
#include <RmlUi_Platform_GLFW.h>

#include <cmath>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr Input outside_pointer{-1.f, -1.f};

enum class Surface { Content, Workbench, Picker, Pane };
enum class Modal { None, Host, Picker, Pane };

Input pointer(double x, double y, int mods = 0) {
  Input input{static_cast<float>(x), static_cast<float>(y)};
  input.shift = (mods & GLFW_MOD_SHIFT) != 0;
  input.ctrl = (mods & GLFW_MOD_CONTROL) != 0;
  return input;
}

CollectionNavigation collection_key(int key) {
  switch (key) {
  case GLFW_KEY_UP:
    return CollectionNavigation::Previous;
  case GLFW_KEY_DOWN:
    return CollectionNavigation::Next;
  case GLFW_KEY_HOME:
    return CollectionNavigation::First;
  case GLFW_KEY_END:
    return CollectionNavigation::Last;
  case GLFW_KEY_LEFT:
    return CollectionNavigation::Left;
  case GLFW_KEY_RIGHT:
    return CollectionNavigation::Right;
  default:
    return CollectionNavigation::None;
  }
}

std::optional<QuickPickKey> picker_key(int key, int mods) {
  const bool ctrl = (mods & GLFW_MOD_CONTROL) != 0;
  switch (key) {
  case GLFW_KEY_UP:
    return QuickPickKey::Up;
  case GLFW_KEY_DOWN:
    return QuickPickKey::Down;
  case GLFW_KEY_LEFT:
    return QuickPickKey::Left;
  case GLFW_KEY_RIGHT:
    return QuickPickKey::Right;
  case GLFW_KEY_HOME:
    return QuickPickKey::Home;
  case GLFW_KEY_END:
    return QuickPickKey::End;
  case GLFW_KEY_PAGE_UP:
    if (!mods)
      return QuickPickKey::PageUp;
    break;
  case GLFW_KEY_PAGE_DOWN:
    if (!mods)
      return QuickPickKey::PageDown;
    break;
  case GLFW_KEY_BACKSPACE:
    return QuickPickKey::Backspace;
  case GLFW_KEY_DELETE:
    return QuickPickKey::Delete;
  case GLFW_KEY_ENTER:
  case GLFW_KEY_KP_ENTER:
    return QuickPickKey::Accept;
  case GLFW_KEY_ESCAPE:
    return QuickPickKey::Dismiss;
  case GLFW_KEY_TAB:
    return QuickPickKey::Tab;
  case GLFW_KEY_A:
    if (ctrl)
      return QuickPickKey::A;
    break;
  case GLFW_KEY_C:
    if (ctrl)
      return QuickPickKey::C;
    break;
  case GLFW_KEY_V:
    if (ctrl)
      return QuickPickKey::V;
    break;
  case GLFW_KEY_X:
    if (ctrl)
      return QuickPickKey::X;
    break;
  case GLFW_KEY_SPACE:
    if (ctrl)
      return QuickPickKey::ToggleSelection;
    break;
  }
  return std::nullopt;
}

} // namespace

class GlfwInput::Impl {
public:
  Impl(GLFWwindow *window, Workbench &workbench, Rml::Context &content,
       GlfwInputOptions options)
      : window_(window), workbench_(workbench), content_(content),
        options_(std::move(options)) {
    if (!window_)
      throw std::invalid_argument("GlfwInput needs a window");
    if (!routers().emplace(window_, this).second)
      throw std::logic_error("This GLFW window already has an input router");

    key_callback_ =
        glfwSetKeyCallback(window_, dispatch<&Impl::key, &Impl::key_callback_>);
    char_callback_ = glfwSetCharCallback(
        window_, dispatch<&Impl::character, &Impl::char_callback_>);
    move_callback_ = glfwSetCursorPosCallback(
        window_, dispatch<&Impl::move, &Impl::move_callback_>);
    enter_callback_ = glfwSetCursorEnterCallback(
        window_, dispatch<&Impl::enter, &Impl::enter_callback_>);
    button_callback_ = glfwSetMouseButtonCallback(
        window_, dispatch<&Impl::button, &Impl::button_callback_>);
    scroll_callback_ = glfwSetScrollCallback(
        window_, dispatch<&Impl::scroll, &Impl::scroll_callback_>);
    focus_callback_ = glfwSetWindowFocusCallback(
        window_, dispatch<&Impl::focus, &Impl::focus_callback_>);
    iconify_callback_ = glfwSetWindowIconifyCallback(
        window_, dispatch<&Impl::iconify, &Impl::iconify_callback_>);
  }

  ~Impl() {
    restore<&Impl::key, &Impl::key_callback_>(glfwSetKeyCallback);
    restore<&Impl::character, &Impl::char_callback_>(glfwSetCharCallback);
    restore<&Impl::move, &Impl::move_callback_>(glfwSetCursorPosCallback);
    restore<&Impl::enter, &Impl::enter_callback_>(glfwSetCursorEnterCallback);
    restore<&Impl::button, &Impl::button_callback_>(glfwSetMouseButtonCallback);
    restore<&Impl::scroll, &Impl::scroll_callback_>(glfwSetScrollCallback);
    restore<&Impl::focus, &Impl::focus_callback_>(glfwSetWindowFocusCallback);
    restore<&Impl::iconify, &Impl::iconify_callback_>(
        glfwSetWindowIconifyCallback);
    routers().erase(window_);
  }

  void cancel_pointer() {
    const auto buttons = std::exchange(buttons_, 0u);
    target_context().ProcessMouseLeave();
    // A plain outside event would move an active sash before cancelling it.
    if (!buttons || capture_ != Surface::Workbench) {
      auto input = outside_pointer;
      input.cancel_view_drag = true;
      send_workbench(input);
    }
    if (workbench_.quick_pick_open() &&
        (!buttons || capture_ != Surface::Picker))
      send_picker(outside_pointer);
    if (!buttons || capture_ != Surface::Pane)
      send_pane(outside_pointer);
    if (buttons && capture_ == Surface::Content) {
      for (int button = 0; button <= GLFW_MOUSE_BUTTON_LAST; ++button) {
        if (buttons & (1u << button))
          RmlGLFW::ProcessMouseButtonCallback(&target_context(), button,
                                              GLFW_RELEASE, 0);
      }
    } else if (buttons) {
      auto input = outside_pointer;
      input.cancel_view_drag = true;
      input.up = (buttons & (1u << GLFW_MOUSE_BUTTON_LEFT)) != 0;
      input.middle_up = (buttons & (1u << GLFW_MOUSE_BUTTON_MIDDLE)) != 0;
      if (capture_ == Surface::Picker)
        send_picker(input);
      else if (capture_ == Surface::Pane)
        send_pane(input);
      else
        send_workbench(input);
    }
    notify_pointer_release();
  }

private:
  GLFWwindow *window_;
  Workbench &workbench_;
  Rml::Context &content_;
  Rml::Context *popup_ = nullptr;
  GlfwInputOptions options_;
  GLFWkeyfun key_callback_ = nullptr;
  GLFWcharfun char_callback_ = nullptr;
  GLFWcursorposfun move_callback_ = nullptr;
  GLFWcursorenterfun enter_callback_ = nullptr;
  GLFWmousebuttonfun button_callback_ = nullptr;
  GLFWscrollfun scroll_callback_ = nullptr;
  GLFWwindowfocusfun focus_callback_ = nullptr;
  GLFWwindowiconifyfun iconify_callback_ = nullptr;
  Surface capture_ = Surface::Content;
  Modal modal_ = Modal::None;
  unsigned buttons_ = 0;
  int mods_ = 0;
  // An Alt key pressed with no other key or button since. Its release toggles
  // the menu bar, as in VS Code.
  bool alt_alone_ = false;
  // The last key gave a covering pane's text field the focus, so the character
  // that GLFW reports next was not typed there.
  bool skip_character_ = false;
  // The last key pressed in a picker or a covering pane. When the press closed
  // it, nothing below may see the key's repeats and release.
  std::optional<int> covered_key_;
  // The content element Alt took focus from, and the document focus it parked
  // there, restored when the menu bar returns focus to the host unless
  // something else took content focus since.
  Rml::ObserverPtr<Rml::Element> content_return_, content_parked_;

  static std::unordered_map<GLFWwindow *, Impl *> &routers() {
    static std::unordered_map<GLFWwindow *, Impl *> instances;
    return instances;
  }

  template <auto Handler, auto Previous, class... Args>
  static void dispatch(GLFWwindow *window, Args... args) {
    const auto found = routers().find(window);
    if (found == routers().end())
      return;
    auto &router = *found->second;
    const auto previous = router.*Previous;
    (router.*Handler)(args...);
    if (previous)
      previous(window, args...);
  }

  template <auto Handler, auto Previous, class Callback>
  void restore(Callback (*set)(GLFWwindow *, Callback)) {
    const Callback installed = dispatch<Handler, Previous>;
    const auto current = set(window_, this->*Previous);
    if (current != installed)
      set(window_, current);
  }

  Rml::Context &target_context() const { return popup_ ? *popup_ : content_; }

  void sync_modal() {
    auto *popup = options_.popup_context ? options_.popup_context() : nullptr;
    const auto next = popup || (options_.modal_open && options_.modal_open())
                          ? Modal::Host
                      : workbench_.quick_pick_open() ? Modal::Picker
                      : workbench_.modal_open()      ? Modal::Pane
                                                     : Modal::None;
    if (next == modal_ && popup == popup_)
      return;

    // Release an outstanding press in the context where it started, not in the
    // incoming popup.
    if (buttons_ || workbench_.view_drag_active())
      cancel_pointer();
    else
      leave();
    popup_ = popup;
    modal_ = next;
  }

  Input cursor() const {
    double x = 0, y = 0;
    glfwGetCursorPos(window_, &x, &y);
    return pointer(x, y, mods_);
  }

  bool inside_window(const Input &input) const {
    int width = 0, height = 0;
    glfwGetWindowSize(window_, &width, &height);
    return input.x >= 0 && input.y >= 0 && input.x < width && input.y < height;
  }

  Surface target(const Input &point) const {
    if (buttons_)
      return capture_;
    if (modal_ == Modal::Host)
      return Surface::Content;
    if (modal_ == Modal::Picker)
      return Surface::Picker;
    if (modal_ == Modal::Pane)
      return Surface::Pane;
    if (workbench_.contains(point.x, point.y))
      return Surface::Workbench;
    if (options_.controller &&
        (options_.controller->stack_resizing() ||
         options_.controller->stack_sash_contains(point.x, point.y)))
      return Surface::Workbench;
    return Surface::Content;
  }

  void send_workbench(const Input &input) {
    if (options_.controller)
      options_.controller->input(workbench_, input);
    else
      workbench_.input(input, options_.layout ? options_.layout() : nullptr);
    return_from_menu_bar();
  }

  void return_from_menu_bar() {
    if (!workbench_.take_menu_bar_return())
      return;
    auto *target = content_return_.get();
    if (target && content_.GetFocusElement() == content_parked_.get())
      target->Focus(workbench_.focus_origin() == FocusOrigin::Keyboard);
    content_return_.reset();
    content_parked_.reset();
  }

  QuickPickInput modal_event(const Input &input, std::u32string_view text,
                             std::optional<QuickPickKey> key) const {
    QuickPickInput event;
    event.pointer = input;
    event.text = text;
    event.alt = (mods_ & GLFW_MOD_ALT) != 0;
    if (key)
      event.keys.push_back(*key);
    return event;
  }

  void send_picker(const Input &input, std::u32string_view text = {},
                   std::optional<QuickPickKey> key = {}) {
    workbench_.input_quick_pick(modal_event(input, text, key));
  }

  void send_pane(const Input &input, std::u32string_view text = {},
                 std::optional<QuickPickKey> key = {}) {
    if (auto *pane = workbench_.impl_->modal_pane())
      pane->input(modal_event(input, text, key));
  }

  Rml::Element *pane_text() const {
    const auto *pane = workbench_.impl_->modal_pane();
    return pane ? pane->focused_text() : nullptr;
  }

  void move_content(const Input &input) {
    int width = 0, height = 0;
    glfwGetWindowSize(window_, &width, &height);
    if (width <= 0 || height <= 0)
      return;
    auto &context = target_context();
    const auto size = context.GetDimensions();
    const auto x = static_cast<int>(std::round(input.x * size.x / width));
    const auto y = static_cast<int>(std::round(input.y * size.y / height));
    context.ProcessMouseMove(x, y, RmlGLFW::ConvertKeyModifiers(mods_));
  }

  void route_pointer(Surface surface, const Input &input) {
    const bool clamping_sash =
        workbench_.sash_active() ||
        (options_.controller && options_.controller->stack_resizing());
    if (buttons_ && surface == Surface::Workbench &&
        !input.outside_editor_drop && !inside_window(input)) {
      if (clamping_sash) {
        int width = 0, height = 0;
        glfwGetWindowSize(window_, &width, &height);
        Input clamped = input;
        clamped.x =
            std::clamp(clamped.x, 0.f, std::max(0.f, float(width) - 1.f));
        clamped.y =
            std::clamp(clamped.y, 0.f, std::max(0.f, float(height) - 1.f));
        send_workbench(clamped);
      } else if (workbench_.view_drag_active()) {
        send_workbench(outside_pointer);
      }
      return;
    }
    if (surface == Surface::Content) {
      if (!popup_)
        send_workbench(outside_pointer);
      move_content(input);
    } else {
      content_.ProcessMouseLeave();
      if (surface == Surface::Picker)
        send_picker(input);
      else if (surface == Surface::Pane)
        send_pane(input);
      else
        send_workbench(input);
    }
  }

  void leave() {
    target_context().ProcessMouseLeave();
    send_workbench(outside_pointer);
    if (workbench_.quick_pick_open())
      send_picker(outside_pointer);
    send_pane(outside_pointer);
  }

  void focus_content_document() {
    auto *focused = content_.GetFocusElement();
    auto *document = focused ? focused->GetOwnerDocument() : nullptr;
    if (!document)
      document = content_.GetDocument(0);
    if (document)
      document->Focus();
  }

  void cycle_focus(bool reverse) {
    const int step = reverse ? -1 : 1;
    if (options_.cycle_focus) {
      if (!buttons_ && !workbench_.view_drag_active() &&
          !workbench_.sash_active())
        options_.cycle_focus(step);
      return;
    }
    if (options_.controller) {
      if (!buttons_ && !workbench_.view_drag_active() &&
          !workbench_.sash_active() && !options_.controller->stack_resizing()) {
        const auto current = options_.controller->focus_region(workbench_);
        const bool moved = options_.controller->cycle_focus(
            workbench_, step, [&](WorkbenchRegion next) {
              if (current == WorkbenchRegion::None ||
                  (step > 0 ? next > current : next < current))
                return false;
              // The content gets a turn before the cycle starts again.
              workbench_.clear_focus();
              return true;
            });
        if (!moved)
          workbench_.clear_focus();
        if (current == WorkbenchRegion::None || moved)
          focus_content_document();
      }
      return;
    }
    using Region = WorkbenchRegion;
    const bool content = !workbench_.keyboard_active();
    const auto current = content                           ? Region::None
                         : workbench_.status_bar_focused() ? Region::StatusBar
                         : workbench_.toolbar_focused() ? Region::EditorToolbar
                         : workbench_.editor_header_focused()
                             ? Region::Editor
                             : Region::ActivityBar;
    const bool moved = cycle_workbench_focus(current, step, [&](Region region) {
      // Crossing the end of the workbench gives focus back to the host before
      // we wrap.
      if (!content && (reverse ? region >= current : region <= current))
        return false;
      switch (region) {
      case Region::ActivityBar:
        return workbench_.focus_section(Section::Activity);
      case Region::EditorToolbar:
        return workbench_.focus_section(Section::Toolbar);
      case Region::Editor:
        return workbench_.focus_editor_header();
      case Region::StatusBar:
        return workbench_.focus_status_bar();
      default:
        return false;
      }
    });
    if (!moved)
      workbench_.clear_focus();
    if (!content || moved)
      focus_content_document();
  }

  void key(int key, int, int action, int mods) {
    const auto *before = pane_text();
    route_key(key, action, mods);
    const auto *after = pane_text();
    const bool prints =
        key >= GLFW_KEY_SPACE && key <= GLFW_KEY_WORLD_2 &&
        !(mods & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER));
    skip_character_ =
        prints && action != GLFW_RELEASE && after && after != before;
  }

  void route_key(int key, int action, int mods) {
    mods_ = mods;
    return_from_menu_bar();
    sync_modal();
    const bool covered = modal_ == Modal::Picker || modal_ == Modal::Pane;
    if (action == GLFW_PRESS)
      covered_key_ = covered ? std::optional(key) : std::nullopt;
    else if (covered_key_ == key && !covered)
      return;
    const bool alt = key == GLFW_KEY_LEFT_ALT || key == GLFW_KEY_RIGHT_ALT;
    if (action == GLFW_PRESS)
      alt_alone_ =
          alt && !(mods & (GLFW_MOD_SHIFT | GLFW_MOD_CONTROL | GLFW_MOD_SUPER));
    const bool alt_alone =
        alt && action == GLFW_RELEASE && std::exchange(alt_alone_, false);
    if (action != GLFW_RELEASE && key != GLFW_KEY_UNKNOWN &&
        (key < GLFW_KEY_LEFT_SHIFT || key > GLFW_KEY_RIGHT_SUPER))
      workbench_.set_focus_origin(FocusOrigin::Keyboard);
    if (modal_ == Modal::Picker) {
      if (options_.picker_key && options_.picker_key(key, action, mods))
        return;
      if (action != GLFW_RELEASE) {
        const auto command = picker_key(key, mods);
        if ((key == GLFW_KEY_SPACE || command == QuickPickKey::Accept) &&
            workbench_.impl_->quick_pick->menu()) {
          // A repeat must not choose an item in a menu opened by the first
          // press.
          if (action != GLFW_PRESS ||
              (mods & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER)))
            return;
          auto point = cursor();
          point.space = key == GLFW_KEY_SPACE;
          send_picker(point, {}, command);
        } else if (command)
          send_picker(cursor(), {}, command);
      }
      return;
    }
    if (modal_ == Modal::Pane) {
      const auto command = picker_key(key, mods);
      const bool space = key == GLFW_KEY_SPACE && !command;
      // A repeat must not act on what the first press opened.
      const bool acts = space || command == QuickPickKey::Accept ||
                        command == QuickPickKey::Dismiss;
      if (action == GLFW_RELEASE || (acts && action != GLFW_PRESS))
        return;
      auto point = cursor();
      point.space = space;
      if (space || command)
        send_pane(point, {}, command);
      return;
    }
    if (modal_ == Modal::None) {
      if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS &&
          workbench_.view_drag_active()) {
        cancel_pointer();
        return;
      }
      if (options_.key && options_.key(key, action, mods))
        return;
      // Alt again leaves the bar as Escape does.
      if (alt_alone && workbench_.menu_bar_focused()) {
        auto input = cursor();
        input.escape = true;
        send_workbench(input);
        return;
      }
      auto *previous = alt_alone ? content_.GetFocusElement() : nullptr;
      if (alt_alone && workbench_.focus_menu_bar()) {
        content_return_ = previous ? previous->GetObserverPtr()
                                   : Rml::ObserverPtr<Rml::Element>{};
        focus_content_document();
        auto *parked = content_.GetFocusElement();
        content_parked_ = parked ? parked->GetObserverPtr()
                                 : Rml::ObserverPtr<Rml::Element>{};
        return;
      }
      if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS &&
          capture_ == Surface::Workbench &&
          (buttons_ & (1u << GLFW_MOUSE_BUTTON_LEFT))) {
        cancel_pointer();
        return;
      }
      // Lock-key state belongs to the host event, not to a shortcut chord.
      constexpr int modifiers =
          GLFW_MOD_CONTROL | GLFW_MOD_SHIFT | GLFW_MOD_ALT | GLFW_MOD_SUPER;
      const int held = mods & modifiers;
      const bool workbench_keys = workbench_.keyboard_active();
      if (action == GLFW_PRESS && key == GLFW_KEY_ESCAPE && !held &&
          !workbench_keys && workbench_.bounds("tooltip").width > 0) {
        auto input = cursor();
        input.escape = true;
        send_workbench(input);
        return;
      }
      if (key == GLFW_KEY_F6 && (held == 0 || held == GLFW_MOD_SHIFT)) {
        if (action == GLFW_PRESS)
          cycle_focus(held == GLFW_MOD_SHIFT);
        return;
      }
      if (action != GLFW_RELEASE && held == (GLFW_MOD_ALT | GLFW_MOD_SHIFT) &&
          workbench_.editor_tab_key(collection_key(key), true))
        return;
      if (workbench_keys && !(mods & (GLFW_MOD_ALT | GLFW_MOD_SUPER))) {
        Input input = cursor();
        input.tab = key == GLFW_KEY_TAB && !input.ctrl;
        input.enter =
            (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) && !input.ctrl;
        input.space = key == GLFW_KEY_SPACE &&
                      (!input.ctrl || workbench_.editor_header_focused());
        input.context_key =
            key == GLFW_KEY_MENU || (key == GLFW_KEY_F10 && input.shift);
        input.cancel_view_drag = input.escape = key == GLFW_KEY_ESCAPE;
        input.collection_navigation = collection_key(key);
        if (input.tab || input.enter || input.space || input.context_key ||
            input.cancel_view_drag ||
            input.collection_navigation != CollectionNavigation::None) {
          if (action != GLFW_RELEASE)
            send_workbench(input);
          return;
        }
      }
      // A host can keep an unfinished draft focused in its separate context.
      // Only release keys held there.
      if (workbench_keys && options_.cycle_focus && action != GLFW_RELEASE)
        return;
    }
    // The GLFW backend maps the application menu key to left Alt. Content
    // widgets use RmlUi's dedicated context key, as the native backends do.
    if (key == GLFW_KEY_MENU) {
      const int modifiers = RmlGLFW::ConvertKeyModifiers(mods);
      if (action == GLFW_RELEASE)
        target_context().ProcessKeyUp(Rml::Input::KI_APPS, modifiers);
      else
        target_context().ProcessKeyDown(Rml::Input::KI_APPS, modifiers);
    } else
      RmlGLFW::ProcessKeyCallback(&target_context(), key, action, mods);
  }

  void character(unsigned int codepoint) {
    return_from_menu_bar();
    sync_modal();
    if (std::exchange(skip_character_, false))
      return;
    if (modal_ == Modal::Pane) {
      const auto character = static_cast<char32_t>(codepoint);
      send_pane(cursor(), {&character, 1});
    } else if (modal_ == Modal::Picker) {
      if ((mods_ & GLFW_MOD_SUPER) && workbench_.impl_->quick_pick->menu())
        return;
      const auto character = static_cast<char32_t>(codepoint);
      send_picker(cursor(), {&character, 1});
    } else if (modal_ == Modal::Host || !workbench_.keyboard_active()) {
      RmlGLFW::ProcessCharCallback(&target_context(), codepoint);
    }
  }

  void move(double x, double y) {
    sync_modal();
    const auto input = pointer(x, y, mods_);
    route_pointer(target(input), input);
  }

  void enter(int entered) {
    sync_modal();
    if (!entered) {
      if (!buttons_ || capture_ != Surface::Workbench ||
          workbench_.view_drag_active())
        leave();
      return;
    }
    const auto input = cursor();
    route_pointer(target(input), input);
  }

  void button(int button, int action, int mods) {
    if (button < 0 || button > GLFW_MOUSE_BUTTON_LAST)
      return;
    mods_ = mods;
    alt_alone_ = false;
    return_from_menu_bar();
    sync_modal();
    auto input = cursor();
    const auto bit = 1u << button;
    const bool down = action == GLFW_PRESS;
    if (down) {
      capture_ = target(input);
      buttons_ |= bit;
    } else if (action != GLFW_RELEASE || !(buttons_ & bit)) {
      return;
    }

    const bool sash_dragging =
        workbench_.sash_active() ||
        (options_.controller && options_.controller->stack_resizing());
    if (capture_ == Surface::Workbench && !inside_window(input)) {
      if (!down && button == GLFW_MOUSE_BUTTON_LEFT &&
          workbench_.editor_drag_active())
        input.outside_editor_drop = true;
      else if (!down && button == GLFW_MOUSE_BUTTON_LEFT && sash_dragging) {
        int width = 0, height = 0;
        glfwGetWindowSize(window_, &width, &height);
        input.x = std::clamp(input.x, 0.f, std::max(0.f, float(width) - 1.f));
        input.y = std::clamp(input.y, 0.f, std::max(0.f, float(height) - 1.f));
      } else {
        if (!down)
          cancel_pointer();
        return;
      }
    }

    if (capture_ == Surface::Content) {
      if (down)
        workbench_.set_focus_origin(FocusOrigin::Pointer);
      if (down && !popup_) {
        workbench_.clear_focus();
        if (options_.controller)
          options_.controller->activate_editor_at(input.x, input.y);
      }
      route_pointer(capture_, input);
      RmlGLFW::ProcessMouseButtonCallback(&target_context(), button, action,
                                          mods);
    } else {
      if (button == GLFW_MOUSE_BUTTON_LEFT) {
        if (down && capture_ != Surface::Pane)
          focus_content_document();
        input.down = down;
        input.up = !down;
      }
      if (button == GLFW_MOUSE_BUTTON_MIDDLE) {
        input.middle_down = down;
        input.middle_up = !down;
      }
      if (button == GLFW_MOUSE_BUTTON_RIGHT)
        input.context_click = down;
      route_pointer(capture_, input);
    }

    if (!down) {
      buttons_ &= ~bit;
      notify_pointer_release();
    }
  }

  void scroll(double x, double y) {
    sync_modal();
    auto input = cursor();
    const auto surface = target(input);
    input.wheel = static_cast<float>(y);
    route_pointer(surface, input);
    if (surface == Surface::Content) {
      const Rml::Vector2f delta{-static_cast<float>(x), -static_cast<float>(y)};
      target_context().ProcessMouseWheel(delta,
                                         RmlGLFW::ConvertKeyModifiers(mods_));
    }
  }

  void focus(int focused) {
    if (focused)
      return;
    mods_ = 0;
    alt_alone_ = false;
    cancel_pointer();
  }

  void iconify(int iconified) {
    if (iconified && (buttons_ || workbench_.view_drag_active()))
      cancel_pointer();
  }

  void notify_pointer_release() {
    if (options_.pointer_release)
      options_.pointer_release();
  }
};

GlfwInput::GlfwInput(GLFWwindow *window, Workbench &workbench,
                     Rml::Context &content, GlfwInputOptions options)
    : impl_(std::make_unique<Impl>(window, workbench, content,
                                   std::move(options))) {}

GlfwInput::~GlfwInput() = default;

void GlfwInput::cancel_pointer() { impl_->cancel_pointer(); }

} // namespace rmlui_visual
