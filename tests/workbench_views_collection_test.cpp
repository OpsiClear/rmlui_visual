#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench_manifest.hpp>
#include "../core/workbench/src/collection_view.hpp"
#include "workbench_views_harness.hpp"
#include "workbench_semantics.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

using namespace rmlui_visual;
using namespace workbench_views_test;

namespace {

void collection_accessibility_replaces_a_multi_selection() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  view.attach(*doc, "objects", h.workbench_frame());
  CollectionSnapshot rows{"objects",
                          "Objects",
                          CollectionState::Ready,
                          {},
                          {{"a", "Alpha"}, {"b", "Beta"}}};
  rows.multiple = true;
  rows.scope = "one";
  const Rect box{0, 0, 320, 160};
  view.present(rows, box, h.workbench_frame(), true);
  view.select_rows("a", [](std::string_view row) { return row == "a"; });
  AccessibilityFrame frame;
  view.describe_accessibility(frame, 1, nullptr);
  const auto &a =
      parity::semantics::node(frame, AccessibleRole::ListItem, "Alpha");
  const auto &b =
      parity::semantics::node(frame, AccessibleRole::ListItem, "Beta");
  std::vector<AccessibilityRequest> changes{
      {AccessibleAction::RemoveSelection, a.id, {}},
      {AccessibleAction::AddSelection, b.id, {}}};
  auto requests = changes;
  check(view.submit_accessibility(requests),
        "the mounted collection accepted the selection replacement");
  const auto remove = view.take_interaction(), add = view.take_interaction();
  check(remove && remove->ctrl && remove->row == "a" && add && add->ctrl &&
            add->row == "b" && !view.take_interaction(),
        "a native selection replacement removes Alpha and adds Beta exactly "
        "once");
  check(view.submit_accessibility(changes),
        "the replacement was queued before rebinding");
  rows.scope = "two";
  view.present(rows, box, h.workbench_frame(), true);
  check(!view.take_interaction(), "a replacement document with the same row "
                                  "IDs does not inherit pending toggles");
}

void collection_honors_snapshot_primary_id() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  view.attach(*doc, "nav", h.workbench_frame());
  const Rect box{0, 0, 280, 160};

  CollectionSnapshot s1{"nav",
                        "Views",
                        CollectionState::Ready,
                        {},
                        {{"r1", "First"}, {"r2", "Second"}, {"r3", "Third"}}};
  s1.primary_id = "r2";
  s1.selected_ids = {"r2"};
  view.present(s1, box, h.workbench_frame(), false);
  check(view.selection() == "r2",
        "CollectionView honors snapshot.primary_id on initial present");

  CollectionSnapshot s2 = s1;
  s2.primary_id = "r3";
  s2.selected_ids = {"r3"};
  view.present(s2, box, h.workbench_frame(), false);
  check(view.selection() == "r3",
        "CollectionView updates selection when snapshot.primary_id changes");
}

void controller_hides_inactive_sidebar_collections() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_container({"explorer",
                                 "Explorer",
                                 "$(search)",
                                 ViewArea::PrimarySideBar,
                                 {},
                                 true,
                                 true});
  controller.register_container({"outline",
                                 "Outline",
                                 "$(layers)",
                                 ViewArea::PrimarySideBar,
                                 {},
                                 false,
                                 true});

  auto reg_col = [&](const char *id, const char *container, const char *title) {
    ViewPaneDescriptor d;
    d.id = id;
    d.container = container;
    d.title = title;
    d.default_area = ViewArea::PrimarySideBar;
    d.fixed_container = true;
    d.collection = [id = std::string(id), title = std::string(title)]() {
      return std::make_shared<CollectionSnapshot>(CollectionSnapshot{
          id, title, CollectionState::Ready, {}, {{"row1", "Row One"}}});
    };
    controller.register_view(std::move(d));
  };
  reg_col("views", "explorer", "Views");
  reg_col("groups", "explorer", "Subsystems");
  reg_col("outline_view", "outline", "Outline View");

  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(wb.collection_bounds("views").width > 0.f &&
            wb.collection_bounds("groups").width > 0.f,
        "Initial stacked Explorer views are visible");
  check(wb.collection_bounds("outline_view").width <= 0.f,
        "Inactive Outline collection is initially hidden");

  const Rect outline_btn = wb.bounds("outline");
  wb.input({outline_btn.x + outline_btn.width * 0.5f,
            outline_btn.y + outline_btn.height * 0.5f, 0, true},
           &layout);
  wb.input({outline_btn.x + outline_btn.width * 0.5f,
            outline_btn.y + outline_btn.height * 0.5f, 0, false, true},
           &layout);
  controller.dispatch(wb);
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(wb.collection_bounds("outline_view").width > 0.f,
        "Outline collection appears after clicking Outline activity");
  check(wb.collection_bounds("views").width <= 0.f &&
            wb.collection_bounds("groups").width <= 0.f,
        "Stacked Explorer collections are hidden when switching to Outline");

  const Rect exp_btn = wb.bounds("explorer");
  wb.input({exp_btn.x + exp_btn.width * 0.5f, exp_btn.y + exp_btn.height * 0.5f,
            0, true},
           &layout);
  wb.input({exp_btn.x + exp_btn.width * 0.5f, exp_btn.y + exp_btn.height * 0.5f,
            0, false, true},
           &layout);
  controller.dispatch(wb);
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(wb.collection_bounds("views").width > 0.f &&
            wb.collection_bounds("groups").width > 0.f,
        "Explorer collections reappear when switching back to Explorer");
  check(wb.collection_bounds("outline_view").width <= 0.f,
        "Outline collection hides when switching back to Explorer");
}

void controller_stack_sash_and_square_collection_rows() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_container({"explorer",
                                 "Explorer",
                                 "$(search)",
                                 ViewArea::PrimarySideBar,
                                 {},
                                 true,
                                 true});
  for (const char *id : {"views", "groups"}) {
    ViewPaneDescriptor d;
    d.id = id;
    d.container = "explorer";
    d.title = id;
    d.default_area = ViewArea::PrimarySideBar;
    d.fixed_container = true;
    d.collection = [id = std::string(id)]() {
      return std::make_shared<CollectionSnapshot>(CollectionSnapshot{
          id, id, CollectionState::Ready, {}, {{"r1", "Row One"}}});
    };
    controller.register_view(std::move(d));
  }

  h.frame([&] {
    controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  });

  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  Rml::ElementList rows;
  doc->QuerySelectorAll(rows, ".workbench-collection .collection-row");
  check(!rows.empty(), "Mounted collection rows exist");
  check(rows.front()->IsClassSet("collection-row"),
        "Mounted collection rows carry expected class");

  const Rect top_box = wb.collection_bounds("views");
  const Rect bot_box = wb.collection_bounds("groups");
  check(top_box.width > 0.f && bot_box.y > top_box.y + top_box.height,
        "Stacked collections are separated by ViewStack section header");
  const auto &stack_sections = controller.stack_for("explorer").sections();
  check(stack_sections.size() == 2 &&
            std::abs(stack_sections[1].header.y -
                     (stack_sections[0].body.y +
                      stack_sections[0].body.height)) <= 1.f,
        "Stacked ViewStack section header sits flush without carving a blank "
        "sash gap");
  const float sx = top_box.x + top_box.width * 0.5f;
  const float sy = top_box.y + top_box.height;
  check(controller.stack_sash_contains(sx, sy),
        "Controller detects ViewStack sash at boundary between sections");

  const float initial_top_weight = layout.stack_weight("views");
  check(controller.input(wb, {sx, sy, 0.f, true}, 0),
        "Controller captures pointer down on ViewStack sash");
  check(controller.stack_resizing(),
        "ViewStack enters resizing state on sash press");
  check(controller.input(wb, {sx, sy + 40.f, 0.f, false, false}, 0),
        "Controller routes sash drag");
  check(controller.input(wb, {sx, sy + 40.f, 0.f, false, true}, 0),
        "Controller completes sash drag");
  check(!controller.stack_resizing(),
        "ViewStack exits resizing state on release");
  check(layout.stack_weight("views") > initial_top_weight,
        "Dragging ViewStack sash downward increases top weight");
}

void controller_primary_sidebar_never_orphans_containers() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_layout_actions("menubar.view", "palette");

  // 1. Empty PrimarySideBar -> zero activity strip width; Panel actions hidden
  // when no Panel views exist.
  const WorkbenchLayout empty_geom =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(empty_geom.activity_bar.width <= 0.f,
        "Empty PrimarySideBar does not reserve a blank Activity Bar strip");
  check(!actions.status("workbench.panel.position.bottom").visible &&
            !actions.status("workbench.panel.align.editor").visible,
        "Panel layout actions are hidden when no Panel views are registered");
  check(!controller.area_status(ViewArea::SecondarySideBar).enabled &&
            !controller.toggle_area(ViewArea::SecondarySideBar),
        "Empty SecondarySideBar disables toggle_area cleanly");

  // 2. Register a PrimarySideBar view WITHOUT calling register_container() ->
  // fallback Activity Bar destination.
  ViewPaneDescriptor implicit_primary;
  implicit_primary.id = "host.left_tree";
  implicit_primary.container = "host.left_container";
  implicit_primary.title = "Left Tree";
  implicit_primary.default_area = ViewArea::PrimarySideBar;
  implicit_primary.collection = []() {
    return std::make_shared<CollectionSnapshot>(
        CollectionSnapshot{"host.left_tree",
                           "Left Tree",
                           CollectionState::Ready,
                           {},
                           {{"r1", "Row 1"}}});
  };
  controller.register_view(std::move(implicit_primary));

  // 3. Register a movable SecondarySideBar container even with
  // show_in_activity_bar=false and glyph=$(tune).
  controller.register_container({"host.inspector",
                                 "Inspector",
                                 "$(tune)",
                                 ViewArea::SecondarySideBar,
                                 {},
                                 false,
                                 false});
  ViewPaneDescriptor insp;
  insp.id = "host.insp_view";
  insp.container = "host.inspector";
  insp.title = "Inspector";
  insp.default_area = ViewArea::SecondarySideBar;
  insp.collection = []() {
    return std::make_shared<CollectionSnapshot>(
        CollectionSnapshot{"host.insp_view",
                           "Inspector",
                           CollectionState::Ready,
                           {},
                           {{"i1", "Item 1"}}});
  };
  controller.register_view(std::move(insp));

  const WorkbenchLayout with_left =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(with_left.activity_bar.width > 0.f &&
            wb.bounds("host.left_container").width > 0.f,
        "Implicit PrimarySideBar container receives fallback Activity Bar "
        "button");
  check(wb.bounds("host.inspector").width <= 0.f,
        "SecondarySideBar container stays off Activity Bar while in "
        "SecondarySideBar");
  check(controller.area_status(ViewArea::PrimarySideBar).enabled &&
            controller.area_status(ViewArea::PrimarySideBar).checked,
        "area_status reports enabled & checked for populated open "
        "PrimarySideBar");

  // 4. Move Inspector into PrimarySideBar -> immediately gains Activity Bar
  // button with its glyph.
  check(layout.place_container({"host.inspector", ViewArea::PrimarySideBar}),
        "Movable Inspector container docks into PrimarySideBar");
  layout.select_container(ViewArea::PrimarySideBar, "host.left_container");
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  const Rect insp_btn = wb.bounds("host.inspector");
  check(insp_btn.width > 0.f,
        "Moved PrimarySideBar container appears on Activity Bar");

  wb.input({insp_btn.x + insp_btn.width * 0.5f,
            insp_btn.y + insp_btn.height * 0.5f, 0, true},
           &layout);
  wb.input({insp_btn.x + insp_btn.width * 0.5f,
            insp_btn.y + insp_btn.height * 0.5f, 0, false, true},
           &layout);
  controller.dispatch(wb);
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(layout.selected_container(ViewArea::PrimarySideBar) ==
                "host.inspector" &&
            wb.collection_bounds("host.insp_view").width > 0.f,
        "Clicking moved container Activity Bar icon activates it");

  // 5. Move Inspector back to SecondarySideBar -> leaves Activity Bar;
  // toggle_area works symmetrically.
  check(layout.place_container({"host.inspector", ViewArea::SecondarySideBar}),
        "Inspector returns to SecondarySideBar");
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(wb.bounds("host.inspector").width <= 0.f,
        "Returned SecondarySideBar container leaves Activity Bar");
  check(controller.toggle_area(ViewArea::PrimarySideBar) &&
            layout.collapsed(ViewArea::PrimarySideBar),
        "toggle_area collapses PrimarySideBar cleanly");
  check(controller.toggle_area(ViewArea::PrimarySideBar) &&
            !layout.collapsed(ViewArea::PrimarySideBar),
        "toggle_area expands PrimarySideBar cleanly");

  // 6. Closing the only PrimarySideBar view keeps area_status enabled
  // (unchecked) and toggle_area reopens it.
  layout.close("host.left_tree");
  const ActionStatus closed_stat =
      controller.area_status(ViewArea::PrimarySideBar);
  check(closed_stat.enabled && !closed_stat.checked,
        "Closed PrimarySideBar view keeps toggle enabled and unchecked");
  check(controller.toggle_area(ViewArea::PrimarySideBar) &&
            layout.selected(ViewArea::PrimarySideBar) == "host.left_tree",
        "toggle_area reopens closed PrimarySideBar view");

  // 7. Dynamic badge callback on ContainerDescriptor surfaces live badge in
  // ActivityBar without direct add_destination.
  int badge_n = 7;
  controller.register_container(
      {"host.badge_box",
       "Badges",
       "$(notifications)",
       ViewArea::PrimarySideBar,
       {},
       false,
       true,
       [&badge_n] { return std::to_string(badge_n); }});
  ViewPaneDescriptor badge_view;
  badge_view.id = "host.badge_view";
  badge_view.container = "host.badge_box";
  badge_view.title = "Badges";
  badge_view.default_area = ViewArea::PrimarySideBar;
  badge_view.collection = []() {
    return std::make_shared<CollectionSnapshot>(
        CollectionSnapshot{"host.badge_view",
                           "Badges",
                           CollectionState::Ready,
                           {},
                           {{"b1", "Alert"}}});
  };
  controller.register_view(std::move(badge_view));
  const auto items_with_badge = controller.activity_bar().present();
  const auto badge_it = std::find_if(
      items_with_badge.begin(), items_with_badge.end(),
      [](const ActivityItem &item) { return item.id == "host.badge_box"; });
  check(badge_it != items_with_badge.end() && badge_it->badge == "7",
        "ContainerDescriptor dynamic badge surfaced on ActivityBar");
}

void collection_hides_unreadable_narrow_detail_slivers() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  view.attach(*doc, "narrowtest", h.workbench_frame());
  CollectionSnapshot snap{"narrowtest",
                          "Narrow Test",
                          CollectionState::Ready,
                          {},
                          {
                              {"long",
                               "Extremely Long Architecture Overview Label "
                               "That Fills A Narrow Strip",
                               "Verified Static"},
                              {"short", "Node", "OK"},
                          }};
  view.present(snap, {0.f, 0.f, 180.f, 120.f}, h.workbench_frame(), false);
  auto *root =
      doc->GetElementById(std::string(CollectionView::root_id) + "-narrowtest");
  check(root != nullptr, "Narrow CollectionView mounted root");
  Rml::ElementList narrow_details;
  root->GetElementsByClassName(narrow_details, "collection-detail");
  check(narrow_details.size() == 2 &&
            narrow_details[0]->IsClassSet("detail-hidden"),
        "Unreadable narrow detail sliver is hidden cleanly via .detail-hidden");

  view.present(snap, {0.f, 0.f, 640.f, 120.f}, h.workbench_frame(), false);
  Rml::ElementList wide_details;
  root->GetElementsByClassName(wide_details, "collection-detail");
  check(wide_details.size() == 2 &&
            !wide_details[0]->IsClassSet("detail-hidden") &&
            wide_details[0]->GetBox().GetSize(Rml::BoxArea::Border).x >= 18.f,
        "Widening CollectionView restores previously hidden detail text");

  for (int i = 0; i < 20; ++i)
    snap.rows.push_back({"row:" + std::to_string(i), "Other"});
  snap.rows.push_back({"last", snap.rows.front().title, "Verified Static"});
  view.present(snap, {0, 0, 180, 120}, h.workbench_frame(), true);
  check(view.focus(collection_control_id("narrowtest", "last", "narrowtest"),
                   true) &&
            root->GetContext()->GetFocusElement()->QuerySelector(
                ".collection-detail.detail-hidden"),
        "keyboard reveal fits a newly mounted row before the next placement");
}

void collection_keeps_short_details_and_counts_at_fractional_scales() {
  for (const float ratio : {1.f, 1.1f, 1.25f, 1.75f}) {
    const auto require = [&](bool condition, const std::string &message) {
      if (!condition)
        throw std::runtime_error(message + " at scale " +
                                 std::to_string(ratio));
    };
    // RmlUi's own ellipsis rule: the line must fit the content and padding.
    const auto complete = [](Rml::Element &element, const std::string &text) {
      const auto &box = element.GetBox();
      return Rml::ElementUtilities::GetStringWidth(&element, text) <=
             box.GetSize().x +
                 box.GetEdge(Rml::BoxArea::Padding, Rml::BoxEdge::Right);
    };
    CanvasHarness h{ratio, 900, 800};
    CollectionView view;
    auto *doc =
        Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
    view.attach(*doc, "short", h.workbench_frame());
    auto *root =
        doc->GetElementById(std::string(CollectionView::root_id) + "-short");
    const auto part = [&](const char *selector) -> Rml::Element & {
      auto *element = root->QuerySelector(selector);
      require(element != nullptr, std::string("missing ") + selector);
      return *element;
    };
    CollectionSnapshot snap{"short",
                            "Short",
                            CollectionState::Ready,
                            {},
                            {{"find", "Find in project", "Ctrl+P"},
                             {"role", "Role", "Actor"},
                             {"runs", "Recordings", "12"},
                             {"issues", "Open issues", "1"}}};
    snap.tree = true;
    snap.rows[2].badge = "1427";
    // Layout rounds down only for some text widths, which change with scale.
    for (std::size_t i = 1; i <= 10; ++i)
      snap.rows.push_back(
          {"width:" + std::to_string(i), "Width", std::string(i, 'l')});
    const float wide = 420 * ratio;
    view.present(snap, {20, 20, wide, 760}, h.workbench_frame(), true);

    Rml::ElementList texts;
    root->GetElementsByClassName(texts, "collection-detail");
    require(texts.size() == snap.rows.size(), "not every detail is mounted");
    for (std::size_t i = 0; i < texts.size(); ++i)
      require(!texts[i]->IsClassSet("detail-hidden") &&
                  complete(*texts[i], snap.rows[i].detail),
              "a roomy row cut \"" + snap.rows[i].detail + "\"");
    Rml::ElementList titles;
    root->GetElementsByClassName(titles, "collection-title");
    require(titles.size() == snap.rows.size(), "not every title is mounted");
    for (std::size_t i = 0; i < titles.size(); ++i)
      require(titles[i]->GetBox().GetSize().x > 0 &&
                  complete(*titles[i], snap.rows[i].title),
              "a roomy row cut its title \"" + snap.rows[i].title + "\"");
    texts.insert(texts.end(), titles.begin(), titles.end());
    auto &count = part(".collection-badge span");
    require(complete(count, snap.rows[2].badge), "a roomy row cut its badge");
    texts.push_back(&count);

    h.frame();
    const auto drawn = h.pixels();
    const auto stride = static_cast<std::size_t>(h.workbench_frame().width);
    for (auto *element : texts) {
      const auto at = element->GetAbsoluteOffset(Rml::BoxArea::Content);
      const auto size = element->GetBox().GetSize();
      // RmlUi rounds the text's origin, and layout can leave its width a
      // fraction short of a whole pixel.
      const auto left = static_cast<std::size_t>(std::lround(at.x)),
                 top = static_cast<std::size_t>(std::lround(at.y)),
                 width = static_cast<std::size_t>(std::lround(size.x)),
                 height = static_cast<std::size_t>(std::lround(size.y));
      require(left + width <= stride &&
                  top + height <=
                      static_cast<std::size_t>(h.workbench_frame().height),
              "row text fits inside test framebuffer");
      const auto *corner = &drawn[4 * (top * stride + left)];
      bool ink = false;
      for (std::size_t y = 0; y < height; ++y)
        for (std::size_t x = 0; x < width; ++x)
          ink |= !std::equal(corner, corner + 4,
                             &drawn[4 * ((top + y) * stride + left + x)]);
      require(ink, "no ink for \"" + element->GetInnerRML() + "\"");
    }
    // Clipped overflow never draws an ellipsis, so it is the complete text.
    // RmlUi regenerates the text only on layout, which min-width triggers.
    for (auto *element : texts) {
      element->SetProperty("text-overflow", "clip");
      element->SetProperty("min-width", "1px");
    }
    h.frame();
    require(h.pixels() == drawn,
            "a title, short detail or count was abbreviated");

    snap.rows = {{"only", "Open issues", "High confidence"}};
    const auto resize = [&](float width) {
      view.present(snap, {20, 20, width, 200}, h.workbench_frame(), true);
    };
    resize(wide);
    const float chrome = wide - part(".collection-label").GetOffsetWidth();
    // The margin box is the space a part takes in the row, without its slack.
    const auto space = [&](const char *selector) {
      return part(selector).GetBox().GetSize(Rml::BoxArea::Margin).x;
    };
    const float name = space(".collection-title");
    require(name > 0, "the title has no width");
    const auto keeps_name = [&] {
      return std::abs(space(".collection-title") - name) < .1f &&
             complete(part(".collection-title"), snap.rows[0].title);
    };
    const float gap = part(".collection-detail")
                          .GetBox()
                          .GetEdge(Rml::BoxArea::Margin, Rml::BoxEdge::Left);
    resize(chrome + name + space(".collection-detail") - 10 * ratio);
    auto &detail = part(".collection-detail");
    require(keeps_name() && !detail.IsClassSet("detail-hidden") &&
                !complete(detail, snap.rows[0].detail),
            "a readable detail did not give way before the title");
    resize(chrome + name + gap + 10 * ratio);
    require(keeps_name() && detail.IsClassSet("detail-hidden"),
            "an unreadable detail fragment stayed beside the title");
    resize(wide);
    require(!detail.IsClassSet("detail-hidden") &&
                complete(detail, snap.rows[0].detail),
            "widening did not restore the complete detail");

    snap.rows[0].detail = "1";
    resize(wide);
    resize(chrome + name + space(".collection-detail"));
    auto &single = part(".collection-detail");
    require(keeps_name() && !single.IsClassSet("detail-hidden") &&
                complete(single, "1"),
            "a complete one-digit count was hidden for being narrow");

    snap.tree = false;
    snap.rows = {{"long", "A name far longer than this narrow list can show"}};
    snap.rows[0].badge = "12";
    resize(160 * ratio);
    auto &title = part(".collection-title");
    require(complete(part(".collection-badge span"), "12") &&
                !complete(title, snap.rows[0].title) &&
                title.GetBox().GetSize().x >=
                    design_metric(*root, "--size-icon-s") * ratio &&
                title.GetAbsoluteLeft() + title.GetOffsetWidth() <=
                    part(".collection-badge").GetAbsoluteLeft(),
            "a long name squeezed the short count beside it");
  }
}

void collection_stacks_and_wraps_tree_labels() {
  CanvasHarness h{1, 720, 520};
  CollectionView view;
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  view.attach(*doc, "notes", h.workbench_frame());
  const std::string token = "org.example.component:abcdefghijklmno-1234567890:"
                            "abcdefghijklmno-1234567890";
  CollectionSnapshot snap{
      "notes",
      "Notes",
      CollectionState::Ready,
      {},
      {{"group", "Group"},
       {"summary", token,
        "Confidence and a description that cannot fit beside the title",
        "group", 1},
       {"text", token, "Read the full text before moving to the next item",
        "group", 1},
       {"after", "After", {}, "group", 1}}};
  snap.tree = true;
  snap.rows[0].expanded = true;
  snap.rows[1].badge = "11 cases";
  const auto box = [&](std::string_view row) {
    return view.bounds(collection_control_id("notes", row, "notes"), 1);
  };
  const Rect narrow{10, 10, 220, 480};
  view.present(snap, narrow, h.workbench_frame(), true);
  const float pitch = box("summary").height;
  snap.rows[1].layout = CollectionRowLayout::Stacked;
  snap.rows[2].layout = CollectionRowLayout::Wrapped;
  view.present(snap, narrow, h.workbench_frame(), true);
  auto *root =
      doc->GetElementById(std::string(CollectionView::root_id) + "-notes");
  Rml::ElementList rows;
  root->GetElementsByClassName(rows, "collection-row");
  check(rows.size() == 4 && box("group").height == pitch &&
            box("after").height == pitch,
        "a layout-only snapshot change leaves its ordinary siblings at the "
        "original pitch");
  auto *title = rows[1]->QuerySelector(".collection-title");
  auto *detail = rows[1]->QuerySelector(".collection-detail");
  auto *badge = rows[1]->QuerySelector(".collection-badge");
  check(badge->GetBox().GetSize(Rml::BoxArea::Content).x >=
            Rml::ElementUtilities::GetStringWidth(badge, snap.rows[1].badge),
        "a stacked row leaves room for the complete multi-word count badge");
  AccessibilityFrame frame;
  view.describe_accessibility(frame, 1, nullptr);
  check(std::any_of(frame.controls.begin(), frame.controls.end(),
                    [&](const AccessibleControl &item) {
                      return item.role == AccessibleRole::TreeItem &&
                             item.name == token &&
                             item.help.find(snap.rows[1].detail) !=
                                 std::string::npos &&
                             item.help.find("11 cases") != std::string::npos;
                    }),
        "the stacked row exposes both its description and case count");
  check(
      box("summary").height > pitch &&
          title->GetOffsetWidth() > narrow.width / 2 &&
          title->GetAbsoluteLeft() == detail->GetAbsoluteLeft() &&
          title->GetOffsetWidth() == detail->GetOffsetWidth() &&
          title->GetAbsoluteTop() + title->GetOffsetHeight() <=
              detail->GetAbsoluteTop() &&
          detail->GetAbsoluteTop() + detail->GetOffsetHeight() <=
              box("text").y &&
          title->GetAbsoluteLeft() + title->GetOffsetWidth() <=
              badge->GetAbsoluteLeft(),
      "a long title and description have separate full lines beside the badge");
  auto *text = rows[2]->QuerySelector(".collection-title");
  const auto &lines =
      static_cast<Rml::ElementText *>(text->GetFirstChild())->GetLines();
  std::string rendered;
  for (const auto &line : lines) {
    rendered += line.text;
    check(Rml::ElementUtilities::GetStringWidth(text, line.text) <=
              text->GetOffsetWidth(),
          "even an unbroken identifier stays inside the label");
  }
  auto *prose = rows[2]->QuerySelector(".collection-detail");
  const float tall = box("text").height;
  check(lines.size() > 1 && rendered == token && tall > box("summary").height &&
            prose->GetOffsetHeight() > prose->GetLineHeight() &&
            prose->GetAbsoluteTop() + prose->GetOffsetHeight() <=
                box("after").y,
        "wrapping preserves the complete identifier and makes room for the "
        "description and following row");
  view.present(snap, {10, 10, 640, 480}, h.workbench_frame(), true);
  check(box("text").height < tall &&
            box("after").y == box("text").y + box("text").height,
        "a wider panel gives back unused lines without leaving a gap");
}

void collection_rows_show_icons() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  constexpr auto mount = "story";
  constexpr std::uint32_t green = 0x2ea043;
  CollectionSnapshot snap{
      mount,
      "Story",
      CollectionState::Ready,
      {},
      {{"story", "As a grower, I want to plant a row of beans"},
       {"open", "Open the garden", "It is shown", "story", 1},
       {"plant", "Plant a row", {}, "story", 1},
       {"bed", "North bed", {}, "story", 1}}};
  auto &rows = snap.rows;
  rows[0].expanded = true;
  rows[0].icon = "$(school)";
  rows[0].layout = CollectionRowLayout::Wrapped;
  rows[1].icon = "$(check_circle)";
  rows[1].icon_label = "Done";
  rows[1].color = green;
  rows[2].icon = "$(radio_button_unchecked)";
  rows[2].icon_label = "Not done";
  rows[2].disabled_reason = "Open a garden first.";
  rows[3].color = green;
  const auto place = [&](float width = 600) {
    wb.place_collection(snap, {20, 20, width, 400}, mount);
  };
  const auto box = [&](std::string_view row) {
    return wb.bounds(collection_control_id(mount, row, mount));
  };
  const auto elements = [&] {
    Rml::ElementList found;
    Rml::GetContext("rmlui-visual-workbench")
        ->GetDocument("workspace")
        ->GetElementById(std::string(CollectionView::root_id) + "-" + mount)
        ->GetElementsByClassName(found, "collection-row");
    check(found.size() == rows.size(), "every row is mounted");
    return found;
  };
  const auto tooltip = [&] {
    AccessibilityFrame frame;
    wb.describe_accessibility(frame);
    for (const auto &control : frame.controls)
      if (control.id == "tooltip")
        return control.name;
    return std::string();
  };
  const auto hover = [&](std::string_view row) {
    const auto at = box(row);
    wb.input({at.x + at.width / 2, at.y + at.height / 2});
    return tooltip();
  };

  for (const bool tree : {true, false}) {
    snap.tree = tree;
    place();
    const auto drawn = elements();
    auto &icon =
        parity::semantics::visible(*drawn[1], ".collection-icon .icon");
    parity::semantics::visible(*drawn[3], ".collection-icon .collection-swatch");
    const auto left = [&](std::size_t row) {
      return parity::semantics::visible(*drawn[row], ".collection-title")
          .GetAbsoluteLeft();
    };
    check(icon.GetAttribute<Rml::String>("name", "") == "check_circle" &&
              icon.GetComputedValues().color() ==
                  Rml::Colourb(0x2e, 0xa0, 0x43) &&
              !drawn[1]->QuerySelector(".collection-swatch") &&
              left(1) == left(3) && left(1) == left(2),
          "an icon takes the swatch's place and the row's color");

    AccessibilityFrame frame;
    wb.describe_accessibility(frame);
    const auto role = tree ? AccessibleRole::TreeItem : AccessibleRole::ListItem;
    check(parity::semantics::node(frame, role, "Open the garden, Done").help ==
                  "It is shown" &&
              drawn[1]->GetAttribute<Rml::String>("aria-label", "") ==
                  "Open the garden, Done, It is shown",
          "the row's name says what its icon means");
    parity::semantics::node(frame, role, "North bed");
    check(hover("open") == "Done" &&
              hover("plant") == "Not done · Open a garden first." &&
              hover("bed").empty(),
          "the pointer explains an icon and why a row is unavailable");
    wb.input({-1, -1});
    check(wb.focus_control(collection_control_id(mount, "open", mount)) &&
              tooltip().empty(),
          "a focused row has no tooltip, as its name already says this");
  }

  snap.tree = true;
  place();
  check(box("story").height == box("bed").height,
        "a wrapped row with one line is as high as the others");
  place(240);
  auto &story = *elements()[0];
  auto &title = parity::semantics::visible(story, ".collection-title");
  const float line = title.GetAbsoluteTop() + title.GetLineHeight() / 2;
  check(title.GetOffsetHeight() > title.GetLineHeight(), "the title wraps");
  for (const auto *mark : {".collection-disclosure .icon", ".collection-icon"}) {
    auto &glyph = parity::semantics::visible(story, mark);
    check(std::abs(glyph.GetAbsoluteTop() + glyph.GetOffsetHeight() / 2 -
                   line) <= 1,
          "the marks stay beside the first line of a wrapped title");
  }
  auto &branch =
      parity::semantics::visible(story, ".collection-disclosure .icon");
  const auto target = design_metric(h.body(), "--size-pointer-target");
  check(branch.GetOffsetWidth() >= target && branch.GetOffsetHeight() >= target,
        "the disclosure of a wrapped row keeps its target size");
  const float x = branch.GetAbsoluteLeft() + target / 2,
              y = branch.GetAbsoluteTop() + 1;
  wb.input({x, y, 0, true});
  wb.input({x, y, 0, false, true});
  const auto toggle = wb.take_collection_interaction(mount);
  check(toggle && toggle->action == CollectionAction::ToggleBranch,
        "the target works up to its edge");

  auto bad = snap;
  for (const auto *icon : {"$(not_an_icon)", "x"}) {
    bad.rows[1].icon = icon;
    std::string problem;
    try {
      wb.place_collection(bad, {20, 20, 240, 400}, mount);
    } catch (const std::invalid_argument &error) {
      problem = error.what();
    }
    check(problem.find(icon) != std::string::npos,
          "an unknown icon is refused by name");
  }
  rows[2].icon = "$(check_circle)";
  rows[2].icon_label = "Done";
  place();
  check(parity::semantics::visible(*elements()[2], ".collection-icon .icon")
                .GetAttribute<Rml::String>("name", "") == "check_circle",
        "a row updates when only its icon changes");
}

void collection_rows_can_start_a_new_part() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  constexpr auto mount = "facts";
  CollectionSnapshot snap{mount, "Facts", CollectionState::Ready, {}, {}};
  for (int i = 0; i < 60; ++i)
    snap.rows.push_back({std::to_string(i), "Row " + std::to_string(i)});
  const Rect area{20, 20, 300, 200};
  const auto place = [&] { wb.place_collection(snap, area, mount); };
  const auto box = [&](int row) {
    return wb.bounds(collection_control_id(mount, std::to_string(row), mount));
  };
  const auto press = [&](float x, float y) {
    wb.input({x, y, 0, true});
    wb.input({x, y, 0, false, true});
    return wb.take_collection_interaction(mount);
  };
  place();
  const float height = box(0).height;
  snap.rows[0].separated = snap.rows[3].separated = snap.rows[59].separated =
      true;
  for (const bool tree : {false, true}) {
    snap.tree = tree;
    place();
    const auto above = box(2), row = box(3);
    const float gap = row.y - above.y - above.height;
    check(box(0).y == area.y && box(1).y == area.y + height && gap > 4 &&
              gap < 12 && row.height == height &&
              box(4).y == row.y + row.height,
          "only a row that is not the first gets space above it");
    auto *line =
        Rml::GetContext("rmlui-visual-workbench")
            ->GetDocument("workspace")
            ->GetElementById(std::string(CollectionView::root_id) + "-" + mount)
            ->QuerySelector(".collection-separator");
    check(line && line->IsVisible(true) &&
              std::abs(line->GetAbsoluteTop() + .5f -
                       (above.y + above.height + gap / 2)) <= .5f &&
              std::abs(line->GetOffsetWidth() - row.width) <= 2,
          "a line in the middle of the space spans the list");
    check(!press(row.x + row.width / 2, row.y - gap / 2) &&
              press(row.x + row.width / 2, row.y + 1)->row == "3",
          "the space belongs to no row");
  }
  AccessibilityFrame frame;
  wb.describe_accessibility(frame);
  const auto &named =
      parity::semantics::node(frame, AccessibleRole::TreeItem, "Row 3");
  check(named.bounds.y == box(3).y && named.bounds.height == height,
        "a screen reader gets the bounds of the row itself");

  check(wb.focus_control(collection_control_id(mount, "59", mount)),
        "a row further down takes focus");
  const auto last = box(59);
  check(std::abs(last.y + last.height - area.y - area.height) <= 1 &&
            last.height == height,
        "scrolling reaches the end of the last row");
  wb.focus_control(collection_control_id(mount, "0", mount));
  check(box(0).y == area.y, "and the start again");
}

void collection_keeps_nested_focus_and_scoped_disclosures() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *context = Rml::GetContext("rmlui-visual-workbench");
  view.attach(*context->GetDocument("workspace"), "runs", h.workbench_frame());
  CollectionTree tree("runs", false, true);
  std::vector<CollectionRow> rows{{"other", "Other"},
                                  {"work", "Workload"},
                                  {"run", "Recording", {}, "work"},
                                  {"path", "Path", {}, "run"},
                                  {"call", "Invocation", {}, "path"}};
  for (int i = 0; i < 16; ++i)
    rows.push_back({"other:" + std::to_string(i), "Other"});
  tree.replace(rows);
  const Rect area{10, 20, 220, 80};
  const auto present = [&] {
    view.present(tree.snapshot({}, "Runs", "Empty", "No matches", false, "job"),
                 area, h.workbench_frame(), true);
  };
  const auto id = [](std::string_view row) {
    return collection_control_id("runs", row, "runs");
  };
  const auto focused = [&](std::string_view row) {
    return view.focused_id(context->GetFocusElement()) == id(row) &&
           view.bounds(id(row), 1).height > 0;
  };
  const auto arrow = [&](CollectionNavigation key) {
    return view.navigate(key, context->GetFocusElement());
  };
  present();
  check(view.select("call") && view.focus(id("call"), true),
        "focus the selected nested invocation");
  tree.toggle("run");
  present();
  check(focused("run") && view.selection() == "call" &&
            !view.bounds(id("call"), 1).height,
        "external collapse returns focus to the surviving recording without "
        "changing the hidden selection");
  check(arrow(CollectionNavigation::Right), "expand the focused recording");
  const auto expand = view.take_interaction();
  check(expand && expand->action == CollectionAction::ToggleBranch &&
            expand->row == "run" && expand->scope == "job",
        "keyboard disclosure retains the provider scope");
  tree.toggle(expand->row);
  present();
  check(arrow(CollectionNavigation::Right) && focused("path") &&
            arrow(CollectionNavigation::Right) && focused("call") &&
            view.selection() == "call",
        "keyboard descent reaches the reselected invocation");
  rows.insert(rows.begin() + 4, {"sibling", "Sibling", {}, "path"});
  for (int i = 0; i < 8; ++i)
    rows.insert(rows.begin() + 4,
                {"new:" + std::to_string(i), "New", {}, "path"});
  tree.replace(rows);
  present();
  check(focused("call") && view.selection() == "call",
        "a visible cursor stays visible when siblings move it past the old "
        "viewport");
  check(arrow(CollectionNavigation::Left) && focused("path") &&
            arrow(CollectionNavigation::Left),
        "Left reaches the parent before requesting collapse");
  tree.toggle("path");
  present();
  check(!view.take_interaction() && focused("path"),
        "a provider refresh that already collapsed the path cannot replay the "
        "pending toggle and reopen it");
}

void collection_contains_long_nested_badges() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  view.attach(*doc, "runs", h.workbench_frame());
  CollectionTree tree("runs");
  std::vector<CollectionRow> rows{{"work", "Workload"},
                                  {"run", "Recording", {}, "work"},
                                  {"path", "Path", {}, "run"},
                                  {"call", "Invocation", "Detail", "path"}};
  rows.back().badge = "123456789 invocations in 123456789 recordings";
  rows.back().disabled_reason = "Recording unavailable";
  const Rect area{10, 20, 200, 400};
  for (const auto layout :
       {CollectionRowLayout::Inline, CollectionRowLayout::Stacked,
        CollectionRowLayout::Wrapped}) {
    rows.back().layout = layout;
    tree.replace(rows);
    view.present(tree.snapshot({}, "Runs", "Empty", "No matches"), area,
                 h.workbench_frame(), true);
    auto *root = doc->GetElementById("rmlui-collection-runs");
    auto *badge = root->QuerySelector(".collection-badge");
    auto *label = badge->GetParentNode()->QuerySelector(".collection-label");
    check(label->GetOffsetWidth() >= design_metric(*root, "--size-icon-s") &&
              label->GetAbsoluteLeft() + label->GetOffsetWidth() <=
                  badge->GetAbsoluteLeft() &&
              badge->GetAbsoluteLeft() + badge->GetOffsetWidth() <=
                  area.x + area.width,
          "a long nested count leaves space for the label and stays inside "
          "the collection");
  }
  AccessibilityFrame frame;
  view.describe_accessibility(frame, 1, nullptr);
  const auto &call =
      parity::semantics::node(frame, AccessibleRole::TreeItem, "Invocation");
  check(call.help.find(rows.back().disabled_reason) != std::string::npos &&
            call.help.find(rows.back().badge) != std::string::npos,
        "an abbreviated count remains available alongside the disabled reason");
}

void collection_scrolls_mixed_height_rows() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *context = Rml::GetContext("rmlui-visual-workbench");
  view.attach(*context->GetDocument("workspace"), "mixed", h.workbench_frame());
  CollectionSnapshot snap{"mixed", "Mixed", CollectionState::Ready};
  for (int i = 0; i < 80; ++i) {
    CollectionRow row{std::to_string(i), "Record", "Description"};
    if (i % 2)
      row.layout = CollectionRowLayout::Stacked;
    snap.rows.push_back(std::move(row));
  }
  snap.rows[61].layout = CollectionRowLayout::Wrapped;
  snap.rows[61].detail = std::string(100, 'W');
  const Rect area{10, 20, 180, 100};
  const auto id = [](std::string_view row) {
    return collection_control_id("mixed", row, "mixed");
  };
  const auto box = [&](std::string_view row) {
    return view.bounds(id(row), 1);
  };
  view.present(snap, area, h.workbench_frame(), true);
  const float pitch = box("0").height;
  check(view.focus(id("61"), true) && box("61").y == area.y &&
            box("61").height == area.height && view.viewport().first > 0 &&
            view.viewport().rendered_rows < 10 && view.selection() == "0",
        "revealing an unmeasured tall row starts at its top without mounting "
        "the full list or changing selection");
  check(view.navigate(CollectionNavigation::Next, context->GetFocusElement()) &&
            box("62").height == pitch &&
            box("62").y + pitch == area.y + area.height,
        "keyboard navigation reveals the entire row after tall content");
  check(view.select("62"), "select the keyboard cursor");
  snap.rows.insert(snap.rows.begin(), CollectionRow{"new", "Inserted"});
  view.present(snap, area, h.workbench_frame(), true);
  check(view.selection() == "62" &&
            view.focused_id(context->GetFocusElement()) == id("62") &&
            box("62").y + pitch == area.y + area.height,
        "inserting a row preserves the fractional scroll anchor, selection and "
        "focus by ID");
  check(view.navigate(CollectionNavigation::Last, context->GetFocusElement()) &&
            box("79").height > pitch &&
            box("79").y + box("79").height == area.y + area.height,
        "End reaches the full final stacked row after scrolling past wrapped "
        "content");
  check(view.scroll_to("3") && box("3").y == area.y &&
            view.selection() == "62" &&
            view.focused_id(context->GetFocusElement()) == id("79") &&
            !view.scroll_to("missing") && box("3").y == area.y,
        "scrolling to a row keeps the selection and the focus");
}

void collection_separates_selection_from_activation() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  CollectionTree tree("nav", false, true);
  CollectionRow unavailable{"missing", "Missing"};
  unavailable.disabled_reason = "Unavailable";
  tree.replace(
      {{"folder", "Folder"}, {"file", "File", {}, "folder"}, unavailable});
  const Rect box{100, 100, 320, 180};
  const auto snapshot =
      tree.snapshot("", "Navigation", "Empty", "No matches", false, "project");
  wb.place_collection(snapshot, box, "nav");
  const auto click = [&](Rect row) {
    check(row.width > 0 && row.height > 0, "the collection target is visible");
    const auto x = row.x + row.width / 2, y = row.y + row.height / 2;
    wb.input({x, y, 0, true});
    wb.input({x, y, 0, false, true});
    return wb.take_collection_interaction("nav");
  };
  const auto file = wb.bounds(collection_control_id("nav", "file", "nav"));
  const auto select = click(file);
  check(select && select->action == CollectionAction::Select &&
            select->row == "file" && wb.collection_selection("nav") == "file",
        "the first click selects the file without opening it");
  auto confirmed = std::make_shared<CollectionSnapshot>(*snapshot);
  confirmed->primary_id = "file";
  confirmed->selected_ids = {"file"};
  wb.place_collection(confirmed, box, "nav");
  const auto open = click(file);
  check(open && open->action == CollectionAction::Activate &&
            open->row == "file" && open->scope == "project" &&
            !wb.take_collection_interaction("nav"),
        "a double-click opens once across the provider's selection update");

  const auto disclosure =
      wb.bounds(collection_disclosure_id("nav", "folder", "nav"));
  const auto target = design_metric(h.body(), "--size-pointer-target");
  check(disclosure.width >= target && disclosure.height >= target,
        "tree branch target is smaller than a pointer hit");
  for (int i = 0; i < 2; ++i) {
    const auto toggle = click(disclosure);
    check(toggle && toggle->action == CollectionAction::ToggleBranch &&
              toggle->row == "folder" && toggle->scope == "project" &&
              wb.collection_selection("nav") == "file",
          "both clicks on a disclosure only toggle its branch");
  }
  Input key{-1, -1};
  key.collection_navigation = CollectionNavigation::First;
  wb.input(key);
  key.collection_navigation = CollectionNavigation::None;
  key.enter = true;
  wb.input(key);
  const auto enter = wb.take_collection_interaction("nav");
  check(enter && enter->action == CollectionAction::Activate &&
            enter->row == "folder" && enter->scope == "project",
        "Enter opens the keyboard cursor rather than the previous selection");
  key.enter = false;
  key.space = true;
  wb.input(key);
  const auto space = wb.take_collection_interaction("nav");
  check(space && space->action == CollectionAction::Select &&
            space->row == "folder",
        "Space still selects");

  const auto disabled =
      wb.bounds(collection_control_id("nav", "missing", "nav"));
  check(!click(disabled) && !click(disabled),
        "a disabled row neither selects nor opens on double-click");
  key.space = false;
  key.enter = true;
  wb.input(key);
  check(!wb.take_collection_interaction("nav") &&
            wb.collection_selection("nav") == "folder",
        "Enter on a disabled row leaves selection alone");

  auto legacy = *confirmed;
  legacy.row_activation = false;
  wb.place_collection(legacy, box, "nav");
  key.enter = false;
  key.collection_navigation = CollectionNavigation::First;
  wb.input(key);
  key.collection_navigation = CollectionNavigation::None;
  key.enter = true;
  wb.input(key);
  const auto legacy_enter = wb.take_collection_interaction("nav");
  check(legacy_enter && legacy_enter->action == CollectionAction::Select &&
            legacy_enter->row == "folder",
        "turning off row activation restores Enter's selection behavior");
  const auto first = click(file), second = click(file);
  check(first && first->action == CollectionAction::Select && second &&
            second->action == CollectionAction::Select &&
            second->row == "file" && !wb.take_collection_interaction("nav"),
        "without activation the second click selects rather than opening");
  key.enter = false;
  key.space = key.ctrl = key.shift = true;
  wb.input(key);
  const auto modified = wb.take_collection_interaction("nav");
  check(modified && modified->action == CollectionAction::Select &&
            modified->row == "file" && modified->ctrl && modified->shift,
        "Space retains selection modifiers without activation");
  check(!click(disabled), "a select-only list still blocks disabled clicks");
  wb.input(key);
  check(!wb.take_collection_interaction("nav") &&
            wb.collection_selection("nav") == "file",
        "Space cannot select a disabled row");
}

void collection_empties_while_its_scrollbar_shows() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  const Rect box{100, 100, 320, 120};
  CollectionSnapshot list{"nav", "Files", CollectionState::Ready};
  for (int i = 0; i < 40; ++i)
    list.rows.push_back({"row-" + std::to_string(i), "Row " + std::to_string(i)});
  wb.place_collection(list, box, "nav");
  wb.render(640, 480);
  const CollectionSnapshot empty{"nav", "Files", CollectionState::Empty,
                                 "No files"};
  wb.place_collection(empty, box, "nav");
  wb.render(640, 480);
  AccessibilityFrame tree;
  wb.describe_accessibility(tree);
  check(parity::semantics::node(tree, AccessibleRole::Text, "No files")
                .bounds.height > 0 &&
            std::none_of(tree.controls.begin(), tree.controls.end(),
                         [](const auto &item) {
                           return item.role == AccessibleRole::Button;
                         }),
        "an emptied list shows its message and offers no action");
}

void collection_rejects_invalid_tree_updates() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  CollectionTree tree("nav");
  const CollectionRow root{"folder", "Folder"},
      file{"file", "File", {}, "folder"};
  tree.replace({file, root});
  const auto snapshot = tree.snapshot("", "Files", "Empty", "No matches");
  const Rect box{100, 100, 320, 180};
  wb.place_collection(snapshot, box, "nav");
  check(wb.select_collection_row("file", "nav") && wb.focus_collection("nav"),
        "the child can precede its parent in provider data");
  const auto reject = [&](std::vector<CollectionRow> rows) {
    auto invalid = *snapshot;
    invalid.rows = std::move(rows);
    try {
      wb.place_collection(invalid, box, "nav");
      check(false, "a malformed tree replaced the active projection");
    } catch (const std::invalid_argument &) {
      check(wb.collection_focused("nav") &&
                wb.collection_selection("nav") == "file" &&
                wb.bounds(collection_control_id("nav", "file", "nav")).height >
                    0,
            "rejecting malformed rows preserves selection, focus and content");
    }
  };
  reject({file});
  reject({root, root});
  reject({{"", "No ID"}});
  reject({{"folder", "Folder", {}, "folder"}});
  const CollectionRow loop{"folder", "Folder", {}, "file"};
  reject({file, loop});
  reject({{"visible", "Visible"}, file, loop});
}

void collection_preserves_click_across_intervening_identical_shared_snapshot() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_container(
      {"explorer", "Explorer", "$(search)", ViewArea::PrimarySideBar});

  std::vector<CollectionInteraction> interactions;
  ViewPaneDescriptor pane;
  pane.id = "nav";
  pane.container = "explorer";
  pane.title = "Navigation";
  pane.default_area = ViewArea::PrimarySideBar;
  pane.collection = []() {
    return std::make_shared<CollectionSnapshot>(
        CollectionSnapshot{"nav",
                           "Navigation",
                           CollectionState::Ready,
                           {},
                           {{"r1", "First"}, {"r2", "Second"}}});
  };
  pane.on_interaction = [&](const CollectionInteraction &ix) {
    interactions.push_back(ix);
  };
  controller.register_view(std::move(pane));

  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  const Rect row_box = wb.bounds(collection_control_id("nav", "r2", "nav"));
  check(row_box.width > 0.f && row_box.height > 0.f,
        "Collection row r2 has valid bounds");

  const float cx = row_box.x + row_box.width * 0.5f;
  const float cy = row_box.y + row_box.height * 0.5f;
  wb.input({cx, cy, 0.f, true}, &layout);
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  wb.input({cx, cy, 0.f, false, true}, &layout);
  controller.dispatch(wb);

  check(interactions.size() == 1 &&
            interactions.front().action == CollectionAction::Select &&
            interactions.front().row == "r2",
        "Click completes even when a frame between mousedown and mouseup "
        "returns an identical shared snapshot");
}

} // namespace

int main() {
  return run_cases("workbench_views_collection_test.cpp", {
          {"collection accessibility replacement",
           collection_accessibility_replaces_a_multi_selection},
          {"collection honors snapshot primary_id",
           collection_honors_snapshot_primary_id},
          {"controller hides inactive sidebar collections",
           controller_hides_inactive_sidebar_collections},
          {"controller stack sash and square collection rows",
           controller_stack_sash_and_square_collection_rows},
          {"controller primary sidebar never orphans containers",
           controller_primary_sidebar_never_orphans_containers},
          {"collection hides unreadable narrow detail slivers",
           collection_hides_unreadable_narrow_detail_slivers},
          {"collection keeps short details and counts at fractional scales",
           collection_keeps_short_details_and_counts_at_fractional_scales},
          {"collection stacks and wraps tree labels",
           collection_stacks_and_wraps_tree_labels},
          {"collection row icons", collection_rows_show_icons},
          {"collection parts", collection_rows_can_start_a_new_part},
          {"collection retains nested focus and scoped disclosures",
           collection_keeps_nested_focus_and_scoped_disclosures},
          {"collection contains long nested badges",
           collection_contains_long_nested_badges},
          {"collection scrolls mixed height rows",
           collection_scrolls_mixed_height_rows},
          {"collection separates selection from activation",
           collection_separates_selection_from_activation},
          {"collection empties while its scrollbar shows",
           collection_empties_while_its_scrollbar_shows},
          {"collection rejects invalid tree updates",
           collection_rejects_invalid_tree_updates},
          {"collection preserves click across intervening identical shared "
           "snapshot",
           collection_preserves_click_across_intervening_identical_shared_snapshot},
  });
}
