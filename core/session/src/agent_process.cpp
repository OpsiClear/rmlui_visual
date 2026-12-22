#include "agent_process.hpp"

#include <rmlui_visual/locale.hpp>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>
#include <mach-o/dyld.h>
#endif
#endif

namespace rmlui_visual {

extern const char agent_runtime_entry[];

namespace {
namespace fs = std::filesystem;

constexpr std::size_t line_limit = 16 * 1024 * 1024;
constexpr std::size_t queue_limit = 2 * line_limit;
constexpr std::size_t line_count_limit = 4096;
constexpr auto exit_grace = std::chrono::milliseconds(250);

bool regular_file(const fs::path& file) {
    std::error_code error;
    return file.is_absolute() && file.native().find(fs::path::value_type{}) == fs::path::string_type::npos &&
        fs::is_regular_file(file, error);
}

#ifdef _WIN32
std::wstring environment(const wchar_t* name) {
    const auto size = GetEnvironmentVariableW(name, nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    const auto length = GetEnvironmentVariableW(name, value.data(), size);
    if (length >= size) throw std::runtime_error("Assistant environment changed during startup");
    value.resize(length);
    return value;
}

std::wstring_view unquote(std::wstring_view value) {
    while (!value.empty() && (value.front() == L' ' || value.front() == L'\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == L' ' || value.back() == L'\t')) value.remove_suffix(1);
    if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
        return value.substr(1, value.size() - 2);
    return value;
}

fs::path executable_path() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const auto size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (!size) return {};
        if (size < path.size()) {
            path.resize(size);
            return path;
        }
        path.resize(path.size() * 2);
    }
}
#else
std::string_view environment(const char* name) {
    const auto* value = std::getenv(name);
    return value ? value : "";
}

fs::path executable_path() {
    std::error_code error;
#ifdef __APPLE__
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string path(size, '\0');
    if (_NSGetExecutablePath(path.data(), &size)) return {};
    return fs::canonical(path.c_str(), error);
#else
    return fs::read_symlink("/proc/self/exe", error);
#endif
}
#endif

bool executable(const fs::path& path) {
#ifdef _WIN32
    return regular_file(path);
#else
    return regular_file(path) && access(path.c_str(), X_OK) == 0;
#endif
}

fs::path node_executable() {
#ifdef _WIN32
    fs::path name(unquote(environment(L"RMLUI_VISUAL_NODE")));
    if (name.empty()) name = L"node.exe";
    if (!name.has_extension()) name += L".exe";
    if (_wcsicmp(name.extension().c_str(), L".exe") != 0)
        throw std::runtime_error("RMLUI_VISUAL_NODE must specify an executable, not a shell script");
    const auto path = environment(L"PATH");
    std::wstring_view directories(path);
    constexpr auto separator = L';';
#else
    fs::path name(environment("RMLUI_VISUAL_NODE"));
    if (name.empty()) name = "node";
    auto directories = environment("PATH");
    constexpr auto separator = ':';
#endif
    if (name.has_parent_path() || name.has_root_name()) {
        if (executable(name)) return name;
        throw std::runtime_error("RMLUI_VISUAL_NODE must point to an absolute Node.js executable");
    }
    // Neither CreateProcess's default search nor empty/relative PATH entries may select a project file.
    while (!directories.empty()) {
        const auto end = directories.find(separator);
        auto entry = directories.substr(0, end);
#ifdef _WIN32
        entry = unquote(entry);
#endif
        const fs::path directory(entry);
        if (directory.is_absolute()) {
            auto candidate = directory / name;
            if (executable(candidate)) return candidate;
        }
        if (end == directories.npos) break;
        directories.remove_prefix(end + 1);
    }
#ifdef _WIN32
    for (const auto* key : {L"ProgramFiles", L"ProgramFiles(x86)"}) {
        auto candidate = fs::path(environment(key)) / L"nodejs" / name;
        if (executable(candidate)) return candidate;
    }
#else
    for (const auto* directory : {"/opt/homebrew/bin", "/usr/local/bin", "/usr/bin"}) {
        auto candidate = directory / name;
        if (executable(candidate)) return candidate;
    }
#endif
    throw std::runtime_error("Install Node.js 22 or newer or set RMLUI_VISUAL_NODE to its executable");
}

struct Handle {
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { close(); }

#ifdef _WIN32
    HANDLE value = nullptr;
    void close() {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(std::exchange(value, nullptr));
    }
#else
    int value = -1;
    void close() {
        if (value >= 0) ::close(std::exchange(value, -1));
    }
#endif
};

#ifdef _WIN32
void check_windows(BOOL ok, const char* message) {
    if (!ok) throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), message);
}

struct StartupAttributes {
    std::unique_ptr<unsigned char[]> buffer;
    LPPROC_THREAD_ATTRIBUTE_LIST list;

    StartupAttributes() {
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        buffer.reset(new unsigned char[bytes]);
        list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buffer.get());
        check_windows(InitializeProcThreadAttributeList(list, 1, 0, &bytes), "Cannot prepare assistant handles");
    }
    ~StartupAttributes() { DeleteProcThreadAttributeList(list); }
};

struct Child {
    Handle input, output, job, process;

    Child(const fs::path& node, const fs::path& runtime) {
        job.value = CreateJobObjectW(nullptr, nullptr);
        check_windows(job.value != nullptr, "Cannot create assistant process group");
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        check_windows(SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)),
            "Cannot configure assistant process group");

        Handle reader, writer, errors;
        check_windows(CreatePipe(&reader.value, &input.value, nullptr, 0) &&
            CreatePipe(&output.value, &writer.value, nullptr, 0), "Cannot create assistant pipes");
        errors.value = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        check_windows(errors.value != INVALID_HANDLE_VALUE, "Cannot redirect assistant errors");
        HANDLE inherited[] = {reader.value, writer.value, errors.value};
        StartupAttributes attributes;
        for (auto handle : inherited)
            check_windows(SetHandleInformation(handle, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT),
                "Cannot pass assistant handles");
        check_windows(UpdateProcThreadAttribute(attributes.list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            inherited, sizeof(inherited), nullptr, nullptr), "Cannot restrict assistant handles");
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = reader.value;
        startup.StartupInfo.hStdOutput = writer.value;
        startup.StartupInfo.hStdError = errors.value;
        startup.lpAttributeList = attributes.list;

        auto command = L"\"" + node.native() + L"\" \"" + runtime.native() + L"\"";
        PROCESS_INFORMATION info{};
        // The child must not spawn providers before the job owns its whole process tree.
        check_windows(CreateProcessW(node.c_str(), command.data(), nullptr, nullptr, TRUE,
            EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr,
            &startup.StartupInfo, &info), "Cannot start the assistant with Node.js");
        process.value = info.hProcess;
        Handle thread;
        thread.value = info.hThread;
        if (!AssignProcessToJobObject(job.value, process.value) || ResumeThread(thread.value) == DWORD(-1)) {
            const auto error = GetLastError();
            TerminateProcess(process.value, 1);
            WaitForSingleObject(process.value, 1000);
            throw std::system_error(static_cast<int>(error), std::system_category(), "Cannot start assistant process group");
        }
    }

    std::size_t read(char* data, std::size_t size) {
        DWORD count = 0;
        return ReadFile(output.value, data, static_cast<DWORD>(size), &count, nullptr) ? count : 0;
    }
    std::size_t write(std::string_view text) {
        DWORD count = 0;
        return WriteFile(input.value, text.data(), static_cast<DWORD>(text.size()), &count, nullptr) ? count : 0;
    }
    void terminate() {
        WaitForSingleObject(process.value, static_cast<DWORD>(exit_grace.count()));
        TerminateJobObject(job.value, 1);
        job.close();
        WaitForSingleObject(process.value, 1000);
    }
    void cancel_io() {
        if (input.value) CancelIoEx(input.value, nullptr);
        CancelIoEx(output.value, nullptr);
    }
};
#else
void check_posix(int error, const char* message) {
    if (error) throw std::system_error(error, std::generic_category(), message);
}

void socket_pair(Handle& parent, Handle& child) {
    int pair[2];
    int type = SOCK_STREAM;
#ifdef SOCK_CLOEXEC
    type |= SOCK_CLOEXEC;
#endif
    if (socketpair(AF_UNIX, type, 0, pair)) check_posix(errno, "Cannot create assistant pipes");
    parent.value = pair[0];
    child.value = pair[1];
#ifndef SOCK_CLOEXEC
    if (fcntl(parent.value, F_SETFD, FD_CLOEXEC) < 0 || fcntl(child.value, F_SETFD, FD_CLOEXEC) < 0)
        check_posix(errno, "Cannot restrict assistant pipes");
#endif
    // GUI hosts may not have opened the three standard descriptors.
    if (child.value <= STDERR_FILENO) {
        const int fd = fcntl(child.value, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
        if (fd < 0) check_posix(errno, "Cannot duplicate assistant pipe");
        child.close();
        child.value = fd;
    }
}

struct SpawnOptions {
    posix_spawn_file_actions_t io;
    posix_spawnattr_t attributes;

    SpawnOptions() {
        check_posix(posix_spawn_file_actions_init(&io), "Cannot prepare assistant pipes");
        const int error = posix_spawnattr_init(&attributes);
        if (error) {
            posix_spawn_file_actions_destroy(&io);
            check_posix(error, "Cannot prepare assistant process group");
        }
    }
    ~SpawnOptions() {
        posix_spawnattr_destroy(&attributes);
        posix_spawn_file_actions_destroy(&io);
    }
};

struct Child {
    Handle input, output;
    pid_t pid = -1;

    Child(const fs::path& node, const fs::path& runtime) {
        Handle reader, writer;
        socket_pair(input, reader);
        socket_pair(output, writer);
#ifndef MSG_NOSIGNAL
        const int enabled = 1;
        if (setsockopt(input.value, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)))
            check_posix(errno, "Cannot suppress assistant pipe signals");
#endif
        SpawnOptions options;
        check_posix(posix_spawn_file_actions_adddup2(&options.io, reader.value, STDIN_FILENO),
            "Cannot redirect assistant input");
        check_posix(posix_spawn_file_actions_adddup2(&options.io, writer.value, STDOUT_FILENO),
            "Cannot redirect assistant output");
        check_posix(posix_spawn_file_actions_addopen(&options.io, STDERR_FILENO, "/dev/null", O_WRONLY, 0),
            "Cannot redirect assistant errors");
        short flags = POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK;
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
        flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#elif defined(__GLIBC__) && defined(__USE_GNU)
#if __GLIBC_PREREQ(2, 34)
        check_posix(posix_spawn_file_actions_addclosefrom_np(&options.io, 3), "Cannot restrict assistant handles");
#endif
#endif
        sigset_t mask;
        sigemptyset(&mask);
        check_posix(posix_spawnattr_setsigmask(&options.attributes, &mask), "Cannot set assistant signal mask");
        check_posix(posix_spawnattr_setpgroup(&options.attributes, 0), "Cannot set assistant process group");
        check_posix(posix_spawnattr_setflags(&options.attributes, flags), "Cannot set assistant process flags");
        char* args[] = {const_cast<char*>(node.c_str()), const_cast<char*>(runtime.c_str()), nullptr};
#ifdef __APPLE__
        auto env = *_NSGetEnviron();
#else
        auto env = environ;
#endif
        check_posix(posix_spawn(&pid, node.c_str(), &options.io, &options.attributes, args, env),
            "Cannot start the assistant with Node.js");
    }

    std::size_t read(char* data, std::size_t size) {
        ssize_t count;
        do count = recv(output.value, data, size, 0); while (count < 0 && errno == EINTR);
        return count > 0 ? static_cast<std::size_t>(count) : 0;
    }
    std::size_t write(std::string_view text) {
        // Never change the embedding application's SIGPIPE disposition.
#ifdef MSG_NOSIGNAL
        constexpr int flags = MSG_NOSIGNAL;
#else
        constexpr int flags = 0;
#endif
        ssize_t count;
        do count = ::send(input.value, text.data(), text.size(), flags); while (count < 0 && errno == EINTR);
        return count > 0 ? static_cast<std::size_t>(count) : 0;
    }
    void terminate() {
        const auto deadline = std::chrono::steady_clock::now() + exit_grace;
        // Retain the leader until the group is gone so its ID cannot be reused between wait and kill.
        while (std::chrono::steady_clock::now() < deadline) {
            siginfo_t status{};
            if (waitid(P_PID, pid, &status, WEXITED | WNOHANG | WNOWAIT) < 0) {
                if (errno == ECHILD) return;
                if (errno == EINTR) continue;
                break;
            }
            if (status.si_pid) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        kill(-pid, SIGKILL);
        while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
    }
    void cancel_io() {
        if (input.value >= 0) shutdown(input.value, SHUT_RDWR);
        shutdown(output.value, SHUT_RDWR);
    }
};
#endif

}

std::filesystem::path default_agent_runtime() {
#ifdef _WIN32
    const fs::path configured(unquote(environment(L"RMLUI_VISUAL_AGENT_RUNTIME")));
#else
    const fs::path configured(environment("RMLUI_VISUAL_AGENT_RUNTIME"));
#endif
    if (!configured.empty()) {
        if (!regular_file(configured))
            throw std::runtime_error("RMLUI_VISUAL_AGENT_RUNTIME must be the absolute path to main.mjs");
        return configured;
    }
    const auto executable = executable_path();
    if (executable.is_absolute()) {
        auto installed = executable.parent_path().parent_path() / "share/rmlui_visual/agent/main.mjs";
        if (regular_file(installed)) return installed;
    }
    for (const auto* location : {agent_runtime_entry, RMLUI_VISUAL_AGENT_INSTALL}) {
        auto path = fs::u8path(location);
        if (regular_file(path)) return path;
    }
    throw std::runtime_error("Cannot find the assistant runtime. Set RMLUI_VISUAL_AGENT_RUNTIME to main.mjs");
}

struct AgentProcess::Run {
    const std::function<void()>& wake;
    std::thread reader, writer;
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<std::string> outgoing;
    std::vector<std::string> incoming;
    std::size_t outgoing_bytes = 0, incoming_bytes = 0;
    const char* error = nullptr;
    bool stopping = false;
    Child child;

    Run(const fs::path& runtime, const std::function<void()>& wake) : wake(wake), child(node_executable(), runtime) {}
    ~Run() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        ready.notify_one();
        child.terminate();
        {
            std::lock_guard lock(mutex);
            child.cancel_io();
        }
        if (writer.joinable()) writer.join();
        if (reader.joinable()) reader.join();
    }

    void fail(const char* message) {
        {
            std::lock_guard lock(mutex);
            if (stopping || error) return;
            error = message;
        }
        ready.notify_one();
        if (wake) wake();
    }

    bool write(std::string_view text) {
        while (!text.empty()) {
            const auto count = child.write(text);
            if (!count) return false;
            text.remove_prefix(count);
        }
        return true;
    }

    void transmit() {
        for (;;) {
            std::unique_lock lock(mutex);
            ready.wait(lock, [&] { return stopping || error || !outgoing.empty(); });
            if (stopping || error) break;
            auto line = std::move(outgoing.front());
            outgoing.pop_front();
            outgoing_bytes -= line.size();
            lock.unlock();
            if (!write(line) || !write("\n")) {
                fail(message("Cannot write to the assistant runtime"));
                break;
            }
        }
        std::lock_guard lock(mutex);
        child.input.close();
    }

    bool publish(std::string& line) {
        std::unique_lock lock(mutex);
        if (stopping || error) return false;
        if (incoming.size() >= line_count_limit || incoming_bytes + line.size() > queue_limit) {
            lock.unlock();
            fail(message("Assistant output queue is full"));
            return false;
        }
        const bool notify = incoming.empty();
        incoming_bytes += line.size();
        incoming.push_back(std::move(line));
        lock.unlock();
        if (notify && wake) wake();
        return true;
    }

    void receive() {
        std::string line;
        char data[16384];
        while (const auto count = child.read(data, sizeof(data))) {
            std::string_view chunk(data, count);
            while (!chunk.empty()) {
                const auto end = chunk.find('\n');
                const auto part = chunk.substr(0, end);
                if (line.size() + part.size() > line_limit + 1) return fail(message("Assistant output exceeds 16 MiB"));
                line.append(part);
                if (line.size() > line_limit && line.back() != '\r') return fail(message("Assistant output exceeds 16 MiB"));
                if (end == chunk.npos) break;
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!publish(line)) return;
                line.clear();
                chunk.remove_prefix(end + 1);
            }
        }
        fail(line.empty() ? message("Assistant runtime exited unexpectedly. Check Node.js 22 or newer is installed") :
            message("Assistant runtime closed with an incomplete response"));
    }
};

AgentProcess::AgentProcess(std::function<void()> wake) : wake_(std::move(wake)) {}
AgentProcess::~AgentProcess() = default;

void AgentProcess::start(const fs::path& runtime) {
    if (run_) {
        std::lock_guard lock(run_->mutex);
        if (run_->error) throw std::runtime_error(run_->error);
        return;
    }
    if (!runtime.empty() && !regular_file(runtime))
        throw std::runtime_error("Assistant runtime must be an absolute path to main.mjs");
    auto run = runtime.empty() ? std::make_unique<Run>(default_agent_runtime(), wake_) :
        std::make_unique<Run>(runtime, wake_);
    run->writer = std::thread(&Run::transmit, run.get());
    run->reader = std::thread(&Run::receive, run.get());
    run_ = std::move(run);
}

void AgentProcess::send(std::string line) {
    if (!run_) throw std::runtime_error("Assistant runtime is not running");
    if (line.size() > line_limit) throw std::runtime_error("Assistant request exceeds 16 MiB");
    if (line.empty() || line.find('\r') != line.npos || line.find('\n') != line.npos)
        throw std::runtime_error("Assistant request must be one JSON line");
    {
        std::lock_guard lock(run_->mutex);
        if (run_->error) throw std::runtime_error(run_->error);
        if (run_->outgoing.size() >= line_count_limit || run_->outgoing_bytes + line.size() > queue_limit)
            throw std::runtime_error("Assistant input queue is full");
        run_->outgoing.push_back(std::move(line));
        run_->outgoing_bytes += run_->outgoing.back().size();
    }
    run_->ready.notify_one();
}

std::vector<std::string> AgentProcess::drain() {
    if (!run_) return {};
    std::vector<std::string> lines;
    const char* error;
    {
        std::lock_guard lock(run_->mutex);
        lines.swap(run_->incoming);
        run_->incoming_bytes = 0;
        error = run_->error;
    }
    if (error) {
        if (lines.empty()) {
            stop();
            throw std::runtime_error(error);
        }
        // Deliver complete events first, even if EOF and the last event shared one wake.
        if (wake_) wake_();
    }
    return lines;
}

void AgentProcess::stop() { run_.reset(); }

}
