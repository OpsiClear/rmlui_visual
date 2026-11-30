#include <rmlui_visual/operators.hpp>

#include <stdexcept>
#include <utility>

namespace rmlui_visual {

UndoStack::UndoStack(Document& document, std::size_t limit) : document_(document), limit_(limit) {
    if (limit == 0) throw std::invalid_argument("The undo limit must be positive");
}

void UndoStack::commit(std::string label, const Change& change, std::string_view merge_key) {
    if (change.empty()) return;
    auto inverse = document_.apply(change);
    if (group_depth_ > 0) {
        // The group undoes in reverse order, so each new inverse goes in front.
        group_.forward.append(change);
        inverse.append(group_.inverse);
        group_.inverse = std::move(inverse);
        return;
    }
    steps_.resize(cursor_);
    if (mergeable_ && !merge_key.empty() && !steps_.empty() && steps_.back().merge_key == merge_key) {
        // The inverse undoes the newest commit first.
        steps_.back().forward.append(change);
        inverse.append(steps_.back().inverse);
        steps_.back().inverse = std::move(inverse);
        return;
    }
    steps_.push_back(Step{std::move(label), std::string(merge_key), change, std::move(inverse)});
    if (steps_.size() > limit_) steps_.erase(steps_.begin(), steps_.begin() + (steps_.size() - limit_));
    cursor_ = steps_.size();
    mergeable_ = !merge_key.empty();
}

void UndoStack::begin_group(std::string label) {
    if (group_depth_++ == 0) group_ = Step{std::move(label), {}, {}, {}};
}

void UndoStack::end_group() {
    if (group_depth_ == 0) throw std::logic_error("end_group without begin_group");
    if (--group_depth_ > 0) return;
    mergeable_ = false;
    if (group_.forward.empty()) return;
    steps_.resize(cursor_);
    steps_.push_back(std::move(group_));
    group_ = Step();
    if (steps_.size() > limit_) steps_.erase(steps_.begin(), steps_.begin() + (steps_.size() - limit_));
    cursor_ = steps_.size();
}

bool UndoStack::can_undo() const { return group_depth_ == 0 && cursor_ > 0; }

bool UndoStack::can_redo() const { return group_depth_ == 0 && cursor_ < steps_.size(); }

std::string_view UndoStack::undo_label() const { return cursor_ > 0 ? steps_[cursor_ - 1].label : std::string_view(); }

std::string_view UndoStack::redo_label() const {
    return cursor_ < steps_.size() ? steps_[cursor_].label : std::string_view();
}

bool UndoStack::undo() {
    if (group_depth_ > 0) throw std::logic_error("undo while a group is open");
    if (cursor_ == 0) return false;
    mergeable_ = false;
    document_.apply(steps_[cursor_ - 1].inverse);
    --cursor_;
    return true;
}

bool UndoStack::redo() {
    if (group_depth_ > 0) throw std::logic_error("redo while a group is open");
    if (cursor_ == steps_.size()) return false;
    mergeable_ = false;
    document_.apply(steps_[cursor_].forward);
    ++cursor_;
    return true;
}

void UndoStack::clear() {
    steps_.clear();
    cursor_ = 0;
    mergeable_ = false;
}

}
