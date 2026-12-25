#include <rmlui_visual/user_message.hpp>

#include <utility>

namespace rmlui_visual {

namespace {

constexpr std::string_view ellipsis = "\xE2\x80\xA6";

bool is_ascii_space(unsigned char ch) {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

std::string_view trim_end(std::string_view text) {
    while (!text.empty() && is_ascii_space(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return text;
}

bool ends_sentence(std::string_view text) {
    const char last = text.back();
    return last == '.' || last == '!' || last == '?' ||
        (text.size() >= ellipsis.size() && text.substr(text.size() - ellipsis.size()) == ellipsis);
}

void append_sentence(std::string& out, std::string_view part) {
    part = trim_end(part);
    if (part.empty()) return;
    if (!out.empty()) out += ' ';
    out += part;
    if (!ends_sentence(part)) out += '.';
}

}

std::string format_user_message(const UserMessage& message, UserMessageDetails details) {
    std::string out;
    append_sentence(out, message.what);
    append_sentence(out, message.why);
    append_sentence(out, message.next);
    if (details == UserMessageDetails::Append) {
        const auto raw = trim_end(message.details);
        if (!raw.empty()) append_sentence(out, "Details: " + std::string(raw));
    }
    return out;
}

UserMessage user_message_from(std::string_view details, UserMessage context) {
    context.details = std::string(trim_end(details));
    return context;
}

UserMessage user_message_from(const std::exception& error, UserMessage context) {
    return user_message_from(std::string_view(error.what() ? error.what() : ""), std::move(context));
}

}
