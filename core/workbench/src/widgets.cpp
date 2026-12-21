#include <rmlui_visual/widgets.hpp>

#include <algorithm>
#include <cmath>

namespace rmlui_visual {
namespace {

bool hit(const Rect& rect, float x, float y) {
    return x >= rect.x && y >= rect.y && x < rect.x + rect.width && y < rect.y + rect.height;
}

}

const SashDescriptor* SashController::find_at(float x, float y) const {
    for (const auto& [mount, list] : mounts_) {
        for (const auto& sash : list) {
            if (sash.enabled && hit(sash.hit_rect, x, y)) return &sash;
        }
    }
    return nullptr;
}

const SashDescriptor* SashController::find_by_id(std::string_view id) const {
    for (const auto& [mount, list] : mounts_) {
        for (const auto& sash : list) {
            if (sash.id == id) return &sash;
        }
    }
    return nullptr;
}

void SashController::set_sashes(std::string_view mount, std::vector<SashDescriptor> sashes) {
    if (sashes.empty()) mounts_.erase(std::string(mount));
    else mounts_.insert_or_assign(std::string(mount), std::move(sashes));
    if (active_) {
        const auto* s = find_by_id(active_->id);
        if (!s || !s->enabled || s->orientation != active_->orientation) clear_active();
    }
    if (!hovered_.empty()) {
        const auto* s = find_by_id(hovered_);
        if (!s || !s->enabled) hovered_.clear();
    }
}

bool SashController::handle_pointer(float x, float y, bool down, bool up, bool cancel, bool blocked) {
    if (blocked || cancel) {
        const bool was_active = active_.has_value();
        if (was_active && active_->moved)
            pending_.push_back({active_->id, -active_->total_delta, false, true});
        clear_active();
        return was_active;
    }

    if (active_) {
        const float pos = active_->orientation == Orientation::Vertical ? x : y;
        if (std::isfinite(pos)) {
            const float delta = pos - active_->last_pos;
            if (std::abs(delta) > 0.01f) {
                last_click_id_.clear(); // A quick second drag is not a double-click reset.
                pending_.push_back({active_->id, delta, false, false});
                active_->last_pos = pos;
                active_->total_delta += delta;
                active_->moved = true;
            }
        }
        if (up) active_.reset();
        return true;
    }

    const auto* over = (std::isfinite(x) && std::isfinite(y)) ? find_at(x, y) : nullptr;
    hovered_ = over ? over->id : std::string{};
    if (down && over) {
        const auto now = std::chrono::steady_clock::now();
        const bool double_click = last_click_id_ == over->id &&
            std::chrono::duration_cast<std::chrono::milliseconds>(now - last_click_time_).count() <= 350;
        last_click_id_ = over->id;
        last_click_time_ = now;
        if (double_click) {
            pending_.push_back({over->id, 0.f, true});
            last_click_id_.clear();
        } else {
            const float pos = over->orientation == Orientation::Vertical ? x : y;
            active_ = ActiveDrag{over->id, over->orientation, pos};
        }
        return true;
    }
    return false;
}

std::vector<SashDelta> SashController::take_deltas() {
    std::vector<SashDelta> out;
    out.swap(pending_);
    return out;
}

SashCursor SashController::cursor() const {
    if (active_) {
        return active_->orientation == Orientation::Vertical ? SashCursor::ResizeEW : SashCursor::ResizeNS;
    }
    if (!hovered_.empty()) {
        if (const auto* sash = find_by_id(hovered_))
            return sash->orientation == Orientation::Vertical ? SashCursor::ResizeEW : SashCursor::ResizeNS;
    }
    return SashCursor::Default;
}

void SashController::clear_active() {
    active_.reset();
    hovered_.clear();
    last_click_id_.clear();
}

}
