#include <rmlui_visual/locale.hpp>

#include <utf8proc.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <deque>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <unordered_map>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace rmlui_visual {
namespace {

using namespace std::string_view_literals;

#include "messages.inc"

struct State {
    std::size_t language = 0;  // An index into locales().
    bool pseudo = false;
    std::uint64_t revision = 0;
    // The selected language only, and empty for English.
    std::unordered_map<std::string_view, std::string_view> messages;
    std::deque<std::string> owned;  // Text that messages refers to and the SDK's own table does not hold.
    std::vector<std::string> tables;
};

State& state() {
    static State value;
    return value;
}

// Reads what a message table holds: objects, arrays, strings and null.
class TableReader {
    std::string_view text_;
    std::size_t at_ = 0;

    [[noreturn]] void fail() const {
        throw std::invalid_argument("Invalid message table at byte " + std::to_string(at_));
    }

    char peek() {
        at_ = std::min(text_.find_first_not_of(" \t\r\n", at_), text_.size());
        return at_ < text_.size() ? text_[at_] : '\0';
    }

    bool accept(char c) {
        if (peek() != c) return false;
        ++at_;
        return true;
    }

    void expect(char c) {
        if (!accept(c)) fail();
    }

    unsigned hex() {
        unsigned value = 0;
        for (int i = 0; i < 4; ++i, ++at_) {
            const char c = at_ < text_.size() ? text_[at_] : '\0';
            if (c >= '0' && c <= '9') value = value * 16 + static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') value = value * 16 + static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value = value * 16 + static_cast<unsigned>(c - 'A' + 10);
            else fail();
        }
        return value;
    }

    void append_code_point(std::string& result) {
        auto code = hex();
        if (code >= 0xd800 && code < 0xdc00) {
            if (text_.substr(at_, 2) != "\\u") fail();
            at_ += 2;
            const auto low = hex();
            if (low < 0xdc00 || low > 0xdfff) fail();
            code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
        } else if (code >= 0xdc00 && code < 0xe000) {
            fail();
        }
        const auto byte = [&result](unsigned value) { result += static_cast<char>(value); };
        if (code < 0x80) {
            byte(code);
        } else if (code < 0x800) {
            byte(0xc0 | (code >> 6));
            byte(0x80 | (code & 0x3f));
        } else if (code < 0x10000) {
            byte(0xe0 | (code >> 12));
            byte(0x80 | ((code >> 6) & 0x3f));
            byte(0x80 | (code & 0x3f));
        } else {
            byte(0xf0 | (code >> 18));
            byte(0x80 | ((code >> 12) & 0x3f));
            byte(0x80 | ((code >> 6) & 0x3f));
            byte(0x80 | (code & 0x3f));
        }
    }

    std::string string() {
        expect('"');
        std::string result;
        for (;;) {
            const auto stop = text_.find_first_of("\"\\", at_);
            if (stop == std::string_view::npos) fail();
            result.append(text_.substr(at_, stop - at_));
            at_ = stop + 1;
            if (text_[stop] == '"') return result;
            const char escape = at_ < text_.size() ? text_[at_++] : '\0';
            switch (escape) {
            case '"': case '\\': case '/': result += escape; break;
            case 'b': result += '\b'; break;
            case 'f': result += '\f'; break;
            case 'n': result += '\n'; break;
            case 'r': result += '\r'; break;
            case 't': result += '\t'; break;
            case 'u': append_code_point(result); break;
            default: fail();
            }
        }
    }

    void skip_string() {
        expect('"');
        for (;;) {
            const auto stop = text_.find_first_of("\"\\", at_);
            if (stop == std::string_view::npos) fail();
            at_ = stop + (text_[stop] == '\\' ? 2 : 1);
            if (text_[stop] == '"') return;
        }
    }

    bool accept_null() {
        if (peek() != 'n') return false;
        if (text_.substr(at_, 4) != "null") fail();
        at_ += 4;
        return true;
    }

    // Steps over one object or array. A string may hold brackets.
    void skip_nested() {
        int depth = 0;
        do {
            switch (peek()) {
            case '"': skip_string(); break;
            case '{': case '[': ++depth; ++at_; break;
            case '}': case ']': --depth; ++at_; break;
            case '\0': fail();
            default: ++at_;
            }
        } while (depth > 0);
    }

public:
    explicit TableReader(std::string_view text) : text_(text) {}

    // Each text that the table translates into the language, with its translation.
    std::vector<std::pair<std::string, std::string>> read(std::string_view locale) {
        std::vector<std::pair<std::string, std::string>> result;
        std::vector<std::string> languages;
        std::optional<std::size_t> messages;
        expect('{');
        do {
            const auto field = string();
            expect(':');
            if (field == "languages") {
                expect('[');
                do languages.push_back(string()); while (accept(','));
                expect(']');
            } else if (field == "messages") {
                messages = at_;
                skip_nested();
            } else {
                fail();
            }
        } while (accept(','));
        expect('}');
        if (peek() != '\0' || !messages) fail();
        const auto column = static_cast<std::size_t>(
            std::find(languages.begin(), languages.end(), locale) - languages.begin());
        if (column == languages.size()) return result;

        at_ = *messages;
        expect('{');
        if (accept('}')) return result;
        do {
            auto source = string();
            std::optional<std::string> text;
            expect(':');
            expect('[');
            for (std::size_t i = 0; i < languages.size(); ++i) {
                if (i) expect(',');
                if (accept_null()) continue;
                if (i == column) text = string();
                else skip_string();
            }
            expect(']');
            if (text && !text->empty()) result.emplace_back(std::move(source), std::move(*text));
        } while (accept(','));
        expect('}');
        return result;
    }
};

void add_table(State& current, const std::string& table) {
    for (auto& [source, text] : TableReader(table).read(locales()[current.language].locale)) {
        const std::string_view shown = current.owned.emplace_back(std::move(text));
        const auto known = current.messages.find(source);
        if (known != current.messages.end()) known->second = shown;
        else current.messages.emplace(current.owned.emplace_back(std::move(source)), shown);
    }
}

void add_shipped(State& current) {
    current.messages.reserve(message_count);
    for (auto rows : message_rows) {
        while (!rows.empty()) {
            std::string_view source, text;
            for (std::size_t column = 0; column < std::size(shipped_locales); ++column) {
                const auto field = rows.substr(0, rows.find('\0'));
                if (column == 0) source = field;
                else if (column == current.language) text = field;
                rows.remove_prefix(field.size() + 1);
            }
            if (!text.empty()) current.messages.emplace(source, text);
        }
    }
}

std::string normalized_tag(std::string_view tag) {
    // POSIX names add an encoding and a modifier, as in "zh_CN.UTF-8".
    std::string result(tag.substr(0, tag.find_first_of(".@")));
    for (auto& c : result) {
        if (c == '_') c = '-';
        else if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return result;
}

std::optional<std::size_t> find_locale(std::string_view tag) {
    const auto& all = locales();
    const auto found = std::find_if(all.begin(), all.end(), [&](const auto& item) { return item.locale == tag; });
    if (found == all.end()) return {};
    return static_cast<std::size_t>(found - all.begin());
}

std::optional<std::size_t> match_locale(std::string_view system_language) {
    const auto wanted = normalized_tag(system_language);
    const auto base = [](std::string_view tag) { return tag.substr(0, tag.find('-')); };
    const auto& all = locales();
    for (std::size_t i = 0; i < all.size(); ++i)
        if (normalized_tag(all[i].locale) == wanted) return i;
    if (base(wanted) == "zh") {
        // Hong Kong and Macau read the Traditional script, as Taiwan does.
        const bool traditional = wanted.find("hant") != std::string::npos || wanted == "zh-hk" || wanted == "zh-mo";
        return find_locale(traditional ? "zh-TW" : "zh-CN");
    }
    for (std::size_t i = 0; i < all.size(); ++i)
        if (base(normalized_tag(all[i].locale)) == base(wanted)) return i;
    return {};
}

std::string_view without_context(std::string_view source) {
    std::size_t at = 0;
    const auto is = [&](char first, char last) { return at < source.size() && source[at] >= first && source[at] <= last; };
    if (!is('a', 'z')) return source;
    while (is('a', 'z') || is('0', '9') || is('-', '-')) ++at;
    if (!is('|', '|') || at + 1 == source.size() || " \t\r\n"sv.find(source[at + 1]) != std::string_view::npos)
        return source;
    return source.substr(at + 1);
}

// Moves the first character from the text to the result, in upper case. A byte that is not UTF-8 stays as it is.
void take_upper(std::string_view& text, bool turkish, std::string& result) {
    utf8proc_int32_t code = 0;
    const auto count = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(text.data()),
        static_cast<utf8proc_ssize_t>(text.size()), &code);
    if (count <= 0) {
        result += text.front();
        text.remove_prefix(1);
        return;
    }
    text.remove_prefix(static_cast<std::size_t>(count));
    if (code == 0xdf) {  // The German sharp s, whose upper case is two letters.
        result += "SS";
        return;
    }
    utf8proc_uint8_t bytes[4];
    const auto size = utf8proc_encode_char(turkish && code == 'i' ? 0x130 : utf8proc_toupper(code), bytes);
    result.append(reinterpret_cast<const char*>(bytes), static_cast<std::size_t>(size));
}

std::string_view pseudo_text(State& current, std::string_view source) {
    const auto text = without_context(source);
    std::string shown = "\302\253";
    shown += text;
    // Padding in words, so that a sentence still wraps.
    for (auto left = std::max<std::size_t>(2, text.size() * 2 / 5); left > 0;) {
        const auto word = std::min<std::size_t>(left, 6);
        shown.append(" ").append(word, '~');
        left -= word;
    }
    shown += "\302\273";
    const std::string_view key = current.owned.emplace_back(source);
    return current.messages.emplace(key, current.owned.emplace_back(std::move(shown))).first->second;
}

}

const std::vector<LocaleInfo>& locales() {
    static const std::vector<LocaleInfo> all(std::begin(shipped_locales), std::end(shipped_locales));
    return all;
}

bool select_language(std::string_view setting, const std::vector<std::string>& preferred) {
    const bool pseudo = setting == pseudo_language;
    std::size_t language = 0;
    if (setting == "auto") {
        for (const auto& tag : preferred) {
            const auto match = match_locale(tag);
            if (!match) continue;
            language = *match;
            break;
        }
    } else if (!pseudo) {
        const auto found = find_locale(setting);
        if (!found) return false;
        language = *found;
    }
    auto& current = state();
    if (current.language == language && current.pseudo == pseudo) return true;
    // A malformed application table must not leave half of a language behind.
    State next;
    next.language = language;
    next.pseudo = pseudo;
    next.revision = current.revision + 1;
    if (next.language != 0) {
        add_shipped(next);
        for (const auto& table : current.tables) add_table(next, table);
    }
    next.tables = std::move(current.tables);
    current = std::move(next);
    return true;
}

std::string_view current_language() {
    const auto& current = state();
    return current.pseudo ? pseudo_language : locales()[current.language].locale;
}

std::uint64_t language_revision() { return state().revision; }

std::vector<std::string> system_languages() {
    std::vector<std::string> result;
#ifdef _WIN32
    ULONG count = 0, size = 0;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) && size > 0) {
        std::wstring names(size, L'\0');
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names.data(), &size)) {
            // Tags are ASCII, each one ends with a NUL, and an empty one ends the list.
            for (const wchar_t* at = names.c_str(); *at; ++at) {
                auto& tag = result.emplace_back();
                for (; *at; ++at) tag += static_cast<char>(*at);
            }
        }
    }
#elif defined(__APPLE__)
    if (const auto names = CFLocaleCopyPreferredLanguages()) {
        for (CFIndex i = 0; i < CFArrayGetCount(names); ++i) {
            char tag[64];
            if (CFStringGetCString(static_cast<CFStringRef>(CFArrayGetValueAtIndex(names, i)), tag, sizeof tag,
                    kCFStringEncodingASCII)) result.emplace_back(tag);
        }
        CFRelease(names);
    }
#else
    // LANGUAGE holds gettext's list of preferences, and the others name one locale in order of precedence.
    if (const char* value = std::getenv("LANGUAGE")) {
        for (std::string_view list = value; !list.empty();) {
            const auto tag = list.substr(0, list.find(':'));
            if (!tag.empty()) result.emplace_back(tag);
            list.remove_prefix(std::min(tag.size() + 1, list.size()));
        }
    }
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* value = std::getenv(name);
        if (!value || !*value) continue;
        result.emplace_back(value);
        break;
    }
#endif
    return result;
}

void add_messages(std::string_view table_json) {
    auto& current = state();
    std::string table(table_json);
    if (current.language != 0) {
        add_table(current, table);
        ++current.revision;
    }
    current.tables.push_back(std::move(table));
}

std::string_view localize(std::string_view source) {
    auto& current = state();
    if (current.language != 0 || current.pseudo) {
        const auto found = current.messages.find(source);
        if (found != current.messages.end()) return found->second;
        if (current.pseudo && !source.empty()) return pseudo_text(current, source);
    }
    return without_context(source);
}

std::string localize(std::string_view source,
        std::initializer_list<std::pair<std::string_view, std::string_view>> args) {
    auto rest = localize(source);
    std::string result;
    result.reserve(rest.size() + 32);
    for (;;) {
        const auto open = rest.find('{');
        const auto close = rest.find('}', open);
        if (close == std::string_view::npos) break;
        result.append(rest.substr(0, open));
        const auto name = rest.substr(open + 1, close - open - 1);
        const auto arg = std::find_if(args.begin(), args.end(), [&](const auto& item) { return item.first == name; });
        if (arg != args.end()) {
            result.append(arg->second);
            rest.remove_prefix(close + 1);
        } else {
            result += '{';
            rest.remove_prefix(open + 1);
        }
    }
    result.append(rest);
    return result;
}

std::string capitalize(std::string_view text) {
    std::string result;
    if (text.empty()) return result;
    result.reserve(text.size() + 1);
    take_upper(text, current_language() == "tr", result);
    return result.append(text);
}

std::string uppercase(std::string_view text) {
    std::string result;
    result.reserve(text.size() + 1);
    const bool turkish = current_language() == "tr";
    while (!text.empty()) take_upper(text, turkish, result);
    return result;
}

} // namespace rmlui_visual
