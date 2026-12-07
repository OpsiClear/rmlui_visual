#pragma once

#include <rmlui_visual/operators.hpp>

#include <deque>
#include <optional>

namespace rmlui_visual {

// The refused or failed runs that a module keeps until its host takes them, one per take in the order they happened,
// so a second refusal before the host takes the first still reaches the host's alert and log.
class RefusalQueue {
    std::deque<OperatorResult> refusals_;
    bool pushed_ = false;

public:
    void push(OperatorResult refused);
    // The oldest refusal, once, or nothing when every refusal was taken.
    std::optional<OperatorResult> take();
    // A run that applied outdates the reasons of the earlier refusals, so those without an error go. Those with an
    // error stay, because the host's log must see the exception.
    void applied();
    void clear();
    bool empty() const;
    // Whether a refusal was pushed since the last call, once. A module's tick() returns it, so the host draws the frame
    // that shows the refusal, which a host that waits for events would otherwise leave for its next event.
    bool take_pushed();
};

}
