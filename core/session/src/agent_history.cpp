#include "agent_history.hpp"

#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/project.hpp>
#include <rmlui_visual/sha256.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace rmlui_visual::detail {
namespace {

using Json = nlohmann::json;
using Messages = std::vector<AgentMessage>;

constexpr std::size_t max_conversations = 24;
constexpr std::size_t max_messages = 128;
constexpr std::size_t conversation_bytes = 512 * 1024;
constexpr std::size_t history_bytes = 2 * 1024 * 1024;
constexpr std::size_t title_bytes = 80;

// Atomic replacement changes the file identity, so writers lock a stable sibling instead.
class HistoryLock {
public:
    explicit HistoryLock(std::filesystem::path path) {
        path += ".rvis-lock";
#ifdef _WIN32
        handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, nullptr);
#else
        fd_ = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd_ != -1 && flock(fd_, LOCK_EX | LOCK_NB) != 0) {
            close(fd_);
            fd_ = -1;
        }
#endif
    }

    HistoryLock(const HistoryLock&) = delete;
    HistoryLock& operator=(const HistoryLock&) = delete;
    ~HistoryLock() {
#ifdef _WIN32
        if (acquired()) CloseHandle(handle_);
#else
        if (acquired()) close(fd_);
#endif
    }

#ifdef _WIN32
    bool acquired() const { return handle_ != INVALID_HANDLE_VALUE; }

private:
    HANDLE handle_;
#else
    bool acquired() const { return fd_ != -1; }

private:
    int fd_;
#endif
};

std::string read_history(const std::filesystem::path& path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    // Allow for escaped control characters as well as the bounded transcript and metadata.
    if (error || !size || size > 8 * history_bytes) return {};
    std::ifstream file(path, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!file.read(bytes.data(), static_cast<std::streamsize>(bytes.size())) ||
            file.peek() != std::char_traits<char>::eof() || file.bad()) return {};
    return bytes;
}

std::size_t text_bytes(const Messages& messages) {
    std::size_t total = 0;
    for (const auto& message : messages) total += message.text.size();
    return total;
}

bool read_messages(Json& array, Messages& messages) {
    if (!array.is_array() || array.size() > max_messages) return false;
    messages.reserve(array.size());
    for (auto& item : array) {
        auto& role = item.at("role").get_ref<std::string&>();
        auto& text = item.at("text").get_ref<std::string&>();
        const auto& images = item.at("images");
        if (role != "user" && role != "assistant" && role != "tool") return false;
        if (messages.empty() && role != "user") return false;
        if (text.size() > (role == "user" ? agent_prompt_bytes : role == "assistant" ? agent_reply_bytes :
                agent_tool_preview_bytes)) return false;
        if (!images.is_number_integer() || images < 0 || images > agent_image_count ||
                (role != "user" && images != 0)) return false;
        messages.push_back({std::move(role), std::move(text), images.get<int>()});
    }
    return true;
}

} // namespace

std::string agent_id() {
    static std::atomic<std::uint64_t> serial{
        static_cast<std::uint64_t>(std::chrono::system_clock::now().time_since_epoch().count())};
    return std::to_string(serial.fetch_add(1, std::memory_order_relaxed));
}

bool valid_agent_id(std::string_view id) {
    return !id.empty() && id.size() <= 128 && std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '.' || c == '_' || c == '-';
    });
}

bool valid_agent_model(std::string_view model) {
    if (model.size() > 256) return false;
    for (std::size_t i = 0; i < model.size(); ++i) {
        const auto c = static_cast<unsigned char>(model[i]);
        if (c < 32 || c == 127 || (c == 0xc2 && i + 1 < model.size() &&
                static_cast<unsigned char>(model[i + 1]) < 0xa0)) return false;
    }
    return true;
}

std::string_view agent_prefix(std::string_view text, std::size_t limit) {
    if (text.size() <= limit) return text;
    while (limit && (static_cast<unsigned char>(text[limit]) & 0xc0) == 0x80) --limit;
    return text.substr(0, limit);
}

std::string agent_line(std::string_view text, std::size_t limit) {
    const auto start = text.find_first_not_of(" \t\n\r\f\v");
    if (start == std::string_view::npos) return {};
    std::string line(agent_prefix(text.substr(start), limit));
    for (char& c : line) {
        if (static_cast<unsigned char>(c) < 32 || c == 127) c = ' ';
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    return line;
}

Json agent_messages_json(const Messages& messages) {
    auto result = Json::array();
    for (const auto& message : messages) {
        result.push_back({{"role", message.role}, {"text", message.text}, {"images", message.images}});
    }
    return result;
}

AgentHistory::AgentHistory(AgentSnapshot& state, std::filesystem::path path) : state_(state), path_(std::move(path)) {
    if (!path_.empty()) {
        std::error_code error;
        if (std::filesystem::exists(path_, error) || error) {
            if (!error && load()) return;
            path_.clear();   // Never replace an unreadable or newer history with this session's empty one.
            state_.phase = "error";
            state_.status = message("Cannot read assistant history; conversations will stay in memory");
        }
    }
    create(false);
}

bool AgentHistory::load() {
    const auto bytes = read_history(path_);
    if (bytes.empty()) return false;
    try {
        std::size_t events = 0;
        auto root = Json::parse(bytes, [&](int depth, Json::parse_event_t, Json&) {
            if (depth > 5 || ++events > max_conversations * max_messages * 10)
                throw std::invalid_argument("Invalid assistant history structure");
            return true;
        });
        if (root.at("version") != 1) return false;
        auto& provider = root.at("provider").get_ref<std::string&>();
        auto& model = root.at("model").get_ref<std::string&>();
        auto& conversations = root.at("conversations");
        if (!valid_agent_id(provider) || !valid_agent_model(model) || !conversations.is_array() ||
                conversations.empty() || conversations.size() > max_conversations) return false;

        std::vector<AgentConversation> tabs;
        std::map<std::string, Messages> stored;
        std::size_t total = 0;
        for (auto& item : conversations) {
            auto& id = item.at("id").get_ref<std::string&>();
            auto& title = item.at("title").get_ref<std::string&>();
            if (!valid_agent_id(id) || title.empty() || title.size() > title_bytes) return false;
            auto [it, added] = stored.try_emplace(id);
            if (!added || !read_messages(item.at("messages"), it->second)) return false;
            const auto count = text_bytes(it->second);
            if (count > conversation_bytes || (total += count) > history_bytes) return false;
            tabs.push_back({std::move(id), std::move(title)});
        }
        state_.provider = std::move(provider);
        state_.model = std::move(model);
        state_.conversations = std::move(tabs);
        state_.conversation = state_.conversations.front().id;
        state_.messages = std::move(stored.extract(state_.conversation).mapped());
        active_bytes_ = text_bytes(state_.messages);
        inactive_ = std::move(stored);
        saved_digest_ = sha256_hex(bytes);
        return true;
    } catch (const Json::exception&) {
        return false;
    } catch (const std::invalid_argument&) {
        return false;
    }
}

void AgentHistory::create(bool branch) {
    std::string title = message("New conversation");
    if (branch) {
        title = agent_line("Branch: " + state_.conversations.front().title, title_bytes);
        inactive_.emplace(state_.conversation, state_.messages);
    } else if (!state_.conversation.empty()) {
        inactive_.emplace(state_.conversation, std::move(state_.messages));
        state_.messages.clear();
        active_bytes_ = 0;
    }
    do {
        state_.conversation = agent_id();
    } while (inactive_.count(state_.conversation));
    state_.conversations.insert(state_.conversations.begin(), AgentConversation{state_.conversation, std::move(title)});
}

void AgentHistory::select(const std::string& id) {
    if (id == state_.conversation) return;
    auto found = inactive_.extract(id);
    if (found.empty()) throw std::invalid_argument("Unknown assistant conversation");
    inactive_.emplace(state_.conversation, std::move(state_.messages));
    state_.messages = std::move(found.mapped());
    active_bytes_ = text_bytes(state_.messages);
    state_.conversation = id;
    auto& tabs = state_.conversations;
    const auto tab = std::find_if(tabs.begin(), tabs.end(), [&](const auto& item) { return item.id == id; });
    std::rotate(tabs.begin(), tab, tab + 1);
}

void AgentHistory::append(AgentMessage message) {
    if (state_.messages.empty() && message.role == "user") {
        state_.conversations.front().title = agent_line(message.text, title_bytes);
    }
    active_bytes_ += message.text.size();
    state_.messages.push_back(std::move(message));
    trim();
}

void AgentHistory::delta(std::string&& text) {
    if (state_.messages.back().role != "assistant") append({"assistant", std::move(text)});
    else {
        state_.messages.back().text.append(text);
        active_bytes_ += text.size();
        trim();
    }
}

void AgentHistory::trim() {
    auto& messages = state_.messages;
    // Keep whole turns so replay never starts halfway through a response or a tool exchange.
    while (messages.size() > max_messages || active_bytes_ > conversation_bytes) {
        auto next = messages.begin();
        do {
            active_bytes_ -= next->text.size();
            ++next;
        } while (next != messages.end() && next->role != "user");
        messages.erase(messages.begin(), next);
    }
}

void AgentHistory::save() {
    auto& tabs = state_.conversations;
    std::size_t used = active_bytes_;
    std::size_t count = 1;
    while (count < tabs.size() && count < max_conversations) {
        used += text_bytes(inactive_.at(tabs[count].id));
        if (used > history_bytes) break;
        ++count;
    }
    while (tabs.size() > count) {
        inactive_.erase(tabs.back().id);
        tabs.pop_back();
    }
    if (path_.empty()) return;

    const auto warn = [&](std::string_view warning) {
        if (state_.status.empty()) state_.status = warning;
        else state_.status.assign(localize(state_.status)).append(" — ").append(localize(warning));
    };
    constexpr auto failure = message("Cannot save assistant history; check the folder and available space");
    std::error_code error;
    if (path_.has_parent_path()) std::filesystem::create_directories(path_.parent_path(), error);
    if (error) return warn(failure);

    const HistoryLock lock(path_);
    if (!lock.acquired()) return warn(message("Cannot lock assistant history; local changes are in memory only"));
    const bool changed = saved_digest_.empty() ? std::filesystem::exists(path_, error) :
        sha256_hex(read_history(path_)) != saved_digest_;
    if (error) return warn(failure);
    if (changed) return warn(message("Assistant history changed outside this session; local changes are in memory only"));

    auto conversations = Json::array();
    for (const auto& tab : tabs) {
        const auto& messages = tab.id == state_.conversation ? state_.messages : inactive_.at(tab.id);
        conversations.push_back({{"id", tab.id}, {"title", tab.title}, {"messages", agent_messages_json(messages)}});
    }
    Json root{{"version", 1}, {"provider", state_.provider}, {"model", state_.model},
        {"conversations", std::move(conversations)}};
    const auto bytes = root.dump(-1, ' ', false, Json::error_handler_t::replace);
    auto digest = sha256_hex(bytes);
    if (digest == saved_digest_) return;
    if (save_file_atomically(path_, bytes)) return warn(failure);
    saved_digest_ = std::move(digest);
}

} // namespace rmlui_visual::detail
