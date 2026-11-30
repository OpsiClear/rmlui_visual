#pragma once

#include <rmlui_visual/extensions.hpp>
#include <rmlui_visual/workbench.hpp>

namespace rmlui_visual {

// Hosts supply a local file chooser and apply requests between presentations.
class ExtensionManager {
public:
    using Translate = std::function<std::string(std::string_view)>;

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
    enum class Operation { Enable, Disable, Rollback, Remove, Install };
    struct Row {
        std::string id, title, detail, keywords;
        std::uint64_t revision = 0;
        bool enabled = true;
        std::optional<Operation> operation;
    };
    struct Edit {
        Operation operation;
        std::uint64_t revision;
        std::filesystem::path manifest{};
    };

    bool active_ = false, install_requested_ = false;
    std::optional<std::uint64_t> selected_;
    std::optional<Edit> pending_;
    std::optional<std::string> query_;
    std::string browse_query_, prompt_, error_;
    QuickPickHeader header_;
    std::vector<Row> items_;
    std::vector<CommandContribution> rows_;

    void browse();
};

}
