#include "extension_store.hpp"

#include <rmlui_visual/locale.hpp>

#include <chrono>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <thread>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace rmlui_visual::detail {
namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
constexpr std::chrono::milliseconds save_patience{250};

// Sleeps before another try, or returns false after the deadline.
bool try_again(Clock::time_point deadline) {
    if (Clock::now() >= deadline) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return true;
}

class DirectoryLock {
#ifdef _WIN32
    HANDLE handle_;
#else
    int fd_;
#endif
public:
    // Another window may hold the lock while it saves. Waits up to `patience` for it.
    explicit DirectoryLock(const fs::path& path, std::chrono::milliseconds patience = {}) {
        const auto status = fs::symlink_status(path);
        if (fs::exists(status) && !fs::is_regular_file(status)) throw std::runtime_error("Expected a regular lock file");
        const auto deadline = Clock::now() + patience;
#ifdef _WIN32
        for (;;) {
            handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                FILE_ATTRIBUTE_NORMAL, nullptr);
            if (handle_ != INVALID_HANDLE_VALUE) break;
            const auto error = GetLastError();
            if (error != ERROR_SHARING_VIOLATION || !try_again(deadline))
                throw std::system_error(static_cast<int>(error), std::system_category(), "Cannot acquire the write lock");
        }
#else
        fd_ = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd_ == -1) throw std::system_error(errno, std::generic_category(), "Cannot open the write lock");
        while (flock(fd_, LOCK_EX | LOCK_NB) != 0) {
            const auto error = errno;
            if (error == EINTR || (error == EWOULDBLOCK && try_again(deadline))) continue;
            close(fd_);
            throw std::system_error(error, std::generic_category(), "Cannot acquire the write lock");
        }
#endif
    }

    DirectoryLock(const DirectoryLock&) = delete;
    ~DirectoryLock() {
#ifdef _WIN32
        CloseHandle(handle_);
#else
        close(fd_);
#endif
    }
};

// The caller's lock makes the pending name its own, so a file left there by a crash can be overwritten.
void replace_locked(const fs::path& path, const fs::path& pending, std::string_view bytes, const char* failure) {
    const auto status = fs::symlink_status(pending);
    if (fs::exists(status) && !fs::is_regular_file(status)) throw std::runtime_error(failure);
    try {
        std::ofstream output(pending, std::ios::binary | std::ios::trunc);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        output.close();
        if (!output) throw std::runtime_error(failure);
#ifdef _WIN32
        // Windows refuses while a virus scanner or another window reads the file.
        const auto deadline = Clock::now() + save_patience;
        std::error_code refused;
        do fs::rename(pending, path, refused);
        while (refused == std::errc::permission_denied && try_again(deadline));
        if (refused) throw fs::filesystem_error(failure, path, refused);
#else
        fs::rename(pending, path);
#endif
    } catch (...) {
        std::error_code error;
        fs::remove(pending, error);
        throw;
    }
}

}

std::string read_preferences(const fs::path& path, std::size_t max_bytes) {
    if (!fs::is_regular_file(fs::symlink_status(path)))
        throw std::runtime_error(message("Choose a regular preferences file"));
    const auto size = fs::file_size(path);
    if (size > max_bytes) throw std::length_error(message("Preferences exceed 1 MiB"));
    std::ifstream stream(path, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!stream.read(bytes.data(), static_cast<std::streamsize>(size)) || stream.peek() != std::char_traits<char>::eof() ||
        stream.bad()) throw std::runtime_error(message("Cannot read the preferences file"));
    return bytes;
}

void update_preferences(const fs::path& path, std::size_t max_bytes,
        const std::function<std::string(const std::optional<std::string>& current)>& edit) {
    if (path.has_parent_path()) fs::create_directories(path.parent_path());
    const DirectoryLock lock(fs::path(path) += ".rvis-lock", save_patience);
    std::optional<std::string> current;
    if (fs::exists(fs::symlink_status(path))) current = read_preferences(path, max_bytes);
    const auto bytes = edit(current);
    if (current == bytes) return;
    if (bytes.size() > max_bytes) throw std::length_error(message("Preferences exceed 1 MiB"));
    replace_locked(path, fs::path(path) += ".rvis-pending", bytes, message("Cannot write the preferences file"));
}

void replace_preferences(const fs::path& path, std::string_view expected, std::string_view bytes, std::size_t max_bytes) {
    if (expected.empty() && fs::exists(fs::symlink_status(path)))
        throw std::runtime_error(message("File already exists. Choose a new file for export."));
    const DirectoryLock lock(fs::path(path) += ".rvis-lock");
    // Never truncate a pre-existing sibling. The staging directory belongs
    // exclusively to this write, even in a folder managed by another app.
    const auto staging = fs::path(path) += ".rvis-pending";
    if (!fs::create_directory(staging))
        throw std::runtime_error(message("Cannot reserve a temporary preferences file"));
    const auto pending = staging / "preferences";
    std::error_code cleanup;
    try {
        std::ofstream output(pending, std::ios::binary);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        output.close();
        if (!output) throw std::runtime_error(message("Cannot write the preferences file"));
        if (expected.empty()) {
#ifdef _WIN32
            if (!MoveFileExW(pending.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH))
                throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Cannot create preferences");
#else
            fs::create_hard_link(pending, path);
            fs::remove(pending, cleanup);
#endif
        } else {
            if (read_preferences(path, max_bytes) != expected)
                throw std::runtime_error(message("The sync file changed. Use Sync Now before saving again."));
            fs::rename(pending, path);
        }
    } catch (...) {
        fs::remove(pending, cleanup);
        fs::remove(staging, cleanup);
        throw;
    }
    fs::remove(staging, cleanup);
}

std::string read_extension_file(const fs::path& path, std::size_t limit) {
    if (!fs::is_regular_file(fs::symlink_status(path))) throw std::runtime_error("Expected a regular extension file");
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("Cannot read the extension file");
    std::string bytes(limit + 1, '\0');
    stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (stream.bad()) throw std::runtime_error("Cannot read the extension file");
    bytes.resize(static_cast<std::size_t>(stream.gcount()));
    if (bytes.size() > limit) throw std::runtime_error("The extension file exceeds its size limit");
    return bytes;
}

fs::path extension_record_directory(const fs::path& root) {
    auto path = root / ".packages";
    const auto status = fs::symlink_status(path);
    if (fs::exists(status) && !fs::is_directory(status))
        throw std::runtime_error("Expected a directory for managed UI extensions");
    return path;
}

std::optional<std::string> read_extension_record(const fs::path& path) {
    if (!fs::exists(fs::symlink_status(path))) return {};
    return read_extension_file(path, record_limit);
}

void replace_extension_record(const fs::path& path, const std::optional<std::string>& expected, std::string_view bytes) {
    const auto directory = path.parent_path();
    fs::create_directories(directory);
    if (!fs::is_directory(fs::symlink_status(directory)))
        throw std::runtime_error("Expected a directory for managed UI extensions");
    const DirectoryLock lock(directory / ".lock");
    if (read_extension_record(path) != expected)
        throw std::runtime_error(message("This extension changed in another workbench. Reopen before updating it."));
    replace_locked(path, directory / ".pending", bytes, message("Cannot write the extension package"));
}

}
