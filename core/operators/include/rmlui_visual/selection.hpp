#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace rmlui_visual {

class Document;
struct DocumentChange;

// View state that modules share: an ordered set of object IDs with a primary. It is never undoable and never stored
// in the Document.
class Selection {
    // The index keys each entry by a view of the ID the entry itself holds, so a lookup by view builds no string.
    struct Entry {
        std::string id;
        std::size_t index = 0;
    };
    using Index = std::unordered_map<std::string_view, Entry>;

    std::vector<std::string> order_;   // each ID once, in the order chosen
    Index position_;                   // ID -> index in order_
    std::string primary_;              // empty, or a member
    std::uint64_t revision_ = 0;

    static void put(Index& index, const std::string& id, std::size_t at);
    void changed();
    void reindex(std::size_t from);

public:
    Selection() = default;
    Selection(const Selection& other);
    Selection& operator=(const Selection& other);
    // A moved-from selection is empty with revision 0, as a new one is, so equal revisions keep implying equal members.
    Selection(Selection&& other);
    Selection& operator=(Selection&& other);

    const std::vector<std::string>& objects() const { return order_; }
    // Any change to the selection invalidates the view.
    std::string_view primary() const { return primary_; }
    std::size_t size() const { return order_.size(); }
    bool empty() const { return order_.empty(); }
    bool contains(std::string_view id) const;
    // Advances on every change that alters the members or the primary; a copy keeps it.
    std::uint64_t revision() const { return revision_; }
    // Just this one. An empty ID clears.
    void select(std::string id);
    // Ctrl+click. A removed primary passes to the last remaining ID.
    void toggle(std::string id);
    // The ID becomes the primary and moves to the end of the order chosen.
    void add(std::string id);
    // Empty IDs and repeats are skipped. The primary is primary when it is a member, else the last ID.
    void replace(std::vector<std::string> ids, std::string primary = {});
    // As add() for each ID in order, in O(size + ids).
    void add_all(const std::vector<std::string>& ids, std::string primary = {});
    void clear();
    // Drops IDs the document no longer holds. A removed or missing primary passes to the last remaining ID.
    // Returns whether anything changed.
    bool prune(const Document& document);
    // The same prune from the change the document reported, for a listener: a replace prunes in full, and otherwise
    // only the IDs that the change removed and that the document no longer holds go, at a cost in proportion to the
    // change and the part of the order after the first ID that goes. An ID the document never held stays selected until
    // the host removes it or the document is replaced, and an object later created with that ID is then selected.
    bool prune(const Document& document, const DocumentChange& change);
    bool operator==(const Selection& other) const;
    bool operator!=(const Selection& other) const;
};

}
