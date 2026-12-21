#pragma once

#include <rmlui_visual/node_graph.hpp>

#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/ObserverPtr.h>

#include <chrono>
#include <memory>
#include <optional>
#include <string>

namespace rmlui_visual {

// One instance per canvas. All geometry is local to the clipped editor, not
// to the workbench window, so a split never covers another graph's controls.
class NodeGraphOverlay final : public Rml::EventListener {
public:
  struct Command {
    std::string node_id;
    bool secondary = false;
  };

  explicit NodeGraphOverlay(Canvas &canvas);
  ~NodeGraphOverlay() override;
  void reset();
  void listen(bool enabled);
  bool dragging() const { return bool(drag_owner_); }
  bool card_active() const;
  void track_pointer(CanvasPoint position) { pointer_ = position; }
  void request_details(const std::string &node, const std::string &item,
                       bool keyboard, int delay_ms);
  void leave(bool outside);
  void clear_details();
  bool details_visible() const;
  void open_menu(const std::string &node, CanvasPoint point,
                 const std::string &secondary);
  bool menu_open() const;
  bool menu_closed() const;
  std::optional<Command> take_command();
  void update(const GraphScene &scene, std::string_view readable_node,
              bool menu_enabled);
  void describe_accessibility(AccessibilityFrame &frame,
                              std::string_view parent,
                              float framebuffer_scale) const;
  bool handle_accessibility(const AccessibilityRequest &request);

private:
  using Clock = std::chrono::steady_clock;
  struct Menu;
  Canvas &canvas_;
  CanvasPoint pointer_{};
  std::unique_ptr<Menu> menu_;
  Rml::ObserverPtr<Rml::Element> card_, ring_, input_root_, drag_owner_;
  std::string node_, item_;
  Clock::time_point due_{};
  std::optional<Clock::time_point> leave_at_;
  bool keyboard_ = false, dismissed_ = false;

  void ProcessEvent(Rml::Event &event) override;
  void remove_card();
  void show(const GraphNode &node, Rect box, bool menu_enabled);
  void update_focus(Rml::Element &element);
};

} // namespace rmlui_visual
