#include <rmlui_visual/locale.hpp>

#include "check.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace rmlui_visual;

namespace {

void system_language_matching() {
    const std::pair<std::vector<std::string>, std::string_view> cases[] = {
        {{"de-AT"}, "de"}, {{"de_DE.UTF-8"}, "de"}, {{"ca_ES@valencia", "fr_CA"}, "fr"}, {{"pt-PT"}, "pt-BR"},
        {{"zh-HK"}, "zh-TW"}, {{"zh_Hant_CN"}, "zh-TW"}, {{"zh-Hans-HK"}, "zh-CN"}, {{"zh-SG"}, "zh-CN"},
        {{"zh"}, "zh-CN"}, {{"EN-gb", "de"}, "en"}, {{"sv", "C"}, "en"}, {{}, "en"},
    };
    for (const auto& [system, expected] : cases)
        check(select_language("auto", system) && current_language() == expected,
            ("Wrong language for " + (system.empty() ? std::string("no preference") : system.front())).c_str());
    check(select_language("ko") && !select_language("ko-KR") && !select_language("") && current_language() == "ko",
        "An unknown setting changed the language");
    for (const auto& item : locales())
        check(select_language(item.locale) && current_language() == item.locale, "A listed language cannot be selected");
    check(locales().size() == 16 && locales().front().locale == "en" && select_language("en"), "The language list changed");
}

void application_messages() {
    select_language("en");
    add_messages(R"({"languages": ["de", "ja"], "messages": {
        "Bed": ["Beet", "\u82b1\u58c7"], "verb|Plant": ["Pflanzen", null], "Plant": ["Pflanze", ""],
        "{count} beds in {place}": ["In {place}: {count} Beete", "{place}\u306b{count}\ud83c\udf31"]}})");
    check(localize("Bed") == "Bed" && localize("verb|Plant") == "Plant", "English shows a context or a translation");

    const auto revision = language_revision();
    check(select_language("de") && language_revision() != revision && localize("Bed") == "Beet" &&
        localize("verb|Plant") == "Pflanzen" && localize("Plant") == "Pflanze", "A host row was not used");
    check(localize("{count} beds in {place}", {{"count", "3"}, {"place", "{count}"}}) == "In {count}: 3 Beete",
        "A value was expanded, or the translation's order was ignored");
    check(localize("{count} left of {total}", {{"count", "1"}}) == "1 left of {total}" &&
        localize("Set {", {{"count", "1"}}) == "Set {", "A field without a value was dropped");
    check(localize("a | b") == "a | b" && localize("Note|Bed") == "Note|Bed" && localize("noun|Seed") == "Seed",
        "Text was mistaken for a context, or a context was shown");

    select_language("ja");
    check(localize("Bed") == "\350\212\261\345\243\207" && localize("verb|Plant") == "Plant" && localize("Plant") == "Plant",
        "A missing translation did not fall back to English");
    check(localize("{count} beds in {place}", {{"count", "3"}, {"place", "A"}}) == "A\343\201\253" "3\360\237\214\261",
        "An escaped character outside the basic plane was damaged");
    select_language("fr");
    check(localize("Bed") == "Bed", "A language that the table lacks did not fall back to English");

    select_language("de");
    const auto before = language_revision();
    add_messages(R"({"languages": ["de"], "messages": {"Bed": ["Gartenbeet"]}})");
    check(localize("Bed") == "Gartenbeet" && localize("Plant") == "Pflanze" && language_revision() != before,
        "A later table did not win, or replaced the earlier one");
    for (const auto* table : {"{", "[]", R"({"languages": ["de"]})", R"({"languages": ["de"], "messages": {"Bed": []}})",
            R"({"languages": ["de"], "messages": {"Bed": ["a", "b"]}})", R"({"languages": ["de"], "messages": {"Bed": ["a"]}} x)",
            R"({"languages": ["de"], "messages": {"Bed": ["\ud83c"]}})", R"({"languages": ["de"], "messages": {"Bed": [1]}})"}) {
        bool refused = false;
        try { add_messages(table); }
        catch (const std::invalid_argument&) { refused = true; }
        check(refused && localize("Bed") == "Gartenbeet", "A malformed table was accepted or damaged the language");
    }
    check(select_language("fr") && select_language("de") && localize("Bed") == "Gartenbeet",
        "A refused table still broke the next change of language");
    select_language("en");
}

void upper_case() {
    struct Case { const char *language, *text, *capitalized, *uppercase; };
    const Case cases[] = {
        {"en", "open file", "Open file", "OPEN FILE"}, {"en", "in place", "In place", "IN PLACE"},
        {"en", "Open", "Open", "OPEN"}, {"en", "", "", ""}, {"en", "3 files", "3 files", "3 FILES"},
        {"en", "\"quoted\"", "\"quoted\"", "\"QUOTED\""}, {"en", "\377 a", "\377 a", "\377 A"},
        {"fr", "\303\251l\303\251ment", "\303\211l\303\251ment", "\303\211L\303\211MENT"},
        {"fr", "e\314\201t\303\251", "E\314\201t\303\251", "E\314\201T\303\211"},
        {"de", "gr\303\266\303\237e", "Gr\303\266\303\237e", "GR\303\226SSE"},
        {"ru", "\320\266\321\203\320\272", "\320\226\321\203\320\272", "\320\226\320\243\320\232"},
        {"vi", "\341\273\237 \304\221\303\242y", "\341\273\236 \304\221\303\242y", "\341\273\236 \304\220\303\202Y"},
        {"tr", "i\303\247in", "\304\260\303\247in", "\304\260\303\207\304\260N"},
        {"tr", "\304\261s\304\261", "Is\304\261", "ISI"},
        {"zh-CN", "\350\256\276\347\275\256", "\350\256\276\347\275\256", "\350\256\276\347\275\256"},
    };
    for (const auto& item : cases) {
        select_language(item.language);
        check(capitalize(item.text) == item.capitalized && uppercase(item.text) == item.uppercase,
            (std::string("Wrong upper case in ") + item.language + ": " + item.text).c_str());
    }
    select_language("en");
}

void pseudo_translations() {
    check(select_language(pseudo_language) && current_language() == pseudo_language, "The test language is missing");
    const auto text = localize("verb|Open");
    check(text.substr(0, 6) == "\302\253Open" && text.substr(text.size() - 2) == "\302\273" && text.size() > 8,
        "The test language does not mark both ends");
    check(localize("verb|Open").data() == text.data() && localize("").empty(), "A repeated text was translated again");
    check(localize("{count} files", {{"count", "2"}}).find("2 files") != std::string::npos, "A field was not filled");
    check(std::none_of(locales().begin(), locales().end(), [](const auto& item) { return item.locale == pseudo_language; }),
        "The test language is offered to users");
    select_language("en");
}

}

int main() {
    return run_cases("locale_test", {
        {"system language matching", system_language_matching},
        {"application messages", application_messages},
        {"upper case", upper_case},
        {"pseudo translations", pseudo_translations},
    });
}
