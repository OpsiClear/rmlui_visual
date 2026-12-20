#include <rmlui_visual/document.hpp>
#include <rmlui_visual/sha256.hpp>

#include <algorithm>
#include <cmath>
#include <deque>
#include <exception>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>

namespace rmlui_visual {

namespace {

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool holds_ref(const DocumentValue* value) { return value && std::holds_alternative<Ref>(*value); }

int channel_byte(double value) {
    if (!(value > 0)) return 0;
    if (value >= 1) return 255;
    return static_cast<int>(std::lround(value * 255));
}

// The removals of direct children from one parent in one apply. When no other edit of the apply touches the
// parent's children list, the list is compacted once instead of shifting once per removal, and each inverse
// position is the one a removal at a time records: the original index less the earlier removals before it.
struct SiblingRemovals {
    bool pure = true;
    std::size_t removals = 0;
    // Built at the first removal. The keys view the parent's list, which nothing changes until compact().
    std::unordered_map<std::string_view, std::size_t> index;
    // A Fenwick tree over the original indices, counting the removals so far.
    std::vector<std::size_t> counts;
    // Views of the removed IDs in the change's edits.
    std::unordered_set<std::string_view> removed;

    // Returns the position a removal at a time would record.
    std::size_t take(std::string_view id, const std::vector<std::string>& list) {
        if (index.empty()) {
            index.reserve(list.size());
            for (std::size_t i = 0; i < list.size(); ++i) index.emplace(list[i], i);
            counts.assign(list.size() + 1, 0);
        }
        const auto original = index.find(id)->second;
        std::size_t earlier = 0;
        for (auto i = original; i > 0; i -= i & (std::size_t(0) - i)) earlier += counts[i];
        for (auto i = original + 1; i < counts.size(); i += i & (std::size_t(0) - i)) ++counts[i];
        removed.insert(id);
        return original - earlier;
    }

    void compact(std::vector<std::string>& list) {
        list.erase(std::remove_if(list.begin(), list.end(),
            [&](const std::string& id) { return removed.count(id) != 0; }), list.end());
        pure = false;
        index.clear();
        counts.clear();
        removed.clear();
    }
};

}

bool within_time_limit(Time time) {
    return time.flicks >= -time_limit && time.flicks <= time_limit;
}

std::string_view blob_dtype_name(BlobDType dtype) {
    switch (dtype) {
    case BlobDType::Bytes: return "bytes";
    case BlobDType::Float32: return "float32";
    case BlobDType::Float64: return "float64";
    case BlobDType::Int8: return "int8";
    case BlobDType::UInt8: return "uint8";
    case BlobDType::Int16: return "int16";
    case BlobDType::UInt16: return "uint16";
    case BlobDType::Int32: return "int32";
    case BlobDType::UInt32: return "uint32";
    case BlobDType::Int64: return "int64";
    case BlobDType::UInt64: return "uint64";
    }
    return "bytes";
}

std::optional<BlobDType> parse_blob_dtype(std::string_view name) {
    if (name == "bytes") return BlobDType::Bytes;
    if (name == "float32") return BlobDType::Float32;
    if (name == "float64") return BlobDType::Float64;
    if (name == "int8") return BlobDType::Int8;
    if (name == "uint8") return BlobDType::UInt8;
    if (name == "int16") return BlobDType::Int16;
    if (name == "uint16") return BlobDType::UInt16;
    if (name == "int32") return BlobDType::Int32;
    if (name == "uint32") return BlobDType::UInt32;
    if (name == "int64") return BlobDType::Int64;
    if (name == "uint64") return BlobDType::UInt64;
    return std::nullopt;
}

std::size_t blob_dtype_size(BlobDType dtype) {
    switch (dtype) {
    case BlobDType::Bytes:
    case BlobDType::Int8:
    case BlobDType::UInt8: return 1;
    case BlobDType::Int16:
    case BlobDType::UInt16: return 2;
    case BlobDType::Float32:
    case BlobDType::Int32:
    case BlobDType::UInt32: return 4;
    case BlobDType::Float64:
    case BlobDType::Int64:
    case BlobDType::UInt64: return 8;
    }
    return 1;
}

namespace {

Blob make_blob_shared(std::shared_ptr<const std::vector<std::uint8_t>> bytes, std::optional<std::string> verified_hash,
        BlobDType dtype, std::vector<std::uint64_t> shape, std::string mime) {
    if (!bytes) bytes = std::make_shared<std::vector<std::uint8_t>>();
    const std::size_t element_size = blob_dtype_size(dtype);
    const std::size_t total_bytes = bytes->size();
    if (total_bytes % element_size != 0) throw std::invalid_argument("Blob byte size is not aligned to element dtype");
    if (shape.empty()) {
        shape.push_back(static_cast<std::uint64_t>(total_bytes / element_size));
    } else {
        std::uint64_t elements = 1;
        for (const std::uint64_t dim : shape) {
            if (dim > 0 && elements > std::numeric_limits<std::uint64_t>::max() / dim)
                throw std::invalid_argument("Blob shape product overflows");
            elements *= dim;
        }
        if (elements > std::numeric_limits<std::uint64_t>::max() / element_size ||
                elements * element_size != static_cast<std::uint64_t>(total_bytes))
            throw std::invalid_argument("Blob shape does not match byte size");
    }
    const auto is_valid_hex_hash = [](std::string_view text) {
        if (text.size() != 64) return false;
        for (const char c : text) {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        }
        return true;
    };
    Blob blob;
    blob.data = std::move(bytes);
    blob.hash = (verified_hash && is_valid_hex_hash(*verified_hash))
        ? std::move(*verified_hash)
        : sha256_hex(blob.data->data(), blob.data->size());
    blob.dtype = dtype;
    blob.shape = std::move(shape);
    blob.mime = std::move(mime);
    return blob;
}

} // namespace

Blob Blob::from_bytes(std::vector<std::uint8_t> bytes, BlobDType dtype, std::vector<std::uint64_t> shape,
        std::string mime) {
    return from_shared(std::make_shared<std::vector<std::uint8_t>>(std::move(bytes)), dtype, std::move(shape),
        std::move(mime));
}

Blob Blob::from_shared(std::shared_ptr<const std::vector<std::uint8_t>> bytes, BlobDType dtype,
        std::vector<std::uint64_t> shape, std::string mime) {
    return make_blob_shared(std::move(bytes), std::nullopt, dtype, std::move(shape), std::move(mime));
}

Blob Blob::from_shared_verified(std::shared_ptr<const std::vector<std::uint8_t>> bytes, std::string hash,
        BlobDType dtype, std::vector<std::uint64_t> shape, std::string mime) {
    return make_blob_shared(std::move(bytes), std::move(hash), dtype, std::move(shape), std::move(mime));
}

bool Blob::operator==(const Blob& other) const {
    if (dtype != other.dtype || shape != other.shape || mime != other.mime || byte_size() != other.byte_size())
        return false;
    if (!hash.empty() && !other.hash.empty()) return hash == other.hash;
    if (empty()) return true;
    return *data == *other.data;
}

bool Referrer::operator==(const Referrer& other) const {
    return object == other.object && property == other.property;
}

bool Referrer::operator!=(const Referrer& other) const { return !(*this == other); }

std::size_t ReferrerHash::operator()(const Referrer& referrer) const {
    const auto object = std::hash<std::string>()(referrer.object);
    return object ^ (std::hash<std::string>()(referrer.property) + static_cast<std::size_t>(0x9e3779b97f4a7c15ULL) +
        (object << 6) + (object >> 2));
}

bool DocumentColor::operator==(const DocumentColor& other) const {
    return r == other.r && g == other.g && b == other.b && a == other.a;
}

bool DocumentColor::operator!=(const DocumentColor& other) const { return !(*this == other); }

std::optional<DocumentColor> parse_color(std::string_view text) {
    if ((text.size() != 7 && text.size() != 9) || text[0] != '#') return std::nullopt;
    double channels[4] = {0, 0, 0, 1};
    for (std::size_t i = 0; i * 2 + 1 < text.size(); ++i) {
        const int high = hex_digit(text[i * 2 + 1]), low = hex_digit(text[i * 2 + 2]);
        if (high < 0 || low < 0) return std::nullopt;
        channels[i] = (high * 16 + low) / 255.0;
    }
    return DocumentColor{channels[0], channels[1], channels[2], channels[3]};
}

std::string format_color(const DocumentColor& color) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string text = "#";
    for (const double channel : {color.r, color.g, color.b, color.a}) {
        const int byte = channel_byte(channel);
        text += digits[byte / 16];
        text += digits[byte % 16];
    }
    return text;
}

Change& Change::create(std::string id, std::string type, Properties properties, std::size_t position) {
    return create_child({}, std::move(id), std::move(type), std::move(properties), position);
}

Change& Change::create_child(std::string parent, std::string id, std::string type, Properties properties,
        std::size_t position) {
    Edit edit;
    edit.kind = Kind::Create;
    edit.id = std::move(id);
    edit.type = std::move(type);
    edit.parent = std::move(parent);
    edit.properties = std::move(properties);
    edit.position = position;
    edits_.push_back(std::move(edit));
    return *this;
}

Change& Change::remove(std::string id) {
    Edit edit;
    edit.kind = Kind::Remove;
    edit.id = std::move(id);
    edits_.push_back(std::move(edit));
    return *this;
}

Change& Change::set(std::string id, std::string property, DocumentValue value) {
    Edit edit;
    edit.kind = Kind::Set;
    edit.id = std::move(id);
    edit.property = std::move(property);
    edit.value = std::move(value);
    edits_.push_back(std::move(edit));
    return *this;
}

Change& Change::unset(std::string id, std::string property) {
    Edit edit;
    edit.kind = Kind::Unset;
    edit.id = std::move(id);
    edit.property = std::move(property);
    edits_.push_back(std::move(edit));
    return *this;
}

Change& Change::move(std::string id, std::string parent, std::size_t position) {
    Edit edit;
    edit.kind = Kind::Move;
    edit.id = std::move(id);
    edit.parent = std::move(parent);
    edit.position = position;
    edits_.push_back(std::move(edit));
    return *this;
}

Change& Change::append(const Change& other) {
    edits_.insert(edits_.end(), other.edits_.begin(), other.edits_.end());
    return *this;
}

Document::Document(const Document& other)
        : objects_(other.objects_), roots_(other.roots_), revision_(other.revision_), referrers_(other.referrers_) {}

Document::Document(Document&& other) noexcept
        : objects_(std::move(other.objects_)), roots_(std::move(other.roots_)), revision_(other.revision_),
        referrers_(std::move(other.referrers_)) {
    other.objects_.clear();
    other.roots_.clear();
    other.referrers_.clear();
    other.invalidate_preorder();
}

bool Document::contains(std::string_view id) const { return objects_.find(id) != objects_.end(); }

std::string_view Document::type(std::string_view id) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) throw std::invalid_argument("Unknown object ID: " + std::string(id));
    return found->second.type;
}

const std::vector<std::string>& Document::preorder() const {
    if (preorder_valid_) return preorder_;
    preorder_.clear();
    preorder_.reserve(objects_.size());
    std::vector<const std::string*> pending;
    for (auto it = roots_.rbegin(); it != roots_.rend(); ++it) pending.push_back(&*it);
    while (!pending.empty()) {
        const auto& id = *pending.back();
        pending.pop_back();
        preorder_.push_back(id);
        const auto& children = objects_.find(id)->second.children;
        for (auto it = children.rbegin(); it != children.rend(); ++it) pending.push_back(&*it);
    }
    preorder_valid_ = true;
    return preorder_;
}

std::vector<std::string> Document::objects() const { return preorder(); }

std::string_view Document::parent(std::string_view id) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) throw std::invalid_argument("Unknown object ID: " + std::string(id));
    return found->second.parent;
}

const std::vector<std::string>& Document::children(std::string_view id) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) throw std::invalid_argument("Unknown object ID: " + std::string(id));
    return found->second.children;
}

bool Document::is_ancestor(std::string_view ancestor, std::string_view id) const {
    if (objects_.find(ancestor) == objects_.end()) return false;
    auto found = objects_.find(id);
    if (found == objects_.end()) return false;
    while (!found->second.parent.empty()) {
        if (found->second.parent == ancestor) return true;
        found = objects_.find(found->second.parent);
    }
    return false;
}

const DocumentValue* Document::get(std::string_view id, std::string_view property) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) return nullptr;
    const auto value = found->second.properties.find(property);
    return value == found->second.properties.end() ? nullptr : &value->second;
}

const Properties& Document::properties(std::string_view id) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) throw std::invalid_argument("Unknown object ID: " + std::string(id));
    return found->second.properties;
}

std::vector<Referrer> Document::referrers(std::string_view id) const {
    const auto found = referrers_.find(std::string(id));
    if (found == referrers_.end()) return {};
    return std::vector<Referrer>(found->second.begin(), found->second.end());
}

void Document::validate(const Change& change) const {
    // Replays the structure of every edit on an overlay of the touched IDs, so each edit sees the earlier ones.
    // An entry copies its stored children only when an attach, detach or cascade needs them, so a Set on an
    // object with many children stays cheap.
    struct Overlay {
        bool exists = false;
        // Created by this change, so none of the stored properties of the ID count.
        bool created = false;
        bool children_loaded = false;
        std::string parent;
        std::vector<std::string> children;
    };
    std::unordered_map<std::string, Overlay> overlay;
    // Per parent, the stored children detached before its list was loaded, so removing many siblings copies the
    // list at most once. Made at the first such detach, because an empty map allocates on some standard libraries.
    std::optional<std::unordered_map<std::string, std::unordered_set<std::string>>> detached;
    const auto detached_from = [&](const std::string& parent) -> const std::unordered_set<std::string>* {
        if (!detached) return nullptr;
        const auto found = detached->find(parent);
        return found == detached->end() ? nullptr : &found->second;
    };
    const auto state = [&](const std::string& id) -> Overlay& {
        const auto found = overlay.find(id);
        if (found != overlay.end()) return found->second;
        Overlay entry;
        const auto stored = objects_.find(id);
        if (stored != objects_.end()) {
            entry.exists = true;
            entry.parent = stored->second.parent;
        } else {
            entry.children_loaded = true;
        }
        return overlay.emplace(id, std::move(entry)).first->second;
    };
    const auto children = [&](const std::string& id) -> std::vector<std::string>& {
        auto& entry = state(id);
        if (!entry.children_loaded) {
            const auto& stored = objects_.find(id)->second.children;
            if (const auto* gone = detached_from(id)) {
                for (const auto& child : stored)
                    if (!gone->count(child)) entry.children.push_back(child);
                detached->erase(id);
            } else {
                entry.children = stored;
            }
            entry.children_loaded = true;
        }
        return entry.children;
    };
    const auto existing = [&](const std::string& id) -> Overlay& {
        auto& entry = state(id);
        if (!entry.exists) throw std::invalid_argument("Unknown object ID: " + id);
        return entry;
    };
    const auto require_parent = [&](const std::string& parent) {
        if (!parent.empty() && !state(parent).exists) throw std::invalid_argument("Unknown parent ID: " + parent);
    };
    const auto attach = [&](const std::string& id, const std::string& parent) {
        if (!parent.empty()) children(parent).push_back(id);
        state(id).parent = parent;
    };
    const auto detach = [&](const std::string& id) {
        const auto parent = state(id).parent;
        if (parent.empty()) return;
        auto& entry = state(parent);
        if (!entry.children_loaded) {
            if (!detached) detached.emplace();
            (*detached)[parent].insert(id);
            return;
        }
        entry.children.erase(std::find(entry.children.begin(), entry.children.end(), id));
    };
    // The depth a child of the parent would have. Every object already obeys the cap, so the walk is bounded by
    // it. A moved object must not be among the ancestors.
    const auto child_depth = [&](const std::string& parent, const std::string* moved) {
        std::size_t depth = 1;
        for (auto ancestor = parent; !ancestor.empty(); ancestor = state(ancestor).parent) {
            if (moved && ancestor == *moved)
                throw std::invalid_argument("Cannot move an object under itself: " + *moved);
            ++depth;
        }
        return depth;
    };
    // References are judged after the replay, on the final state, so the inverse of a valid change is valid too.
    // Per object, the final Ref of each property the change writes one to, or nothing where the last write is not
    // a Ref but hides an earlier Ref of the change or a stored one. A Create drops what earlier edits wrote to its
    // ID. Ordered, so a refusal names the same reference every time; made at the first such write.
    using Written = std::map<std::string, std::optional<std::string>, std::less<>>;
    std::optional<std::map<std::string, Written, std::less<>>> written;
    // The removed IDs, cascades included, that have stored referrers.
    std::vector<std::string> removed_targets;
    const auto write = [&](const std::string& id, const std::string& property, const Ref* ref) {
        if (!ref) {
            bool hides = false;
            if (written) {
                const auto earlier = written->find(id);
                hides = earlier != written->end() && earlier->second.count(property);
            }
            // An empty index means no stored Ref, so the lookup is skipped.
            if (!hides && (referrers_.empty() || !holds_ref(get(id, property)))) return;
        }
        if (!written) written.emplace();
        (*written)[id][property] = ref ? std::optional<std::string>(ref->id) : std::nullopt;
    };
    // How many levels lie below the object, counted only up to one past the limit.
    const auto height_below = [&](const std::string& id, std::size_t limit) {
        const auto listed = [&](const std::string& member) -> const std::vector<std::string>& {
            const auto found = overlay.find(member);
            if (found != overlay.end() && (found->second.children_loaded || detached_from(member)))
                return children(member);
            return objects_.find(member)->second.children;
        };
        std::size_t height = 0;
        std::vector<const std::string*> level{&id};
        while (height <= limit) {
            std::vector<const std::string*> next;
            for (const auto* member : level)
                for (const auto& child : listed(*member)) next.push_back(&child);
            if (next.empty()) break;
            ++height;
            level = std::move(next);
        }
        return height;
    };

    for (const auto& edit : change.edits()) {
        switch (edit.kind) {
        case Change::Kind::Create: {
            if (edit.id.empty()) throw std::invalid_argument("Object ID cannot be empty");
            if (state(edit.id).exists) throw std::invalid_argument("Duplicate object ID: " + edit.id);
            require_parent(edit.parent);
            if (child_depth(edit.parent, nullptr) > document_max_depth)
                throw std::invalid_argument("Hierarchy too deep: " + edit.id);
            auto& entry = state(edit.id);
            entry.exists = entry.created = true;
            attach(edit.id, edit.parent);
            if (written) written->erase(edit.id);
            for (const auto& property : edit.properties)
                if (const auto* ref = std::get_if<Ref>(&property.second)) write(edit.id, property.first, ref);
            break;
        }
        case Change::Kind::Remove: {
            existing(edit.id);
            detach(edit.id);
            std::vector<std::string> pending{edit.id};
            while (!pending.empty()) {
                const auto id = std::move(pending.back());
                pending.pop_back();
                auto& removed = children(id);
                state(id).exists = false;
                if (!referrers_.empty() && referrers_.count(id)) removed_targets.push_back(id);
                pending.insert(pending.end(), removed.begin(), removed.end());
                removed.clear();
            }
            break;
        }
        case Change::Kind::Set:
            existing(edit.id);
            write(edit.id, edit.property, std::get_if<Ref>(&edit.value));
            break;
        case Change::Kind::Unset:
            existing(edit.id);
            write(edit.id, edit.property, nullptr);
            break;
        case Change::Kind::Move: {
            existing(edit.id);
            require_parent(edit.parent);
            const auto depth = child_depth(edit.parent, &edit.id);
            // The subtree already fits where it is, so only a move that deepens it measures it.
            if (depth > child_depth(state(edit.id).parent, nullptr)) {
                const auto room = depth > document_max_depth ? 0 : document_max_depth - depth;
                if (depth > document_max_depth || height_below(edit.id, room) > room)
                    throw std::invalid_argument("Hierarchy too deep: " + edit.id);
            }
            detach(edit.id);
            attach(edit.id, edit.parent);
            break;
        }
        }
    }

    const auto exists_at_end = [&](const std::string& id) {
        const auto found = overlay.find(id);
        return found != overlay.end() ? found->second.exists : objects_.find(id) != objects_.end();
    };
    const auto dangling = [](const std::string& object, const std::string& property) {
        return std::invalid_argument("Dangling reference: " + object + "." + property);
    };
    // Every Ref the change leaves names an object that exists. An empty ID never does.
    if (written)
        for (const auto& [object, properties] : *written) {
            if (!exists_at_end(object)) continue;
            for (const auto& [property, target] : properties)
                if (target && !exists_at_end(*target)) throw dangling(object, property);
        }
    // A removed target leaves no stored Ref behind: each referrer is gone, created anew or rewritten. The refusal
    // names the smallest dangling referrer among the stored referrers, so it does not depend on the order of the
    // index. A Ref the change writes is judged above and may be named first.
    const Referrer* first = nullptr;
    for (const auto& id : removed_targets) {
        if (exists_at_end(id)) continue;
        for (const auto& referrer : referrers_.find(id)->second) {
            if (!exists_at_end(referrer.object)) continue;
            const auto touched = overlay.find(referrer.object);
            if (touched != overlay.end() && touched->second.created) continue;
            if (written) {
                const auto found = written->find(referrer.object);
                if (found != written->end() && found->second.count(referrer.property)) continue;
            }
            if (!first || std::tie(referrer.object, referrer.property) < std::tie(first->object, first->property))
                first = &referrer;
        }
    }
    if (first) throw dangling(first->object, first->property);
}

std::vector<std::string>& Document::siblings(const std::string& parent) {
    return parent.empty() ? roots_ : objects_.find(parent)->second.children;
}

void Document::refer(const std::string& object, const std::string& property, const DocumentValue& value) {
    if (const auto* ref = std::get_if<Ref>(&value)) referrers_[ref->id].insert(Referrer{object, property});
}

void Document::unrefer(const std::string& object, const std::string& property, const DocumentValue& value) {
    const auto* ref = std::get_if<Ref>(&value);
    if (!ref) return;
    const auto found = referrers_.find(ref->id);
    if (found == referrers_.end()) return;
    found->second.erase(Referrer{object, property});
    if (found->second.empty()) referrers_.erase(found);
}

Change Document::apply(const Change& change) {
    if (notifying_) throw std::logic_error("apply while the document notifies its listeners");
    validate(change);

    // Validation passed, so nothing below throws except on allocation failure. Each edit gets one inverse
    // segment, and the segments run in reverse edit order.
    std::vector<Change> segments;
    segments.reserve(change.edits().size());
    DocumentChange report;
    std::unordered_map<std::string, std::size_t> object_index;
    std::unordered_set<std::string> property_names;
    // An object's report index and a property name, joined by a character no index contains.
    std::unordered_set<std::string> object_properties;
    // Returns the object's index in the report.
    const auto note_object = [&](const std::string& id) {
        const auto [found, added] = object_index.emplace(id, report.changes.size());
        if (added) {
            report.objects.push_back(id);
            ObjectChange entry;
            entry.id = id;
            report.changes.push_back(std::move(entry));
        }
        return found->second;
    };
    const auto note_property = [&](std::size_t object, const std::string& name) {
        if (object_properties.insert(std::to_string(object) + ':' + name).second)
            report.changes[object].properties.push_back(name);
        if (property_names.insert(name).second) report.properties.push_back(name);
    };
    const auto insert = [&](const std::string& id, const std::string& parent, std::size_t position) {
        auto& list = siblings(parent);
        const auto at = std::min(position, list.size());
        list.insert(list.begin() + static_cast<std::ptrdiff_t>(at), id);
    };
    const auto detach = [&](const std::string& id, const std::string& parent) {
        auto& list = siblings(parent);
        const auto slot = std::find(list.begin(), list.end(), id);
        const auto position = static_cast<std::size_t>(slot - list.begin());
        list.erase(slot);
        return position;
    };

    // A parent whose children list only Remove edits of its direct children touch is "pure", and its
    // removals take the batched path once there are two of them. Any other edit of the list makes it sequential.
    std::unordered_map<std::string, SiblingRemovals> batches;
    const auto removes = std::count_if(change.edits().begin(), change.edits().end(),
        [](const Change::Edit& edit) { return edit.kind == Change::Kind::Remove; });
    if (removes > 1) {
        for (const auto& edit : change.edits()) {
            if (edit.kind == Change::Kind::Create || edit.kind == Change::Kind::Move) batches[edit.parent].pure = false;
            if (edit.kind != Change::Kind::Remove && edit.kind != Change::Kind::Move) continue;
            const auto stored = objects_.find(edit.id);
            if (stored == objects_.end()) continue;
            auto& batch = batches[stored->second.parent];
            if (edit.kind == Change::Kind::Move) batch.pure = false;
            else ++batch.removals;
        }
    }

    for (const auto& edit : change.edits()) {
        Change segment;
        switch (edit.kind) {
        case Change::Kind::Create: {
            objects_.emplace(edit.id, Object{edit.type, edit.properties, edit.parent, {}});
            insert(edit.id, edit.parent, edit.position);
            const auto created = note_object(edit.id);
            report.changes[created].created = true;
            for (const auto& entry : edit.properties) {
                note_property(created, entry.first);
                refer(edit.id, entry.first, entry.second);
            }
            segment.remove(edit.id);
            break;
        }
        case Change::Kind::Remove: {
            // The inverse recreates the subtree in pre-order, each object at its original position.
            const auto parent = objects_.find(edit.id)->second.parent;
            const auto batch = batches.empty() ? batches.end() : batches.find(parent);
            const auto first = batch != batches.end() && batch->second.pure && batch->second.removals > 1 ?
                batch->second.take(edit.id, siblings(parent)) : detach(edit.id, parent);
            std::vector<std::pair<std::string, std::size_t>> pending{{edit.id, first}};
            while (!pending.empty()) {
                const auto [id, position] = std::move(pending.back());
                pending.pop_back();
                auto node = objects_.extract(id);
                auto& object = node.mapped();
                // A removed parent's list must be compact before the inverse records its children's positions.
                if (!batches.empty()) {
                    const auto own = batches.find(id);
                    if (own != batches.end() && !own->second.removed.empty()) own->second.compact(object.children);
                }
                const auto removed = note_object(id);
                report.changes[removed].removed = true;
                for (const auto& entry : object.properties) {
                    note_property(removed, entry.first);
                    unrefer(id, entry.first, entry.second);
                }
                for (auto i = object.children.size(); i-- > 0;) pending.emplace_back(object.children[i], i);
                segment.create_child(std::move(object.parent), id, std::move(object.type),
                    std::move(object.properties), position);
            }
            break;
        }
        case Change::Kind::Set: {
            auto& object = objects_.find(edit.id)->second;
            const auto old = object.properties.find(edit.property);
            if (old == object.properties.end()) {
                segment.unset(edit.id, edit.property);
            } else {
                if (old->second == edit.value) break;
                segment.set(edit.id, edit.property, old->second);
                unrefer(edit.id, edit.property, old->second);
            }
            object.properties.insert_or_assign(edit.property, edit.value);
            refer(edit.id, edit.property, edit.value);
            note_property(note_object(edit.id), edit.property);
            break;
        }
        case Change::Kind::Unset: {
            auto& object = objects_.find(edit.id)->second;
            const auto old = object.properties.find(edit.property);
            if (old == object.properties.end()) break;
            unrefer(edit.id, edit.property, old->second);
            segment.set(edit.id, edit.property, std::move(old->second));
            object.properties.erase(old);
            note_property(note_object(edit.id), edit.property);
            break;
        }
        case Change::Kind::Move: {
            auto& object = objects_.find(edit.id)->second;
            auto old_parent = object.parent;
            const auto old_position = detach(edit.id, old_parent);
            object.parent = edit.parent;
            insert(edit.id, edit.parent, edit.position);
            report.changes[note_object(edit.id)].moved = true;
            segment.move(edit.id, std::move(old_parent), old_position);
            break;
        }
        }
        segments.push_back(std::move(segment));
    }
    for (auto& entry : batches)
        if (!entry.second.removed.empty()) entry.second.compact(siblings(entry.first));

    Change reverse;
    for (auto it = segments.rbegin(); it != segments.rend(); ++it) reverse.append(*it);

    if (!report.changes.empty()) {
        for (const auto& entry : report.changes)
            if (entry.created || entry.removed || entry.moved) {
                invalidate_preorder();
                break;
            }
        report.revision = ++revision_;
        notify(report);
    }
    return reverse;
}

void Document::replace(Document&& other) {
    if (notifying_) throw std::logic_error("replace while the document notifies its listeners");
    if (other.notifying_) throw std::logic_error("replace from a document that notifies its listeners");
    if (&other != this) {
        objects_ = std::move(other.objects_);
        roots_ = std::move(other.roots_);
        referrers_ = std::move(other.referrers_);
        other.objects_.clear();
        other.roots_.clear();
        other.referrers_.clear();
        other.invalidate_preorder();
    }
    invalidate_preorder();
    DocumentChange report;
    report.revision = revision_ = std::max(revision_, other.revision_) + 1;
    report.replaced = true;
    notify(report);
}

void Document::invalidate_preorder() {
    preorder_.clear();
    preorder_valid_ = false;
}

void Document::notify(const DocumentChange& change) {
    struct Guard {
        bool& notifying;
        ~Guard() { notifying = false; }
    } guard{notifying_};
    notifying_ = true;
    std::vector<std::size_t> tokens;
    for (const auto& entry : listeners_) tokens.push_back(entry.first);
    std::exception_ptr failure;
    for (const auto token : tokens) {
        const auto found = listeners_.find(token);
        if (found == listeners_.end()) continue;
        const auto listener = found->second;
        try {
            listener(change);
        } catch (...) {
            if (!failure) failure = std::current_exception();
        }
    }
    if (failure) std::rethrow_exception(failure);
}

std::size_t Document::subscribe(std::function<void(const DocumentChange&)> listener) const {
    if (!listener) throw std::invalid_argument("A listener needs a function");
    const auto token = next_token_++;
    listeners_.emplace(token, std::move(listener));
    return token;
}

void Document::unsubscribe(std::size_t token) const { listeners_.erase(token); }

// Each object taken out, first the IDs and then the referrers, walks its subtree once, and the referrers of that
// subtree that are not out yet are taken out after it. An object walked before, whose subtree is already out, is
// carried by the object whose walk reaches it, so only the objects nothing carries are removed by name. Every object
// is walked once and every reference followed once, so the cost is what the change removes.
Change remove_with_referrers(const Document& document, const std::vector<std::string>& ids) {
    std::deque<std::string> order;
    std::unordered_set<std::string> queued, removed, carried;
    for (const auto& id : ids)
        if (document.contains(id) && queued.insert(id).second) order.push_back(id);
    const auto given = order.size();
    std::vector<std::string_view> stack, walked;
    for (std::size_t next = 0; next < order.size(); ++next) {
        const auto& top = order[next];
        if (removed.count(top)) continue;
        walked.clear();
        stack.assign(1, top);
        while (!stack.empty()) {
            const auto at = stack.back();
            stack.pop_back();
            if (!removed.emplace(at).second) {
                carried.emplace(at);
                continue;
            }
            if (at != top) carried.emplace(at);
            walked.push_back(at);
            for (const auto& child : document.children(at)) stack.push_back(child);
        }
        for (const auto object : walked) {
            auto referrers = document.referrers(object);
            std::sort(referrers.begin(), referrers.end(), [](const Referrer& left, const Referrer& right) {
                return std::tie(left.object, left.property) < std::tie(right.object, right.property);
            });
            for (auto& referrer : referrers)
                if (!removed.count(referrer.object) && queued.insert(referrer.object).second)
                    order.push_back(std::move(referrer.object));
        }
    }
    Change change;
    for (std::size_t i = given; i < order.size(); ++i)
        if (!carried.count(order[i])) change.remove(order[i]);
    for (std::size_t i = 0; i < given; ++i)
        if (!carried.count(order[i])) change.remove(order[i]);
    return change;
}

}
