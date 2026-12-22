#pragma once

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

struct LocaleInfo {
    std::string_view locale;  // A language tag, and the appearance.language value that selects it.
    std::string_view name;  // In the language itself.
    std::string_view english_name;
};

// Interface text is written in English, and that text is its key in a message table. Everything here belongs to the
// UI thread.

// The languages of the Display language setting, English first.
const std::vector<LocaleInfo>& locales();

// Applies a Display language value: a tag from locales(), or "auto" for the first of the system's languages with an
// exact or base-language match there, and English without one. False leaves the language unchanged.
bool select_language(std::string_view setting, const std::vector<std::string>& system_languages = {});
// The user's languages in order of preference, as the operating system reports them.
std::vector<std::string> system_languages();
// The tag in use, after "auto" is resolved.
std::string_view current_language();
// Changes whenever localize() may return something else, so retained markup can tell that it is stale.
std::uint64_t language_revision();

// Adds an application's message table: JSON text in the format of specs/messages.json. Its rows win over the SDK's rows
// for the same text. The table is copied, and read when a language needs it. Malformed text throws
// std::invalid_argument then.
void add_messages(std::string_view table_json);

// The text to show for an English source text, which is the source itself without a translation. A "verb|Open" source
// separates two uses of one English text, and shows as "Open". The result points into the source or into a table and
// stays valid until the language or its messages change.
std::string_view localize(std::string_view source);
// Fills the {name} fields after translating the whole sentence.
std::string localize(std::string_view source,
    std::initializer_list<std::pair<std::string_view, std::string_view>> args);

// Upper case by the rules of the language in use, for text that localize() returned: the first letter, or all of them.
// Text without case, such as Chinese or a digit, stays as it is.
std::string capitalize(std::string_view text);
std::string uppercase(std::string_view text);

// Marks English text that is stored as data. The code that shows it calls localize().
constexpr std::string_view message(std::string_view source) { return source; }
constexpr const char* message(const char* source) { return source; }

// For tests, and absent from locales(): shows every localized text between guillemets and longer than the English.
// Text without the first mark bypassed localize(), and text without the last one was clipped.
inline constexpr std::string_view pseudo_language = "en-XA";

} // namespace rmlui_visual
