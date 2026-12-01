#include <rmlui_visual/scene.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rmlui_visual {

namespace {

using Text = std::function<std::string(std::string_view)>;

constexpr auto delete_reason = "Select an object to delete.";
constexpr auto set_parent_reason = "Select the children, then the parent last.";
constexpr auto needs_parent_reason = "Set Parent needs a parent.";
constexpr auto cycle_reason = "An object cannot become a child of its own descendant.";
constexpr auto hidden_parent_reason = "An object cannot go under a parent that the Outliner hides.";
constexpr auto unchanged_reason = "The objects are already under the parent.";
constexpr auto clear_parent_reason = "Select an object that has a parent.";
constexpr auto missing_object_reason = "The object does not exist.";
constexpr auto missing_parent_reason = "The parent does not exist.";
constexpr auto non_finite_transform_reason = "A transform must hold finite numbers.";
constexpr auto non_finite_color_reason = "A color must hold finite numbers.";
constexpr auto select_object_reason = "Select an object.";
constexpr auto no_transform_reason = "The object has no transform.";
constexpr auto no_color_reason = "The object has no color.";
constexpr auto not_parentable_reason = "Only scene objects can be parented.";
constexpr auto not_a_parent_reason = "Only scene objects can be parents.";

const std::string* string_parameter(const OperatorParams& params, std::string_view name) {
    const auto found = params.find(name);
    return found == params.end() ? nullptr : std::get_if<std::string>(&found->second);
}

std::string target_of(const OperatorParams& params, const ActionContext& context) {
    if (const auto* object = string_parameter(params, "object")) return *object;
    return context.item;
}

// True when the "object" parameter names an object the document lacks.
bool names_a_missing_object(const Document& document, const OperatorParams& params) {
    const auto* object = string_parameter(params, "object");
    return object && !document.contains(*object);
}

// Whether the object has a transform, a color and a parent in the scene. Without a registry every type has.
bool spatial(const Document& document, const ObjectTypes* types, std::string_view object) {
    return !types || types->spatial(document.type(object));
}

// True when the "object" parameter names an object of a non-spatial type.
bool names_a_non_spatial_object(const Document& document, const OperatorParams& params, const ObjectTypes* types) {
    const auto* object = string_parameter(params, "object");
    return object && document.contains(*object) && !spatial(document, types, *object);
}

std::uint64_t revision_of(const ObjectTypes* types) { return types ? types->revision() : 0; }

std::string trimmed(std::string_view text) {
    constexpr auto space = " \t\r\n";
    const auto first = text.find_first_not_of(space);
    if (first == std::string_view::npos) return {};
    return std::string(text.substr(first, text.find_last_not_of(space) - first + 1));
}

// Only a change that removed an object can leave the selection holding one the document lacks. The inspector prunes
// its copy of the selection on the same condition, so an ID the document never held stays in both or neither.
bool removes_objects(const DocumentChange& change) {
    if (change.replaced) return true;
    for (const auto& object : change.changes)
        if (object.removed) return true;
    return false;
}

ActionStatus disabled(std::string reason) {
    ActionStatus status;
    status.enabled = false;
    status.disabled_reason = std::move(reason);
    return status;
}

// The IDs the document holds, in its pre-order.
std::vector<std::string> in_document_order(const Document& document, const std::vector<std::string>& ids) {
    const std::unordered_set<std::string_view> wanted(ids.begin(), ids.end());
    std::vector<std::string> ordered;
    for (const auto& id : document.preorder())
        if (wanted.count(id)) ordered.push_back(id);
    return ordered;
}

// The one ID, when the document holds it.
std::vector<std::string> held(const Document& document, const std::string& id) {
    if (!document.contains(id)) return {};
    return {id};
}

// The objects whose ancestors are not among them. A moved or removed object carries its descendants, so they are
// left out.
std::vector<std::string> topmost(const Document& document, const std::vector<std::string>& objects) {
    const std::unordered_set<std::string_view> among(objects.begin(), objects.end());
    std::vector<std::string> kept;
    for (const auto& object : objects) {
        if (!document.contains(object)) {
            kept.push_back(object);
            continue;
        }
        auto at = document.parent(object);
        while (!at.empty() && !among.count(at)) at = document.parent(at);
        if (at.empty()) kept.push_back(object);
    }
    return kept;
}

// The objects a run acts on: the "object" parameter, or else the selection. An item outside the selection acts
// alone, as a VS Code list acts on an unselected row.
std::vector<std::string> targets(const Document& document, const OperatorParams& params, const ActionContext& context,
        const Selection& selection) {
    if (const auto* object = string_parameter(params, "object")) return held(document, *object);
    if (!context.item.empty() && !selection.contains(context.item)) return held(document, context.item);
    return in_document_order(document, selection.objects());
}

// Delete acts on every type, so it ignores the registry.
std::vector<std::string> deletions(const Document& document, const OperatorParams& params,
        const ActionContext& context, const Selection& selection, const ObjectTypes*) {
    return topmost(document, targets(document, params, context, selection));
}

// The targets that have a place in the scene. The others are skipped, so a selection that holds a non-spatial object
// colors or moves the rest, and the carry rule applied to the result counts spatial members only: a selected
// non-spatial ancestor carries none of its spatial descendants.
std::vector<std::string> spatial_targets(const Document& document, const OperatorParams& params,
        const ActionContext& context, const Selection& selection, const ObjectTypes* types) {
    auto chosen = targets(document, params, context, selection);
    if (!types) return chosen;
    chosen.erase(std::remove_if(chosen.begin(), chosen.end(),
        [&](const std::string& id) { return !spatial(document, types, id); }), chosen.end());
    return chosen;
}

// What one operator's poll without parameters found, for the document revision, selection revision, context item and,
// when it reads the object-type registry, the registry's revision it found it at. A palette, menu or toolbar asks
// every frame, and equal revisions imply equal contents.
struct PollMemo {
    std::uint64_t document = 0, selection = 0, types = 0;
    std::string item;
    // Whether the operator found nothing to act on.
    bool none = false;
    // Set Parent's refusal, which depends on more than its targets.
    std::string refusal;
    bool valid = false;
};

// A poll that reads the object-type registry passes its revision as types.
template <typename Compute>
const PollMemo& remembered(PollMemo& memo, const Document& document, const Selection& selection,
        const ActionContext& context, Compute compute, std::uint64_t types = 0) {
    if (memo.valid && memo.document == document.revision() && memo.selection == selection.revision() &&
            memo.types == types && memo.item == context.item)
        return memo;
    // A throw leaves the memo invalid rather than half computed.
    memo.valid = false;
    compute(memo);
    memo.document = document.revision();
    memo.selection = selection.revision();
    memo.types = types;
    memo.item = context.item;
    memo.valid = true;
    return memo;
}

using Find = std::vector<std::string> (*)(const Document&, const OperatorParams&, const ActionContext&,
    const Selection&, const ObjectTypes*);

// Whether a poll finds nothing to act on. A poll with parameters always computes. A find that reads types gets the
// registry's revision into the memo's key, so a registration that changes what spatial() answers is seen.
bool finds_none(PollMemo& memo, Find find, const Document& document, const OperatorParams& params,
        const ActionContext& context, const Selection& selection, const ObjectTypes* types) {
    if (!params.empty()) return find(document, params, context, selection, types).empty();
    return remembered(memo, document, selection, context, [&](PollMemo& fresh) {
        fresh.none = find(document, params, context, selection, types).empty();
    }, revision_of(types)).none;
}

// The depth an object has, counting a root as depth 1.
std::size_t depth_of(const Document& document, std::string_view object) {
    std::size_t depth = 1;
    for (auto at = document.parent(object); !at.empty(); at = document.parent(at)) ++depth;
    return depth;
}

// How many levels of descendants lie below the object.
std::size_t height_below(const Document& document, std::string_view object) {
    std::size_t height = 0;
    std::vector<std::string_view> level{object};
    for (;;) {
        std::vector<std::string_view> next;
        for (const auto id : level)
            for (const auto& child : document.children(id)) next.push_back(child);
        if (next.empty()) return height;
        ++height;
        level = std::move(next);
    }
}

std::string too_deep_reason() {
    return "The hierarchy cannot be deeper than " + std::to_string(document_max_depth) + " levels.";
}

struct Parenting {
    std::string parent;
    // In document order, without the moves that would change nothing.
    std::vector<std::string> children;
    // Empty unless the run is refused.
    std::string refusal;
};

// Whether the registry hides the object, through its own type or an ancestor's.
bool hidden(const Document& document, const ObjectTypes* types, std::string_view object) {
    if (!types) return false;
    for (auto at = object; !at.empty(); at = document.parent(at))
        if (!types->shown(document.type(at))) return true;
    return false;
}

// Without parameters the selected objects other than the primary go under the primary, except those that already
// are its descendants and those whose ancestor moves too. An "object" parameter moves that object, and a "parent"
// parameter names the parent. A parent that the Outliner hides is refused, because its new children would leave the
// Outliner with it. A non-spatial object is refused as the "object" or the parent, before the parent's hiddenness, and
// skipped among the selected children, so a selection of non-spatial children alone is refused for them.
Parenting parenting(const Document& document, const OperatorParams& params, const Selection& selection,
        const ObjectTypes* types) {
    Parenting plan;
    const auto* object = string_parameter(params, "object");
    const auto* parent = string_parameter(params, "parent");
    if (object && !document.contains(*object)) {
        plan.refusal = missing_object_reason;
        return plan;
    }
    if (parent && !document.contains(*parent)) {
        plan.refusal = missing_parent_reason;
        return plan;
    }
    if (object && !spatial(document, types, *object)) {
        plan.refusal = not_parentable_reason;
        return plan;
    }
    plan.parent = parent ? *parent : std::string(selection.primary());
    if (object && !parent && (plan.parent.empty() || plan.parent == *object || !document.contains(plan.parent))) {
        plan.refusal = needs_parent_reason;
        return plan;
    }
    if (document.contains(plan.parent) && !spatial(document, types, plan.parent)) {
        plan.refusal = not_a_parent_reason;
        return plan;
    }
    std::vector<std::string> chosen;
    // Whether a selected child was left out for being non-spatial.
    bool skipped = false;
    if (object) chosen.push_back(*object);
    else {
        for (const auto& id : selection.objects()) {
            if (id == plan.parent || !document.contains(id)) continue;
            if (spatial(document, types, id)) chosen.push_back(id);
            else skipped = true;
        }
    }
    const auto children = in_document_order(document, chosen);
    if (!document.contains(plan.parent) || children.empty()) {
        plan.refusal = skipped && children.empty() && document.contains(plan.parent) ? not_parentable_reason :
            set_parent_reason;
        return plan;
    }
    if (hidden(document, types, plan.parent)) {
        plan.refusal = hidden_parent_reason;
        return plan;
    }
    for (const auto& child : children) {
        if (child == plan.parent || document.is_ancestor(child, plan.parent)) {
            plan.refusal = cycle_reason;
            return plan;
        }
    }
    std::vector<std::string> moving;
    for (const auto& child : children) {
        if (object) {
            const auto& siblings = document.children(plan.parent);
            if (!siblings.empty() && siblings.back() == child) continue;
        } else if (document.is_ancestor(plan.parent, child)) {
            continue;
        }
        moving.push_back(child);
    }
    plan.children = topmost(document, moving);
    if (plan.children.empty()) {
        plan.refusal = unchanged_reason;
        return plan;
    }
    // Document::apply would throw for a move that nests any object of the moved subtree past the cap.
    const auto child_depth = depth_of(document, plan.parent) + 1;
    for (const auto& child : plan.children) {
        if (child_depth + height_below(document, child) > document_max_depth) {
            plan.refusal = too_deep_reason();
            return plan;
        }
    }
    return plan;
}

std::vector<std::string> parented(const Document& document, const OperatorParams& params,
        const ActionContext& context, const Selection& selection, const ObjectTypes* types) {
    auto chosen = spatial_targets(document, params, context, selection, types);
    chosen.erase(std::remove_if(chosen.begin(), chosen.end(),
        [&](const std::string& id) { return document.parent(id).empty(); }), chosen.end());
    return topmost(document, chosen);
}

Change add_cube(const Document& document, const OperatorParams& params, const ActionContext&) {
    std::size_t number = 1;
    while (document.contains("cube-" + std::to_string(number))) ++number;
    std::string name = "Cube " + std::to_string(number);
    if (const auto* given = string_parameter(params, "name")) name = *given;
    Change change;
    change.create("cube-" + std::to_string(number), cube_object_type,
        {{object_name_property, name}, {object_transform_property, Transform{}},
            {object_color_property, default_object_color}});
    return change;
}

const Transform* transform_of(const OperatorParams& params) {
    const auto found = params.find("transform");
    return found == params.end() ? nullptr : std::get_if<Transform>(&found->second);
}

bool finite(const Vec3& vector) {
    return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z);
}

// A project file cannot hold a non-finite number, so a document never does.
bool finite(const Transform& transform) {
    return finite(transform.translation) && finite(transform.rotation_degrees) && finite(transform.scale);
}

bool finite(const DocumentColor& color) {
    return std::isfinite(color.r) && std::isfinite(color.g) && std::isfinite(color.b) && std::isfinite(color.a);
}

// An unchanged value gives an empty change, which adds no undo step and keeps the redo steps.
Change set_transform(const Document& document, const OperatorParams& params, const ActionContext& context,
        const ObjectTypes* types) {
    Change change;
    const auto object = target_of(params, context);
    const auto* transform = transform_of(params);
    if (!transform || !finite(*transform) || !document.contains(object) || !spatial(document, types, object))
        return change;
    const auto* stored = document.get(object, object_transform_property);
    const auto* current = stored ? std::get_if<Transform>(stored) : nullptr;
    if (!current || *current != *transform) change.set(object, object_transform_property, *transform);
    return change;
}

std::string set_transform_merge_key(const OperatorParams& params, const ActionContext&) {
    const auto found = params.find("gesture");
    if (found == params.end()) return {};
    const auto* gesture = std::get_if<std::int64_t>(&found->second);
    if (!gesture) return {};
    // The key leaves out the object, so a drag that moves every selected object is one undo step.
    return std::string(set_transform_operator) + ":" + std::to_string(*gesture);
}

Change rename_object(const Document& document, const OperatorParams& params, const ActionContext& context) {
    Change change;
    const auto object = target_of(params, context);
    const auto* given = string_parameter(params, "name");
    if (!given || !document.contains(object)) return change;
    const auto name = trimmed(*given);
    const auto* stored = document.get(object, object_name_property);
    const auto* current = stored ? std::get_if<std::string>(stored) : nullptr;
    if (!name.empty() && (!current || *current != name)) change.set(object, object_name_property, name);
    return change;
}

const DocumentColor* color_of(const OperatorParams& params) {
    const auto found = params.find("color");
    return found == params.end() ? nullptr : std::get_if<DocumentColor>(&found->second);
}

// A child does not inherit its parent's color, so every target is colored, even one whose ancestor is a target too.
// The targets that already have the color are left out, so an equal color gives an empty change.
Change set_color(const Document& document, const OperatorParams& params, const ActionContext& context,
        const Selection& selection, const ObjectTypes* types) {
    Change change;
    const auto* color = color_of(params);
    if (!color || !finite(*color)) return change;
    for (const auto& object : spatial_targets(document, params, context, selection, types)) {
        const auto* stored = document.get(object, object_color_property);
        const auto* current = stored ? std::get_if<DocumentColor>(stored) : nullptr;
        if (!current || *current != *color) change.set(object, object_color_property, *color);
    }
    return change;
}

OperatorParameter parameter(const char* name, const char* description, ParameterType type, bool required = false) {
    OperatorParameter declared;
    declared.name = name;
    declared.description = description;
    declared.type = type;
    declared.required = required;
    return declared;
}

}

std::string_view SceneModule::id() const { return "scene"; }

void SceneModule::attach(ModuleContext& context) {
    if (context_) throw std::logic_error("Module is already attached: scene");
    const Text text = [&context](std::string_view english) {
        return context.translate && *context.translate ? (*context.translate)(english) : std::string(english);
    };
    auto& operators = context.operators;
    const auto& selection = context.selection;
    const auto category = text("Object");
    // What this attach registered, so a throw removes exactly that and leaves the module detached.
    std::vector<std::string> added_operators, added_actions;
    const auto add = [&](ActionDefinition action, const char* description, std::vector<OperatorParameter> parameters,
            OperatorRegistry::Execute execute, OperatorRegistry::Poll poll = {},
            OperatorRegistry::MergeKey merge_key = {}) {
        auto id = action.id;
        operators.add(OperatorDefinition(std::move(action), description, std::move(parameters)), std::move(execute),
            std::move(poll), std::move(merge_key));
        added_operators.push_back(std::move(id));
    };
    try {
        if (context.types) {
            context.types->add(cube_object_type, {text("Cube"), true});
            types_ = context.types;
        }
        add({add_object_operator, text("Add Cube"), category, "", "", {{"palette", 1, 0}}},
            "Adds a cube named after its ID with an identity transform, or with the given name.",
            {parameter("name", "The new cube's name.", ParameterType::String)}, add_cube);
        add({delete_object_operator, text("Delete Object"), category, "", "", {{"palette", 1, 1}}},
            "Deletes objects together with their descendants and the objects that refer to them as one undo step.",
            {parameter("object", "The object to delete; when omitted, the operator deletes the selected objects, or "
                "the context item alone when that item is not selected.", ParameterType::String)},
            [&selection](const Document& document, const OperatorParams& params, const ActionContext& run) {
                return remove_with_referrers(document, deletions(document, params, run, selection, nullptr));
            },
            [&selection, text, memo = std::make_shared<PollMemo>()](const Document& document,
                    const OperatorParams& params, const ActionContext& run) {
                if (names_a_missing_object(document, params)) return disabled(text(missing_object_reason));
                return finds_none(*memo, deletions, document, params, run, selection, nullptr) ?
                    disabled(text(delete_reason)) : ActionStatus();
            });
        add({set_transform_operator, text("Set Transform"), category},
            "Sets an object's transform, which is relative to its parent.",
            {parameter("object", "The object to change; when omitted, the operator changes the context item.",
                ParameterType::String),
                parameter("transform", "The new transform, relative to the parent.", ParameterType::Transform, true),
                parameter("gesture", "A drag's number, so the commits that share it merge into one undo step.",
                    ParameterType::Integer)},
            // The registry is read from the context on every call, as Set Parent reads it.
            [&context](const Document& document, const OperatorParams& params, const ActionContext& run) {
                return set_transform(document, params, run, context.types);
            },
            // A palette or menu has no transform to pass, so only a run with one is enabled. The poll is never
            // remembered, so it reads the registry fresh.
            [&context, text](const Document& document, const OperatorParams& params, const ActionContext& run) {
                const ObjectTypes* types = context.types;
                if (names_a_missing_object(document, params)) return disabled(text(missing_object_reason));
                if (names_a_non_spatial_object(document, params, types)) return disabled(text(no_transform_reason));
                const auto* transform = transform_of(params);
                if (!transform) return disabled(text("Set Transform needs a transform."));
                if (!finite(*transform)) return disabled(text(non_finite_transform_reason));
                const auto object = target_of(params, run);
                return document.contains(object) && spatial(document, types, object) ? ActionStatus() :
                    disabled(text(select_object_reason));
            },
            set_transform_merge_key);
        add({rename_object_operator, text("Rename Object"), category, "", "", {{"palette", 1, 4}}},
            "Renames an object with the trimmed name, where an empty name changes nothing.",
            {parameter("object", "The object to rename; when omitted, the operator renames the context item.",
                ParameterType::String),
                parameter("name", "The new name.", ParameterType::String, true)},
            rename_object,
            [text](const Document& document, const OperatorParams& params, const ActionContext& run) {
                if (names_a_missing_object(document, params)) return disabled(text(missing_object_reason));
                return document.contains(target_of(params, run)) ? ActionStatus() :
                    disabled(text(select_object_reason));
            });
        add({set_parent_operator, text("Set Parent"), category, "", "", {{"palette", 1, 2}}},
            "Moves objects to the end of a parent's children, keeping their transforms relative to the parent.",
            {parameter("object", "The object to move; when omitted, the operator moves the selected objects other "
                "than the parent, except those whose ancestor moves too.", ParameterType::String),
                parameter("parent", "The new parent; when omitted, the selection's primary.", ParameterType::String)},
            // The registry is read from the context on every call, as Select All reads it, because the host may lend
            // or change it after attach.
            [&context](const Document& document, const OperatorParams& params, const ActionContext&) {
                Change change;
                const auto plan = parenting(document, params, context.selection, context.types);
                if (!plan.refusal.empty()) return change;
                for (const auto& child : plan.children) change.move(child, plan.parent);
                return change;
            },
            [&context, text, memo = std::make_shared<PollMemo>()](const Document& document,
                    const OperatorParams& params, const ActionContext& run) {
                const ObjectTypes* types = context.types;
                if (!params.empty()) {
                    const auto refusal = parenting(document, params, context.selection, types).refusal;
                    return refusal.empty() ? ActionStatus() : disabled(text(refusal));
                }
                const auto& refusal = remembered(*memo, document, context.selection, run, [&](PollMemo& fresh) {
                    fresh.refusal = parenting(document, params, context.selection, types).refusal;
                }, revision_of(types)).refusal;
                return refusal.empty() ? ActionStatus() : disabled(text(refusal));
            });
        add({clear_parent_operator, text("Clear Parent"), category, "", "", {{"palette", 1, 3}}},
            "Moves objects to the end of the roots, keeping their transforms.",
            {parameter("object", "The object to move; when omitted, the operator moves the selected objects, or the "
                "context item alone when that item is not selected, except those whose ancestor moves too.",
                ParameterType::String)},
            [&context](const Document& document, const OperatorParams& params, const ActionContext& run) {
                Change change;
                for (const auto& object : parented(document, params, run, context.selection, context.types))
                    change.move(object, {});
                return change;
            },
            [&context, text, memo = std::make_shared<PollMemo>()](const Document& document,
                    const OperatorParams& params, const ActionContext& run) {
                if (names_a_missing_object(document, params)) return disabled(text(missing_object_reason));
                if (names_a_non_spatial_object(document, params, context.types))
                    return disabled(text(not_parentable_reason));
                return finds_none(*memo, parented, document, params, run, context.selection, context.types) ?
                    disabled(text(clear_parent_reason)) : ActionStatus();
            });
        add({set_color_operator, text("Set Color"), category, "", "", {{"palette", 1, 5}}},
            "Sets the color of objects as one undo step, where a child does not inherit its parent's color.",
            {parameter("object", "The object to color; when omitted, the operator colors the selected objects, or the "
                "context item alone when that item is not selected.", ParameterType::String),
                parameter("color", "The new color.", ParameterType::Color, true)},
            [&context](const Document& document, const OperatorParams& params, const ActionContext& run) {
                return set_color(document, params, run, context.selection, context.types);
            },
            // The registry refuses a run without a color, and the palette polls without one before it asks for it.
            [&context, text, memo = std::make_shared<PollMemo>()](const Document& document,
                    const OperatorParams& params, const ActionContext& run) {
                const ObjectTypes* types = context.types;
                if (names_a_missing_object(document, params)) return disabled(text(missing_object_reason));
                if (names_a_non_spatial_object(document, params, types)) return disabled(text(no_color_reason));
                const auto* color = color_of(params);
                if (color && !finite(*color)) return disabled(text(non_finite_color_reason));
                return finds_none(*memo, spatial_targets, document, params, run, context.selection, types) ?
                    disabled(text(select_object_reason)) : ActionStatus();
            });

        if (auto* actions = context.actions) {
            const auto selection_category = text("Selection");
            actions->add({select_all_action, text("Select All"), selection_category, "", "", {{"palette", 2, 0}}},
                [&context] { context.selection.replace(shown_objects(context.document, context.types)); });
            added_actions.push_back(select_all_action);
            ActionDefinition clear{clear_selection_action, text("Clear Selection"), selection_category, "", "",
                {{"palette", 2, 1}}};
            // Only a module that publishes the count may gate on it, or Clear Selection would stay disabled.
            if (context.keys) clear.enablement = std::string(selection_count_key) + " > 0";
            actions->add(std::move(clear), [&context] { context.selection.clear(); });
            added_actions.push_back(clear_selection_action);
        }
        subscription_ = context.document.subscribe([&context](const DocumentChange& change) {
            if (removes_objects(change)) context.selection.prune(context.document, change);
        });
    } catch (...) {
        for (const auto& id : added_operators) operators.remove(id);
        for (const auto& id : added_actions) context.actions->remove(id);
        if (types_) types_->remove(cube_object_type);
        types_ = nullptr;
        throw;
    }
    published_count_.reset();
    context_ = &context;
}

void SceneModule::detach(ModuleContext& context) {
    if (!context_) return;
    context.document.unsubscribe(subscription_);
    for (const auto id : {add_object_operator, delete_object_operator, set_transform_operator,
             rename_object_operator, set_parent_operator, clear_parent_operator, set_color_operator})
        context.operators.remove(id);
    if (context.actions) {
        context.actions->remove(select_all_action);
        context.actions->remove(clear_selection_action);
    }
    if (context.keys && published_count_) context.keys->remove(selection_count_key);
    if (types_) types_->remove(cube_object_type);
    types_ = nullptr;
    published_count_.reset();
    context_ = nullptr;
}

bool SceneModule::tick(ModuleContext& context) {
    if (!context_ || !context.keys) return false;
    const auto count = context.selection.size();
    if (published_count_ == count) return false;
    context.keys->set(selection_count_key, static_cast<double>(count));
    published_count_ = count;
    return false;
}

}
