#pragma once

#include <rmlui_visual/extensions.hpp>
#include <rmlui_visual/workbench.hpp>

namespace rmlui_visual {

// Hosts supply approved catalog directories and a local file chooser. Apply changes between presentations.
class ExtensionManager {
public:
    using Translate = std::function<std::string(std::string_view)>;
    enum class Section { Installed, Discover, Updates };
    enum class Operation { Enable, Disable, Rollback, Remove, Install, Update };
    struct Catalog {
        std::filesystem::path directory;
        std::string label;
    };
    struct Entry {
        std::string key, source;
        ExtensionPreview preview;
        bool matches(Section) const;
        bool supports(Operation) const;
        std::string summary(const Translate& = {}) const;
    };

    // Only opaque entry keys cross presentation boundaries; refresh invalidates catalog keys.
    void set_catalogs(std::vector<Catalog>);
    void refresh() { dirty_ = true; }
    const std::vector<Entry>& entries(const Extensions&);
    std::uint64_t generation() const { return generation_; }
    bool queue(std::string_view key, Operation);
    bool pending() const { return pending_.has_value(); }
    std::string_view feedback() const { return feedback_; }

    void open(Workbench&);
    void close(Workbench&);
    bool active() const { return active_; }
    float present(Workbench&, const Rect&, const Extensions&, const Translate& = {});
    void dispatch(Workbench&);
    bool take_install_request();
    void queue_install(std::filesystem::path);
    std::optional<ExtensionChange> apply(Extensions&);

    const QuickPickHeader& header() const { return header_; }
    const std::vector<CommandContribution>& rows() const { return rows_; }
    const std::string& prompt() const { return prompt_; }

private:
    struct Row {
        std::string id, title, detail, keywords, key;
        bool enabled = true;
        std::optional<Operation> operation;
    };
    struct Edit {
        Operation operation;
        std::string key;
        std::filesystem::path manifest{};
    };

    std::vector<Catalog> catalogs_;
    std::vector<Entry> entries_;
    const Extensions* session_ = nullptr;
    std::uint64_t revision_ = 0, generation_ = 0, picker_session_ = 0;
    bool dirty_ = true, active_ = false, install_requested_ = false;
    std::optional<Section> section_;
    std::string selected_;
    std::optional<Edit> pending_;
    std::optional<std::string> query_;
    std::string browse_query_, prompt_, error_;
    std::string_view feedback_;
    QuickPickHeader header_;
    std::vector<Row> items_;
    std::vector<CommandContribution> rows_;

    const Entry* find(std::string_view key) const;
    void browse();
};

}
