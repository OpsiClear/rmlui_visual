#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/table_pane.hpp>
#include "workbench_views_harness.hpp"
#include "workbench_semantics.hpp"
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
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

// Reports text that sticks out of its own box or out of the panel.
void check_text_fits(Rml::Element &element, Rect panel) {
  const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Border);
  const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
  if (auto *text = dynamic_cast<Rml::ElementText *>(&element)) {
    if (text->GetText().empty())
      return;
    auto &parent = *element.GetParentNode();
    for (const auto &line : text->GetLines()) {
      const float right =
          offset.x + line.position.x +
          static_cast<float>(
              Rml::ElementUtilities::GetStringWidth(text, line.text));
      if (right > panel.x + panel.width + 1 ||
          parent.GetScrollWidth() > parent.GetClientWidth() + 1)
        throw std::runtime_error("\"" + line.text + "\" is cut off");
    }
    return;
  }
  // A field scrolls its text, and a list elides its value.
  if (!element.IsVisible() || element.GetTagName() == "input" ||
      element.GetTagName() == "select")
    return;
  if (offset.x < panel.x - 1 || offset.x + size.x > panel.x + panel.width + 1)
    throw std::runtime_error(element.GetAddress() + " leaves the panel");
  for (int i = 0; i < element.GetNumChildren(); ++i)
    check_text_fits(*element.GetChild(i), panel);
}

void settings_panel_saves_and_refuses_typed_values() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  using Action = SettingsPanel::Action;
  p.open();
  check(p.focused("search"), "the panel opens with the focus in the search");

  p.replace("garden.spacing", U"48");
  check(p.number("garden.spacing") == 28, "typing alone saves nothing");
  p.press(Key::Accept);
  check(p.number("garden.spacing") == 48 && p.focused("garden.spacing") &&
            p.find("garden.spacing/modified"),
        "Enter saves a number, marks its row and stays in the field");
  p.replace("garden.spacing", U"960");
  p.press(Key::Accept);
  check(p.number("garden.spacing") == 48 &&
            p.at("garden.spacing").value == "960" &&
            p.at("garden.spacing/problem").name ==
                "Enter a number from 18 to 96.",
        "a number out of range stays in the field, unsaved, with the reason");
  p.press(Key::Backspace);
  check(p.number("garden.spacing") == 48 && !p.find("garden.spacing/problem"),
        "the reason goes as soon as the text is valid");
  p.press(Key::Tab);
  check(p.number("garden.spacing") == 96 && !p.focused("garden.spacing"),
        "leaving a field saves it");

  p.request(Action::Focus, "garden.spacing");
  p.press(Key::Up);
  check(p.number("garden.spacing") == 96, "a step stays within the range");
  p.press(Key::Down);
  check(p.number("garden.spacing") == 94, "Down takes one step");
  p.request(Action::Focus, "garden.slope");
  p.press(Key::Up);
  check(p.number("garden.slope") == .3 && p.at("garden.slope").value == "0.3",
        "a step leaves no noise of binary fractions");
  p.replace("garden.slope", U"2,5");
  p.press(Key::Accept);
  check(p.number("garden.slope") == 2.5,
        "a comma can stand before the decimals");
  p.replace("garden.slope", U"steep");
  p.press(Key::Accept);
  check(p.number("garden.slope") == 2.5 &&
            p.at("garden.slope/problem").name == "Enter a number.",
        "a word is no number");
  p.pane.close();
  p.open();
  check(p.at("garden.slope").value == "2.5" && !p.find("garden.slope/problem"),
        "closing drops a draft that cannot be saved");

  p.replace("garden.author", U"Grace");
  p.press(Key::Tab);
  check(p.text("garden.author") == "Grace" && p.focused("garden.folder"),
        "Tab saves one text and goes on to the next");
  p.type(U"beds/");
  p.store.set("garden.snap", "on");
  p.draw();
  check(p.at("garden.folder").value == "beds/" &&
            p.text("garden.folder").empty() &&
            p.at("garden.snap").checked == true,
        "a draft outlives a change elsewhere, which shows at once");
  p.type(U"new");
  p.pane.close();
  check(p.text("garden.author") == "Grace" &&
            p.text("garden.folder") == "beds/new",
        "closing saves a valid draft, and each field keeps its own text");
  p.open();
  check(!p.request(Action::SetValue, "garden.folder", std::string(1025, 'x')) &&
            p.text("garden.folder") == "beds/new" &&
            p.at("garden.folder/problem").live,
        "a text over the limit is refused");

  p.save_problem = "The disk is full.";
  p.request(Action::SetValue, "garden.author", "Linus");
  check(p.text("garden.author") == "Linus" && p.at("status").live &&
            p.at("status").name.find("The disk is full.") != std::string::npos,
        "a failed save keeps the change and tells why");
  p.save_problem.clear();
  p.request(Action::SetValue, "garden.author", "Grace");
  check(!p.find("status"), "the next save clears the message");
}

void settings_panel_previews_choices_before_saving() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  p.open();
  p.type(U"beds");
  p.click("garden.snap");
  check(p.text("garden.snap") == "on" && p.at("garden.snap").checked == true &&
            p.focused("garden.snap"),
        "a click checks a box");
  auto &row = *p.root().QuerySelector(".rv-setting:not(.rv-hidden)");
  const auto title = row.QuerySelector(".rv-setting-title")
                         ->GetAbsoluteOffset(Rml::BoxArea::Border);
  QuickPickInput press;
  press.pointer = {title.x + 5, title.y + 5, 0, true};
  p.pane.input(press);
  press.pointer.down = false;
  press.pointer.up = true;
  p.pane.input(press);
  p.draw();
  check(p.text("garden.snap") == "off" && p.focused("garden.snap"),
        "a click on the title does the same");
  p.click("garden.snap");
  QuickPickInput space;
  space.pointer.space = true;
  p.pane.input(space);
  p.draw();
  check(p.text("garden.snap") == "off", "Space clears it");
  p.press(Key::Accept);
  check(p.text("garden.snap") == "on", "Enter checks it");

  p.click("garden.pattern");
  check(p.at("garden.pattern").expanded == true, "a click opens the choices");
  p.press(Key::Down);
  check(p.at("garden.pattern/lines").selected == true &&
            p.text("garden.pattern") == "dots",
        "an arrow key only previews a choice");
  p.press(Key::Dismiss);
  check(p.pane.is_open() && p.at("garden.pattern").expanded == false &&
            p.at("garden.pattern").value == "Dots" &&
            p.text("garden.pattern") == "dots",
        "Escape takes the preview back and leaves the panel open");
  p.press(Key::Down);
  p.press(Key::Accept);
  check(p.text("garden.pattern") == "lines" &&
            p.at("garden.pattern").value == "Lines" &&
            p.at("garden.pattern").expanded == false,
        "Enter saves the previewed choice");
  // Hovering redraws, which replaces the described controls. Read them only after it.
  const auto tooltip = [&] {
    p.hover("garden.pattern");
    auto &tip = *p.root().QuerySelector(".rv-pane-tooltip");
    return tip.IsVisible() ? tip.GetInnerRML() : std::string();
  };
  const auto explains_its_value = [&] {
    const auto shown = tooltip();
    return shown == p.at("garden.pattern").value;
  };
  p.click("garden.pattern");
  p.click("garden.pattern/waves");
  check(p.text("garden.pattern") == "waves" && explains_its_value(),
        "a value that is cut off shows whole in a tooltip");
  p.pane.close();
  p.open();
  p.type(U"beds");
  check(explains_its_value(), "and does so as soon as the panel opens");
  p.click("garden.pattern");
  p.click("garden.pattern/dots");
  check(p.text("garden.pattern") == "dots" &&
            !p.find("garden.pattern/modified") && tooltip().empty(),
        "a click saves a choice, and the default counts as unmodified");
}

void settings_panel_follows_new_definitions() {
  SettingsPanel p;
  p.open();
  p.replace("garden.author", U"Grace");
  auto all = SettingsPanel::definitions();
  auto &hives = all.emplace_back();
  hives.id = "extension.bees.hives";
  hives.title = "Hives";
  hives.category = "Bees";
  hives.owner = "Beekeeper";
  hives.initial = 2.;
  p.store.define(all);
  p.draw();
  check(p.at(hives.id).value == "2" && p.at("garden.author").value == "Grace" &&
            p.text("garden.author") == "Grace" && p.focused("garden.author"),
        "a new extension adds its row and disturbs neither edit nor focus");
  // A reload removes the extension and adds the next version of it.
  p.request(AccessibleAction::Focus, hives.id);
  hives.title = "Beehives";
  p.store.define(SettingsPanel::definitions());
  p.store.define(all);
  p.draw();
  check(p.at(hives.id).name == "Beehives" && p.focused(hives.id),
        "a reload between two frames updates the row in place");
  p.store.define(SettingsPanel::definitions());
  p.draw();
  check(!p.find(hives.id) && p.focused("search"),
        "the search takes the focus of a row that goes away");
}

void settings_panel_searches_and_resets() {
  SettingsPanel p;
  using Action = SettingsPanel::Action;
  const auto sections = [&] {
    return std::count_if(p.tree.controls.begin(), p.tree.controls.end(),
                         [](const auto &control) {
                           return control.role == AccessibleRole::ListItem;
                         });
  };
  p.open();
  const auto all = sections();
  p.type(U"align");
  check(p.find("garden.snap") && !p.find("garden.pattern") &&
            !p.find(theme_setting) && sections() == 1 &&
            p.at("found").name == "1 setting found",
        "a keyword finds its setting and hides the other rows and sections");
  p.click("clear");
  check(p.at("search").value.empty() && p.focused("search") &&
            p.find(theme_setting) && !p.find("found") && sections() == all,
        "the clear button brings every row back");

  p.type(U"@modified");
  check(p.at("found").name == "No matching settings" && sections() == 0,
        "nothing is modified at first");
  p.click("clear-search");
  check(p.focused("search") && sections() == all,
        "the empty result offers to clear the search");
  p.store.set("garden.spacing", 40.);
  p.store.set(density_setting, "compact");
  p.request(Action::SetValue, "search", "@modified");
  check(p.at("found").name == "2 settings found" &&
            p.at("garden.spacing/reset").name == "Reset Row spacing" &&
            p.at("garden.spacing").help.find("Modified") != std::string::npos,
        "@modified lists the changed settings");
  p.click("garden.spacing/reset");
  check(p.number("garden.spacing") == 28 && p.focused("garden.spacing") &&
            !p.find("garden.spacing/modified") &&
            p.at("found").name == "2 settings found",
        "a reset row stays with the focus until the query changes");
  p.request(Action::SetValue, "search", "");
  p.request(Action::Focus, density_setting);
  p.click(std::string(density_setting) + "/reset");
  check(p.text(density_setting) == "default" &&
            !p.find(std::string(density_setting) + "/reset") &&
            p.focused(density_setting),
        "the focus moves from the vanished button to its control");
}

void settings_panel_filters_and_resets_modified_settings() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  using Action = SettingsPanel::Action;
  p.open();
  p.click("modified");
  check(p.at("search").value == "@modified" &&
            p.at("modified").checked == true && p.focused("modified") &&
            p.at("found").name == "No matching settings" &&
            !p.find("reset-all"),
        "the filter button searches for modified settings, of which there are "
        "none yet");
  p.press(Key::Accept);
  check(p.at("search").value.empty() && p.at("modified").checked == false,
        "it takes the filter back");
  p.request(Action::SetValue, "search", "beds  @Modified");
  check(p.at("modified").checked == true, "a typed filter presses it too");
  p.click("modified");
  check(p.at("search").value == "beds", "the other words stay");

  p.store.set("garden.spacing", 30.);
  p.store.set("garden.pattern", "lines");
  p.store.set(density_setting, "compact");
  p.store.set(previous_theme_setting, "abyss");
  p.request(Action::SetValue, "search", "@modified");
  check(p.at("found").name == "3 settings found" &&
            !p.find(previous_theme_setting) &&
            p.at("reset-all").name == "Reset All",
        "the count leaves out what the panel never shows");
  p.request(Action::Focus, "garden.spacing");
  p.press(Key::Down);
  check(p.number("garden.spacing") == 28 && p.focused("garden.spacing") &&
            !p.find("garden.spacing/modified"),
        "a value that passes its default keeps its row and the focus");
  p.press(Key::Down);

  const auto values = [&] {
    return std::tuple(p.number("garden.spacing"), p.text("garden.pattern"),
                      p.text(density_setting));
  };
  const auto changed = std::tuple(26., std::string("lines"), std::string("compact"));
  const auto defaults = std::tuple(28., std::string("dots"), std::string("default"));
  p.saves = 0;
  p.click("reset-all");
  check(values() == defaults && p.saves == 1 &&
            p.text(previous_theme_setting) == "abyss",
        "Reset All resets the results in one save, and nothing else");
  check(p.at("reset-all").name == "Undo: Reset All" && p.focused("reset-all") &&
            p.find("garden.pattern") && p.at("found").name == "3 settings found",
        "the rows stay, and the button offers to undo");
  p.press(Key::Accept);
  check(values() == changed && p.saves == 2 &&
            p.at("reset-all").name == "Reset All" && p.focused("reset-all"),
        "Undo brings every value back in one save");

  auto twice = p.hover("reset-all");
  for (int i = 0; i < 2; ++i) {
    twice.pointer.down = true;
    twice.pointer.up = false;
    p.pane.input(twice);
    twice.pointer.down = false;
    twice.pointer.up = true;
    p.pane.input(twice);
  }
  p.draw();
  check(values() == defaults && p.at("reset-all").name == "Undo: Reset All",
        "a double click resets once");
  p.store.set("garden.author", "Grace");
  p.draw();
  check(p.at("reset-all").name == "Reset All" && p.find("garden.author"),
        "a change elsewhere ends the offer to undo");
  p.click("reset-all");
  p.request(Action::SetValue, "search", "beds @modified");
  check(p.at("found").name == "No matching settings" && !p.find("reset-all"),
        "so does another query");

  p.store.set("garden.snap", "on");
  p.draw();
  const auto top = p.at("garden.snap").bounds.y;
  p.click("garden.snap/reset");
  check(!p.find("reset-all") && p.at("garden.snap").bounds.y == top,
        "a row stays in its place when there is nothing left to reset");

  p.store.set("garden.spacing", 40.);
  p.store.set("garden.author", "Grace");
  p.store.set("garden.pattern", "waves");
  p.store.set("garden.pattern", "lines", SettingScope::Workspace);
  p.request(Action::SetValue, "search", "@modified row spacing");
  p.click("reset-all");
  check(p.number("garden.spacing") == 28 && p.text("garden.author") == "Grace",
        "Reset All leaves modified settings outside the results alone");
  p.request(Action::SetValue, "search", "@modified");
  p.request(Action::Invoke, "scope/workspace");
  check(p.at("found").name == "1 setting found", "the workspace has one value");
  const auto pattern = [&](SettingScope scope) {
    const auto *value =
        p.store.settings().override_value(scope, "garden.pattern");
    return value ? std::get<std::string>(*value) : std::string();
  };
  p.request(Action::Invoke, "reset-all");
  check(pattern(SettingScope::Workspace).empty() &&
            pattern(SettingScope::User) == "waves",
        "Reset All belongs to the scope shown");
  p.request(Action::Invoke, "reset-all");
  check(pattern(SettingScope::Workspace) == "lines", "and so does Undo");
}

void settings_panel_enters_a_section_by_keyboard() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  using Action = SettingsPanel::Action;
  p.open();
  const auto entry = [&](std::string_view name) {
    for (const auto &control : p.tree.controls)
      if (control.role == AccessibleRole::ListItem && control.name == name)
        return control.id.substr(control.id.rfind("sections/"));
    throw std::runtime_error("no section " + std::string(name));
  };
  const auto beds = entry("Beds");
  p.request(Action::Focus, entry("General"));
  for (int i = 0; i < 6 && !p.focused(beds); ++i)
    p.press(Key::Down);
  QuickPickInput space;
  space.pointer.space = true;
  p.pane.input(space);
  p.draw();
  check(p.focused(beds) && p.at(beds).selected == true,
        "arrow keys and Space only scroll to a section");
  p.press(Key::Tab);
  check(p.focused("garden.snap"), "Tab goes on to its first setting");
  p.press(Key::Tab);
  p.press(Key::Tab, true);
  p.press(Key::Tab, true);
  check(p.focused(beds), "Shift+Tab leads back to the section");

  p.store.set("garden.snap", "on");
  p.draw();
  p.press(Key::Accept);
  check(p.focused("garden.snap") && p.text("garden.snap") == "on",
        "Enter does the same, and passes the button that resets it");
  p.press(Key::Tab, true);
  check(p.focused("garden.snap/reset"), "which Shift+Tab reaches");
  p.press(Key::Tab, true);
  check(p.focused(beds), "before the section");

  p.request(Action::Focus, "garden.slope");
  p.press(Key::Tab);
  p.press(Key::Tab, true);
  check(p.focused("garden.slope"),
        "between two rows Shift+Tab takes back a Tab across sections");

  p.frame.width = 500;
  p.draw();
  const std::string option = beds;
  p.request(Action::Expand, "sections");
  check(p.request(Action::Select, option), "a narrow window has a menu instead");
  p.request(Action::Focus, "sections");
  p.press(Key::Tab);
  check(p.focused("garden.snap/reset") || p.focused("garden.snap"),
        "from which Tab enters the chosen section");
  p.press(Key::Tab, true);
  if (!p.focused("sections"))
    p.press(Key::Tab, true);
  check(p.focused("sections"), "and Shift+Tab returns to it");
}

void settings_panel_finds_choices_by_key() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  p.open();
  const std::string theme = theme_setting, language = language_setting;
  const auto menu = [&](std::string_view label) {
    Rml::ElementList menus;
    p.root().GetElementsByTagName(menus, "select");
    for (auto *element : menus)
      if (element->GetAttribute<Rml::String>("aria-label", "") == label)
        return static_cast<Rml::ElementFormControlSelect *>(element);
    throw std::runtime_error("no list " + std::string(label));
  };
  // The option that the keys reached, which must be in view.
  const auto reached = [&](std::string_view label) {
    p.draw();
    auto *option = menu(label)->GetOption(menu(label)->GetSelection());
    check(holds(border_box(*option->GetParentNode()), border_box(*option)),
          "the open list scrolls to the option");
    return option->GetInnerRML();
  };
  // A phrase ends after a pause, so its events come without a frame between.
  const auto type = [&](std::initializer_list<std::u32string_view> events) {
    for (const auto text : events) {
      QuickPickInput event;
      if (text == U" ") {
        event.pointer.space = true;
        p.pane.input(event);
      }
      event.pointer.space = false;
      event.text = text;
      p.pane.input(event);
    }
  };
  p.click(theme);
  p.press(Key::End);
  check(reached("Color theme") ==
            std::prev(contract::theme_labels.end())->label &&
            p.text(theme_setting).empty(),
        "End goes to the last choice of an open list and saves nothing");
  p.press(Key::Home);
  check(reached("Color theme").find("Default") == 0, "Home goes to the first");
  type({U"m", U"onokai d"});
  check(reached("Color theme") == "Monokai Dimmed",
        "typed letters find a choice");
  p.press(Key::Home);
  type({U"s"});
  const auto first = reached("Color theme");
  type({U"s"});
  check(first == "Solarized Dark" &&
            reached("Color theme") == "Solarized Light",
        "the same letter again goes to the next one");
  p.press(Key::Home);
  type({U"dark", U" ", U"h"});
  check(reached("Color theme") == "Dark High Contrast" &&
            p.at(theme).expanded == true && p.text(theme_setting).empty(),
        "a space within a name does not choose");
  p.press(Key::Accept);
  check(p.text(theme_setting) == "hc-dark" && p.at(theme).expanded == false,
        "Enter chooses what the letters found");

  p.request(AccessibleAction::Focus, language);
  type({U"deu"});
  check(reached("Display language") == "Deutsch" &&
            p.at(language).expanded == true && p.text(language_setting) == "auto",
        "letters open a closed list");
  p.press(Key::Dismiss);
  check(p.at(language).expanded == false && p.at(language).value != "Deutsch",
        "Escape takes the preview back");
  p.request(AccessibleAction::Focus, "garden.snap");
  type({U"d"});
  check(p.at("search").value.empty() && p.text("garden.snap") == "off",
        "letters elsewhere do nothing");
}

void settings_panel_tells_the_scopes_apart() {
  SettingsPanel p;
  using Action = SettingsPanel::Action;
  p.open();
  check(!p.find("scope"), "a host without workspace values offers no scopes");
  const auto help = [&](std::string_view text) {
    return p.at("garden.pattern").help.find(text) != std::string::npos;
  };
  p.store.set("garden.pattern", "lines", SettingScope::Workspace);
  p.draw();
  check(p.at("scope/user").selected == true &&
            p.at("garden.pattern").value == "Dots" &&
            !p.find("garden.pattern/reset") &&
            help("This workspace uses Lines instead."),
        "the user's own value shows, with the workspace's named below");
  p.request(Action::SetValue, "search", "@modified");
  check(!p.find("garden.pattern") && p.find("clear-search"),
        "the user has modified nothing");
  p.request(Action::Invoke, "scope/workspace");
  check(p.find("garden.pattern") && p.at("found").name == "1 setting found",
        "the workspace has");
  p.request(Action::SetValue, "search", "");
  p.request(Action::Invoke, "scope/workspace");
  check(p.at("garden.pattern").value == "Lines" &&
            p.request(Action::Invoke, "garden.pattern/reset") &&
            p.text("garden.pattern") == "dots" && p.find("scope"),
        "a reset removes the workspace's last value and keeps the scopes in "
        "view");
  p.request(Action::SetValue, "garden.author", "Bed team");
  check(p.store.settings().override_value(SettingScope::Workspace,
                                          "garden.author") &&
            !p.store.settings().override_value(SettingScope::User,
                                               "garden.author"),
        "an edit goes to the selected scope");

  p.replace("garden.folder", U"shared");
  p.request(Action::Invoke, "scope/user");
  check(p.store.settings().override_value(SettingScope::Workspace,
                                          "garden.folder") &&
            p.text("garden.folder") == "shared" &&
            p.at("garden.folder").value.empty(),
        "a change of the scope first saves the draft in the old one");
  p.store.set("garden.pattern", "lines", SettingScope::Session);
  p.draw();
  check(p.at("garden.pattern").value == "Lines" &&
            !p.find("garden.pattern/modified") &&
            help("Set for this session only."),
        "a session value shows as such and not as modified");
  p.request(Action::Expand, "garden.pattern");
  p.request(Action::Select, "garden.pattern/dots");
  check(p.text("garden.pattern") == "dots" &&
            !p.store.settings().override_value(SettingScope::Session,
                                               "garden.pattern") &&
            !help("session"),
        "a choice ends the session value");

  p.frame.contrast.emplace();
  p.draw();
  check(p.at(theme_setting).help.find("Your choice is kept.") !=
            std::string::npos,
        "the theme's row tells when the system's colors replace it");
}

void settings_panel_closes_in_steps_and_returns_the_focus() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  auto &wb = p.h.workbench();
  wb.set_activity({{"files", "Files", "$(search)", true}});
  wb.place_rail(0, 0, 480);
  p.draw();
  check(wb.focus_section(Section::Activity) && !wb.modal_open(),
        "an Activity Bar button has the focus");
  p.open();
  check(wb.modal_open() && !wb.keyboard_active() && p.pane.caret(),
        "the open panel takes the keyboard from the workbench");
  p.type(U"pattern");
  p.click("garden.pattern");
  p.press(Key::Dismiss);
  check(p.pane.is_open() && p.at("garden.pattern").expanded == false &&
            p.at("search").value == "pattern",
        "the first Escape closes the open list");
  p.press(Key::Dismiss);
  check(p.pane.is_open() && p.at("search").value.empty() &&
            p.focused("search"),
        "the next one clears the search");
  p.press(Key::Dismiss);
  check(!p.pane.is_open() && !wb.modal_open() &&
            wb.focused_control() == "files" && !p.pane.input({}),
        "the last one closes the panel, and the button has the focus again");
  p.open();
  p.click("close");
  check(!p.pane.is_open() && wb.bounds("tooltip").width == 0,
        "a click on Close leaves no tooltip of that button");

  TablePane table(wb, [](auto &&...) {}, {});
  table.place({80, 40, 480, 300});
  table.set_visible(true);
  table.update(mounted_records(), "Records");
  p.draw();
  AccessibilityFrame tree;
  wb.describe_accessibility(tree);
  const auto filter =
      parity::semantics::node(tree, AccessibleRole::Edit, "Filter rows").id;
  const auto filter_text = [&] {
    AccessibilityFrame now;
    wb.describe_accessibility(now);
    return parity::semantics::node(now, AccessibleRole::Edit, "Filter rows")
        .value;
  };
  table.accessibility_request({AccessibleAction::Focus, filter, {}});
  table.input({{}, U"Row", {}});
  check(filter_text() == "Row", "a table's filter takes text");
  p.open();
  table.input({{}, U"x", {}});
  p.type(U"slope");
  check(p.at("search").value == "slope", "the search has the focus now");
  p.pane.close();
  p.draw();
  table.input({{}, U" 1", {}});
  check(filter_text() == "Row 1",
        "a covered field takes no text and continues where it was");
}

void settings_panel_takes_all_input_of_the_window() {
  SettingsPanel p;
  auto &wb = p.h.workbench();
  wb.set_activity({{"files", "Files", "$(search)", true}});
  wb.place_rail(0, 0, 480);

  struct Counter final : Rml::EventListener {
    int events = 0;
    void ProcessEvent(Rml::Event &) override { ++events; }
  } content;
  auto &body = p.h.body();
  body.SetInnerRML("<input type=\"text\" id=\"note\" style=\"display: block; "
                   "width: 900px; height: 700px;\"/>");
  auto *note = static_cast<Rml::ElementFormControlInput *>(
      body.GetOwnerDocument()->GetElementById("note"));
  for (const char *type : {"mousedown", "mouseup", "click", "mousemove",
                           "mousescroll", "keydown", "keyup", "textinput"})
    body.AddEventListener(type, &content, true);

  int shortcuts = 0;
  GlfwInputOptions options;
  options.key = [&](int, int action, int) {
    shortcuts += action == GLFW_PRESS;
    return false;
  };
  options.cycle_focus = [&](int) { ++shortcuts; };
  auto *window = glfwGetCurrentContext();
  GlfwInput router(window, wb, p.h.context(), std::move(options));
  const auto key = glfwSetKeyCallback(window, nullptr);
  glfwSetKeyCallback(window, key);
  const auto character = glfwSetCharCallback(window, nullptr);
  glfwSetCharCallback(window, character);
  const auto cursor = glfwSetCursorPosCallback(window, nullptr);
  glfwSetCursorPosCallback(window, cursor);
  const auto wheel = glfwSetScrollCallback(window, nullptr);
  glfwSetScrollCallback(window, wheel);
  // A key held long enough to repeat.
  const auto tap = [&](int code, int mods = 0) {
    for (const int action : {GLFW_PRESS, GLFW_REPEAT, GLFW_RELEASE})
      key(window, code, 0, action, mods);
    p.h.context().Update();
    p.draw();
  };
  const auto write = [&](unsigned code) {
    character(window, code);
    p.h.context().Update();
    p.draw();
  };
  // GlfwInput reads the position of a press from the real cursor, so presses go
  // to the panel and to the workbench directly.
  const auto click = [&](float x, float y, auto &&send) {
    Input pointer;
    pointer.x = x;
    pointer.y = y;
    for (const bool down : {true, false}) {
      pointer.down = down;
      pointer.up = !down;
      send(pointer);
    }
    p.draw();
  };

  p.h.frame();
  note->Focus();
  tap(GLFW_KEY_A);
  write('a');
  cursor(window, 500, 400);
  check(note->GetValue() == "a" && shortcuts == 1 && content.events > 0,
        "without the panel the content has the input");

  p.open();
  content.events = shortcuts = 0;
  for (const char32_t code : U"beds")
    if (code)
      write(code);
  tap(GLFW_KEY_F6);
  tap(GLFW_KEY_P, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
  tap(GLFW_KEY_ENTER);
  check(p.at("search").value == "beds" && p.focused("search"),
        "typed text goes to the search");
  cursor(window, 500, 400);
  wheel(window, 0, -1);
  tap(GLFW_KEY_ESCAPE);
  check(p.pane.is_open(), "a held Escape only clears the search");
  tap(GLFW_KEY_ESCAPE);
  check(!p.pane.is_open() && content.events == 0 && shortcuts == 0 &&
            note->GetValue() == "a",
        "neither the content nor the host's shortcuts see any of it");
  write('b');
  check(note->GetValue() == "ab", "the content's field has the focus again");

  p.open();
  const auto rail = wb.bounds("files");
  const float x = rail.x + rail.width / 2, y = rail.y + rail.height / 2;
  const auto to_workbench = [&](const Input &pointer) { wb.input(pointer); };
  click(x, y, to_workbench);
  check(p.pane.is_open() && wb.contains(500, 5) && wb.take_commands().empty(),
        "the workbench claims the whole window and does nothing with it");
  click(x, y, [&](const Input &pointer) { p.pane.input({pointer, {}, {}}); });
  check(!p.pane.is_open() && wb.take_commands().empty(),
        "a click beside the panel only closes it");
  click(x, y, to_workbench);
  check(wb.take_commands() == std::vector<std::string>{"files"} &&
            !wb.contains(500, 5),
        "the next click reaches the workbench");
}

void settings_panel_follows_the_language() {
  SettingsPanel p;
  using Action = SettingsPanel::Action;
  const auto draw = [&] {
    apply_framework_settings(p.store.settings(), {}, p.h.workbench(), p.frame);
    p.draw();
  };
  const auto choose = [&](const char *language) {
    const std::string id = language_setting;
    p.request(Action::Expand, id);
    p.request(Action::Select, id + "/" + language);
    draw();
  };
  p.open();
  p.replace("garden.author", U"Gr");
  choose("de");
  check(current_language() == "de" &&
            p.at("search").name == localize("Search settings") &&
            p.at("search").name != "Search settings" &&
            p.at(scale_setting).name == localize("Interface scale") &&
            p.at(scale_setting).name != "Interface scale" &&
            p.at(language_setting).value == "Deutsch",
        "a chosen language renames the open panel");
  check(p.text("garden.author") == "Gr" && p.focused(language_setting),
        "the switch keeps the edits and the focus");
  p.request(Action::SetValue, "search", std::string(localize("Interface scale")));
  check(p.find(scale_setting) && !p.find("garden.snap"),
        "the search finds the translated title");
  p.request(Action::SetValue, "search", "Interface scale");
  check(p.find(scale_setting) && !p.find("garden.snap"),
        "and still the English one");

  p.request(Action::SetValue, "search", "");
  p.request(Action::Expand, density_setting);
  select_language(pseudo_language);
  p.draw();
  check(p.at(density_setting).expanded == false,
        "a switch closes a list in the old language");
  const std::set<std::string_view> data{language_setting, theme_setting};
  for (const auto &control : p.tree.controls) {
    if (control.name.find("\302\253") == std::string::npos)
      throw std::runtime_error(control.id + " keeps \"" + control.name + "\"");
    if (control.role == AccessibleRole::List && control.id != p.tree.controls[0].id + "/sections" &&
        !data.count(std::string_view(control.id).substr(control.id.find_last_of('/') + 1)) &&
        control.value.find('%') == std::string::npos &&
        control.value.find("\302\253") == std::string::npos)
      throw std::runtime_error(control.id + " keeps \"" + control.value + "\"");
  }
}

void settings_panel_fits_every_window() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  using Action = SettingsPanel::Action;
  p.store.set("garden.spacing", 40.);
  p.store.set("garden.pattern", "lines", SettingScope::Workspace);
  p.open();
  p.request(Action::SetValue, "garden.slope", "steep");
  struct Case {
    int width, height;
    float scale, text;
    std::string_view language;
    bool narrow;
    float pixels = 1;  // Framebuffer pixels per unit of the window.
  };
  for (const auto &c : {Case{1000, 800, 1, 1, "en", false},
                        Case{1000, 800, 1.1f, 1, "de", false},
                        Case{1000, 800, 1.75f, 1, "ru", true},
                        Case{1000, 800, 1, 1.3f, "fr", false},
                        Case{360, 640, 1, 1, "de", true},
                        Case{360, 640, 1, 1.3f, "pt-BR", true},
                        Case{720, 800, 2, 1, pseudo_language, true},
                        Case{500, 400, 1, 1, "nl", true, 2}}) {
    try {
      select_language(c.language);
      p.h.set_size(int(c.width * c.pixels), int(c.height * c.pixels));
      p.frame.width = c.width;
      p.frame.height = c.height;
      p.frame.scale = c.scale;
      p.frame.framebuffer_scale = c.pixels;
      p.frame.appearance.text_size = c.text;
      p.draw();
      const Rect window{0, 0, float(c.width), float(c.height)};
      const auto panel = p.tree.controls.at(0).bounds;
      check(holds(window, panel) && panel.width >= .8f * std::min(c.width, 640),
            "the panel uses the window and stays inside it");
      check((p.at("sections").value.empty() == false) == c.narrow,
            "a narrow window has a list of sections above the rows");
      check_text_fits(*p.root().QuerySelector(".rv-settings"),
                      {panel.x * c.pixels, panel.y * c.pixels,
                       panel.width * c.pixels, panel.height * c.pixels});

      const auto listed = p.store.settings().search("");
      Rml::ElementList rows;
      p.root().GetElementsByClassName(rows, "rv-setting");
      check(rows.size() == listed.size() &&
                listed.size() == p.store.settings().definitions().size() - 1,
            "every setting but the hidden one has a row");
      for (auto *row : rows) {
        const auto info = border_box(*row->QuerySelector(".rv-setting-info")),
                   control =
                       border_box(*row->QuerySelector(".rv-setting-control"));
        check(control.x >= info.x + info.width - 1 ||
                  control.y >= info.y + info.height - 1,
              "a control stays clear of its title and description");
      }

      // From the first section, Tab goes through every control, brings it into
      // view and returns.
      p.request(Action::SetValue, "search", "");
      p.request(Action::Focus, "search");
      const auto list = border_box(*p.root().QuerySelector(".rv-settings-rows"));
      std::set<std::string> reached;
      do {
        p.press(Key::Tab);
        auto *row = Rml::GetContext("rmlui-visual-panes")->GetFocusElement();
        while (row && !row->IsClassSet("rv-setting"))
          row = row->GetParentNode();
        check(!row || border_box(*row).height > list.height ||
                  holds(list, border_box(*row)),
              "a focused control shows its description");
        const auto at = std::find_if(
            p.tree.controls.begin(), p.tree.controls.end(),
            [&](const auto &control) { return control.id == p.tree.focused; });
        check(at != p.tree.controls.end() && at->bounds.width > 0 &&
                  at->bounds.height > 0 && holds(panel, at->bounds),
              "a focused control is in view");
        check(reached.insert(at->id).second, "Tab visits a control once");
      } while (!p.focused("search"));
      for (const auto *item : listed)
        check(reached.count(p.at(item->id).id), "Tab reaches every setting");
      check(reached.count(p.at("close").id) &&
                reached.count(p.at("modified").id) &&
                reached.count(p.at("garden.spacing/reset").id),
            "Tab reaches the buttons");

      const Rect framebuffer{panel.x * c.pixels, panel.y * c.pixels,
                             panel.width * c.pixels, panel.height * c.pixels};
      p.request(Action::SetValue, "search", "@modified");
      check_text_fits(*p.root().QuerySelector(".rv-settings"), framebuffer);
      check(holds(panel, p.at("reset-all").bounds) &&
                p.at("reset-all").bounds.height > 0,
            "the line above the rows has room for Reset All");
      p.request(Action::SetValue, "search", "");

      expect("panel background", p.h.theme_color("editorWidget.background"),
             p.h.pixel(int((panel.x + panel.width / 2) * c.pixels),
                       int((panel.y + 3) * c.pixels)));
      check(p.h.pixel(1, 1) != p.h.theme_color("editorWidget.background"),
            "the window around the panel is not the panel");
    } catch (const std::exception &error) {
      throw std::runtime_error(std::string(c.language) + " in " +
                               std::to_string(c.width) + " x " +
                               std::to_string(c.height) + " at " +
                               std::to_string(c.scale) + ": " + error.what());
    }
  }
}

void framework_settings_apply_over_the_hosts_defaults() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  select_language("en");
  SettingsStore store;
  store.define(framework_settings());
  auto garden = std::make_shared<ColorTheme>(
      builtin_color_theme(BuiltinTheme::Light2026));
  garden->label = "Garden";
  garden->colors["editor.background"] = {10, 60, 20};
  const auto background = [&] {
    return css_color(*wb.theme_color("editor.background"));
  };
  Frame frame = h.workbench_frame();
  frame.appearance.compact = true;
  const auto apply = [&](bool system_reduces_motion = false) {
    apply_framework_settings(store.settings(),
                             {garden, 1.5f, system_reduces_motion}, wb, frame);
    wb.update(frame, {});
  };
  store.set(scale_setting, "200%");
  apply();
  apply();
  check(frame.scale == 3, "the scale multiplies the host's own, once");
  expect("the host's own theme", css_color({10, 60, 20}), background());
  check(!frame.appearance.compact && frame.appearance.text_size == 1 &&
            !frame.appearance.reduced_motion,
        "the settings own density, text size and motion");
  apply(true);
  check(frame.appearance.reduced_motion,
        "the system's reduced motion stays on");

  store.set(theme_setting, "dark");
  store.set(text_size_setting, "130%");
  store.set(density_setting, "compact");
  store.set(reduced_motion_setting, "on");
  store.set(language_setting, "fr");
  apply();
  check(wb.theme_type() == ColorThemeType::Dark &&
            background() == css_color(builtin_color_theme(BuiltinTheme::Obsidian)
                                          .colors.at("editor.background")) &&
            frame.appearance.compact && frame.appearance.reduced_motion &&
            std::abs(frame.appearance.text_size - 1.3f) < 1e-6f &&
            current_language() == "fr",
        "every core setting takes effect");
  store.reset(theme_setting);
  apply();
  expect("the default brings the host's theme back", css_color({10, 60, 20}),
         background());

  store.define({});
  frame.scale = 1.25f;
  apply();
  check(frame.scale == 1.25f && frame.appearance.compact &&
            current_language() == "fr",
        "a host without these settings keeps control of them");
  select_language("en");
}

} // namespace

int main() {
  return run_cases("workbench_views_settings_test.cpp", {
          {"Settings typed values",
           settings_panel_saves_and_refuses_typed_values},
          {"Settings choices", settings_panel_previews_choices_before_saving},
          {"Settings definitions", settings_panel_follows_new_definitions},
          {"Settings search and reset", settings_panel_searches_and_resets},
          {"Settings modified filter",
           settings_panel_filters_and_resets_modified_settings},
          {"Settings section keyboard",
           settings_panel_enters_a_section_by_keyboard},
          {"Settings list keys", settings_panel_finds_choices_by_key},
          {"Settings scopes", settings_panel_tells_the_scopes_apart},
          {"Settings Escape and focus return",
           settings_panel_closes_in_steps_and_returns_the_focus},
          {"Settings input isolation",
           settings_panel_takes_all_input_of_the_window},
          {"Settings language switch", settings_panel_follows_the_language},
          {"Settings layout", settings_panel_fits_every_window},
          {"framework settings",
           framework_settings_apply_over_the_hosts_defaults},
  });
}
