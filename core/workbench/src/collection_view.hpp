#pragma once

#include <RmlUi/Core.h>
#include <map>
#include <rmlui_visual/workbench.hpp>

namespace rmlui_visual {

class CollectionView {
  struct Item {
    std::string control;
    Rml::Element *element = nullptr;
    Rml::Element *disclosure = nullptr;
    Rml::Element *detail = nullptr;
  };

  std::shared_ptr<const CollectionSnapshot> snapshot_;
  std::string mount_, control_prefix_, action_control_, selected_, cursor_;
  std::optional<CollectionInteraction> interaction_;
  std::vector<std::size_t> selection_changes_;
  std::optional<std::size_t> cursor_index_;
  std::map<std::size_t, Item> items_;
  // Rows of one height without space between them need no per-row geometry.
  struct RowMetrics {
    float gap, height, bottom;  // The gap is above the row.
  };
  std::vector<RowMetrics> row_metrics_;
  bool wraps_ = false;
  Rml::Element *root_ = nullptr, *content_ = nullptr, *status_ = nullptr,
               *empty_action_ = nullptr;
  Rect box_;
  CollectionViewport viewport_;
  std::optional<float> restore_scroll_;
  std::optional<ViewArea> area_;
  float row_height_ = 0, stacked_height_ = 0;
  float detail_fit_width_ = -1.f;
  enum class Press { None, Click, DoubleClick };
  Press press_ = Press::None;
  bool visible_ = false, blocked_ = false;
  std::uint64_t language_ = 0;

  bool ready() const {
    return snapshot_ && snapshot_->state == CollectionState::Ready;
  }
  float row_top(std::size_t index) const;
  float row_at(float position) const;
  float scroll_rows() const;
  void rebuild();
  void name_state();
  void
  update_selection(const std::function<bool(std::string_view)> &selected = {});
  void choose(const CollectionRow &, CollectionAction, bool ctrl = false,
              bool shift = false);
  bool toggle_branch(const CollectionRow &);
  bool fit_row_details(bool mounted);
  std::optional<std::size_t> row_index(std::string_view id) const;
  std::optional<std::size_t> item_index(const Rml::Element *element) const;
  void position_rows();
  bool measure_wrapped_rows();
  void position_row(std::size_t index, Rml::Element *);
  void mount_row(std::size_t index);
  bool focus_item(std::size_t index, bool keyboard, bool reveal);
  void reveal_item(std::size_t index);
  bool activate_empty();
  void remember_cursor(std::size_t index);
  std::string accessibility_id() const;
  bool accessibility_request(const AccessibilityRequest &);

public:
  static constexpr auto root_id = "rmlui-collection";
  bool submitted = false;

  void attach(Rml::ElementDocument &, std::string_view mount, const Frame &);
  void present(const CollectionSnapshot &, const Rect &, const Frame &,
               bool keyboard);
  void present(std::shared_ptr<const CollectionSnapshot>, const Rect &,
               const Frame &, bool keyboard);
  // Picks the part background the list paints. Returns whether its classes
  // changed.
  bool use_area(std::optional<ViewArea> area);
  bool position(float ratio);
  bool sync_rows(std::optional<std::size_t> reveal = {});
  void set_blocked(bool blocked);
  void hide();
  bool owns(const Rml::Element *) const;
  // Sets the focused class, the :focus-within RmlUi lacks, while focus is
  // inside the collection and the workbench is active. Returns whether it
  // changed.
  bool sync_focus(bool active);
  bool handle(Rml::Event &);
  void release_pointer() { press_ = Press::None; }
  CollectionAction activation_action(bool double_or_enter = true) const;
  bool focus_current(bool keyboard, bool reveal = true);
  bool focus(std::string_view control, bool keyboard, bool reveal = true);
  bool navigate(CollectionNavigation, Rml::Element *focus);
  bool show_actions(const Rml::Element *target);
  std::string_view focused_id(const Rml::Element *) const;
  std::string_view selection() const;
  bool select(std::string_view row, bool reveal = false);
  bool scroll_to(std::string_view row);
  void select_rows(std::string_view primary,
                   const std::function<bool(std::string_view)> &selected);
  std::optional<CollectionInteraction> take_interaction();
  CollectionViewport viewport() const {
    return visible_ ? viewport_ : CollectionViewport{};
  }
  Rect bounds(float ratio) const;
  Rect bounds(std::string_view control, float ratio) const;
  void describe_accessibility(AccessibilityFrame &, float ratio,
                              const Rml::Element *focus) const;
  bool submit_accessibility(std::vector<AccessibilityRequest> &requests);
};

} // namespace rmlui_visual
