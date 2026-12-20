#include <rmlui_visual/operators.hpp>

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

namespace {

void append_slot(Change& change, const std::string& id, const std::string& property,
        const std::optional<DocumentValue>& value) {
    if (value) change.set(id, property, *value);
    else change.unset(id, property);
}

}

UndoStack::UndoStack(Document& document, std::size_t limit) : document_(document), limit_(limit) {
    if (limit == 0) throw std::invalid_argument("The undo limit must be positive");
    base_ = saved_ = next_serial_++;
    subscription_ = document_.subscribe([this](const DocumentChange& change) {
        if (!change.replaced) return;
        clear();
        saved_ = base_;
    });
}

UndoStack::~UndoStack() { document_.unsubscribe(subscription_); }

Change UndoStack::apply(const Change& change) {
    const auto revision = document_.revision();
    const auto clears = clears_;
    try {
        auto inverse = document_.apply(change);
        // A listener that cleared the stack after the change was made left the change in no step, so the document
        // stays modified until the next save, as after a listener throws.
        if (clears_ != clears && document_.revision() != revision) saved_ = 0;
        return inverse;
    } catch (...) {
        // A listener threw after the change was made, so the steps no longer match the document. Serial 0 is
        // never issued, so the document stays modified until the next save.
        if (document_.revision() != revision) {
            clear();
            saved_ = 0;
        }
        throw;
    }
}

void UndoStack::trim() {
    if (steps_.size() <= limit_) return;
    const auto dropped = steps_.size() - limit_;
    base_ = steps_[dropped - 1].serial;
    steps_.erase(steps_.begin(), steps_.begin() + static_cast<std::ptrdiff_t>(dropped));
    if (kept_for_ != 0 && (steps_.empty() || steps_.back().origin != kept_for_)) free_kept();
}

void UndoStack::free_kept() {
    kept_.clear();
    kept_for_ = 0;
}

void UndoStack::push(Step step) {
    std::vector<Step> dropped(std::make_move_iterator(steps_.begin() + static_cast<std::ptrdiff_t>(cursor_)),
        std::make_move_iterator(steps_.end()));
    steps_.resize(cursor_);
    // A keyed step that continues the step the kept steps belong to keeps them; any other step lets them go.
    if (!(dropped.empty() && step.origin == kept_for_)) {
        kept_ = step.merge_key.empty() ? std::vector<Step>() : std::move(dropped);
        kept_for_ = step.merge_key.empty() ? 0 : step.origin;
    }
    steps_.push_back(std::move(step));
    trim();
    cursor_ = steps_.size();
}

void UndoStack::record(Step& step, const Change& change, const Change& inverse, std::uint64_t serial) {
    const auto& edits = change.edits();
    const bool coalesces = std::all_of(edits.begin(), edits.end(), [](const Change::Edit& edit) {
        return edit.kind == Change::Kind::Set || edit.kind == Change::Kind::Unset;
    });
    if (!coalesces) {
        Segment segment;
        segment.forward = change;
        segment.inverse = inverse;
        step.segments.push_back(std::move(segment));
        return;
    }
    if (step.segments.empty() || !step.segments.back().coalesced) {
        step.segments.emplace_back();
        step.segments.back().coalesced = true;
    }
    auto& segment = step.segments.back();
    const auto slot = [&segment](const std::string& id, const std::string& property) -> Slot& {
        const auto [found, added] = segment.index.emplace(std::make_pair(id, property), segment.slots.size());
        if (added) {
            Slot entry;
            entry.id = id;
            entry.property = property;
            segment.slots.push_back(std::move(entry));
        }
        return segment.slots[found->second];
    };
    const auto value_of = [](const Change::Edit& edit) {
        return edit.kind == Change::Kind::Set ? std::optional<DocumentValue>(edit.value) : std::nullopt;
    };
    for (const auto& edit : edits) {
        auto& entry = slot(edit.id, edit.property);
        entry.has_after = true;
        entry.after = value_of(edit);
    }
    // An earlier commit's value is older and stays. Within this commit's inverse, which runs newest first, the
    // last edit of a pair holds the oldest value.
    for (const auto& edit : inverse.edits()) {
        auto& entry = slot(edit.id, edit.property);
        if (entry.has_before && entry.recorded != serial) continue;
        entry.has_before = true;
        entry.before = value_of(edit);
        entry.recorded = serial;
    }
}

Change UndoStack::forward_of(const Step& step) {
    Change forward;
    for (const auto& segment : step.segments) {
        if (!segment.coalesced) {
            forward.append(segment.forward);
            continue;
        }
        for (const auto& entry : segment.slots)
            if (entry.has_after) append_slot(forward, entry.id, entry.property, entry.after);
    }
    return forward;
}

Change UndoStack::inverse_of(const Step& step) {
    Change inverse;
    for (auto segment = step.segments.rbegin(); segment != step.segments.rend(); ++segment) {
        if (!segment->coalesced) {
            inverse.append(segment->inverse);
            continue;
        }
        for (const auto& entry : segment->slots)
            if (entry.has_before) append_slot(inverse, entry.id, entry.property, entry.before);
    }
    return inverse;
}

void UndoStack::commit(std::string label, const Change& change, std::string_view merge_key) {
    if (change.empty()) return;
    const auto clears = clears_;
    auto inverse = apply(change);
    if (inverse.empty() || clears_ != clears) return;
    const auto serial = next_serial_++;
    if (group_depth_ > 0) {
        record(group_, change, inverse, serial);
        group_.serial = serial;
        return;
    }
    // A merge needs the cursor on the last step, as only a commit leaves mergeable_ set.
    if (mergeable_ && !merge_key.empty() && cursor_ == steps_.size() && !steps_.empty() &&
            steps_.back().merge_key == merge_key) {
        record(steps_.back(), change, inverse, serial);
        steps_.back().serial = serial;
        return;
    }
    Step step{std::move(label), std::string(merge_key), {}, serial, serial};
    record(step, change, inverse, serial);
    push(std::move(step));
    mergeable_ = !merge_key.empty();
}

void UndoStack::begin_group(std::string label, std::string_view merge_key) {
    if (group_depth_++ > 0) return;
    // The last step goes back into the open group, whose commits then record into it as they would into a new one.
    if (mergeable_ && !merge_key.empty() && cursor_ == steps_.size() && !steps_.empty() &&
            steps_.back().merge_key == merge_key) {
        group_ = std::move(steps_.back());
        steps_.pop_back();
        cursor_ = steps_.size();
        return;
    }
    const auto serial = next_serial_++;
    group_ = Step{std::move(label), std::string(merge_key), {}, serial, serial};
}

void UndoStack::end_group() {
    if (group_depth_ == 0) {
        if (discarded_groups_ == 0) throw std::logic_error("end_group without begin_group");
        --discarded_groups_;
        return;
    }
    if (--group_depth_ > 0) return;
    // A read-only group leaves the previous gesture open for merging.
    if (group_.segments.empty()) return;
    mergeable_ = !group_.merge_key.empty();
    push(std::move(group_));
    group_ = Step();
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
    free_kept();
    const auto clears = clears_;
    apply(inverse_of(steps_[cursor_ - 1]));
    if (clears_ == clears) --cursor_;
    return true;
}

bool UndoStack::discard(std::string_view merge_key) {
    if (group_depth_ > 0) throw std::logic_error("discard while a group is open");
    if (merge_key.empty() || cursor_ == 0 || cursor_ != steps_.size() || steps_[cursor_ - 1].merge_key != merge_key)
        return false;
    mergeable_ = false;
    const auto clears = clears_;
    apply(inverse_of(steps_[cursor_ - 1]));
    if (clears_ != clears) return true;
    --cursor_;
    const bool restores = steps_.back().origin == kept_for_;
    steps_.pop_back();
    if (restores)
        steps_.insert(steps_.end(), std::make_move_iterator(kept_.begin()), std::make_move_iterator(kept_.end()));
    free_kept();
    return true;
}

bool UndoStack::redo() {
    if (group_depth_ > 0) throw std::logic_error("redo while a group is open");
    if (cursor_ == steps_.size()) return false;
    mergeable_ = false;
    free_kept();
    const auto clears = clears_;
    apply(forward_of(steps_[cursor_]));
    if (clears_ == clears) ++cursor_;
    return true;
}

void UndoStack::clear() {
    const auto committed = (group_depth_ > 0 && group_.segments.empty())
        ? (cursor_ == 0 ? base_ : steps_[cursor_ - 1].serial)
        : state();
    const auto saved = committed == saved_;
    ++clears_;
    steps_.clear();
    cursor_ = 0;
    mergeable_ = false;
    discarded_groups_ += group_depth_;
    group_depth_ = 0;
    group_ = Step();
    free_kept();
    // A saved serial that no state can take again keeps an unsaved document modified.
    base_ = next_serial_++;
    if (saved) saved_ = base_;
}

std::uint64_t UndoStack::state() const {
    if (group_depth_ > 0) return group_.serial;
    return cursor_ == 0 ? base_ : steps_[cursor_ - 1].serial;
}

void UndoStack::mark_saved(std::uint64_t state) { saved_ = state; }

bool UndoStack::modified() const { return state() != saved_; }

std::uint64_t UndoStack::clear_count() const { return clears_; }

}
