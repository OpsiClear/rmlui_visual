#include <rmlui_visual/agent_pane.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/workbench.hpp>

#include "icon_markup.hpp"
#include "mounted_pane.hpp"
#include "select_menu.hpp"
#include "view_elements.hpp"

#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Elements/ElementFormControlTextArea.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

using Rml::Element;
using Rml::ElementText;
using Select = Rml::ElementFormControlSelect;
using TextArea = Rml::ElementFormControlTextArea;
using Picker = view_elements::SelectMenu;
using view_elements::append;
using view_elements::disable;
using view_elements::option_label;
using view_elements::value_of;

constexpr std::size_t max_message_bytes = 65536;
constexpr std::size_t max_images = 4;
constexpr std::size_t max_image_bytes = 8 * 1024 * 1024;
constexpr auto invitation = message("What would you like to process?");
// The history stores this title in English.
constexpr std::string_view new_conversation = message("New conversation");
constexpr auto dangerous_warning =
    message("Current and future eligible tools, including SDK tools, will run without review. They can edit projects or disclose data. This affects all conversations and clients in this session only. Host limits and explicit Ask and Block rules still apply.");

ElementText* text_node(Element* parent) {
    return static_cast<ElementText*>(parent->AppendChild(parent->GetOwnerDocument()->CreateTextNode("")));
}

void show(Element* element, bool visible) {
    element->SetClass("agent-hidden", !visible);
}

std::string tool_origin(const AgentToolInfo& item) {
    const auto source = localize(item.source == "builtin" ? message("Built-in") : item.source == "python" ?
        message("Python") : item.source == "remote" ? message("Remote SDK") : message("Host"));
    return std::string(source) + " · " + item.name;
}

std::string image_count(std::size_t images) {
    return localize(images == 1 ? message("{count} image") : message("{count} images"),
        {{"count", std::to_string(images)}});
}

struct MessageRow {
    Element* row;
    ElementText *author, *text, *attachments;
    int images = 0;
    std::uint64_t language = 0;

    explicit MessageRow(Element& parent) {
        row = append(parent, "div", "rv-agent-message");
        author = text_node(append(*row, "div", "rv-agent-author"));
        text = text_node(append(*row, "div", "rv-agent-text"));
        attachments = text_node(append(*row, "div", "rv-agent-muted"));
    }

    void update(const AgentMessage& entry) {
        row->SetClass("assistant", entry.role == "assistant");
        row->SetClass("tool", entry.role == "tool");
        author->SetText(std::string(localize(entry.role == "user" ? message("You") :
            entry.role == "tool" ? message("Tool") : message("Assistant"))));
        // The session writes fixed English sentences for the user's decisions and the view tools.
        if (entry.role == "tool") text->SetText(std::string(localize(entry.text)));
        else text->SetText(entry.text);
        const bool translated = std::exchange(language, language_revision()) != language_revision();
        if (images != entry.images || translated) {
            images = entry.images;
            attachments->SetText(images ? image_count(static_cast<std::size_t>(images)) : std::string());
        }
    }
};

void scroll_key(Rml::Event& event, Element* target, int key) {
    auto top = target->GetScrollTop();
    switch (key) {
    case Rml::Input::KI_HOME: top = 0; break;
    case Rml::Input::KI_END: top = target->GetScrollHeight(); break;
    case Rml::Input::KI_PRIOR: top -= target->GetClientHeight(); break;
    case Rml::Input::KI_NEXT: top += target->GetClientHeight(); break;
    case Rml::Input::KI_UP: top -= target->GetLineHeight(); break;
    case Rml::Input::KI_DOWN: top += target->GetLineHeight(); break;
    default: return;
    }
    event.StopPropagation();
    target->SetScrollTop(top);
}

}

struct AgentPane::Impl final : Rml::EventListener, MountedPane {
    Command command;
    PickImage pick_image;
    const std::string owner;
    std::string prefix = "agent-";
    Picker conversations, providers, models, access, tool, permission;
    Picker* browsing = nullptr;
    Element *banner, *restore, *content, *permissions, *back, *fields, *tool_details, *reset, *confirmation;
    Element *risk = nullptr, *cancel = nullptr, *enable = nullptr;
    ElementText *skipped, *notice, *origin, *description, *effective;
    std::uint64_t intent = 0;
    view_elements::Captions captions;
    // The dynamic texts still show the last language, until the next update().
    bool stale_words = false;
    bool dangerous_available = false;
    std::vector<AgentToolInfo> catalog;
    std::string mode, tool_id, approval_tool;
    bool configuring = false;
    float history_top = 0;
    Element *new_chat, *branch, *transcript, *empty, *feedback, *status_row, *undo, *approval;
    Element *preview = nullptr, *approve = nullptr, *reject = nullptr, *allow = nullptr;
    ElementText *status, *account, *clear_caption, *arguments = nullptr;
    TextArea* composer;
    Element *clear_images, *attach, *selection, *send, *stop, *refresh, *login, *logout;
    std::optional<std::uint64_t> revision;
    std::vector<MessageRow> rows;
    std::string conversation, provider, approval_id, approval_name, approval_label, session_status, problem;
    ElementText* approval_origin = nullptr;
    std::map<std::string, std::string> drafts;
    enum class ImagePick { None, Pending, Discard };
    ImagePick image_pick = ImagePick::None;
    std::vector<std::string> images;
    std::size_t image_bytes = 0;
    bool busy = false, failed = false, syncing = false, follow = true;
    float width = 0, height = 0;

    void describe_accessibility(AccessibilityFrame& frame, float ratio) const override;
    bool accessibility_request(const AccessibilityRequest& request) override;
    bool dropdown_open() const override {
        if (visible)
            for (auto* menu : menus())
                if (menu->IsSelectBoxVisible()) return true;
        return false;
    }

    void blur() override {
        if (!visible || !root()) return;
        MountedPane::blur();
        close_menus();
        dismiss_confirmation(false);
    }

    Element* identify(Element* element, const char* id, std::string_view label) {
        element->SetId(prefix + id);
        captions.attribute(element, "aria-label", label);
        return element;
    }

    // The caption and the label are literals marked with message().
    Element* button(Element& row, const char* id, const char* caption, std::string_view label,
            const char* style = "flat", std::string_view glyph = {}) {
        auto* node = identify(view_elements::append_button(row, {},
            glyph.empty() ? std::string{} : glyph_markup(glyph)), id, label);
        if (*caption) captions.text(append(*node, "span", "action-label"), caption);
        node->SetAttribute("data-agent-action", id);
        captions.attribute(node, !glyph.empty() && !*caption ? "data-help" : "title", label);
        if (style) node->SetClass(style, true);
        if (!glyph.empty()) {
            node->SetClass("has-icon", true);
            node->SetClass("with-label", *caption != 0);
        }
        return node;
    }

    void picker(Element& row, Picker& picker, const char* id, const char* label) {
        picker.create(row);
        identify(picker.menu, id, label);
    }

    Impl(Element& parent, Command on_command, PickImage picker_callback, Workbench* host = nullptr)
        : MountedPane(parent, PaneOverflow::Auto), command(std::move(on_command)), pick_image(std::move(picker_callback)),
          owner((host ? "agent/" : "host/agent/") + std::to_string(view_elements::next_overlay_session())) {
        if (!command) throw std::invalid_argument("Agent pane needs a command callback");
        if (parent.GetOwnerDocument()->GetElementById("agent-pane"))
            prefix += std::to_string(view_elements::next_overlay_session()) + "-";
        auto* panel = identify(root(), "pane", message("Assistant"));
        panel->SetClass("rv-agent", true);
        panel->SetAttribute("role", "region");

        banner = append(*panel, "div", "rv-agent-row");
        auto* marker = append(*banner, "div", "rv-agent-warning");
        marker->SetId(prefix + "skipped");
        marker->SetAttribute("role", "status");
        marker->SetAttribute("aria-live", "assertive");
        captions.text(marker, message("Approvals skipped"));
        skipped = static_cast<ElementText*>(marker->GetFirstChild());
        restore = button(*banner, "restore", message("Restore approvals"), message("Restore approvals"), nullptr);
        captions.attribute(restore, "title", message("Return to Standard tool access"));
        show(banner, false);

        // Keep the session-wide warning and exit action visible even when a short pane scrolls to the composer.
        content = append(*panel, "div", "rv-agent-content");
        auto& header = *append(*content, "div", "rv-agent-row");
        header.SetClass("rv-agent-heading", true);
        picker(header, conversations, "conversation", message("Conversation"));
        new_chat = button(header, "new", "", message("New conversation"), "flat", "$(add)");
        branch = button(header, "branch", "", message("Branch this conversation"), "flat", "$(account_tree)");
        permissions = button(header, "permissions", "", message("Tool permissions"), "flat", "$(tune)");
        show(permissions, false);
        auto& body = *append(*content, "div", "rv-agent-body");
        transcript = identify(append(body, "div", "rv-agent-log"), "transcript", message("Conversation history"));
        transcript->SetAttribute("role", "log");
        transcript->SetAttribute("aria-live", "polite");
        empty = append(*transcript, "div", "rv-agent-empty");
        captions.text(append(*empty, "div", "rv-agent-invitation"), invitation);

        feedback = append(*content, "div", "rv-agent-feedback");
        status_row = append(*feedback, "div", "rv-agent-row");
        auto* indicator = append(*status_row, "div", "rv-agent-status");
        indicator->SetId(prefix + "status");
        indicator->SetAttribute("aria-live", "polite");
        status = text_node(indicator);
        undo = button(*status_row, "undo", "", message("Undo the last assistant change"), "flat", "$(undo)");
        undo->SetClass("end", true);
        show(undo, false);
        approval = append(*feedback, "div", "rv-agent-approval");
        approval->SetId(prefix + "approval");
        show(approval, false);

        auto& compose = *append(*content, "div", "rv-agent-compose");
        compose.AddEventListener("focus", this, true);
        compose.AddEventListener("blur", this, true);
        composer = static_cast<TextArea*>(identify(append(compose, "textarea", "rv-agent-composer"),
            "composer", message("Message the assistant")));
        composer->SetNumRows(3);
        captions.attribute(composer, "placeholder", message("Message the assistant…"));
        captions.attribute(composer, "title", message("Enter to send, Shift+Enter for a new line, Escape to stop"));
        auto& actions = *append(compose, "div", "rv-agent-row");
        attach = button(actions, "attach", "", message("Attach a PNG or JPEG image"), "flat", "$(image)");
        show(attach, bool(pick_image));
        clear_images = view_elements::append_button(actions, {});
        clear_images->SetId(prefix + "clear-images");
        clear_images->SetAttribute("data-agent-action", "clear-images");
        clear_images->SetClass("flat", true);
        captions.attribute(clear_images, "title", message("Remove all attached images"));
        clear_caption = text_node(append(*clear_images, "span", "action-label"));
        selection = button(actions, "selection", "", message("Include the current selection"));
        selection->SetClass("rv-agent-toggle", true);
        append(*selection, "span", "rv-check")->SetInnerRML(glyph_markup("$(check)"));
        captions.text(append(*selection, "span", "action-label"), message("Selection"));
        include_selection(false);
        send = button(actions, "send", "", message("Send message (Enter)"), "primary", "$(arrow_upward)");
        stop = button(actions, "stop", "", message("Stop the current request (Escape)"), nullptr, "$(stop)");
        send->SetClass("end", true);
        stop->SetClass("end", true);
        show(stop, false);
        update_attachments();
        update_draft();

        auto& backend = *append(*content, "div", "rv-agent-row");
        picker(backend, providers, "provider", message("Provider"));
        picker(backend, models, "model", message("Model"));
        auto& connection = *append(*content, "div", "rv-agent-row");
        refresh = button(connection, "refresh", "", message("Refresh account and models"), "flat", "$(refresh)");
        account = text_node(append(connection, "div", "rv-agent-account"));
        account->GetParentNode()->SetId(prefix + "account");
        login = button(connection, "login", message("Sign in"), message("Sign in to the selected provider"), nullptr);
        logout = button(connection, "logout", message("Sign out"), message("Sign out of the selected provider"), nullptr);
        login->SetClass("end", true);
        logout->SetClass("end", true);
        show(login, false);
        show(logout, false);

        auto& settings = *append(*content, "div", "rv-agent-settings");
        auto& heading = *append(settings, "div", "rv-agent-row");
        back = button(heading, "back", "", message("Back to chat"), "flat", "$(arrow_back)");
        captions.attribute(back, "data-help", message("Back to chat (Escape)"));
        captions.text(append(heading, "div", "rv-agent-title"), message("Tool permissions"));
        fields = append(settings, "div", "rv-agent-fields");
        notice = text_node(append(*fields, "div", "rv-agent-muted"));
        notice->GetParentNode()->SetId(prefix + "notice");
        notice->GetParentNode()->SetAttribute("aria-live", "polite");
        const auto setting = [&](Element& parent, Picker& choice, const char* id, const char* label) {
            captions.text(append(parent, "div", "rv-agent-label"), label);
            picker(parent, choice, id, label);
        };
        setting(*fields, access, "access", message("Tool access"));
        setting(*fields, tool, "tool", message("Tool"));
        tool_details = append(*fields, "div", "rv-agent-details");
        origin = text_node(append(*tool_details, "div", "rv-agent-muted"));
        origin->GetParentNode()->SetId(prefix + "origin");
        description = text_node(identify(append(*tool_details, "div", "rv-agent-description"),
            "description", message("Tool description")));
        description->GetParentNode()->SetAttribute("role", "region");
        setting(*tool_details, permission, "permission", message("Permission"));
        effective = text_node(append(*tool_details, "div", "rv-agent-effective"));
        effective->GetParentNode()->SetId(prefix + "effective");
        effective->GetParentNode()->SetAttribute("aria-live", "polite");
        reset = button(*fields, "resetPermissions", message("Reset permissions"), message("Reset permissions"), nullptr);
        captions.attribute(reset, "title", message("Restore Standard access and all default tool permissions"));
        confirmation = append(settings, "div", "rv-agent-confirmation");
        show(confirmation, false);

        for (auto* menu : {access.menu, permission.menu}) menu->AddEventListener("blur", this);
        panel->AddEventListener("mousedown", this, true);
        panel->AddEventListener("scroll", this, true);
        panel->AddEventListener("click", this);
        panel->AddEventListener("change", this);
        panel->AddEventListener("keydown", this, true);
        panel->AddEventListener("textinput", this, true);
        if (host) MountedPane::attach(*host);
    }

    void include_selection(bool include) {
        selection->SetAttribute("aria-pressed", include ? "true" : "false");
        selection->SetClass("selected", include);
    }

    void update_attachments() {
        show(clear_images, !images.empty());
        disable(attach, images.size() == max_images);
        if (!images.empty()) {
            const auto count = std::to_string(images.size());
            clear_caption->SetText(localize(images.size() == 1 ? message("Clear {count} image") :
                message("Clear {count} images"), {{"count", count}}));
            clear_images->SetAttribute("aria-label", localize(images.size() == 1 ? message("Remove {count} image") :
                message("Remove {count} images"), {{"count", count}}));
        }
    }

    void discard_images() {
        if (image_pick == ImagePick::Pending) image_pick = ImagePick::Discard;
        images.clear();
        image_bytes = 0;
        update_attachments();
    }

    void switch_draft(const AgentSnapshot& snapshot) {
        // Only text is restored. Selection and image consent never carry across a switch, even on return.
        const auto& draft = value_of(composer);
        if (!draft.empty()) drafts.emplace(conversation, draft);
        const auto saved = drafts.find(snapshot.conversation);
        if (saved != drafts.end()) {
            composer->SetValue(saved->second);
            drafts.erase(saved);
        } else if (!draft.empty()) composer->SetValue("");
        for (auto it = drafts.begin(); it != drafts.end();) {
            const auto matches = [&](const AgentConversation& chat) { return chat.id == it->first; };
            if (std::none_of(snapshot.conversations.begin(), snapshot.conversations.end(), matches)) it = drafts.erase(it);
            else ++it;
        }
        include_selection(false);
        discard_images();
    }

    void update_draft() {
        const auto& text = value_of(composer);
        const bool too_long = text.size() > max_message_bytes;
        disable(send, busy || too_long || text.find_first_not_of(" \t\r\n") == std::string::npos);
        const bool error = too_long || !problem.empty() || failed;
        status->SetText(std::string(localize(too_long ? message("Shorten the message to 65,536 UTF-8 bytes or fewer") :
            problem.empty() ? std::string_view(session_status) : std::string_view(problem))));
        auto* label = status->GetParentNode();
        if (!label->HasAttribute("role") || label->IsClassSet("error") != error) {
            label->SetClass("error", error);
            label->SetAttribute("role", error ? "alert" : "status");
        }
        show(label, !status->GetText().empty());
        const bool has_status = !status->GetText().empty() || !undo->IsClassSet("agent-hidden");
        show(status_row, has_status);
        show(feedback, has_status || !approval_id.empty());
    }

    void attach_image(std::string image) {
        if (std::exchange(image_pick, ImagePick::None) == ImagePick::Discard || image.empty()) return;
        constexpr std::string_view png = "data:image/png;base64,", jpeg = "data:image/jpeg;base64,";
        std::string_view payload = image;
        if (payload.substr(0, png.size()) == png) payload.remove_prefix(png.size());
        else if (payload.substr(0, jpeg.size()) == jpeg) payload.remove_prefix(jpeg.size());
        else payload = {};
        if (payload.size() < 4 || payload.size() % 4) {
            problem = message("Choose a PNG or JPEG image");
        } else {
            const auto bytes = payload.size() / 4 * 3 - (payload.back() == '=') - (payload[payload.size() - 2] == '=');
            if (images.size() == max_images || bytes > max_image_bytes - image_bytes) {
                problem = message("Attach up to 4 images, 8 MiB total");
            } else {
                image_bytes += bytes;
                images.push_back(std::move(image));
                problem.clear();
                update_attachments();
            }
        }
        update_draft();
    }

    std::array<Select*, 6> menus() const {
        return {conversations.menu, providers.menu, models.menu, access.menu, tool.menu, permission.menu};
    }

    void cancel_browsing() {
        if (!browsing) return;
        browsing->menu->SetSelection(browsing->selected);
        browsing = nullptr;
    }

    bool close_menus() {
        cancel_browsing();
        bool closed = false;
        for (auto* menu : menus()) {
            if (!menu->IsSelectBoxVisible()) continue;
            menu->HideSelectBox();
            closed = true;
        }
        return closed;
    }

    void permission_notice(const char* error = nullptr) {
        auto* label = notice->GetParentNode();
        label->SetClass("error", error != nullptr);
        label->SetAttribute("role", error ? "alert" : "status");
        notice->SetText(std::string(localize(error ? error : busy ?
                message("This session only. Finish the request to change permissions.") :
            mode == "dangerous" ? message("This session only. Eligible tools run without review. Host limits and explicit Ask and Block rules still apply.") :
            mode == "off" ? message("This session only. All tools are blocked. Individual permissions are kept.") :
            mode == "ask" ? message("This session only. Each call needs approval. Blocked tools stay blocked.") :
                message("This session only. Default uses the permission set when the tool was registered."))));
    }

    const AgentToolInfo* selected_tool() const {
        for (const auto& item : catalog)
            if (item.id == tool_id) return &item;
        return nullptr;
    }

    void show_tool(const AgentToolInfo* item) {
        show(tool_details, item != nullptr);
        if (!item) return disable(permission.menu, true);
        auto label = tool_origin(*item);
        if (item->always_ask)
            label.append(" · ").append(item->effective == "ask" ? localize("Requires approval") :
                localize("Session grants unavailable"));
        origin->SetText(label);
        description->SetText(item->description);
        permission.update(item->rule, busy, [&](auto add) {
            add("default", std::string(localize("Default")));
            add("ask", std::string(localize("Ask")));
            if (!item->always_ask) add("allow", std::string(localize("Allow for session")));
            add("deny", std::string(localize("Block")));
        });
        effective->SetText(localize("Effective: {permission}", {{"permission",
            item->effective == "allow" ? localize("Allowed") :
                item->effective == "ask" ? localize("Ask every time") : localize("Blocked")}}));
    }

    void sync_permissions() {
        permission_notice();
        access.update(mode, busy, [&](auto add) {
            add("standard", std::string(localize("Standard")));
            add("ask", std::string(localize("Ask every time")));
            add("off", std::string(localize("Chat only")));
            if (dangerous_available) add("dangerous", std::string(localize("Dangerously skip permissions")));
        });
        if (tool_id.empty() && !catalog.empty()) tool_id = catalog.front().id;
        const auto* item = selected_tool();
        // Never retarget an open permission editor to a replacement registration, even one with the same name.
        tool.update(tool_id, catalog.empty(), [&](auto add) {
            if (!item) add(tool_id, std::string(tool_id.empty() ? localize("No tools registered") :
                localize("Tool removed — choose another")));
            for (const auto& entry : catalog) add(entry.id, entry.name);
        }, true);
        if (!item) disable(tool.menu->GetOption(0), true);
        show_tool(item);
        disable(reset, busy || (mode == "standard" && std::all_of(catalog.begin(), catalog.end(),
            [](const AgentToolInfo& item) { return item.rule == "default"; })));
    }

    Element* focus_target() const {
        if (!configuring) return composer;
        if (cancel) return cancel;
        return busy ? back : access.menu;
    }

    void confirm_dangerous_access() {
        close_menus();
        // Selecting an option only opens the warning. Keep the current policy selected until the host changes it.
        syncing = true;
        access.menu->SetSelection(access.selected);
        syncing = false;
        disable(access.menu, true);
        show(fields, false);
        show(confirmation, true);
        ++intent;
        captions.text(append(*confirmation, "div", "rv-agent-warning"), message("Dangerously skip permissions?"));
        risk = identify(captions.text(append(*confirmation, "div", "rv-agent-preview"), dangerous_warning),
            "risk", message("Dangerously skip permissions?"));
        risk->SetAttribute("role", "alert");
        risk->SetAttribute("aria-live", "assertive");
        auto& actions = *append(*confirmation, "div", "rv-agent-row");
        cancel = button(actions, "cancel-dangerous", message("Cancel"), message("Cancel"), nullptr);
        enable = button(actions, "dangerouslySkipPermissions", message("Enable without prompts"),
            message("Enable without prompts"),
            "destructive", "$(warning)");
        captions.attribute(enable, "title", dangerous_warning);
        root()->GetOwnerDocument()->UpdateDocument();
        content->SetScrollTop(0);
        if (cancel->Focus(true)) cancel->ScrollIntoView(Rml::ScrollAlignment::Nearest);
    }

    void dismiss_confirmation(bool focus) {
        if (!enable) return;
        // Retire the actual buttons as well as their accessibility IDs before another confirmation can open.
        risk = cancel = enable = nullptr;
        captions.forget(*confirmation);
        view_elements::clear(*confirmation);
        show(confirmation, false);
        show(fields, true);
        disable(access.menu, busy);
        if (focus) {
            root()->GetOwnerDocument()->UpdateDocument();
            auto* target = focus_target();
            if (target->Focus(true)) target->ScrollIntoView(Rml::ScrollAlignment::Nearest);
        }
    }

    void show_permissions(bool open, bool focus) {
        close_menus();
        dismiss_confirmation(false);
        if (open) {
            if (!approval_tool.empty()) tool_id = approval_tool;
            else if (!selected_tool()) tool_id.clear();
            history_top = transcript->GetScrollTop();
            follow = follow || near_bottom();
            syncing = true;
            sync_permissions();
            syncing = false;
        }
        configuring = open;
        root()->SetClass("configuring", open);
        root()->GetOwnerDocument()->UpdateDocument();
        content->SetScrollTop(0);
        if (!open) {
            transcript->SetScrollTop(history_top);
            scroll_to_end();
        }
        if (focus) {
            auto* target = !open && !mode.empty() ? permissions : focus_target();
            if (target->Focus(true)) target->ScrollIntoView(Rml::ScrollAlignment::Nearest);
        }
    }

    void update_permissions(const AgentSnapshot& snapshot, bool busy_changed) {
        const bool changed = !std::equal(catalog.begin(), catalog.end(), snapshot.tools.begin(), snapshot.tools.end(),
            [](const AgentToolInfo& a, const AgentToolInfo& b) {
                return a.id == b.id && a.rule == b.rule && a.effective == b.effective && a.always_ask == b.always_ask &&
                    a.name == b.name && a.source == b.source && a.description == b.description;
            });
        if (changed) catalog = snapshot.tools;
        const bool mode_changed = mode != snapshot.access;
        const bool availability_changed = dangerous_available != snapshot.dangerous_available;
        dangerous_available = snapshot.dangerous_available;
        if (mode_changed) {
            mode = snapshot.access;
            show(permissions, !mode.empty());
            show(banner, mode == "dangerous");
            captions.attribute(permissions, "data-help",
                mode == "dangerous" ? message("Tool permissions — Approvals skipped") :
                mode == "ask" ? message("Tool permissions — Ask every time") :
                mode == "off" ? message("Tool permissions — Chat only") : message("Tool permissions — Standard"));
        }
        disable(restore, busy);
        if (configuring && (changed || mode_changed || availability_changed || busy_changed)) {
            close_menus();
            sync_permissions();
        }
    }

    void update_approval(const std::optional<AgentApproval>& pending) {
        if (!pending && approval_id.empty()) return;
        const auto item = pending ? std::find_if(catalog.begin(), catalog.end(),
            [&](const AgentToolInfo& entry) { return entry.name == pending->name; }) : catalog.end();
        const bool can_allow = mode == "standard" && item != catalog.end() && item->effective == "ask" && !item->always_ask;
        if (pending && pending->id == approval_id && can_allow == bool(allow) &&
                (item == catalog.end() ? approval_tool.empty() : approval_tool == item->id)) return;
        // Replace the buttons as well: a press on one request must never approve the next one on release.
        captions.forget(*approval);
        view_elements::clear(*approval);
        approval_origin = nullptr;
        preview = approve = reject = allow = nullptr;
        arguments = nullptr;
        show(approval, bool(pending));
        feedback->SetClass("reviewing", bool(pending));
        approval_tool.clear();
        if (!pending) {
            approval_id.clear();
            return;
        }
        approval_id = pending->id;
        auto label = pending->name;
        for (auto& c : label)
            if (c == '_' || c == '-') c = ' ';
        if (!label.empty() && label.front() >= 'a' && label.front() <= 'z') label.front() -= 'a' - 'A';
        append(*approval, "div", "rv-agent-operation", label)->SetAttribute("title", pending->name);
        approval_label = std::move(label);
        approval_name = pending->name;
        if (item != catalog.end()) {
            approval_tool = item->id;
            approval_origin = text_node(append(*approval, "div", "rv-agent-muted"));
        }
        auto& details = *append(*approval, "div", "rv-agent-arguments");
        preview = append(details, "div", "rv-agent-preview");
        preview->SetId(prefix + "preview");
        preview->SetAttribute("role", "region");
        arguments = text_node(preview);
        arguments->SetText(pending->arguments);
        if (can_allow) captions.text(append(*approval, "div", "rv-agent-muted"),
            message("Approve runs once. Allow for session also approves future calls to this tool."));
        auto& row = *append(*approval, "div", "rv-agent-row");
        row.SetClass("rv-agent-decisions", true);
        reject = button(row, "reject", message("Reject"), message("Reject"), nullptr);
        approve = button(row, "approve", message("Approve"), message("Approve"), "primary");
        if (can_allow) allow = button(row, "allow", message("Allow for session"), message("Allow for session"), nullptr);
        describe_approval();
    }

    // The words that name the pending call.
    void describe_approval() {
        if (!preview) return;
        const auto item = std::find_if(catalog.begin(), catalog.end(),
            [&](const AgentToolInfo& entry) { return entry.id == approval_tool; });
        const auto source = item == catalog.end() ? approval_name : tool_origin(*item);
        if (approval_origin) approval_origin->SetText(source);
        preview->SetAttribute("title", source);
        preview->SetAttribute("aria-label", localize("{tool} arguments", {{"tool", approval_label}}));
        reject->SetAttribute("title", localize("Reject {tool}", {{"tool", approval_name}}));
        approve->SetAttribute("title", localize("Approve {tool} once", {{"tool", approval_name}}));
        if (allow) allow->SetAttribute("title",
            localize("Approve this and future calls to {tool} for this session", {{"tool", approval_name}}));
    }

    void follow_language() {
        if (!captions.follow_language()) return;
        stale_words = true;
        close_menus();
        update_attachments();
        update_draft();
        describe_approval();
        if (!configuring) return;
        syncing = true;
        sync_permissions();
        syncing = false;
    }

    bool near_bottom() const {
        return !configuring && transcript->GetScrollHeight() - transcript->GetClientHeight() - transcript->GetScrollTop() <=
            2 * transcript->GetLineHeight();
    }

    void scroll_to_end() {
        if (!visible || configuring || !follow || rows.empty()) return;
        transcript->GetOwnerDocument()->UpdateDocument();
        if (transcript->GetClientHeight() > 0) {
            transcript->SetScrollTop(transcript->GetScrollHeight());
            follow = false;
        }
    }

    void update(const AgentSnapshot& snapshot) {
        if (!root()) return;
        follow_language();
        if (revision == snapshot.revision && conversation == snapshot.conversation && !stale_words)
            return scroll_to_end();
        stale_words = false;
        const bool focused = belongs_to(root()->GetContext()->GetFocusElement(), root());
        follow = follow || conversation != snapshot.conversation || (visible && near_bottom());
        // Select controls emit change even for programmatic updates. Only user changes are commands.
        syncing = true;
        if (revision && conversation != snapshot.conversation) switch_draft(snapshot);
        revision = snapshot.revision;
        const bool was_busy = std::exchange(busy, snapshot.phase == "running" || snapshot.phase == "approval");
        const bool interrupt = configuring && (snapshot.access.empty() ||
            (snapshot.approval && snapshot.approval->id != approval_id));
        const bool stale_confirmation = enable != nullptr;
        if (interrupt) show_permissions(false, false);
        else if (stale_confirmation) dismiss_confirmation(false);
        update_permissions(snapshot, busy != was_busy);
        if (conversation != snapshot.conversation || provider != snapshot.provider) problem.clear();
        conversation = snapshot.conversation;
        provider = snapshot.provider;
        conversations.update(conversation, busy, [&](auto add) {
            if (snapshot.conversations.empty() || conversation.empty()) 
                add(conversation, std::string(localize(new_conversation)));
            for (const auto& chat : snapshot.conversations) {
                if (chat.title.empty() || chat.title == new_conversation)
                    add(chat.id, std::string(localize(new_conversation)));
                else add(chat.id, chat.title);
            }
        });
        bool supports_login = false;
        providers.update(provider, busy, [&](auto add) {
            for (const auto& item : snapshot.providers) {
                add(item.id, std::string(localize(item.label)));
                if (item.id == provider) supports_login = item.login;
            }
        });
        models.update(snapshot.model, busy, [&](auto add) {
            add("", std::string(localize("Default")));
            for (const auto& model : snapshot.models) add(model, model);
        });
        syncing = false;
        for (auto* action : {new_chat, branch, refresh, login, logout}) disable(action, busy);
        show(login, supports_login && !snapshot.connected);
        show(logout, supports_login && snapshot.connected);
        if (snapshot.account.empty()) account->SetText(snapshot.connected ? std::string(localize("Connected")) :
            std::string());
        else account->SetText(snapshot.account);
        show(account->GetParentNode(), !account->GetText().empty());
        show(send, !busy);
        show(stop, busy);
        show(undo, snapshot.can_undo && !busy);
        session_status = snapshot.status;
        if (snapshot.approval && session_status.empty()) session_status = message("Review this operation");
        failed = snapshot.phase == "error";
        update_approval(snapshot.approval);
        update_draft();

        show(empty, snapshot.messages.empty());
        while (rows.size() > snapshot.messages.size()) {
            transcript->RemoveChild(rows.back().row);
            rows.pop_back();
        }
        for (std::size_t i = 0; i < snapshot.messages.size(); ++i) {
            if (i == rows.size()) {
                rows.emplace_back(*transcript);
                rows.back().row->SetId(prefix + "message-" + std::to_string(i));
            }
            rows[i].update(snapshot.messages[i]);
        }
        if (visible && focused) {
            const auto* current = root()->GetContext()->GetFocusElement();
            if (interrupt || stale_confirmation || !belongs_to(current, root()) || current->HasAttribute("disabled") ||
                    current->IsClassSet("agent-hidden") || (current == restore && mode != "dangerous") ||
                    (current == description->GetParentNode() && tool_details->IsClassSet("agent-hidden"))) {
                root()->GetOwnerDocument()->UpdateDocument();
                auto* target = interrupt && preview ? preview : focus_target();
                if (target->Focus(true)) target->ScrollIntoView(Rml::ScrollAlignment::Nearest);
            }
        }
        scroll_to_end();
    }

    bool dispatch(const AgentCommand& request) {
        if (configuring) permission_notice();
        else problem.clear();
        try {
            command(request);
            return true;
        } catch (const std::exception& error) {
            if (configuring) {
                permission_notice(error.what());
                notice->GetParentNode()->ScrollIntoView(Rml::ScrollAlignment::Nearest);
            } else {
                problem = error.what();
                update_draft();
            }
            return false;
        }
    }

    void submit() {
        update_draft();
        if (busy || send->HasAttribute("disabled")) return;
        AgentCommand request;
        request.op = "send";
        request.text = composer->GetValue();
        request.selection = selection->IsClassSet("selected");
        request.images.swap(images);
        if (!dispatch(request)) {
            images.swap(request.images);
            return;
        }
        include_selection(false);
        discard_images();
        composer->SetValue("");
        update_draft();
        composer->Focus(true);
    }

    void activate(Element* button) {
        if (button == send) return submit();
        if (button->HasAttribute("disabled") || button->IsClassSet("agent-hidden")) return;
        if (button == permissions || button == back) return show_permissions(button == permissions, true);
        if (button == cancel) return dismiss_confirmation(true);
        if (button == enable) {
            dismiss_confirmation(true);
            AgentCommand request;
            request.op = "dangerouslySkipPermissions";
            dispatch(request);
            return;
        }
        if (button == selection) return include_selection(!selection->IsClassSet("selected"));
        if (button == attach) {
            const auto previous = std::exchange(image_pick, ImagePick::Pending);
            try {
                pick_image();
            } catch (const std::exception& error) {
                image_pick = previous;
                problem = error.what();
                update_draft();
            }
            return;
        }
        if (button == clear_images) {
            discard_images();
            problem.clear();
            update_draft();
            composer->Focus(true);
            return;
        }
        AgentCommand request;
        if (button == restore) {
            request.op = "access";
            request.access = "standard";
        } else if (button == stop) request.op = "cancel";
        else if (button == refresh) request.op = "status";
        else request.op = button->GetAttribute<Rml::String>("data-agent-action", "");
        if (button == approve || button == reject || button == allow) request.approval = approval_id;
        dispatch(request);
    }

    void change(Picker& choice) {
        auto* menu = choice.menu;
        if (browsing == &choice || menu->IsDisabled() || menu->GetSelection() == choice.selected) return;
        AgentCommand request;
        if (menu == tool.menu) {
            tool_id = menu->GetValue();
            permission_notice();
            syncing = true;
            show_tool(selected_tool());
            syncing = false;
            description->GetParentNode()->SetScrollTop(0);
        } else if (menu == access.menu) {
            if (value_of(menu) == "dangerous") return confirm_dangerous_access();
            request.op = "access";
            request.access = menu->GetValue();
        } else if (menu == permission.menu) {
            request.op = "permission";
            request.tool = tool_id;
            request.rule = menu->GetValue();
        } else if (menu == conversations.menu) {
            request.op = "switch";
            request.conversation = menu->GetValue();
        } else {
            request.op = "configure";
            request.provider = menu == providers.menu ? menu->GetValue() : provider;
            if (menu == models.menu) request.model = menu->GetValue();
        }
        if (menu == tool.menu || dispatch(request)) {
            choice.selected = menu->GetSelection();
            if (auto* option = menu->GetOption(choice.selected)) menu->SetAttribute("title", option_label(option));
            else menu->RemoveAttribute("title");
        } else {
            syncing = true;
            menu->SetSelection(choice.selected);
            syncing = false;
        }
    }

    void ProcessEvent(Rml::Event& event) override {
        if (event.GetId() == Rml::EventId::Focus || event.GetId() == Rml::EventId::Blur) {
            auto* element = event.GetCurrentElement();
            if (element == access.menu || element == permission.menu) cancel_browsing();
            else element->SetClass("focused", event.GetId() == Rml::EventId::Focus);
            return;
        }
        if (!visible || syncing) return;
        auto* target = event.GetTargetElement();
        if (event.GetId() == Rml::EventId::Mousedown || event.GetId() == Rml::EventId::Scroll) {
            if (browsing && (event.GetId() == Rml::EventId::Mousedown || !browsing->menu->IsSelectBoxVisible()))
                cancel_browsing();
        } else if (event.GetId() == Rml::EventId::Change) {
            if (target == composer) {
                problem.clear();
                update_draft();
            } else {
                for (auto* choice : {&conversations, &providers, &models, &access, &tool, &permission})
                    if (target == choice->menu) return change(*choice);
            }
        } else if (event.GetId() == Rml::EventId::Click) {
            if (auto* button = view_elements::find_target(event, root(), "data-agent-action")) activate(button);
        } else if (event.GetId() == Rml::EventId::Textinput) {
            // GLFW sends a separate character even when keydown was consumed or moved focus to the editor.
            if (suppress_input) {
                const auto text = event.GetParameter<Rml::String>("text", "");
                if (text.size() == 1 && text.front() == suppress_input) event.StopPropagation();
                suppress_input = 0;
            }
        } else if (event.GetId() == Rml::EventId::Keydown) {
            suppress_input = 0;
            const int key = event.GetParameter<int>("key_identifier", 0);
            const bool enter = key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER;
            if (key == Rml::Input::KI_ESCAPE) {
                if (close_menus()) return event.StopPropagation();
                if (configuring) {
                    event.StopPropagation();
                    if (enable) return dismiss_confirmation(true);
                    return show_permissions(false, true);
                }
                if (busy) {
                    event.StopPropagation();
                    activate(stop);
                } else if (workbench) {
                    event.StopPropagation();
                    root()->GetOwnerDocument()->Focus();
                }
            } else if (configuring && (belongs_to(target, access.menu) || belongs_to(target, permission.menu))) {
                // Arrowing past Allow on the way to Block must not grant a permission.
                if (key == Rml::Input::KI_UP || key == Rml::Input::KI_DOWN) {
                    browsing = belongs_to(target, access.menu) ? &access : &permission;
                    browsing->menu->ShowSelectBox();
                } else if (browsing && (enter || key == Rml::Input::KI_SPACE)) {
                    event.StopPropagation();
                    suppress_input = enter ? '\n' : ' ';
                    auto* choice = std::exchange(browsing, nullptr);
                    choice->menu->HideSelectBox();
                    change(*choice);
                }
            } else if (target == composer && enter && !event.GetParameter<bool>("shift_key", false)) {
                event.StopPropagation();
                suppress_input = '\n';
                submit();
            } else if (target == transcript || target == preview || target == risk || target == description->GetParentNode()) {
                scroll_key(event, target, key);
            } else if (enter || key == Rml::Input::KI_SPACE) {
                if (auto* button = view_elements::find_target(event, root(), "data-agent-action")) {
                    // The default action clicks whatever has focus at the end of this event, which can be a new button.
                    event.StopPropagation();
                    suppress_input = enter ? '\n' : ' ';
                    button->Click();
                }
            }
        }
    }

    std::array<Element*, 37> controls() const {
        return {skipped->GetParentNode(), restore, conversations.menu, new_chat, branch, permissions,
            transcript, status->GetParentNode(), undo, preview,
            reject, approve, allow, composer, attach, clear_images, selection, send, stop, providers.menu, models.menu,
            refresh, account->GetParentNode(), login, logout, back, notice->GetParentNode(), access.menu, tool.menu,
            origin->GetParentNode(), description->GetParentNode(), permission.menu, effective->GetParentNode(), reset,
            risk, cancel, enable};
    }

    ElementText* static_text(Element* control) const {
        for (auto* text : {status, account, notice, origin, effective, skipped})
            if (control == text->GetParentNode()) return text;
        return nullptr;
    }

    std::string control_id(Element* control) const {
        auto id = owner + "/" + control->GetId();
        if (control == approve || control == reject || control == allow || control == preview) id += "/" + approval_id;
        if (control == allow) id += "/" + approval_tool;
        if (control == risk || control == cancel || control == enable) id += "/" + std::to_string(intent);
        if (control == permission.menu || control == description->GetParentNode()) id += "/" + tool_id;
        if (control == login || control == logout || control == models.menu) id += "/" + provider;
        if (control == undo && revision) id += "/" + std::to_string(*revision);
        return id;
    }
};

AgentPane::AgentPane(Element& parent, Command on_command, PickImage pick_image)
    : impl_(std::make_unique<Impl>(parent, std::move(on_command), std::move(pick_image))) {}

AgentPane::AgentPane(Workbench& workbench, Command on_command, PickImage pick_image)
    : impl_(std::make_unique<Impl>(MountedPane::document(workbench), std::move(on_command),
          std::move(pick_image), &workbench)) {}

AgentPane::~AgentPane() { impl_->detach(); }

void AgentPane::place(Rect bounds, float framebuffer_scale) {
    auto& p = *impl_;
    if (p.root()) p.follow_language();
    const float width = bounds.width * framebuffer_scale, height = bounds.height * framebuffer_scale;
    if (p.width != width || p.height != height) {
        if (p.visible && p.root()) p.follow = p.follow || p.near_bottom();
        p.width = width;
        p.height = height;
    }
    if (p.place(bounds, framebuffer_scale)) p.scroll_to_end();
}

void AgentPane::set_visible(bool visible) {
    auto& p = *impl_;
    if (visible == p.visible || !p.root()) return;
    if (!visible) {
        p.follow = p.follow || p.near_bottom();
        if (!p.workbench) p.dismiss_confirmation(false);
    }
    p.set_visible(visible);
    p.scroll_to_end();
}

void AgentPane::focus() { impl_->focus(impl_->focus_target()); }
void AgentPane::blur() { impl_->blur(); }
bool AgentPane::keyboard_active() const { return impl_->keyboard_active(); }
std::optional<Rect> AgentPane::caret() const { return impl_->caret(); }
bool AgentPane::input(const QuickPickInput& input) { return impl_->input(input); }

void AgentPane::update(const AgentSnapshot& snapshot) { impl_->update(snapshot); }
std::string_view AgentPane::conversation() const { return impl_->conversation; }
void AgentPane::attach_image(std::string data_url) {
    if (impl_->root()) impl_->attach_image(std::move(data_url));
}

void AgentPane::describe_accessibility(AccessibilityFrame& frame, float ratio) const {
    impl_->describe_accessibility(frame, ratio);
}

bool AgentPane::accessibility_request(const AccessibilityRequest& request) {
    return impl_->accessibility_request(request);
}

void AgentPane::Impl::describe_accessibility(AccessibilityFrame& frame, float ratio) const {
    const auto& p = *this;
    if (frame.modal || !p.visible || !p.root() || !p.root()->IsVisible(true)) return;
    const auto* focus = p.root()->GetContext()->GetFocusElement();
    const auto clip = element_rect(p.root(), ratio);
    frame.controls.emplace_back(p.owner, "", std::string(localize("Assistant")), AccessibleRole::Group, clip);
    const auto viewport = intersect(clip, element_rect(p.content, ratio));
    for (auto* node : p.controls()) {
        if (!node || !node->IsVisible(true)) continue;
        const auto bounds = intersect(node->GetParentNode() == p.banner ? clip : viewport, element_rect(node, ratio));
        const auto id = p.control_id(node);
        if (node == focus) frame.focused = id;
        if (const auto* text = p.static_text(node)) {
            const bool live = text != p.origin;
            const auto role = live ? AccessibleRole::Status : AccessibleRole::Text;
            if (!text->GetText().empty()) frame.controls.emplace_back(id, p.owner, text->GetText(), role, bounds).live = live;
            continue;
        }
        auto* menu = dynamic_cast<Select*>(node);
        const auto role = menu || node == p.transcript ? AccessibleRole::List : node == p.composer ? AccessibleRole::Edit :
            node == p.preview || node == p.risk || node == p.description->GetParentNode() ? AccessibleRole::Text :
            node == p.selection ? AccessibleRole::CheckBox : AccessibleRole::Button;
        auto& control = frame.controls.emplace_back(id, p.owner, node->GetAttribute<Rml::String>("aria-label", ""), role, bounds);
        control.enabled = control.focusable = !node->HasAttribute("disabled");
        if (node == p.permission.menu) control.help = p.effective->GetText();
        else if (node == p.access.menu) control.help = p.notice->GetText();
        else control.help = node->GetAttribute<Rml::String>(node->HasAttribute("data-help") ? "data-help" : "title", "");
        if (node == p.composer) {
            control.value = p.composer->GetValue();
            control.edit_bytes = max_message_bytes;
            control.multiline = true;
        } else if (node == p.selection) {
            control.checked = node->IsClassSet("selected");
        } else if (node == p.risk) {
            control.name += " ";
            control.name += localize(dangerous_warning);
            control.live = true;
        } else if (node == p.preview || node == p.description->GetParentNode()) {
            control.name += ": " + (node == p.preview ? p.arguments : p.description)->GetText();
            control.live = node == p.preview;
        } else if (node == p.transcript) {
            if (p.rows.empty()) frame.controls.emplace_back(id + "/empty", id, std::string(localize(invitation)),
                AccessibleRole::Text, bounds);
            for (const auto& row : p.rows) {
                const auto box = intersect(bounds, element_rect(row.row, ratio));
                if (box.height <= 0) continue;
                auto text = row.author->GetText() + ": " + row.text->GetText();
                if (row.images) text += " (" + row.attachments->GetText() + ")";
                frame.controls.emplace_back(id + "/" + p.conversation + "/" + row.row->GetId(), id,
                    std::move(text), AccessibleRole::ListItem, box).live = &row == &p.rows.back();
            }
        } else if (menu) {
            control.expanded = menu->IsSelectBoxVisible();
            control.invokable = control.enabled;
            const int current = menu->GetSelection();
            if (current >= 0) control.value = option_label(menu->GetOption(current));
            if (!menu->IsSelectBoxVisible()) continue;
            for (int i = 0; i < menu->GetNumOptions(); ++i) {
                auto* option = menu->GetOption(i);
                auto& item = frame.controls.emplace_back(id + "/" + value_of(option), id, option_label(option),
                    AccessibleRole::ListItem, element_rect(option, ratio));
                item.selected = i == current;
                item.enabled = item.invokable = !option->HasAttribute("disabled");
            }
        } else control.invokable = control.enabled;
    }
}

bool AgentPane::Impl::accessibility_request(const AccessibilityRequest& request) {
    auto& p = *this;
    if (!p.visible || request.id.compare(0, p.owner.size(), p.owner) || !p.root() || !p.root()->IsVisible(true)) return false;
    for (auto* node : p.controls()) {
        if (!node || !node->IsVisible(true) || node->HasAttribute("disabled") || p.static_text(node)) continue;
        const auto id = p.control_id(node);
        auto* menu = dynamic_cast<Select*>(node);
        if (menu && menu->IsSelectBoxVisible() && (request.action == AccessibleAction::Select ||
                request.action == AccessibleAction::Invoke)) {
            for (int i = 0; i < menu->GetNumOptions(); ++i) {
                auto* option = menu->GetOption(i);
                if (option->HasAttribute("disabled") || request.id != id + "/" + value_of(option)) continue;
                p.cancel_browsing();
                menu->HideSelectBox();
                menu->SetSelection(i);
                return true;
            }
        }
        if (id != request.id) continue;
        if (request.action == AccessibleAction::Focus) {
            if (p.workbench) p.workbench->clear_focus();
            node->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
            return node->Focus(true);
        }
        if (menu) {
            if (request.action == AccessibleAction::Collapse) {
                p.cancel_browsing();
                menu->HideSelectBox();
            } else if (request.action == AccessibleAction::Expand || request.action == AccessibleAction::Invoke) {
                if (p.workbench) p.workbench->clear_focus();
                menu->ScrollIntoView(Rml::ScrollAlignment::Nearest);
                menu->Focus(true);
                menu->ShowSelectBox();
            } else return false;
            return true;
        }
        if (node == p.composer && request.action == AccessibleAction::SetValue) {
            if (request.value.size() > max_message_bytes) return false;
            p.composer->SetValue(request.value);
            p.problem.clear();
            p.update_draft();
            return true;
        }
        if (node->HasAttribute("data-agent-action") && (request.action == AccessibleAction::Invoke ||
                (node == p.selection && request.action == AccessibleAction::Toggle))) {
            p.activate(node);
            return true;
        }
        return false;
    }
    return false;
}

}
