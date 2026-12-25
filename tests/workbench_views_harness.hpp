#pragma once

#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/framework_settings.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/settings_pane.hpp>
#include <rmlui_visual/settings_store.hpp>
#include <rmlui_visual/table_view.hpp>
#include "canvas_harness.hpp"
#include "check.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace workbench_views_test {

using Json = nlohmann::json;
using namespace rmlui_visual;

struct DockReplay {
  CanvasHarness harness{1, 900, 560};
  Workbench &wb = harness.workbench();
  ViewLayout layout{{}};

  DockReplay() {
    wb.set_toolbar_visible(false);
    wb.place_rail(0, 0, 560);
  }

  Rect tab(std::string_view mount, ViewHeaderAction action,
           std::string_view id) const {
    const auto box =
        wb.bounds(view_mount_control_id(mount, view_header_id(action, id)));
    check(box.width > 0 && box.height > 0,
          "the requested dock handle must be on screen");
    return box;
  }

  void press(Rect box) {
    wb.input({box.x + box.width / 2, box.y + box.height / 2, 0, true}, &layout);
  }

  Rect hover(Rect box, float x = .25f, float y = .5f) {
    wb.input({box.x + x * box.width, box.y + y * box.height}, &layout);
    return wb.view_drop_indicator();
  }

  void release(Rect box, float x = .25f, float y = .5f) {
    wb.input({box.x + x * box.width, box.y + y * box.height, 0, false, true},
             &layout);
  }

  bool no_move() {
    return !wb.view_drag_active() && wb.view_drop_indicator().width == 0 &&
           !wb.take_view_placement() && !wb.take_container_placement() &&
           wb.take_editor_tab_gestures().empty();
  }
};

inline void require_fields(const Json &object, const char *path,
                    std::initializer_list<const char *> fields) {
  for (const auto &[name, value] : object.items())
    if (std::find(fields.begin(), fields.end(), name) == fields.end())
      throw std::runtime_error(std::string(path) + ": unexpected field " +
                               name);
  for (const auto *name : fields)
    if (!object.contains(name))
      throw std::runtime_error(std::string(path) + ": missing field " + name);
}

template <typename T>
inline void expect(const std::string &what, const T &expected, const T &actual) {
  if (expected != actual)
    throw std::runtime_error(what + ": expected " + Json(expected).dump() +
                             ", got " + Json(actual).dump());
}

inline TableSnapshot mounted_records() {
  TableSnapshot page;
  page.view_id = "records";
  page.columns = {{"name", "Name", false, true, 140},
                  {"score", "Score", true},
                  {"notes", "Notes", false, true, 420}};
  for (int i = 0; i < 30; ++i) {
    const auto id = std::to_string(i);
    page.rows.push_back(
        {id, {{"Row " + id, {}}, {id, double(i)}, {"Text", {}}}});
  }
  page.total_rows = page.total_unfiltered = page.rows.size();
  return page;
}

inline Json read_fixture(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  if (!input)
    throw std::runtime_error("Cannot open fixture: " + path);
  return Json::parse(input);
}

// The Settings panel of a host with settings of its own, kept in memory.
struct SettingsPanel {
  using Key = QuickPickKey;
  using Action = AccessibleAction;

  CanvasHarness h{1, 1000, 800};
  std::string save_problem;
  int saves = 0;
  SettingsStore store{[this](SettingScope, const std::vector<std::string> &) {
    if (!save_problem.empty())
      throw std::runtime_error(save_problem);
    ++saves;
  }};
  SettingsPane pane{h.workbench(), store};
  Frame frame = h.workbench_frame();
  AccessibilityFrame tree;

  SettingsPanel() {
    select_language("en");
    store.define(definitions());
    draw();
  }
  ~SettingsPanel() { select_language("en"); }

  static std::vector<SettingDefinition> definitions() {
    auto all = framework_settings({std::string(compact_rail_setting)});
    const auto add = [&](const char *id, const char *title,
                         const char *category,
                         SettingValue initial) -> SettingDefinition & {
      auto &item = all.emplace_back();
      item.id = id;
      item.title = title;
      item.category = category;
      item.initial = std::move(initial);
      item.owner = "Garden";
      return item;
    };
    auto &snap = add("garden.snap", "Snap to rows", "Beds", "off");
    snap.choices = {"off", "on"};
    snap.toggle = true;
    snap.keywords = "align";
    auto &pattern = add("garden.pattern", "Pattern", "Beds", "dots");
    pattern.choices = {"dots", "lines", "waves"};
    pattern.choice_labels = {
        "Dots", "Lines", "Waves that follow the slope from the gate to the well"};
    auto &spacing = add("garden.spacing", "Row spacing", "Beds", 28.);
    spacing.range = SettingRange{18, 96};
    spacing.step = 2;
    spacing.unit = "px";
    spacing.description = "The distance between two rows of plants.";
    add("garden.slope", "Slope", "Beds", .2).step = .1;
    add("garden.author", "Author", "Export", "Ada");
    add("garden.folder", "Folder", "Export", "");
    return all;
  }

  void draw() {
    auto &wb = h.workbench();
    wb.update(frame, {});
    pane.present(frame);
    const auto pixels = [&](int length) {
      return static_cast<int>(length * frame.framebuffer_scale);
    };
    wb.render(pixels(frame.width), pixels(frame.height), h.context());
    tree = {};
    pane.describe_accessibility(tree, frame.framebuffer_scale);
  }
  void open() {
    pane.open();
    draw();
  }

  // A control by its ID inside the panel.
  const AccessibleControl *find(std::string_view id) const {
    for (const auto &control : tree.controls) {
      const auto slash = control.id.find('/', control.id.find('/') + 1);
      if (slash != std::string::npos && control.id.substr(slash + 1) == id)
        return &control;
    }
    return nullptr;
  }
  const AccessibleControl &at(std::string_view id) const {
    if (const auto *control = find(id))
      return *control;
    throw std::runtime_error("the panel shows no " + std::string(id));
  }
  bool focused(std::string_view id) const { return at(id).id == tree.focused; }
  const std::string &text(std::string_view id) const {
    return std::get<std::string>(store.settings().value(id));
  }
  double number(std::string_view id) const {
    return std::get<double>(store.settings().value(id));
  }

  void press(Key key, bool shift = false) {
    QuickPickInput event;
    event.pointer.shift = shift;
    event.keys = {key};
    check(pane.input(event), "the open panel takes every key");
    draw();
  }
  void type(std::u32string_view text) {
    pane.input({{}, text, {}});
    draw();
  }
  QuickPickInput hover(std::string_view id) {
    const auto box = at(id).bounds;
    if (!(box.width > 0 && box.height > 0))
      throw std::runtime_error(std::string(id) + " is not in view");
    QuickPickInput event;
    event.pointer = {box.x + box.width / 2, box.y + box.height / 2};
    pane.input(event);
    draw();
    return event;
  }
  void click(std::string_view id) {
    auto event = hover(id);
    event.pointer.down = true;
    pane.input(event);
    draw();
    event.pointer.down = false;
    event.pointer.up = true;
    pane.input(event);
    draw();
  }
  bool request(Action action, std::string_view id, std::string value = {}) {
    const bool done =
        pane.accessibility_request({action, at(id).id, std::move(value)});
    draw();
    return done;
  }
  // Types a text over a field's old one and stays in the field.
  void replace(std::string_view id, std::u32string_view text) {
    check(request(Action::Focus, id), "a field takes the focus");
    type(text);
  }

  Rml::Element &root() const {
    return *Rml::GetContext("rmlui-visual-panes")->GetDocument(0);
  }
};

inline Rect border_box(Rml::Element &element) {
  const auto at = element.GetAbsoluteOffset(Rml::BoxArea::Border);
  const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
  return {at.x, at.y, size.x, size.y};
}

inline // Whether a box lies inside another, give or take a rounded pixel.
bool holds(Rect outer, Rect inner) {
  return inner.x >= outer.x - 1 && inner.y >= outer.y - 1 &&
         inner.x + inner.width <= outer.x + outer.width + 1 &&
         inner.y + inner.height <= outer.y + outer.height + 1;
}

} // namespace workbench_views_test
