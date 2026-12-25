#pragma once

#include <exception>
#include <string>
#include <string_view>

namespace rmlui_visual {

// One shape for every user-facing failure. Raw diagnostics stay in details so the
// headline and the next step can be shown, wrapped and read on their own.
struct UserMessage {
    std::string what;      // what happened, naming the operation and object
    std::string why;       // why, or how far the failure reaches
    std::string next;      // the next step
    std::string action;    // optional ID of an action that performs the next step
    std::string details;   // raw diagnostics; never part of what
    bool operator==(const UserMessage& other) const {
        return what == other.what && why == other.why && next == other.next && action == other.action &&
            details == other.details;
    }
};

enum class UserMessageDetails { Omit, Append };

// Each non-empty part becomes one sentence and the sentences are joined by a space.
// Details come last so that truncating the text never removes the next step.
std::string format_user_message(const UserMessage& message, UserMessageDetails details = UserMessageDetails::Omit);

// The caller's context supplies what, why, next and action; the caught text becomes details.
UserMessage user_message_from(const std::exception& error, UserMessage context);
UserMessage user_message_from(std::string_view details, UserMessage context);

}
