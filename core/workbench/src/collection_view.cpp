#include "collection_view.hpp"
#include "icon_markup.hpp"
#include "rml_document.hpp"
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/workbench_policy.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace rmlui_visual {
namespace {

// A deeper row keeps this indent, so a pathological depth cannot grow its
// markup without bound.
constexpr std::size_t max_indent_levels = 32;

// A list paints the background of the part it sits in, as VS Code's parts do
// beneath their lists: the side bar's unless it is in the panel or the editor
// area.
void show_area(Rml::Element &root, std::optional<ViewArea> area) {
  root.SetClass("panel", area == ViewArea::Panel);
  root.SetClass("editor", area == ViewArea::Editor);
}

std::string with_badge(std::string text, const std::string &badge) {
  if (!badge.empty()) {
    if (!text.empty())
      text += ", ";
    text += badge;
  }
  return text;
}

// The icon is drawn, so its meaning belongs to the name that is read.
std::string accessible_name(const CollectionRow &row) {
  return row.icon_label.empty() ? row.title : row.title + ", " + row.icon_label;
}

// A parent-first projection is acyclic by construction. For other provider
// orders, mark each ancestor with the walk that first reached it.
void validate_parent_chains(
    const std::vector<CollectionRow> &rows,
    const std::unordered_map<std::string_view, std::size_t> &ids) {
  std::vector<std::size_t> visited(rows.size(), rows.size());
  for (std::size_t i = 0; i < rows.size(); ++i) {
    auto node = i;
    while (!rows[node].parent.empty()) {
      if (visited[node] == i)
        throw std::invalid_argument("Collection hierarchy contains a cycle");
      if (visited[node] != rows.size())
        break;
      visited[node] = i;
      const auto parent = ids.find(rows[node].parent);
      if (parent == ids.end())
        throw std::invalid_argument("Collection parent is missing");
      node = parent->second;
    }
  }
}

bool same_snapshot(const CollectionSnapshot &a, const CollectionSnapshot &b,
                   bool selection_confirmed = false) {
  return a.id == b.id && a.label == b.label && a.state == b.state &&
         a.message == b.message && a.tree == b.tree &&
         a.filtering == b.filtering && a.multiple == b.multiple &&
         a.scope == b.scope && a.row_actions == b.row_actions &&
         a.row_activation == b.row_activation &&
         (selection_confirmed ||
          (a.primary_id == b.primary_id && a.selected_ids == b.selected_ids)) &&
         a.empty_action == b.empty_action && a.rows == b.rows;
}

} // namespace

void CollectionView::attach(Rml::ElementDocument &document,
                            std::string_view mount, const Frame &frame) {
  if (root_)
    restore_scroll_ = scroll_rows();
  mount_ = mount;
  detail_fit_width_ = -1.f;
  const auto id = mount.empty()
                      ? std::string(root_id)
                      : std::string(root_id) + "-" + std::string(mount);
  if (document.GetElementById(id))
    throw std::runtime_error("Reserved workbench mount ID: " + id);
  auto element = document.CreateElement("div");
  element->SetId(id);
  element->SetClass("workbench-collection", true);
  show_area(*element, area_);
  root_ = document.AppendChild(std::move(element));
  interaction_.reset();
  selection_changes_.clear();
  release_pointer();
  rebuild();
  position(frame.framebuffer_scale);
  set_blocked(frame.blocked);
  if (!visible_)
    root_->SetProperty("display", "none");
  // RmlUi orders a new element among its positioned siblings in the next hover
  // pass, before its styles apply, and never reorders it. Styling it now keeps
  // it above the parts placed before it.
  document.UpdateDocument();
}

bool CollectionView::use_area(std::optional<ViewArea> area) {
  if (area_ == area)
    return false;
  area_ = area;
  show_area(*root_, area_);
  return true;
}

float CollectionView::row_top(std::size_t index) const {
  if (row_metrics_.empty())
    return float(index) * row_height_;
  return index ? row_metrics_[index - 1].bottom : 0.f;
}

// Keep fractional rows as scroll anchors so a resize or projection change can
// move the same text back into view.
float CollectionView::row_at(float position) const {
  if (row_metrics_.empty())
    return position / row_height_;
  const auto row = std::upper_bound(
      row_metrics_.begin(), row_metrics_.end(), position,
      [](float y, const RowMetrics &metrics) { return y < metrics.bottom; });
  const auto index = static_cast<std::size_t>(row - row_metrics_.begin());
  if (row == row_metrics_.end())
    return float(index);
  const float top = row_top(index);
  return float(index) + (position - top) / (row->bottom - top);
}

float CollectionView::scroll_rows() const {
  if (restore_scroll_)
    return *restore_scroll_;
  return ready() && row_height_ > 0 ? row_at(root_->GetScrollTop()) : 0.f;
}

void CollectionView::rebuild() {
  items_.clear();
  viewport_ = {};
  row_height_ = 0;
  detail_fit_width_ = -1.f;
  content_ = status_ = empty_action_ = nullptr;
  if (!snapshot_)
    return;

  control_prefix_ = collection_control_id(snapshot_->id, {}, mount_);
  root_->SetAttribute("aria-busy", snapshot_->state == CollectionState::Loading
                                       ? "true"
                                       : "false");
  root_->SetClass("tree", snapshot_->tree);
  if (ready()) {
    root_->SetAttribute("role", snapshot_->tree ? "tree" : "listbox");
    root_->SetAttribute("aria-multiselectable",
                        snapshot_->multiple ? "true" : "false");
    root_->SetInnerRML("<div class=\"collection-content\"></div>");
    content_ = root_->GetChild(0);
  } else {
    root_->SetAttribute("role", "region");
    const bool error = snapshot_->state == CollectionState::Error;
    const char *tag =
        error ? "<div class=\"collection-status error\" role=\"alert\">"
        : snapshot_->state == CollectionState::Loading
            ? "<div class=\"collection-status loading\" role=\"status\">"
            : "<div class=\"collection-status\" role=\"status\">";
    auto markup = std::string(tag) + "</div>";
    if (snapshot_->empty_action)
      markup += "<button class=\"collection-empty-action\"></button>";
    root_->SetInnerRML(markup);
    status_ = root_->GetChild(0);
    // A list that was scrolling still has its scrollbar as the next child.
    if (snapshot_->empty_action)
      empty_action_ = root_->GetChild(1);
    action_control_ = collection_empty_action_id(snapshot_->id, mount_);
    set_blocked(blocked_);
  }
  name_state();
}

// The rows are data. The view's name, its state and the action it offers are
// interface text.
void CollectionView::name_state() {
  language_ = language_revision();
  root_->SetAttribute("aria-label", std::string(localize(snapshot_->label)));
  if (status_)
    status_->SetInnerRML(escaped(localize(snapshot_->message)));
  if (empty_action_)
    empty_action_->SetInnerRML(
        escaped(localize(snapshot_->empty_action->label)));
}

void CollectionView::present(const CollectionSnapshot &snapshot,
                             const Rect &box, const Frame &frame,
                             bool keyboard) {
  const bool same = snapshot_ && same_snapshot(*snapshot_, snapshot);
  present(same ? snapshot_
               : std::make_shared<const CollectionSnapshot>(snapshot),
          box, frame, keyboard);
}

void CollectionView::present(std::shared_ptr<const CollectionSnapshot> snapshot,
                             const Rect &box, const Frame &frame,
                             bool keyboard) {
  if (!(box.width > 0 && box.height > 0) || !std::isfinite(box.x) ||
      !std::isfinite(box.y) || !std::isfinite(box.width) ||
      !std::isfinite(box.height))
    throw std::invalid_argument("Invalid collection placement");
  if (!snapshot || snapshot->id.empty() ||
      snapshot->id.find(':') != std::string::npos)
    throw std::invalid_argument(
        "A collection requires a nonempty ID without a colon");

  if (snapshot_ && language_ != language_revision())
    name_state();
  auto *context = root_->GetContext();
  // RmlUi recognizes a double-click by element identity. Keep the row mounted
  // when the provider confirms the first click's selection, but retain the new
  // primary ID for later updates.
  if (snapshot_ && snapshot_ != snapshot &&
      same_snapshot(*snapshot_, *snapshot,
                    !snapshot->multiple && snapshot->primary_id == selected_))
    snapshot_ = snapshot;
  const bool same_view = snapshot_ && snapshot_->id == snapshot->id &&
                         snapshot_->scope == snapshot->scope;
  const bool stable_scope = same_view && !snapshot->scope.empty();
  // Keep a pressed row mounted while its provider refreshes. Its scoped ID
  // still has to be present in the new projection when the click is delivered.
  if (stable_scope && press_ != Press::None)
    snapshot = snapshot_;
  const bool changed = snapshot_ != snapshot;
  const bool restore_focus = changed && owns(context->GetFocusElement());
  // Don't undo a deliberate scroll away from the focused item on refresh.
  const bool visible_focus =
      restore_focus && (!cursor_index_ ||
                        (row_top(*cursor_index_ + 1) > root_->GetScrollTop() &&
                         row_top(*cursor_index_) <
                             root_->GetScrollTop() + root_->GetClientHeight()));
  if (changed || !submitted)
    selection_changes_.clear();
  if (changed) {
    if ((snapshot->state == CollectionState::Ready) != !snapshot->rows.empty())
      throw std::invalid_argument(
          "Only the Ready state contains collection rows");
    if (snapshot->empty_action &&
        ((snapshot->state != CollectionState::Empty &&
          snapshot->state != CollectionState::Error) ||
         snapshot->empty_action->id.empty() ||
         snapshot->empty_action->label.empty()))
      throw std::invalid_argument("An empty action requires an empty or error "
                                  "collection and a named action");
    std::unordered_map<std::string_view, std::size_t> ids;
    ids.reserve(snapshot->rows.size());
    bool uneven = false, wraps = false, parents_first = true;
    for (const auto &row : snapshot->rows) {
      if (snapshot->tree && parents_first && !row.parent.empty() &&
          !ids.count(row.parent))
        parents_first = false;
      if (row.id.empty() || !ids.emplace(row.id, ids.size()).second)
        throw std::invalid_argument(
            "Collection row IDs must be nonempty and unique");
      if (!row.icon.empty() && !glyph_is_icon(row.icon))
        throw std::invalid_argument("Unknown collection row icon: " + row.icon);
      uneven |= row.layout != CollectionRowLayout::Inline || row.separated;
      wraps |= row.layout == CollectionRowLayout::Wrapped;
    }
    if (!parents_first)
      validate_parent_chains(snapshot->rows, ids);

    const float scroll = same_view ? scroll_rows() : 0.f;
    const auto top = static_cast<std::size_t>(scroll);
    const auto old = std::exchange(snapshot_, std::move(snapshot));
    // A collapsed subtree can remove both the cursor and the scroll anchor.
    // Prefer its nearest surviving parent, then the next or previous survivor
    // in the old order, never a new row that happens to reuse the index.
    const auto survivor = [&](std::size_t index) -> std::optional<std::size_t> {
      const auto &before = old->rows;
      if (const auto at = ids.find(before[index].id); at != ids.end())
        return at->second;
      if (old->tree && snapshot_->tree) {
        std::string_view parent = before[index].parent;
        for (auto i = index; i && !parent.empty();) {
          const auto &row = before[--i];
          if (row.id != parent)
            continue;
          if (const auto at = ids.find(parent); at != ids.end())
            return at->second;
          parent = row.parent;
        }
      }
      for (auto i = index + 1; i < before.size(); ++i)
        if (const auto at = ids.find(before[i].id); at != ids.end())
          return at->second;
      while (index)
        if (const auto at = ids.find(before[--index].id); at != ids.end())
          return at->second;
      return {};
    };
    restore_scroll_ = 0.f;
    if (same_view && ready() && top < old->rows.size()) {
      if (const auto index = survivor(top)) {
        restore_scroll_ = float(*index);
        if (snapshot_->rows[*index].id == old->rows[top].id)
          *restore_scroll_ += scroll - float(top);
      }
    }
    if (interaction_) {
      const auto current = [&] {
        if (interaction_->action == CollectionAction::ActivateEmpty)
          return snapshot_->empty_action && snapshot_->empty_action->enabled &&
                 snapshot_->empty_action->id == interaction_->row;
        const auto at = ids.find(interaction_->row);
        if (at == ids.end())
          return false;
        const auto &row = snapshot_->rows[at->second];
        if (!row.disabled_reason.empty())
          return false;
        if (interaction_->action == CollectionAction::Activate)
          return activation_action() == CollectionAction::Activate;
        if (interaction_->action == CollectionAction::ShowActions)
          return snapshot_->row_actions;
        if (interaction_->action == CollectionAction::ToggleBranch) {
          // A refresh may already have applied the requested expansion.
          const auto previous =
              std::find_if(old->rows.begin(), old->rows.end(),
                           [&](const auto &item) { return item.id == row.id; });
          return snapshot_->tree && !snapshot_->filtering && row.expanded &&
                 previous != old->rows.end() &&
                 previous->expanded == row.expanded;
        }
        return true;
      };
      if (!stable_scope || !current())
        interaction_.reset();
    }
    if (!same_view)
      release_pointer();
    if (!same_view ||
        (!snapshot_->tree && snapshot_->state == CollectionState::Empty)) {
      selected_.clear();
      cursor_.clear();
    }
    const auto previous_cursor = std::exchange(cursor_index_, std::nullopt);
    if (ready()) {
      if (!snapshot_->multiple) {
        const bool has_primary =
            !snapshot_->primary_id.empty() && ids.count(snapshot_->primary_id);
        if (has_primary && (selected_.empty() || !old ||
                            old->primary_id != snapshot_->primary_id)) {
          selected_ = snapshot_->primary_id;
        } else if (selected_.empty() ||
                   (!snapshot_->tree && !ids.count(selected_))) {
          selected_ = snapshot_->rows.front().id;
        }
      }
      if (same_view && previous_cursor)
        cursor_index_ = survivor(*previous_cursor);
      else if (const auto at = ids.find(cursor_); at != ids.end())
        cursor_index_ = at->second;
      if (!cursor_index_) {
        const auto at = ids.find(selected_);
        cursor_index_ = at == ids.end() ? 0 : at->second;
      }
      cursor_ = snapshot_->rows[*cursor_index_].id;
    }
    row_metrics_.resize(uneven ? snapshot_->rows.size() : 0);
    wraps_ = wraps;
    rebuild();
  }
  const bool shown = !visible_;
  if (shown) {
    root_->RemoveProperty("display");
    visible_ = true;
  }
  box_ = box;
  submitted = true;
  const bool moved = position(frame.framebuffer_scale);
  if (changed || shown || moved)
    context->Update();
  const bool rows_synced = sync_rows();
  if (rows_synced)
    context->Update();
  if (restore_focus) {
    bool reveal = false;
    if (visible_focus && cursor_index_) {
      const auto start = row_top(*cursor_index_);
      const auto end = row_top(*cursor_index_ + 1);
      const auto scroll = root_->GetScrollTop();
      const auto height = root_->GetClientHeight();
      reveal =
          end <= scroll || start >= scroll + height ||
          (end - start <= height && (start < scroll || end > scroll + height));
    }
    focus_current(keyboard, reveal);
  }
}

bool CollectionView::fit_row_details(bool mounted) {
  const float width = root_->GetClientWidth();
  const bool width_changed = std::abs(width - detail_fit_width_) > 0.5f;
  if (!mounted && !width_changed)
    return false;
  detail_fit_width_ = width;
  if (std::none_of(items_.begin(), items_.end(),
                   [](const auto &entry) { return entry.second.detail; }))
    return false;

  bool cleared = false;
  if (width_changed) {
    for (const auto &[index, item] : items_) {
      if (item.detail && item.detail->IsClassSet("detail-hidden")) {
        item.detail->SetClass("detail-hidden", false);
        cleared = true;
      }
    }
  }
  if (cleared || (mounted && !wraps_))
    root_->GetOwnerDocument()->UpdateDocument();
  const float min_detail_px =
      design_metric(*root_, "--line-body") *
      root_->GetContext()->GetDensityIndependentPixelRatio();
  bool any_changed = false;
  for (const auto &[index, item] : items_) {
    if (!item.detail || item.detail->IsClassSet("detail-hidden"))
      continue;
    const auto &box = item.detail->GetBox();
    const float width = box.GetSize().x;
    if (width >= min_detail_px)
      continue;
    // Hide an unusable fragment, not a complete short value such as "0". Like
    // RmlUi's ellipsis, let the text use the right padding.
    const auto *text =
        rmlui_dynamic_cast<Rml::ElementText *>(item.detail->GetFirstChild());
    if (!text || text->GetLines().empty())
      continue;
    const float ink = static_cast<float>(Rml::ElementUtilities::GetStringWidth(
        item.detail, text->GetLines().front().text));
    if (ink > width + box.GetEdge(Rml::BoxArea::Padding, Rml::BoxEdge::Right)) {
      item.detail->SetClass("detail-hidden", true);
      any_changed = true;
    }
  }
  return any_changed || cleared;
}

bool CollectionView::position(float ratio) {
  bool changed = set_px(root_, "left", box_.x * ratio);
  changed |= set_px(root_, "top", box_.y * ratio);
  bool resized = box_.width > 0 && set_px(root_, "width", box_.width * ratio);
  if (box_.height > 0)
    resized |= set_px(root_, "height", box_.height * ratio);
  changed |= resized;
  if (!ready())
    return changed;

  const float scale = root_->GetContext()->GetDensityIndependentPixelRatio();
  const float pitch =
      std::max(1.f, std::round(design_metric(*root_, "--size-row") * scale));
  const float stacked =
      row_metrics_.empty()
          ? 0.f
          : std::max(pitch,
                     std::round(2 * scale *
                                (design_metric(*root_, "--line-body") +
                                 design_metric(*root_, "--space-1") +
                                 design_metric(*root_, "--border-width"))));
  if (row_height_ == pitch && stacked_height_ == stacked &&
      !(wraps_ && resized))
    return changed;

  restore_scroll_ = scroll_rows();
  row_height_ = pitch;
  stacked_height_ = stacked;
  detail_fit_width_ = -1.f;
  for (std::size_t i = 0; i < row_metrics_.size(); ++i) {
    const auto &row = snapshot_->rows[i];
    row_metrics_[i].gap =
        i && row.separated
            ? std::round(scale * (2 * design_metric(*root_, "--space-2") +
                                  design_metric(*root_, "--border-width")))
            : 0.f;
    row_metrics_[i].height =
        row.layout == CollectionRowLayout::Stacked ||
                (row.layout == CollectionRowLayout::Wrapped &&
                 !row.detail.empty())
            ? stacked
            : pitch;
  }
  position_rows();
  return true;
}

void CollectionView::position_rows() {
  float bottom = 0;
  for (auto &row : row_metrics_) {
    bottom += row.gap + row.height;
    row.bottom = bottom;
  }
  set_px(content_, "height", row_top(snapshot_->rows.size()));
  for (const auto &[index, item] : items_)
    position_row(index, item.element);
}

bool CollectionView::measure_wrapped_rows() {
  bool changed = false;
  for (const auto &[index, item] : items_) {
    if (snapshot_->rows[index].layout != CollectionRowLayout::Wrapped)
      continue;
    auto &height = row_metrics_[index].height;
    const float measured = std::ceil(item.element->GetOffsetHeight());
    if (measured == height)
      continue;
    height = measured;
    changed = true;
  }
  if (changed)
    position_rows();
  return changed;
}

void CollectionView::position_row(std::size_t index, Rml::Element *row) {
  set_px(row, "top",
         row_top(index) + (row_metrics_.empty() ? 0.f : row_metrics_[index].gap));
  if (snapshot_->rows[index].layout != CollectionRowLayout::Wrapped)
    set_px(row, "height",
           row_metrics_.empty() ? row_height_ : row_metrics_[index].height);
}

void CollectionView::mount_row(std::size_t index) {
  auto [entry, inserted] = items_.try_emplace(index);
  if (!inserted)
    return;
  const auto &row = snapshot_->rows[index];
  auto element = root_->GetOwnerDocument()->CreateElement("button");
  element->SetClass("collection-row", true);
  if (row.layout != CollectionRowLayout::Inline)
    element->SetClass("multiline", true);
  if (row.layout == CollectionRowLayout::Wrapped)
    element->SetClass("wrapped", true);
  element->SetAttribute("role", snapshot_->tree ? "treeitem" : "option");
  auto name = accessible_name(row);
  if (!row.detail.empty())
    name += ", " + row.detail;
  element->SetAttribute("aria-label", with_badge(std::move(name), row.badge));
  auto hint = row.icon_label;
  if (!row.disabled_reason.empty()) {
    element->SetAttribute("aria-disabled", "true");
    hint += (hint.empty() ? "" : " · ") + row.disabled_reason;
  }
  if (!hint.empty())
    element->SetAttribute("data-help", hint);
  if (snapshot_->tree) {
    element->SetAttribute("aria-level", std::to_string(row.depth + 1));
    if (row.expanded)
      element->SetAttribute("aria-expanded", *row.expanded ? "true" : "false");
  } else {
    element->SetAttribute("aria-posinset", std::to_string(index + 1));
    element->SetAttribute("aria-setsize",
                          std::to_string(snapshot_->rows.size()));
  }
  element->SetProperty("tab-index", row.id == cursor_ ? "auto" : "none");
  const bool selected = row.id == selected_;
  element->SetClass("selected", selected);
  element->SetAttribute("aria-selected", selected ? "true" : "false");
  // Keep the tree controls and badge beside the label, regardless of how many
  // lines it needs.
  std::string markup = "<span class=\"collection-line\">";
  const auto levels = std::min(row.depth, max_indent_levels);
  if (snapshot_->tree) {
    for (std::size_t level = 0; level < levels; ++level)
      markup += "<span class=\"collection-indent\"></span>";
    markup += "<span class=\"collection-disclosure\" aria-hidden=\"true\">";
    if (row.expanded)
      markup +=
          glyph_markup(*row.expanded ? "$(expand_more)" : "$(chevron_right)");
    markup += "</span>";
  }
  if (row.color || !row.icon.empty()) {
    std::string style;
    if (row.color) {
      // The color is the host's data, so it is the row's only inline color.
      char color[8];
      std::snprintf(color, sizeof(color), "#%06x",
                    static_cast<unsigned>(*row.color & 0xffffff));
      style = row.icon.empty() ? " style=\"background-color:" : " style=\"color:";
      style.append(color).append("\"");
    }
    markup += "<span class=\"collection-icon\" aria-hidden=\"true\"";
    markup += row.icon.empty()
                  ? "><span class=\"collection-swatch\"" + style + "></span>"
                  : style + ">" + glyph_markup(row.icon);
    markup += "</span>";
  }
  markup +=
      "<span class=\"collection-label\"><span class=\"collection-title\">" +
      escaped(row.title) + "</span>";
  if (!row.detail.empty())
    markup +=
        "<span class=\"collection-detail\">" + escaped(row.detail) + "</span>";
  markup += "</span>";
  if (!row.badge.empty())
    markup += "<span class=\"collection-badge\" aria-hidden=\"true\"><span>" +
              escaped(row.badge) + "</span></span>";
  markup += "</span>";
  if (row.progress) {
    const auto &progress = *row.progress;
    markup += "<span class=\"collection-progress\" aria-hidden=\"true\">";
    if (progress.measured()) {
      const auto fill =
          100.0 * (double(progress.completed) / double(progress.total));
      markup += "<span style=\"width:" + std::to_string(fill) + "%\" />";
    } else
      markup += "<span class=\"indeterminate\" />";
    markup += "</span>";
  }
  if (index && row.separated) {
    element->SetClass("separated", true);
    markup += "<span class=\"collection-separator\"></span>";
  }
  element->SetInnerRML(markup);
  position_row(index, element.get());
  const auto next = std::next(entry);
  auto *rendered = content_->InsertBefore(
      std::move(element),
      next == items_.end() ? nullptr : next->second.element);
  Rml::Element *detail_el = nullptr;
  if (row.layout == CollectionRowLayout::Inline && !row.detail.empty()) {
    Rml::ElementList detail_matches;
    rendered->GetElementsByClassName(detail_matches, "collection-detail");
    if (!detail_matches.empty())
      detail_el = detail_matches.front();
  }
  entry->second = {
      collection_control_id(snapshot_->id, row.id, mount_), rendered,
      snapshot_->tree && row.expanded
          ? rendered->GetChild(0)->GetChild(static_cast<int>(levels))
          : nullptr,
      detail_el};
}

bool CollectionView::sync_rows(std::optional<std::size_t> reveal) {
  if (!visible_)
    return false;
  if (empty_action_) {
    const bool constrained =
        empty_action_->GetBox().GetSize(Rml::BoxArea::Margin).x >=
        root_->GetClientWidth();
    if (empty_action_->IsClassSet("constrained") == constrained)
      return false;
    empty_action_->SetClass("constrained", constrained);
    return true;
  }
  if (!ready() || row_height_ <= 0)
    return false;
  constexpr std::size_t overscan = 2;
  const auto rows = snapshot_->rows.size();
  const float anchor = scroll_rows();
  bool restore = restore_scroll_.has_value();
  restore_scroll_.reset();
  bool changed = false;
  for (;;) {
    if (restore) {
      const auto index = std::min(rows, static_cast<std::size_t>(anchor));
      const float start = row_top(index);
      const float height = index == rows ? 0.f : row_top(index + 1) - start;
      root_->SetScrollTop(start + (anchor - float(index)) * height);
    }
    if (reveal)
      reveal_item(*reveal);
    const float scroll = root_->GetScrollTop();
    const float top_row = restore || reveal ? row_at(scroll) : anchor;
    const auto top = std::min(rows, static_cast<std::size_t>(top_row));
    const auto bottom = static_cast<std::size_t>(
        std::ceil(row_at(scroll + root_->GetClientHeight())));
    const auto first = top > overscan ? top - overscan : 0;
    const auto end = std::min(rows, bottom + overscan);
    for (auto at = items_.begin(); at != items_.end();) {
      if ((at->first >= first && at->first < end) ||
          cursor_index_ == at->first) {
        ++at;
      } else {
        content_->RemoveChild(at->second.element);
        at = items_.erase(at);
        changed = true;
      }
    }
    const auto retained = items_.size();
    for (auto index = first; index < end; ++index)
      mount_row(index);
    if (cursor_index_)
      mount_row(*cursor_index_);
    viewport_ = {first, end, items_.size()};
    const bool mounted = items_.size() != retained;
    changed |= mounted;
    if (!wraps_)
      break;

    // Let RmlUi break the actual styled text at the available width. Only
    // measure mounted rows; a newly measured row can change the visible window
    // or the width left by the scrollbar.
    if (mounted)
      root_->GetOwnerDocument()->UpdateDocument();
    if (!measure_wrapped_rows())
      break;
    root_->GetOwnerDocument()->UpdateDocument();
    restore = changed = true;
  }
  // Wheel and keyboard input also mount rows between provider placements.
  changed |= fit_row_details(changed);
  return changed;
}

void CollectionView::set_blocked(bool blocked) {
  blocked_ = blocked;
  if (blocked) {
    selection_changes_.clear();
    release_pointer();
  }
  root_->SetAttribute("aria-disabled", blocked ? "true" : "false");
  if (empty_action_) {
    const bool enabled = !blocked && snapshot_->empty_action->enabled;
    empty_action_->SetPseudoClass("disabled", !enabled);
    if (enabled) {
      empty_action_->RemoveAttribute("disabled");
      empty_action_->RemoveProperty("tab-index");
    } else {
      empty_action_->SetAttribute("disabled", true);
      empty_action_->SetProperty("tab-index", "none");
    }
  }
}

void CollectionView::hide() {
  if (!visible_)
    return;
  restore_scroll_ = scroll_rows();
  interaction_.reset();
  selection_changes_.clear();
  release_pointer();
  visible_ = false;
  root_->SetProperty("display", "none");
  root_->GetContext()->Update();
}

bool CollectionView::owns(const Rml::Element *element) const {
  return visible_ && belongs_to(element, root_);
}

std::optional<std::size_t>
CollectionView::row_index(std::string_view id) const {
  if (!ready() || id.empty())
    return {};
  const auto &rows = snapshot_->rows;
  const auto found = std::find_if(
      rows.begin(), rows.end(), [&](const auto &row) { return row.id == id; });
  if (found == rows.end())
    return {};
  return static_cast<std::size_t>(found - rows.begin());
}

std::optional<std::size_t>
CollectionView::item_index(const Rml::Element *element) const {
  for (const auto &[index, item] : items_)
    if (belongs_to(element, item.element))
      return index;
  return {};
}

void CollectionView::update_selection(
    const std::function<bool(std::string_view)> &selected) {
  bool reflow = false;
  for (const auto &[index, item] : items_) {
    const auto &row = snapshot_->rows[index];
    const bool active = selected ? selected(row.id) : row.id == selected_;
    if (item.element->IsClassSet("selected") == active)
      continue;
    item.element->SetClass("selected", active);
    item.element->SetAttribute("aria-selected", active ? "true" : "false");
    reflow |= snapshot_->tree &&
              (item.detail || row.layout == CollectionRowLayout::Wrapped);
  }
  // A selected tree title is bold. It may occupy a different number of lines or
  // leave a different width for its detail.
  if (reflow) {
    detail_fit_width_ = -1.f;
    root_->GetOwnerDocument()->UpdateDocument();
    sync_rows();
  }
}

bool CollectionView::select(std::string_view id, bool reveal) {
  if (!visible_ || (!ready() && !id.empty()))
    return false;
  const auto index = id.empty() ? std::nullopt : row_index(id);
  if (!id.empty() && !index)
    return false;
  if (selected_ != id) {
    selected_ = id;
    update_selection();
  }
  if (reveal && index) {
    if (!owns(root_->GetContext()->GetFocusElement()))
      remember_cursor(*index);
    scroll_to(id);
  }
  return true;
}

bool CollectionView::scroll_to(std::string_view id) {
  const auto index = visible_ && ready() ? row_index(id) : std::nullopt;
  if (!index)
    return false;
  if (sync_rows(index))
    root_->GetContext()->Update();
  return true;
}

void CollectionView::select_rows(
    std::string_view primary,
    const std::function<bool(std::string_view)> &selected) {
  if (!visible_ || !snapshot_->multiple)
    return;
  selected_ = primary;
  update_selection(selected);
}

std::optional<CollectionInteraction> CollectionView::take_interaction() {
  if (selection_changes_.empty())
    return std::exchange(interaction_, std::nullopt);
  const auto index = selection_changes_.back();
  selection_changes_.pop_back();
  return CollectionInteraction{CollectionAction::Select,
                               snapshot_->rows[index].id, true, false,
                               snapshot_->scope};
}

void CollectionView::remember_cursor(std::size_t index) {
  if (cursor_index_ == index)
    return;
  if (cursor_index_) {
    const auto previous = items_.find(*cursor_index_);
    if (previous != items_.end())
      previous->second.element->SetProperty("tab-index", "none");
  }
  cursor_index_ = index;
  cursor_ = snapshot_->rows[index].id;
  const auto item = items_.find(index);
  if (item != items_.end())
    item->second.element->SetProperty("tab-index", "auto");
}

CollectionAction CollectionView::activation_action(bool double_or_enter) const {
  return design::activate_row(snapshot_->row_activation, double_or_enter)
             ? CollectionAction::Activate
             : CollectionAction::Select;
}

void CollectionView::choose(const CollectionRow &row, CollectionAction action,
                            bool ctrl, bool shift) {
  interaction_ =
      CollectionInteraction{action, row.id, ctrl, shift, snapshot_->scope};
  if (!snapshot_->multiple && selected_ != row.id) {
    selected_ = row.id;
    update_selection();
  }
}

bool CollectionView::toggle_branch(const CollectionRow &row) {
  if (!snapshot_->tree || snapshot_->filtering || !row.expanded ||
      !row.disabled_reason.empty())
    return false;
  interaction_ = CollectionInteraction{CollectionAction::ToggleBranch, row.id,
                                       false, false, snapshot_->scope};
  return true;
}

bool CollectionView::handle(Rml::Event &event) {
  const auto *target = event.GetTargetElement();
  const auto &type = event.GetType();
  if (!owns(target))
    return false;
  if (empty_action_ && belongs_to(target, empty_action_)) {
    if (type == "mousedown" && !blocked_ && snapshot_->empty_action->enabled)
      press_ = Press::Click;
    if (type == "click")
      activate_empty();
    return true;
  }
  if (!ready() || blocked_)
    return true;
  const bool keyboard = type == "keydown";
  if (!keyboard && type != "focus" && type != "mousedown" &&
      type != "dblclick" && type != "click")
    return true;
  const auto index = item_index(target);
  if (!index)
    return true;
  remember_cursor(*index);
  if (type == "mousedown")
    press_ = Press::Click;
  // RmlUi sends dblclick on the second press. Commit only on its matching
  // click, not on a drag away.
  if (type == "dblclick")
    press_ = Press::DoubleClick;
  if (!keyboard && type != "click")
    return true;

  bool double_or_enter = press_ == Press::DoubleClick;
  if (keyboard) {
    const auto key = event.GetParameter<int>("key_identifier", 0);
    double_or_enter =
        key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER;
    if (!double_or_enter && key != Rml::Input::KI_SPACE)
      return true;
    event.StopPropagation();
  }
  const auto &row = snapshot_->rows[*index];
  if (!row.disabled_reason.empty())
    return true;
  if (const auto *disclosure = items_.at(*index).disclosure;
      !keyboard && disclosure && belongs_to(target, disclosure)) {
    toggle_branch(row);
    return true;
  }
  choose(row, activation_action(double_or_enter),
         event.GetParameter<int>("ctrl_key", 0) != 0,
         event.GetParameter<int>("shift_key", 0) != 0);
  return true;
}

bool CollectionView::sync_focus(bool active) {
  const bool focused =
      root_ && active && owns(root_->GetContext()->GetFocusElement());
  if (!root_ || root_->IsClassSet("focused") == focused)
    return false;
  root_->SetClass("focused", focused);
  return true;
}

bool CollectionView::activate_empty() {
  if (!visible_ || blocked_ || !empty_action_ ||
      !snapshot_->empty_action->enabled)
    return false;
  interaction_ = CollectionInteraction{CollectionAction::ActivateEmpty,
                                       snapshot_->empty_action->id, false,
                                       false, snapshot_->scope};
  return true;
}

bool CollectionView::focus_item(std::size_t index, bool keyboard, bool reveal) {
  if (!visible_ || blocked_)
    return false;
  remember_cursor(index);
  if (sync_rows(reveal ? std::optional<std::size_t>{index} : std::nullopt))
    root_->GetContext()->Update();
  return items_.at(index).element->Focus(keyboard);
}

void CollectionView::reveal_item(std::size_t index) {
  const float start = row_top(index), end = row_top(index + 1);
  const float scroll = root_->GetScrollTop(), height = root_->GetClientHeight();
  if (start < scroll || end - start >= height)
    root_->SetScrollTop(start);
  else if (end > scroll + height)
    root_->SetScrollTop(end - height);
}

bool CollectionView::focus_current(bool keyboard, bool reveal) {
  if (!visible_ || blocked_)
    return false;
  if (ready())
    return focus_item(cursor_index_.value_or(0), keyboard, reveal);
  if (empty_action_ && snapshot_->empty_action->enabled &&
      empty_action_->Focus(keyboard))
    return true;
  return status_ && status_->Focus(keyboard);
}

bool CollectionView::focus(std::string_view control, bool keyboard,
                           bool reveal) {
  if (!visible_ || blocked_)
    return false;
  if (empty_action_ && control == action_control_ &&
      snapshot_->empty_action->enabled)
    return empty_action_->Focus(keyboard);
  if (!ready())
    return status_ && control == control_prefix_ && status_->Focus(keyboard);
  if (control.size() <= control_prefix_.size() ||
      control.compare(0, control_prefix_.size(), control_prefix_) != 0 ||
      control[control_prefix_.size()] != ':')
    return false;
  const auto index = row_index(control.substr(control_prefix_.size() + 1));
  return index && focus_item(*index, keyboard, reveal);
}

bool CollectionView::show_actions(const Rml::Element *target) {
  if (!ready() || blocked_ || !snapshot_->row_actions)
    return false;
  if (const auto index = item_index(target)) {
    if (!snapshot_->rows[*index].disabled_reason.empty())
      return false;
    interaction_ = CollectionInteraction{CollectionAction::ShowActions,
                                         snapshot_->rows[*index].id, false,
                                         false, snapshot_->scope};
    return true;
  }
  return false;
}

bool CollectionView::navigate(CollectionNavigation navigation,
                              Rml::Element *focus) {
  if (!ready() || blocked_ || !owns(focus) ||
      navigation == CollectionNavigation::None)
    return false;
  auto next = item_index(focus).value_or(0);
  const auto last = snapshot_->rows.size() - 1;
  if (navigation == CollectionNavigation::Left ||
      navigation == CollectionNavigation::Right) {
    if (!snapshot_->tree)
      return false;
    const auto &row = snapshot_->rows[next];
    const bool right = navigation == CollectionNavigation::Right;
    if (row.expanded && *row.expanded != right && toggle_branch(row))
      return true;
    if (right && row.expanded == true && next < last &&
        snapshot_->rows[next + 1].parent == row.id)
      ++next;
    else if (!right) {
      if (const auto parent = row_index(row.parent))
        next = *parent;
    }
    return focus_item(next, true, true);
  }
  switch (navigation) {
  case CollectionNavigation::Previous:
    if (next > 0)
      --next;
    break;
  case CollectionNavigation::Next:
    next = std::min(next + 1, last);
    break;
  case CollectionNavigation::First:
    next = 0;
    break;
  case CollectionNavigation::Last:
    next = last;
    break;
  case CollectionNavigation::None:
  case CollectionNavigation::Left:
  case CollectionNavigation::Right:
    return false;
  }
  return focus_item(next, true, true);
}

std::string_view CollectionView::focused_id(const Rml::Element *element) const {
  if (!visible_)
    return {};
  if (empty_action_ && belongs_to(element, empty_action_))
    return action_control_;
  if (status_ && belongs_to(element, status_))
    return control_prefix_;
  if (const auto index = item_index(element))
    return items_.at(*index).control;
  return {};
}

std::string_view CollectionView::selection() const {
  return visible_ && (ready() || snapshot_->tree) ? std::string_view(selected_)
                                                  : std::string_view{};
}

Rect CollectionView::bounds(float ratio) const {
  return visible_ ? element_rect(root_, ratio) : Rect{};
}

Rect CollectionView::bounds(std::string_view control, float ratio) const {
  if (!visible_)
    return {};
  const auto clip = [&] {
    const auto offset = root_->GetAbsoluteOffset(Rml::BoxArea::Border);
    return Rect{(offset.x + root_->GetClientLeft()) / ratio,
                (offset.y + root_->GetClientTop()) / ratio,
                root_->GetClientWidth() / ratio,
                root_->GetClientHeight() / ratio};
  };
  if (status_ && control == control_prefix_)
    return intersect(clip(), element_rect(status_, ratio));
  if (empty_action_ && control == action_control_)
    return intersect(clip(), element_rect(empty_action_, ratio));
  constexpr std::string_view disclosure = "disclosure:";
  for (const auto &[index, item] : items_) {
    if (item.control == control)
      return intersect(clip(), element_rect(item.element, ratio));
    if (item.disclosure && control.substr(0, disclosure.size()) == disclosure &&
        control.substr(disclosure.size()) == item.control)
      return intersect(clip(), element_rect(item.disclosure, ratio));
  }
  return {};
}

std::string CollectionView::accessibility_id() const {
  return "collection/" + control_prefix_ + "/" +
         std::to_string(snapshot_->scope.size()) + ":" + snapshot_->scope;
}

void CollectionView::describe_accessibility(AccessibilityFrame &frame,
                                            float ratio,
                                            const Rml::Element *focus) const {
  if (!visible_ || !snapshot_)
    return;
  const auto root = accessibility_id();
  const std::string label(localize(snapshot_->label));
  const auto tree = snapshot_->tree;
  auto &parent = frame.controls.emplace_back(
      root, "", label, tree ? AccessibleRole::Tree : AccessibleRole::List,
      bounds(ratio));
  parent.enabled = !blocked_;
  parent.multiple = snapshot_->multiple;
  if (status_) {
    auto &status = frame.controls.emplace_back(
        root + "/status", root, std::string(localize(snapshot_->message)),
        AccessibleRole::Text,
        bounds(control_prefix_, ratio));
    status.live = true;
    status.focusable = status.enabled = !blocked_;
    if (focus == status_)
      frame.focused = status.id;
  }
  if (empty_action_) {
    auto &action = frame.controls.emplace_back(
        root + "/empty-action", root,
        std::string(localize(snapshot_->empty_action->label)),
        AccessibleRole::Button, bounds(action_control_, ratio));
    action.enabled = action.focusable = action.invokable =
        !blocked_ && snapshot_->empty_action->enabled;
    if (focus == empty_action_)
      frame.focused = action.id;
  }
  const auto offset = root_->GetAbsoluteOffset(Rml::BoxArea::Border);
  const Rect clip{(offset.x + root_->GetClientLeft()) / ratio,
                  (offset.y + root_->GetClientTop()) / ratio,
                  root_->GetClientWidth() / ratio,
                  root_->GetClientHeight() / ratio};
  for (const auto &[index, item] : items_) {
    const auto &row = snapshot_->rows[index];
    auto &control = frame.controls.emplace_back(
        root + "/row/" + row.id, root, accessible_name(row),
        tree ? AccessibleRole::TreeItem : AccessibleRole::ListItem,
        intersect(element_rect(item.element, ratio), clip));
    control.help = with_badge(row.disabled_reason.empty() ? row.detail
                                                          : row.disabled_reason,
                              row.badge);
    control.focusable = !blocked_;
    control.enabled = control.invokable =
        !blocked_ && row.disabled_reason.empty();
    control.selected = item.element->GetAttribute<Rml::String>(
                           "aria-selected", "false") == "true";
    if (!snapshot_->filtering)
      control.expanded = row.expanded;
    if (tree)
      control.level = static_cast<int>(row.depth + 1);
    if (belongs_to(focus, item.element))
      frame.focused = control.id;
    if (row.progress) {
      const auto row_id = control.id;
      const auto row_box = control.bounds;
      auto &progress = frame.controls.emplace_back(
          row_id + "/progress", row_id, row.detail,
          row.progress->measured() ? AccessibleRole::ProgressBar
                                   : AccessibleRole::Status,
          row_box);
      progress.live = true;
      if (row.progress->measured())
        progress.range = AccessibleRange{double(row.progress->completed),
                                         double(row.progress->total)};
    }
  }
}

bool CollectionView::submit_accessibility(
    std::vector<AccessibilityRequest> &requests) {
  if (requests.empty() || !visible_ || blocked_ || !snapshot_)
    return false;
  bool handled = false;
  std::optional<std::size_t> focus;
  const auto prefix =
      snapshot_->multiple ? accessibility_id() + "/row/" : std::string{};
  for (auto &request : requests) {
    if (request.id.empty())
      continue;
    const bool add = request.action == AccessibleAction::AddSelection;
    if (add || request.action == AccessibleAction::RemoveSelection) {
      if (prefix.empty() || request.id.compare(0, prefix.size(), prefix) != 0)
        continue;
      const auto id = std::string_view(request.id).substr(prefix.size());
      for (const auto &[index, item] : items_) {
        const auto &row = snapshot_->rows[index];
        if (row.id != id || !row.disabled_reason.empty())
          continue;
        const bool selected = item.element->GetAttribute<Rml::String>(
                                  "aria-selected", "false") == "true";
        if (selected != add &&
            std::find(selection_changes_.begin(), selection_changes_.end(),
                      index) == selection_changes_.end()) {
          selection_changes_.push_back(index);
          if (add || !focus)
            focus = index;
        }
        break;
      }
      request.id.clear();
    } else if (!focus && accessibility_request(request)) {
      handled = true;
      request.id.clear();
      if (request.action != AccessibleAction::Focus)
        break;
    }
  }
  if (focus) {
    // Validate every delta against the same mounted rows before revealing
    // the new focus can scroll another member of the selection away.
    interaction_.reset();
    std::reverse(selection_changes_.begin(), selection_changes_.end());
    focus_item(*focus, true, true);
    handled = true;
  }
  return handled;
}

bool CollectionView::accessibility_request(
    const AccessibilityRequest &request) {
  const auto root = accessibility_id();
  if (request.id == root + "/empty-action" && empty_action_ &&
      snapshot_->empty_action->enabled) {
    if (request.action == AccessibleAction::Focus)
      return empty_action_->Focus(true);
    if (request.action == AccessibleAction::Invoke)
      return activate_empty();
    return false;
  }
  if (request.id == root + "/status" &&
      request.action == AccessibleAction::Focus)
    return status_ && status_->Focus(true);
  const auto prefix = root + "/row/";
  const std::string_view id = request.id;
  if (id.substr(0, prefix.size()) != prefix)
    return false;
  for (const auto &[index, item] : items_) {
    const auto &row = snapshot_->rows[index];
    if (id.substr(prefix.size()) != row.id)
      continue;
    if (request.action == AccessibleAction::Focus)
      return focus_item(index, true, true);
    if (!row.disabled_reason.empty())
      return false;
    if (request.action == AccessibleAction::Expand ||
        request.action == AccessibleAction::Collapse) {
      if (row.expanded != (request.action == AccessibleAction::Expand))
        toggle_branch(row);
      return focus_item(index, true, true);
    }
    if (request.action != AccessibleAction::Invoke &&
        request.action != AccessibleAction::Select)
      return false;
    choose(row, activation_action(request.action == AccessibleAction::Invoke));
    return focus_item(index, true, true);
  }
  return false;
}

} // namespace rmlui_visual
