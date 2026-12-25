#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_menu.hpp>
#include <rmlui_visual/dialog_overlay.hpp>
#include <rmlui_visual/jobs_view_pane.hpp>
#include <rmlui_visual/preferences_editor.hpp>
#include <rmlui_visual/table_pane.hpp>
#include <rmlui_visual/ui_config_contract.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>
#include "../core/workbench/src/collection_view.hpp"
#include "../core/workbench/src/system_fonts.hpp"
#include "../core/workbench/src/text_font_engine.hpp"
#include "workbench_views_harness.hpp"
#include "workbench_chrome.hpp"
#include "workbench_navigation.hpp"
#include "workbench_semantics.hpp"
#include "workbench_states.hpp"
#include "workbench_visual.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

using namespace rmlui_visual;
using namespace workbench_views_test;

namespace {

struct WorkbenchChecks {
  CanvasHarness &h;
  const Json &fixture;

  void control(const std::string &name, Rml::Element *element) const {
    if (!element)
      throw std::runtime_error(name +
                               ": expected a rendered control, got none");
    expect(name + " visible", true, element->IsVisible(true));
    const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
    if (!(size.x > 0 && size.y > 0))
      throw std::runtime_error(name + ": expected a nonempty box, got " +
                               std::to_string(size.x) + " x " +
                               std::to_string(size.y));

    const auto &metrics = fixture.at("metrics");
    if (const auto it = metrics.find(name); it != metrics.end()) {
      const auto &token = it->get_ref<const std::string &>();
      try {
        const float px = design_metric(h.body(), token) *
                         h.context().GetDensityIndependentPixelRatio();
        expect(name + " height in px (" + token + ")", px, size.y);
      } catch (const std::invalid_argument &error) {
        throw std::runtime_error(name + ": " + error.what());
      }
    }

    const auto &backgrounds = fixture.at("backgrounds");
    if (const auto it = backgrounds.find(name); it != backgrounds.end()) {
      const auto &role = it->get_ref<const std::string &>();
      const auto expected = h.workbench().theme_color(role);
      if (!expected)
        throw std::runtime_error(
            name + ": expected a resolved background, got no color for " +
            role);
      const auto actual = element->GetComputedValues().background_color();
      expect(name + " background (" + role + ")", css_color(*expected),
             css_color({double(actual.red), double(actual.green),
                        double(actual.blue), actual.alpha / 255.0}));
    }
  }

  void context_menu() const {
    const auto &spec = fixture.at("menu");
    std::vector<ContextMenuItem> items;
    std::vector<std::string> invoked;
    ActionRegistry actions;
    for (const auto &item : spec.at("items").get_ref<const Json::array_t &>()) {
      require_fields(item, "menu.items", {"id", "label", "enabled"});
      items.push_back({item.at("id").get<std::string>(),
                       item.at("label").get<std::string>(),
                       item.at("enabled").get<bool>()});
      const auto &entry = items.back();
      actions.add({entry.action_id, entry.label},
                  [&invoked, id = entry.action_id] { invoked.push_back(id); });
    }
    ContextMenu menu(h.body(), actions);
    menu.open(20, 20, {0, 0, 640, 480}, items);
    h.frame();
    auto *popup = h.body().QuerySelector(".rv-context-menu");
    control("menu", popup);
    Rml::ElementList buttons;
    popup->QuerySelectorAll(buttons, ".rv-context-item");
    expect("menu item count", items.size(), buttons.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
      control("menuItem", buttons[i]);
      expect("menu " + items[i].action_id + " label", items[i].label,
             parity::semantics::single_line(*buttons[i], ".rv-context-label"));
      expect("menu " + items[i].action_id + " enabled", items[i].enabled,
             !buttons[i]->HasAttribute("disabled"));
    }

    const auto focus = [&](const std::string &step, const Json &expected) {
      expect("menu open after " + step, true, menu.is_open());
      expect("menu invocations after " + step, std::vector<std::string>{},
             invoked);
      const auto at = std::find(buttons.begin(), buttons.end(),
                                h.context().GetFocusElement());
      const auto &id = expected.get_ref<const std::string &>();
      if (at == buttons.end())
        throw std::runtime_error("menu focus after " + step + ": expected " +
                                 id + ", got no focused item");
      expect("menu focus after " + step, id,
             items[static_cast<std::size_t>(at - buttons.begin())].action_id);
    };
    const auto press = [&](Rml::Input::KeyIdentifier key) {
      h.context().ProcessKeyDown(key, 0);
      h.context().ProcessKeyUp(key, 0);
      h.context().Update();
    };
    focus("open", spec.at("initialFocus"));
    const auto &steps = spec.at("steps").get_ref<const Json::array_t &>();
    check(!steps.empty(),
          "menu.steps: expected keyboard navigation, got no steps");
    for (const auto &step : steps) {
      require_fields(step, "menu.steps", {"key", "focus"});
      const auto &key = step.at("key").get_ref<const std::string &>();
      if (key == "ArrowUp")
        press(Rml::Input::KI_UP);
      else if (key == "ArrowDown")
        press(Rml::Input::KI_DOWN);
      else if (key == "Home")
        press(Rml::Input::KI_HOME);
      else if (key == "End")
        press(Rml::Input::KI_END);
      else
        throw std::runtime_error("menu.steps: unexpected key " + key);
      focus(key, step.at("focus"));
    }
    press(Rml::Input::KI_RETURN);
    expect("menu open after Enter", false, menu.is_open());
    const auto *remaining = h.body().QuerySelector(".rv-context-menu");
    expect("menu visible after Enter", false,
           remaining && remaining->IsVisible(true));
    expect("menu actions after Enter",
           std::vector<std::string>{spec.at("accept").get<std::string>()},
           invoked);
  }

  void run() const {
    {
      TableView table(h.body(), {});
      TableSnapshot snapshot;
      snapshot.view_id = "records";
      snapshot.columns = {{"name", "Name"}};
      snapshot.rows = {{"row", {{"Sample", {}}}}};
      snapshot.total_rows = snapshot.total_unfiltered = snapshot.rows.size();
      table.update(snapshot);
      h.context().Update();
      table.layout();
      h.frame();
      control("tableRow", h.body().QuerySelector(".rv-table-row"));
      control("tableFilter", h.body().QuerySelector(".rv-table-filter"));
    }
    {
      JobsViewPane jobs(h.body(), {});
      jobs.update(
          {"tasks", 1, {{"running", "Build", "Working", "", 0.4, true}}});
      h.frame();
      control("jobProgress", h.body().QuerySelector(".rv-job-progress"));
      control("jobFill", h.body().QuerySelector(".rv-job-fill"));
    }
    {
      DialogOverlay dialog(h.body(), {});
      DialogState state;
      state.id = "request";
      state.open = true;
      state.kind = DialogKind::Prompt;
      dialog.update(state);
      h.frame();
      control("dialogInput", h.body().QuerySelector(".rv-dialog-input"));
    }
    context_menu();
  }
};

// Compares every text below an element with what is painted behind it. Text
// outside the clip was not painted.
void check_legible(Rml::Element &element, const Rect &clip,
                   const parity::states::Probe &probe, double opacity = 1) {
  // An unavailable command is dimmed on purpose. The reason below it is not.
  if (!element.IsVisible() ||
      (element.IsClassSet("quick-pick-caption") &&
       element.GetParentNode()->IsClassSet("unavailable")))
    return;
  const auto &style = element.GetComputedValues();
  opacity *= style.opacity();
  const auto &tag = element.GetTagName();
  const bool field = tag == "input" || tag == "select";
  std::string text = field ? tag : "";
  for (int i = 0; i < element.GetNumChildren() && !field; ++i) {
    if (auto *node = dynamic_cast<Rml::ElementText *>(element.GetChild(i)))
      text += node->GetText();
    else
      check_legible(*element.GetChild(i), clip, probe, opacity);
  }
  if (text.empty())
    return;
  // The corner of a line has no ink. A field's text starts after its padding.
  const auto at = element.GetAbsoluteOffset(field ? Rml::BoxArea::Border
                                                  : Rml::BoxArea::Content);
  const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
  const float x = at.x + (field ? 4 : 0),
              y = at.y + (field ? size.y / 2 : 1);
  if (x < clip.x || y < clip.y || x >= clip.x + clip.width ||
      y >= clip.y + clip.height)
    return;
  const auto ink = style.color();
  probe.contrast("\"" + text + "\"", "text",
                 {ink.red, ink.green, ink.blue, ink.alpha}, probe.pixel(x, y),
                 opacity);
}

void workbench_ui_matches_fixture(const char *path) {
  const auto fixture = read_fixture(path);
  require_fields(fixture, "workbench_ui",
                 {"themes", "metrics", "backgrounds", "menu"});
  require_fields(
      fixture.at("metrics"), "metrics",
      {"tableRow", "tableFilter", "menuItem", "dialogInput", "jobProgress"});
  require_fields(fixture.at("backgrounds"), "backgrounds",
                 {"tableFilter", "menu", "dialogInput", "jobFill"});
  require_fields(fixture.at("menu"), "menu",
                 {"items", "initialFocus", "steps", "accept"});

  const auto &names = contract::builtin_themes;
  const auto &catalog = builtin_color_themes();
  const Settings settings(workbench_appearance_settings());
  const auto &picker = *settings.find(theme_setting);
  check(fixture.at("themes").size() == names.size() &&
            catalog.size() == names.size() &&
            picker.choices.size() == names.size(),
        "the UI and native settings must cover every built-in theme");
  std::array<bool, contract::builtin_themes.size()> seen{};
  CanvasHarness h{1, 640, 480};
  h.add_content_sheet(workbench_views_stylesheet);
  h.body().SetProperty("height", "100%");
  for (const auto &entry :
       fixture.at("themes").get_ref<const Json::array_t &>()) {
    const auto &name = entry.get_ref<const std::string &>();
    const auto at = std::find(names.begin(), names.end(), name);
    const auto index = static_cast<std::size_t>(at - names.begin());
    if (at == names.end() || seen[index])
      throw std::runtime_error("Unexpected or duplicate theme " + name);
    seen[index] = true;
    const auto &theme = catalog[index];
    const auto choice_it = std::find_if(
        picker.choices.begin(), picker.choices.end(),
        [&](const std::string &candidate) {
          return find_builtin_color_theme(candidate) == theme.theme;
        });
    check(choice_it != picker.choices.end() &&
              PreferencesEditor::choice_label(picker, *choice_it) ==
                  theme.label,
          "a settings row shows or selects the wrong palette");
    h.set_theme(theme.theme);
    for (const float ratio : {1.f, 2.f}) {
      if (h.context().GetDensityIndependentPixelRatio() != ratio)
        h.set_dp_ratio(ratio);
      try {
        expect("theme type", builtin_color_theme(theme.theme).type,
               h.workbench().theme_type());
        check(h.workbench().theme_label() == theme.label,
              "the active label did not follow the theme");
        WorkbenchChecks{h, fixture}.run();
      } catch (const std::exception &error) {
        throw std::runtime_error(name + " at " + std::to_string(ratio) +
                                 "x: " + error.what());
      }
    }
  }
}

void opengl_clear_preserves_filtered_tooltip_transparency() {
  CanvasHarness h{1, 900, 600};
  h.body().SetProperty("display", "block");
  h.body().SetProperty("width", "100%");
  h.body().SetProperty("height", "100%");
  h.body().SetProperty("background-color", "#336699");

  StatusBarSnapshot sb;
  sb.id = "test.status";
  sb.label = "Status";
  sb.items = {
      {"zoom", "100%", "", "Fit Diagram", "fit", true, true, false,
       StatusAlignment::Right},
  };
  const Rect sb_slot{0.f, 575.f, 900.f, 25.f};
  auto &wb = h.workbench();
  h.frame([&] { wb.place_status_bar(sb_slot, sb); });

  const Rect btn = wb.bounds(status_control_id("zoom"));
  check(btn.width > 0.f && btn.height > 0.f, "Status bar button bounds exist");
  wb.input({btn.x + btn.width * 0.5f, btn.y + btn.height * 0.5f, 0.f});
  h.frame([&] { wb.place_status_bar(sb_slot, sb); });

  const Rect tip = wb.bounds("tooltip");
  check(tip.width > 0.f && tip.width < 280.f && tip.height > 0.f &&
            tip.height < 48.f,
        "Status tooltip stays compact instead of filling large box");

  auto near_px = [](std::uint8_t a, std::uint8_t b) {
    return std::abs(static_cast<int>(a) - static_cast<int>(b)) <= 3;
  };
  const auto bg_far = h.pixel(120, 300);
  const int outside_x = std::clamp(static_cast<int>(tip.x) - 24, 16, 880);
  const int outside_y = std::clamp(static_cast<int>(tip.y) - 24, 48, 560);
  const auto bg_near_tip = h.pixel(outside_x, outside_y);
  check(near_px(bg_far[0], 51) && near_px(bg_far[1], 102) &&
            near_px(bg_far[2], 153),
        "Content background renders expected #336699 color");
  check(near_px(bg_near_tip[0], 51) && near_px(bg_near_tip[1], 102) &&
            near_px(bg_near_tip[2], 153),
        "Filtered #tooltip layer preserves transparent surroundings over "
        "content");
  check(h.log.empty(), "Tooltip GL clear test logged no RmlUi errors");
}

void closed_picker_leaves_no_pixels_in_a_shadow() {
  const CollectionSnapshot files{
      "files", "Files", CollectionState::Ready, {}, {{"one", "One"}}};
  std::vector<std::string> ids;
  for (int i = 0; i < 20; ++i)
    ids.push_back("Command " + std::to_string(i));
  std::vector<CommandContribution> commands;
  for (const auto &id : ids)
    commands.push_back({id, id});
  OverlayWidgetSpec notice;
  notice.id = "notice";
  notice.title = "Saved";
  const auto pixels = [&](bool after_picker) {
    CanvasHarness h{1, 640, 480};
    auto &wb = h.workbench();
    const auto frame = [&](bool notify) {
      h.frame([&] {
        // Its clipping region is still in effect when the notice is drawn.
        wb.place_collection(files, {0, 0, 160, 480}, "files");
        if (notify)
          wb.place_overlay(notice, {0, 0, 640, 480});
      });
    };
    frame(false);
    if (after_picker) {
      wb.open_quick_pick({"Run a command", "No matching commands"});
      wb.place_quick_pick(commands, {180, 0, 440, 480});
      wb.render_quick_pick(640, 480);
      wb.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
      wb.take_quick_pick_result();
    }
    frame(true);
    return h.pixels();
  };
  check(pixels(true) == pixels(false),
        "a notice where a picker was looks like any other");
}

void settings_panel_is_legible_in_every_theme() {
  const auto fixture =
      read_fixture(RMLUI_VISUAL_PARITY_DIR "/workbench_states.json");
  SettingsPanel p;
  using Action = SettingsPanel::Action;
  p.store.set("garden.pattern", "lines", SettingScope::Workspace);
  p.store.set("garden.spacing", 40.);
  p.open();
  // Shows an invalid draft and a problem below the rows too.
  p.request(Action::SetValue, "garden.slope", "steep");
  p.save_problem = "The disk is full.";
  p.request(Action::SetValue, "garden.author", "Linus");
  p.press(SettingsPanel::Key::Tab);
  auto &panel = *p.root().QuerySelector(".rv-settings");
  auto &list = *p.root().QuerySelector(".rv-settings-rows");
  for (const auto &info : builtin_color_themes()) {
    p.h.set_theme(info.theme);
    const parity::states::Probe probe{p.h, fixture, std::string(info.label)};
    const auto legible = [&] {
      for (auto *part : {".rv-settings-header", ".rv-settings-search",
                         ".rv-settings-sections", ".rv-settings-found",
                         ".rv-settings-status"})
        check_legible(*panel.QuerySelector(part), border_box(panel), probe);
      check_legible(list, border_box(list), probe);
    };
    for (const char *query : {"", "@modified", "no such setting"}) {
      p.request(Action::SetValue, "search", query);
      for (float next = 0; next < list.GetScrollHeight();
           next += list.GetClientHeight()) {
        list.SetScrollTop(next);
        p.draw();
        legible();
      }
    }
    p.hover("clear-search");
    legible();
    p.request(Action::SetValue, "search", "@modified");
    for (const char *part : {"reset-all", "scope/workspace", "sections/0"}) {
      if (!p.find(part))
        continue;
      p.hover(part);
      legible();
    }

    // The ring takes the place of a border. What is around it is painted
    // already.
    std::size_t rings = 0;
    for (const char *kind :
         {".rv-table-filter", ".rv-table-clear", ".rv-settings-header button",
          ".rv-settings-search button.square", ".rv-settings-scope button",
          ".rv-settings-found button", ".rv-settings-entry.selected",
          ".rv-setting:not(.rv-hidden) .rv-setting-reset",
          ".rv-setting:not(.rv-hidden) .rv-setting-field"}) {
      auto *element = panel.QuerySelector(kind);
      if (!element || !element->Focus(true))
        throw std::runtime_error(std::string("no focus on ") + kind);
      element->GetOwnerDocument()->UpdateDocument();
      const auto ink = element->GetComputedValues().border_top_color();
      const auto box = border_box(*element);
      // The clear button is inside the field, whose own border is above it.
      const float y = element->IsClassSet("rv-table-clear") ? box.y + 3 : box.y - 2;
      probe.contrast(kind, "focus", {ink.red, ink.green, ink.blue, ink.alpha},
                     probe.pixel(box.x + box.width / 2, y));
      ++rings;
    }
    check(rings == 9, "every kind of control was compared");
  }
}

void quick_pick_is_legible_in_every_theme() {
  auto fixture = read_fixture(RMLUI_VISUAL_PARITY_DIR "/workbench_states.json");
  // The GPU rounds the translucent fill of a selected row by up to one step.
  fixture["minimumContrast"]["text"] = 4.45;
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  std::vector<CommandContribution> items{
      {"plant", "Plant a row", "Beds", "Ctrl+P"},
      {"water", "Water the beds", "Beds", "Ctrl+W"},
      {"sell", "Sell the harvest", "Market"}};
  for (auto &item : items)
    item.detail = "Every bed";
  items.back().enabled = false;
  items.back().disabled_reason = "Nothing is ripe yet";
  for (const bool grouped : {true, false}) {
    QuickPickPrompt prompt{"Run a command", "No matching commands"};
    prompt.grouped = grouped;
    for (const auto &info : builtin_color_themes()) {
      h.set_theme(info.theme);
      const parity::states::Probe probe{h, fixture, std::string(info.label)};
      wb.open_quick_pick(prompt);
      const auto draw = [&] {
        h.frame();
        wb.place_quick_pick(items, {100, 40, 700, 500});
        wb.render_quick_pick(900, 600);
      };
      draw();
      auto &surface = *Rml::GetContext("rmlui-visual-quick-pick")
                           ->GetDocument(0)
                           ->GetElementById("quick-pick");
      check_legible(surface, border_box(surface), probe);
      const auto row = wb.quick_pick_bounds("water");
      wb.input_quick_pick({{row.x + 5, row.y + 5}, {}, {}});
      draw();
      check_legible(surface, border_box(surface), probe);
      wb.close_quick_pick();
    }
  }
}

// The browser derives the same colors for the same themes.
void corrected_colors_match_the_web() {
  const auto token = [](BuiltinTheme id, const std::string &name) {
    const auto &theme = builtin_color_theme(id);
    const auto sheet = design_tokens_stylesheet(
        resolve_colors(vscode_color_registry(), theme), theme.type);
    const auto key = "--workbench-contrast-" + name + ": ";
    const auto from = sheet.find(key) + key.size();
    return sheet.substr(from, sheet.find(';', from) - from);
  };
  const std::string raw = "var(--vscode-focusBorder)";
  expect("a legible color", raw, token(BuiltinTheme::Dark2026, "dialog-focus"));
  expect("a focus ring", std::string("#546fc0ff"),
         token(BuiltinTheme::MonokaiDimmed, "dialog-focus"));
  expect("a light focus ring", std::string("#997e60ff"),
         token(BuiltinTheme::SolarizedLight, "dialog-focus"));
  expect("an error", std::string("#c6413aff"),
         token(BuiltinTheme::LightModern, "dialog-error"));
  expect("a picker heading", std::string("#686f77ff"),
         token(BuiltinTheme::LightModern, "quick-pick-heading"));
  expect("a picker detail", std::string("#6b6b6bff"),
         token(BuiltinTheme::QuietLight, "quick-pick-detail"));
  expect("a selected picker row", std::string("#616161ff"),
         token(BuiltinTheme::SolarizedLight, "quick-pick-selection"));
  expect("a placeholder", std::string("#000000ff"),
         token(BuiltinTheme::SolarizedLight, "placeholder"));
}

void interface_scale_resizes_the_text_of_every_view() {
  SettingsPanel p;
  auto &wb = p.h.workbench();
  p.h.add_content_sheet(workbench_views_stylesheet);
  TablePane table(wb, [](auto &&...) {}, {});
  table.place({80, 40, 480, 300});
  table.set_visible(true);
  table.update(mounted_records(), "Records");
  JobsViewPane jobs(p.h.body(), [](auto &&...) {});
  jobs.update({"tasks", 1, {{"import", "Import", "Reading", "", .4, true}}});
  DialogOverlay dialog(p.h.body(), [](auto &&) {});
  DialogState question;
  question.id = "close";
  question.open = true;
  question.title = "Close the garden?";
  question.message = "Your last change is not saved.";
  question.actions = {{"close", "Close", true, false}};
  dialog.update(question);
  p.open();
  wb.open_quick_pick({"Run a command", "No matching commands"});

  constexpr auto chrome = "rmlui-visual-workbench", panes = "rmlui-visual-panes",
                 picker = "rmlui-visual-quick-pick", content = "canvas-test";
  const std::pair<const char *, const char *> texts[] = {
      {panes, ".rv-settings-heading"},
      {panes, ".rv-settings-search .rv-table-filter"},
      {panes, ".rv-settings-entry"},
      {panes, ".rv-settings-category"},
      {panes, ".rv-setting-title"},
      {panes, ".rv-setting-hint"},
      {panes, ".rv-setting-control select"},
      {panes, ".rv-setting-field"},
      {panes, ".rv-setting-unit"},
      {panes, ".rv-table-row .rv-table-cell"},
      {panes, ".rv-pane-tooltip"},
      {picker, "#quick-pick-search"},
      {picker, ".quick-pick-row .quick-pick-label"},
      {chrome, "#toolbar"},
      {chrome, "#tooltip"},
      {content, ".rv-dialog-title"},
      {content, ".rv-dialog-message"},
      {content, ".rv-job-heading strong"},
  };
  std::vector<std::pair<float, float>> normal;
  for (const float scale : {1.f, 2.f}) {
    p.frame.scale = scale;
    p.h.set_dp_ratio(scale);
    p.draw();
    wb.place_quick_pick({{"plant", "Plant a row", "Garden"}},
                        {200, 40, 600, 400});
    p.h.context().Update();
    for (std::size_t i = 0; i < std::size(texts); ++i) {
      const auto &[context, selector] = texts[i];
      const auto *element =
          Rml::GetContext(context)->GetDocument(0)->QuerySelector(selector);
      if (!element)
        throw std::runtime_error(std::string("no ") + selector);
      const auto &style = element->GetComputedValues();
      const std::pair size{style.font_size(), style.line_height().value};
      if (scale == 1)
        normal.push_back(size);
      else if (std::abs(size.first - 2 * normal[i].first) > .1f ||
               std::abs(size.second - 2 * normal[i].second) > .1f)
        throw std::runtime_error(
            std::string(selector) + " goes from " +
            std::to_string(normal[i].first) + " to " +
            std::to_string(size.first) + " px, with lines of " +
            std::to_string(normal[i].second) + " and " +
            std::to_string(size.second) + " px");
    }
  }
}

void installed_fonts_draw_every_language() {
  CanvasHarness h{1, 640, 200};
  struct English {
    ~English() { select_language("en"); }
  } restore;
  const auto show = [&](std::string_view text, std::string_view attributes) {
    h.body().SetInnerRML("<div style=\"font-size: 64px; color: white;\"" +
                         std::string(attributes) + ">" + std::string(text) +
                         "</div>");
    h.frame();
    return h.pixels();
  };
  select_language("en");
  const auto missing = show("\xef\xbf\xbe", ""); // No font draws U+FFFE.
  check(font_covers_language("en") && font_covers_language("de"),
        "the bundled font has the letters of Western Europe");
  for (const auto &info : locales()) {
    const auto letters = language_letters(info.locale);
    // A computer without a font for a language cannot choose it.
    if (letters.empty() || !font_covers_language(info.locale))
      continue;
    std::set<std::vector<std::uint8_t>> shapes{missing};
    for (const char32_t letter : letters) {
      const auto text = Rml::StringUtilities::ToUTF8(
          static_cast<Rml::Character>(letter));
      const auto drawn =
          show(text, " lang=\"" + std::string(info.locale) + "\"");
      if (drawn == missing || drawn == show(" ", ""))
        throw std::runtime_error(std::string(info.locale) + " lacks " + text);
    }
  }

  // The same character, as Chinese and as Japanese readers write it.
  const auto own_font = [](std::string_view region) {
    for (const auto *font : system_fonts(region))
      if (font->language == region && !find_system_font(font->regular).empty())
        return true;
    return false;
  };
  if (!own_font("zh-CN") || !own_font("ja"))
    return;
  constexpr auto character = "直";
  const auto chinese = show(character, " lang=\"zh-CN\""),
             japanese = show(character, " lang=\"ja\"");
  check(chinese != japanese, "a language tag selects the regional shape");
  select_language("zh-CN");
  check(show(character, "") == chinese,
        "text without a tag has the shape of the interface language");
  select_language("ja");
  h.frame();
  check(h.pixels() == japanese,
        "a switch of the language redraws text that stays the same");
}

} // namespace

int main(int argc, char **argv) {
  if (argc > 2)
    return 2;
  const char *ui_fixture =
      argc == 2 ? argv[1] : RMLUI_VISUAL_PARITY_DIR "/workbench_ui.json";
  return run_cases("workbench_views_visual_test.cpp", {
          {"workbench UI parity", [&] { workbench_ui_matches_fixture(ui_fixture); }},
          {"native chrome",
           [] {
             parity::chrome::check_chrome(read_fixture(
                 RMLUI_VISUAL_PARITY_DIR "/workbench_chrome.json"));
           }},
          {"native navigation",
           [] {
             parity::navigation::check_navigation(read_fixture(
                 RMLUI_VISUAL_PARITY_DIR "/workbench_navigation.json"));
           }},
          {"native semantics",
           [] {
             parity::semantics::check_semantics(read_fixture(
                 RMLUI_VISUAL_PARITY_DIR "/workbench_semantics.json"));
           }},
          {"native states",
           [] {
             parity::states::check_states(read_fixture(
                 RMLUI_VISUAL_PARITY_DIR "/workbench_states.json"));
           }},
          {"native screenshot",
           [] {
             parity::visual::check_visual(read_fixture(
                 RMLUI_VISUAL_PARITY_DIR "/workbench_visual.json"));
           }},
          {"opengl clear preserves filtered tooltip transparency",
           opengl_clear_preserves_filtered_tooltip_transparency},
          {"closed picker pixels", closed_picker_leaves_no_pixels_in_a_shadow},
          {"Settings contrast", settings_panel_is_legible_in_every_theme},
          {"Quick Pick contrast", quick_pick_is_legible_in_every_theme},
          {"corrected colors", corrected_colors_match_the_web},
          {"interface scale", interface_scale_resizes_the_text_of_every_view},
          {"fonts for every language", installed_fonts_draw_every_language},
  });
}
