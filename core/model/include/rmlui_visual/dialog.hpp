#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rmlui_visual {

enum class DialogKind { Info, Confirm, Prompt, File };
enum class DialogFileMode { OpenFile, OpenFolder, SaveFile };

struct DialogAction {
    std::string id, label;
    bool primary = false;
    bool destructive = false;
};

struct DialogState {
    std::string id;
    DialogKind kind = DialogKind::Info;
    std::string title, message, prompt_value, placeholder, filters, default_path;
    DialogFileMode file_mode = DialogFileMode::OpenFile;
    std::vector<DialogAction> actions;
    std::uint64_t revision = 0;
    bool open = false;
};

struct DialogResponse {
    std::string dialog_id, action_id, input_text, selected_path;
    bool cancelled = false;
};

} // namespace rmlui_visual
