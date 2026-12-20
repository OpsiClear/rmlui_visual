#include <rmlui_visual/quick_pick.hpp>

#include "check.hpp"

using namespace rmlui_visual;

namespace {

struct Picker {
    std::vector<CommandContribution> rows{{"a", "Alpha One"}, {"b", "Beta Two"}, {"c", "Gamma One"}};
    QuickInput input;
    QuickPick pick;

    Picker() {
        const auto supply = [this](std::string_view, const QuickInputProvider::Add& add) {
            for (const auto& row : rows) add(row);
        };
        input.providers = {{"", "Editors", {}, {}, supply}, {"@", "Objects", {}, {}, supply},
            {"#", "Workspace", {}, {}, supply}};
    }

    void search(std::string_view query) {
        input.update(query);
        pick.update(input);
    }

    std::string_view selected() const { return input.rows().at(pick.selected().value()).id; }
};

} // namespace

int main() {
    return run_cases("quick_pick_test", {
        {"automatic choice follows rank until navigation", [] {
            Picker p;
            p.rows = {{"atlas", "Atlas River"}, {"river", "River"}, {"bed", "Riverbed"}};
            p.search("");
            p.search("river");
            check(p.selected() == "river", "initial selection displaced an exact match");
            p.pick.move(1, p.input.rows());
            p.search("rive");
            check(p.selected() == "bed", "typing reset the navigated editor");
            p.search("atlas");
            check(p.selected() == "atlas", "hidden editor remained selected");
            p.pick.move(1, p.input.rows());
            p.search("river");
            check(p.selected() == "bed", "moving over a single fallback replaced the cursor");
        }},
        {"provider help and overlapping IDs", [] {
            Picker p;
            p.search("@");
            p.pick.move(1, p.input.rows());
            p.search("@a");
            check(p.selected() == "b", "typing reset the object selection");
            p.search("#");
            check(p.selected() == "a", "workspace inherited the object cursor");
            p.pick.move(-1, p.input.rows());
            p.search("?objects");
            check(p.selected() == "?@", "help did not resolve the object provider");
            p.search("@");
            check(p.selected() == "b", "help discarded the object cursor");
            p.search("#one");
            check(p.selected() == "c", "workspace cursor followed the old index instead of the ID");
        }},
        {"hidden, disabled and replaced rows", [] {
            Picker p;
            p.search("@");
            p.pick.move(1, p.input.rows());
            p.search("@missing");
            check(!p.pick.selected(), "empty results kept a selectable index");
            p.search("@one");
            p.pick.move(1, p.input.rows());
            p.search("@");
            check(p.selected() == "c", "navigation while filtered did not replace the old cursor");
            p.rows[2].enabled = false;
            p.input.invalidate();
            p.search("@");
            check(p.selected() == "a" && !p.pick.select(2, p.input.rows()), "disabled row remained selectable");
            p.rows[2].enabled = true;
            p.input.invalidate();
            p.search("@");
            check(p.selected() == "c", "refresh lost a temporarily disabled cursor");
            p.rows[2].id = "replacement";
            p.input.invalidate();
            p.search("@");
            check(p.selected() == "a", "the replacement inherited the old row's selection");
        }},
        {"session boundaries and plain pickers", [] {
            Picker p;
            p.search("");
            check(p.pick.select(2, p.input.rows()), "could not select an accessible row");
            p.search("one");
            check(p.selected() == "c", "explicit selection did not follow the filtered row");
            QuickInput next;
            next.providers = p.input.providers;
            next.update("one");
            p.pick.update(next);
            check(next.rows().at(p.pick.selected().value()).id == "a", "new session inherited a cursor");
            p.pick.move(1, next.rows());
            p.pick.update("one", p.rows, QuickPickPresentation::Search);
            check(p.pick.selected() == 0, "plain picker inherited the provider cursor");
            p.pick.move(1, p.rows);
            p.pick.update("a", p.rows, QuickPickPresentation::Search);
            check(p.pick.selected() == 0, "plain picker stopped resetting on query changes");
        }},
    });
}
