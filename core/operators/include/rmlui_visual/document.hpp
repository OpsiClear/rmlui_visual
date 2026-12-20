#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace rmlui_visual {

// The deepest hierarchy a document holds, counting a root as depth 1. Document::apply refuses an edit that would
// place an object deeper, so every document can be saved.
inline constexpr std::size_t document_max_depth = 256;

struct Vec3 {
    double x = 0, y = 0, z = 0;
    bool operator==(const Vec3& other) const { return x == other.x && y == other.y && z == other.z; }
    bool operator!=(const Vec3& other) const { return !(*this == other); }
};

struct Transform {
    Vec3 translation, rotation_degrees, scale{1, 1, 1};
    bool operator==(const Transform& other) const {
        return translation == other.translation && rotation_degrees == other.rotation_degrees && scale == other.scale;
    }
    bool operator!=(const Transform& other) const { return !(*this == other); }
};

// Straight-alpha RGBA, each channel nominally from 0 to 1. A value outside that range is kept as it is, in the
// document and in project files; only format_color() clamps it.
struct DocumentColor {
    double r = 0, g = 0, b = 0, a = 1;
    bool operator==(const DocumentColor& other) const;
    bool operator!=(const DocumentColor& other) const;
};

// A reference to another object by ID, or to the object itself. Document::apply refuses a change that leaves a Ref
// naming an object that does not exist, so an empty ID never holds.
struct Ref {
    std::string id;
    bool operator==(const Ref& other) const { return id == other.id; }
    bool operator!=(const Ref& other) const { return id != other.id; }
};

// A time in flicks. Overflow is the caller's to avoid: every value inside time_limit stays far from it.
struct Time {
    std::int64_t flicks = 0;
    bool operator==(Time other) const { return flicks == other.flicks; }
    bool operator!=(Time other) const { return flicks != other.flicks; }
    bool operator<(Time other) const { return flicks < other.flicks; }
    bool operator<=(Time other) const { return flicks <= other.flicks; }
    bool operator>(Time other) const { return flicks > other.flicks; }
    bool operator>=(Time other) const { return flicks >= other.flicks; }
    Time operator+(Time other) const { return {flicks + other.flicks}; }
    Time operator-(Time other) const { return {flicks - other.flicks}; }
    Time operator*(std::int64_t factor) const { return {flicks * factor}; }
};

inline constexpr std::int64_t flicks_per_second = 705'600'000;
// An operator that takes a time must refuse one beyond it, as key_property() does; the evaluator ignores one. 2^52
// flicks is about 74 days.
inline constexpr std::int64_t time_limit = std::int64_t(1) << 52;
// True from -time_limit to time_limit, both included.
bool within_time_limit(Time time);

enum class BlobDType : std::uint8_t {
    Bytes, Float32, Float64, Int8, UInt8, Int16, UInt16, Int32, UInt32, Int64, UInt64
};

std::string_view blob_dtype_name(BlobDType dtype);
std::optional<BlobDType> parse_blob_dtype(std::string_view name);
std::size_t blob_dtype_size(BlobDType dtype);

// Content-addressed immutable binary or typed-array buffer carried inside DocumentValue without per-edit copies.
struct Blob {
    std::shared_ptr<const std::vector<std::uint8_t>> data;
    std::string hash;
    BlobDType dtype = BlobDType::Bytes;
    std::vector<std::uint64_t> shape;
    std::string mime;

    static Blob from_bytes(std::vector<std::uint8_t> bytes, BlobDType dtype = BlobDType::Bytes,
        std::vector<std::uint64_t> shape = {}, std::string mime = {});
    static Blob from_shared(std::shared_ptr<const std::vector<std::uint8_t>> bytes, BlobDType dtype = BlobDType::Bytes,
        std::vector<std::uint64_t> shape = {}, std::string mime = {});
    static Blob from_shared_verified(std::shared_ptr<const std::vector<std::uint8_t>> bytes, std::string hash,
        BlobDType dtype = BlobDType::Bytes, std::vector<std::uint64_t> shape = {}, std::string mime = {});

    std::size_t byte_size() const { return data ? data->size() : 0; }
    const std::uint8_t* bytes() const { return data && !data->empty() ? data->data() : nullptr; }
    bool empty() const { return byte_size() == 0; }
    bool operator==(const Blob& other) const;
    bool operator!=(const Blob& other) const { return !(*this == other); }
};

using DocumentValue = std::variant<bool, std::int64_t, double, std::string, Vec3, Transform, DocumentColor, Ref,
    Time, Blob>;
using Properties = std::map<std::string, DocumentValue, std::less<>>;

// "#RRGGBB" or "#RRGGBBAA", either case. Returns nothing for any other text.
std::optional<DocumentColor> parse_color(std::string_view text);
// "#RRGGBBAA" in upper case, each channel rounded to the nearest of 256 steps. A channel outside 0 to 1 is
// clamped, and NaN writes as 0.
std::string format_color(const DocumentColor& color);

// An object and its property whose Ref names another object, or the object itself.
struct Referrer {
    std::string object, property;
    bool operator==(const Referrer& other) const;
    bool operator!=(const Referrer& other) const;
};

struct ReferrerHash {
    std::size_t operator()(const Referrer& referrer) const;
};

// One touched object: the properties set or unset on it, in first-touch order, and what happened to it. A
// created or removed object lists every property it came or went with. One change can remove and re-create an
// ID, or create and remove it, so both flags can be set; check Document::contains() for the outcome.
struct ObjectChange {
    std::string id;
    std::vector<std::string> properties;
    bool created = false, removed = false, moved = false;
};

// The objects and property names one apply() touched, each listed once. A Set to the value already there and
// an Unset of an absent property touch nothing. The parents whose children lists changed are not listed
// unless an edit touched them too.
struct DocumentChange {
    std::vector<std::string> objects, properties;
    // Each touched object once, in first-touch order.
    std::vector<ObjectChange> changes;
    // The document's revision after the change.
    std::uint64_t revision = 0;
    // True when replace() swapped the whole content. The object and property lists are then empty, and any
    // object may have changed or gone.
    bool replaced = false;
};

// An ordered list of edits. Document::apply returns the Change that reverses it.
class Change {
public:
    enum class Kind { Create, Remove, Set, Unset, Move };
    struct Edit {
        Kind kind = Kind::Set;
        std::string id, type, property;
        // Create and Move: the new parent, empty for a root.
        std::string parent;
        Properties properties;
        DocumentValue value;
        // Create and Move: where the object goes among the parent's children; npos appends.
        std::size_t position = static_cast<std::size_t>(-1);
    };

private:
    std::vector<Edit> edits_;

public:
    Change& create(std::string id, std::string type, Properties properties = {},
        std::size_t position = static_cast<std::size_t>(-1));
    Change& create_child(std::string parent, std::string id, std::string type, Properties properties = {},
        std::size_t position = static_cast<std::size_t>(-1));
    // Removes the object and every descendant.
    Change& remove(std::string id);
    Change& set(std::string id, std::string property, DocumentValue value);
    Change& unset(std::string id, std::string property);
    // Moves an object under another parent, or to the roots with an empty parent. The position is the
    // object's final index among its new siblings, counted with the object already taken out.
    Change& move(std::string id, std::string parent, std::size_t position = static_cast<std::size_t>(-1));
    Change& append(const Change& other);
    bool empty() const { return edits_.empty(); }
    const std::vector<Edit>& edits() const { return edits_; }
};

// The document holds data only. View state such as selection or camera never goes here.
class Document {
    struct Object {
        std::string type;
        Properties properties;
        std::string parent;
        std::vector<std::string> children;
    };
    std::map<std::string, Object, std::less<>> objects_;
    std::vector<std::string> roots_;
    std::uint64_t revision_ = 0;
    // Target -> who refers to it. Every target exists, and every entry matches a stored Ref.
    std::unordered_map<std::string, std::unordered_set<Referrer, ReferrerHash>> referrers_;
    mutable std::vector<std::string> preorder_;
    mutable bool preorder_valid_ = false;
    mutable std::map<std::size_t, std::function<void(const DocumentChange&)>> listeners_;
    mutable std::size_t next_token_ = 1;
    bool notifying_ = false;

    void validate(const Change& change) const;
    std::vector<std::string>& siblings(const std::string& parent);
    void refer(const std::string& object, const std::string& property, const DocumentValue& value);
    void unrefer(const std::string& object, const std::string& property, const DocumentValue& value);
    void notify(const DocumentChange& change);
    void invalidate_preorder();

public:
    Document() = default;
    // Copies or moves the objects, their reverse reference index and the revision. Listeners stay with the
    // original, and a moved-from document is empty. There is no assignment, because it would change an observed
    // document silently. Do not move from a document that has listeners, because they would see it empty without
    // a notification; call replace() on the destination instead.
    Document(const Document& other);
    Document(Document&& other) noexcept;
    Document& operator=(const Document& other) = delete;

    // Increases on every apply that touched something.
    std::uint64_t revision() const { return revision_; }
    std::size_t size() const { return objects_.size(); }
    bool contains(std::string_view id) const;
    std::string_view type(std::string_view id) const;
    // Every ID in pre-order, roots first. Valid until the next apply() that changes the document, a replace() or a
    // move from it. objects() returns a copy of it. Both fill a cache, so unlike the other const members, two threads
    // must not call them on one document at the same time.
    const std::vector<std::string>& preorder() const;
    std::vector<std::string> objects() const;
    // Empty for a root. Throws for an unknown ID. What parent(), children() and roots() return stays valid
    // until the next apply() that changes the document, a replace() or a move from it.
    std::string_view parent(std::string_view id) const;
    // Throws for an unknown ID.
    const std::vector<std::string>& children(std::string_view id) const;
    const std::vector<std::string>& roots() const { return roots_; }
    // False for unknown IDs and for an object and itself.
    bool is_ancestor(std::string_view ancestor, std::string_view id) const;
    const DocumentValue* get(std::string_view id, std::string_view property) const;
    // Every property of the object, sorted by name. Throws for an unknown ID, and stays valid like children().
    const Properties& properties(std::string_view id) const;
    // The objects and properties whose Ref names the ID, in no set order. Empty for an unreferenced ID.
    std::vector<Referrer> referrers(std::string_view id) const;
    // Validates every edit before changing anything, so a throw leaves the document untouched. References are
    // judged on the state after the whole change: a change may create a target after its referrer, or remove a
    // target with its referrers in any order, but it may not leave a Ref naming a missing object. That throws
    // std::invalid_argument("Dangling reference: <object>.<property>").
    Change apply(const Change& change);
    // The one change that bypasses operators, for New and Open. Takes the other document's objects and reverse
    // index, keeps this document's listeners, increases the revision past both documents' revisions and notifies
    // with DocumentChange::replaced set. The other document should have no listeners: it is left empty and is not
    // notified. Replacing a document with itself keeps the content and still notifies, so an UndoStack clears
    // and marks it saved. Throws std::logic_error while either document notifies its listeners.
    void replace(Document&& other);
    // Observing is not editing, so a module holding the read-only document can subscribe. A listener must not
    // call apply() or replace() on the document that notifies it; both throw std::logic_error then. Every
    // listener is called even when one throws, and the first exception then reaches the caller of apply() or
    // replace(), whose change has already been made.
    std::size_t subscribe(std::function<void(const DocumentChange&)> listener) const;
    void unsubscribe(std::size_t token) const;
    // Lets a host check that a document has no listeners before moving from it.
    std::size_t listener_count() const { return listeners_.size(); }
};

// Removes the objects and every object that refers to one of them, transitively, in one change. A referrer that
// is a descendant of a removed object is left to the cascade. Unknown IDs are skipped.
Change remove_with_referrers(const Document& document, const std::vector<std::string>& ids);

}
