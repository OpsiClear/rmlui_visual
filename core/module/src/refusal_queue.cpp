#include <rmlui_visual/refusal_queue.hpp>

#include <algorithm>
#include <utility>

namespace rmlui_visual {

void RefusalQueue::push(OperatorResult refused) {
    refusals_.push_back(std::move(refused));
    pushed_ = true;
}

std::optional<OperatorResult> RefusalQueue::take() {
    if (refusals_.empty()) return {};
    auto refused = std::move(refusals_.front());
    refusals_.pop_front();
    return refused;
}

void RefusalQueue::applied() {
    refusals_.erase(std::remove_if(refusals_.begin(), refusals_.end(),
        [](const OperatorResult& refused) { return refused.error.empty(); }), refusals_.end());
}

void RefusalQueue::clear() {
    refusals_.clear();
    pushed_ = false;
}

bool RefusalQueue::empty() const { return refusals_.empty(); }

bool RefusalQueue::take_pushed() { return std::exchange(pushed_, false); }

}
