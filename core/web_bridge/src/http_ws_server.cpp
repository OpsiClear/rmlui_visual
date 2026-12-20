#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "http_ws_server.hpp"
#include "sha1_base64.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>

namespace rmlui_visual::web_bridge_detail {
namespace {

#ifdef _WIN32
using Socket = SOCKET;
using WakeHandle = SOCKET;
using AddressSize = int;
using PollFd = WSAPOLLFD;
constexpr Socket invalid_socket = INVALID_SOCKET;
constexpr WakeHandle invalid_wake = INVALID_SOCKET;
void close_socket(Socket socket) { closesocket(socket); }
bool nonblocking(Socket socket) {
    u_long enabled = 1;
    return ioctlsocket(socket, FIONBIO, &enabled) == 0;
}
bool create_wake_channel(WakeHandle& read_end, WakeHandle& write_end) {
    read_end = invalid_wake;
    write_end = invalid_wake;
    const Socket tmp = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (tmp == invalid_socket) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(tmp, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 || listen(tmp, 1) != 0) {
        close_socket(tmp);
        return false;
    }
    int len = sizeof(addr);
    if (getsockname(tmp, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
        close_socket(tmp);
        return false;
    }
    const Socket writer = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (writer == invalid_socket) {
        close_socket(tmp);
        return false;
    }
    if (connect(writer, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        close_socket(writer);
        close_socket(tmp);
        return false;
    }
    const Socket reader = accept(tmp, nullptr, nullptr);
    close_socket(tmp);
    if (reader == invalid_socket || !nonblocking(reader) || !nonblocking(writer)) {
        if (reader != invalid_socket) close_socket(reader);
        close_socket(writer);
        return false;
    }
    read_end = reader;
    write_end = writer;
    return true;
}
void close_wake_channel(WakeHandle& read_end, WakeHandle& write_end) {
    if (read_end != invalid_wake) {
        close_socket(read_end);
        read_end = invalid_wake;
    }
    if (write_end != invalid_wake) {
        close_socket(write_end);
        write_end = invalid_wake;
    }
}
void signal_wake(WakeHandle write_end) {
    if (write_end == invalid_wake) return;
    const char byte = 1;
    (void)send(write_end, &byte, 1, 0);
}
void drain_wake(WakeHandle read_end) {
    if (read_end == invalid_wake) return;
    char buf[64];
    while (recv(read_end, buf, sizeof(buf), 0) > 0) {}
}
bool try_again() {
    const int error = WSAGetLastError();
    return error == WSAEWOULDBLOCK || error == WSAEINTR;
}
int wait_sockets(std::vector<PollFd>& sockets) {
    return WSAPoll(sockets.data(), static_cast<ULONG>(sockets.size()), 10);
}
constexpr int send_flags = 0;
#else
using Socket = int;
using WakeHandle = int;
using AddressSize = socklen_t;
using PollFd = pollfd;
constexpr Socket invalid_socket = -1;
constexpr WakeHandle invalid_wake = -1;
void close_socket(Socket socket) { close(socket); }
bool set_nonblocking_fd(int fd) {
    const int flags = fcntl(fd, F_GETFL);
    return flags != -1 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) != -1;
}
bool nonblocking(Socket socket) {
    if (!set_nonblocking_fd(socket)) return false;
#ifdef SO_NOSIGPIPE
    int enabled = 1;
    return setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) == 0;
#else
    return true;
#endif
}
bool create_wake_channel(WakeHandle& read_end, WakeHandle& write_end) {
    int fds[2]{-1, -1};
    if (pipe(fds) != 0) return false;
    if (!set_nonblocking_fd(fds[0]) || !set_nonblocking_fd(fds[1])) {
        close(fds[0]);
        close(fds[1]);
        return false;
    }
    read_end = fds[0];
    write_end = fds[1];
    return true;
}
void close_wake_channel(WakeHandle& read_end, WakeHandle& write_end) {
    if (read_end != invalid_wake) {
        close(read_end);
        read_end = invalid_wake;
    }
    if (write_end != invalid_wake) {
        close(write_end);
        write_end = invalid_wake;
    }
}
void signal_wake(WakeHandle write_end) {
    if (write_end == invalid_wake) return;
    const char byte = 1;
    (void)write(write_end, &byte, 1);
}
void drain_wake(WakeHandle read_end) {
    if (read_end == invalid_wake) return;
    char buf[64];
    while (read(read_end, buf, sizeof(buf)) > 0) {}
}
bool try_again() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
int wait_sockets(std::vector<PollFd>& sockets) { return poll(sockets.data(), sockets.size(), 10); }
#ifdef MSG_NOSIGPIPE
constexpr int send_flags = MSG_NOSIGPIPE;
#else
constexpr int send_flags = 0;
#endif
#endif

using Bytes = std::vector<std::uint8_t>;
using Packet = std::shared_ptr<const Bytes>;
using Clock = std::chrono::steady_clock;
constexpr std::size_t max_message = 16 * 1024 * 1024;
constexpr std::size_t max_headers = 16 * 1024;
constexpr std::size_t max_http_body = 64 * 1024 * 1024;
constexpr std::size_t max_total_http_input_bytes = 128 * 1024 * 1024;
constexpr std::size_t max_pending_bytes = 64 * 1024 * 1024;
constexpr std::size_t max_read_per_turn = 256 * 1024;
constexpr std::size_t max_connections = 128;

std::string lower(std::string_view value) {
    std::string result(value);
    for (auto& c : result)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return result;
}

std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t");
    if (first == std::string_view::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t") - first + 1);
}

bool has_token(std::string_view value, std::string_view token) {
    for (;;) {
        const auto comma = value.find(',');
        if (lower(trim(value.substr(0, comma))) == token) return true;
        if (comma == std::string_view::npos) return false;
        value.remove_prefix(comma + 1);
    }
}

bool is_token(std::string_view value) {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            std::string_view("!#$%&'*+-.^_\x60|~").find(c) != std::string_view::npos;
    });
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::optional<std::string> decode_path(std::string_view path) {
    if (path.empty() || path.front() != '/') return {};
    std::string decoded;
    for (std::size_t i = 0; i < path.size(); ++i) {
        auto c = static_cast<unsigned char>(path[i]);
        if (c == '%') {
            if (i + 2 >= path.size()) return {};
            const int high = hex_digit(path[i + 1]), low = hex_digit(path[i + 2]);
            if (high < 0 || low < 0) return {};
            c = static_cast<unsigned char>((high << 4) | low);
            i += 2;
        }
        if (c < 32 || c == 127 || c == '\\' || c == ':') return {};
        decoded += static_cast<char>(c);
    }
    return decoded;
}

std::optional<std::string> decode_percent(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%') {
            if (i + 2 >= text.size()) return {};
            const int high = hex_digit(text[i + 1]), low = hex_digit(text[i + 2]);
            if (high < 0 || low < 0) return {};
            out += static_cast<char>((high << 4) | low);
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

std::optional<std::string> query_param(std::string_view query, std::string_view key) {
    while (!query.empty()) {
        const auto amp = query.find('&');
        const auto part = query.substr(0, amp);
        const auto eq = part.find('=');
        const auto name = eq == std::string_view::npos ? part : part.substr(0, eq);
        if (name == key) {
            const auto raw = eq == std::string_view::npos ? std::string_view() : part.substr(eq + 1);
            return decode_percent(raw);
        }
        if (amp == std::string_view::npos) break;
        query.remove_prefix(amp + 1);
    }
    return {};
}

bool constant_time_equal(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    return diff == 0;
}

bool authorize(const HttpWsServer::Config& config, const std::map<std::string, std::string, std::less<>>& headers,
        std::string_view query) {
    if (config.auth_token.empty()) return true;
    const auto auth = headers.find("authorization");
    if (auth != headers.end()) {
        const std::string_view value = trim(auth->second);
        constexpr std::string_view bearer = "bearer ";
        if (value.size() > bearer.size() && lower(value.substr(0, bearer.size())) == bearer) {
            if (constant_time_equal(trim(value.substr(bearer.size())), config.auth_token)) return true;
        }
    }
    if (const auto token = query_param(query, "token")) {
        if (constant_time_equal(*token, config.auth_token)) return true;
    }
    return false;
}

std::optional<std::size_t> parse_content_length(std::string_view value) {
    const auto trimmed = trim(value);
    if (trimmed.empty()) return {};
    std::size_t result = 0;
    const auto parsed = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), result);
    if (parsed.ec != std::errc() || parsed.ptr != trimmed.data() + trimmed.size()) return {};
    return result;
}

bool has_crlf(std::string_view value) {
    return value.find('\r') != std::string_view::npos || value.find('\n') != std::string_view::npos;
}

bool is_loopback_host(std::string_view host) {
    auto clean = trim(host);
    if (clean.size() >= 2 && clean.front() == '[' && clean.back() == ']') {
        clean = clean.substr(1, clean.size() - 2);
    }
    const auto low = lower(clean);
    return low == "localhost" || low == "127.0.0.1" || low == "::1" ||
        (low.size() > 4 && low.compare(0, 4, "127.") == 0);
}

bool parse_authority(std::string_view authority, std::string& host, std::string& port, std::string_view default_port) {
    authority = trim(authority);
    if (authority.empty() || authority.find('@') != std::string_view::npos) return false;
    if (authority.front() == '[') {
        const auto close = authority.find(']');
        if (close == std::string_view::npos || close == 1) return false;
        host = lower(authority.substr(1, close - 1));
        const auto rest = authority.substr(close + 1);
        if (rest.empty()) {
            port = std::string(default_port);
            return true;
        }
        if (rest.front() != ':' || rest.size() == 1) return false;
        port = std::string(rest.substr(1));
        return true;
    }
    const auto colon = authority.rfind(':');
    if (colon != std::string_view::npos) {
        if (colon == 0 || colon + 1 >= authority.size()) return false;
        host = lower(authority.substr(0, colon));
        port = std::string(authority.substr(colon + 1));
        return true;
    }
    host = lower(authority);
    port = std::string(default_port);
    return !host.empty();
}

bool is_same_origin(std::string_view origin, std::string_view host_header, bool loopback_listener) {
    if (origin.empty() || host_header.empty() || has_crlf(origin)) return false;
    std::string_view default_port;
    std::string_view rest;
    if (origin.size() > 7 && lower(origin.substr(0, 7)) == "http://") {
        default_port = "80";
        rest = origin.substr(7);
    } else if (origin.size() > 8 && lower(origin.substr(0, 8)) == "https://") {
        default_port = "443";
        rest = origin.substr(8);
    } else {
        return false;
    }
    if (rest.find_first_of("/?#\\") != std::string_view::npos) return false;
    std::string o_host, o_port, h_host, h_port;
    if (!parse_authority(rest, o_host, o_port, default_port) ||
        !parse_authority(host_header, h_host, h_port, default_port)) {
        return false;
    }
    if (o_port != h_port) return false;
    if (o_host == h_host) return true;
    return loopback_listener && is_loopback_host(o_host) && is_loopback_host(h_host);
}

std::string cors_origin_header(const HttpWsServer::Config& config,
        const std::map<std::string, std::string, std::less<>>& headers) {
    if (config.auth_token.empty()) return "Access-Control-Allow-Origin: *\r\n";
    const auto origin_it = headers.find("origin");
    if (origin_it == headers.end()) return {};
    const auto host_it = headers.find("host");
    const std::string_view host = host_it == headers.end() ? std::string_view() : std::string_view(host_it->second);
    if (!is_same_origin(origin_it->second, host, is_loopback_host(config.host))) return {};
    return "Access-Control-Allow-Origin: " + origin_it->second + "\r\nVary: Origin\r\n";
}

const char* mime_type(const std::filesystem::path& path) {
    static const std::map<std::string_view, const char*> types{
        {".html", "text/html; charset=utf-8"}, {".js", "text/javascript"}, {".mjs", "text/javascript"},
        {".css", "text/css"}, {".json", "application/json"}, {".woff2", "font/woff2"}, {".ttf", "font/ttf"},
        {".otf", "font/otf"}, {".txt", "text/plain; charset=utf-8"},
        {".svg", "image/svg+xml"}, {".png", "image/png"}, {".wasm", "application/wasm"}, {".ico", "image/x-icon"},
    };
    const auto found = types.find(lower(path.extension().u8string()));
    return found == types.end() ? "application/octet-stream" : found->second;
}

Packet frame(std::uint8_t opcode, const Bytes& payload) {
    auto result = std::make_shared<Bytes>();
    result->reserve(payload.size() + 10);
    result->push_back(0x80 | opcode);
    const std::uint64_t size = payload.size();
    if (size <= 125) {
        result->push_back(static_cast<std::uint8_t>(size));
    } else {
        const bool wide = size > 65535;
        result->push_back(wide ? 127 : 126);
        for (int shift = wide ? 56 : 8; shift >= 0; shift -= 8)
            result->push_back(static_cast<std::uint8_t>(size >> shift));
    }
    result->insert(result->end(), payload.begin(), payload.end());
    return result;
}

struct Client {
    Socket socket;
    std::uint64_t id;
    Bytes input, fragments;
    int fragmented_opcode = 0;
    std::deque<Packet> output;
    std::size_t offset = 0, queued = 0;
    std::ifstream file;
    std::uintmax_t file_remaining = 0;
    std::function<std::vector<std::uint8_t>()> stream_next;
    bool upgraded = false, closing = false, dead = false, read_closed = false, keep_alive = false, pending_http = false;
    std::optional<std::size_t> expected_http_bytes;
    std::size_t header_scanned = 0;
    std::size_t http_input_counted = 0;
    std::optional<Clock::time_point> request_deadline;
    Clock::time_point deadline = Clock::now() + std::chrono::seconds(15);
    Clock::time_point last_rx = Clock::now();
    Clock::time_point last_ping = Clock::now();

    Client(Socket socket, std::uint64_t id) : socket(socket), id(id) {}
    ~Client() { close_socket(socket); }

    bool has_output() const { return !output.empty() || file_remaining != 0 || static_cast<bool>(stream_next); }
    void enqueue(Packet packet) {
        if (packet->size() > max_pending_bytes - queued) {
            if (upgraded && !closing && !dead) {
                while (output.size() > (offset > 0 ? 1u : 0u)) {
                    queued -= output.back()->size();
                    output.pop_back();
                }
                auto close_pkt = frame(8, {0x03, 0xf0});
                if (close_pkt->size() <= max_pending_bytes - queued) {
                    queued += close_pkt->size();
                    output.push_back(std::move(close_pkt));
                    finish();
                    return;
                }
            }
            dead = true;
            return;
        }
        queued += packet->size();
        output.push_back(std::move(packet));
    }
    void finish() {
        closing = true;
        deadline = Clock::now() + std::chrono::seconds(15);
    }
    void consume_input(std::size_t count) {
        input.erase(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(count));
        expected_http_bytes.reset();
        header_scanned = 0;
        if (input.empty()) {
            request_deadline.reset();
            if (input.capacity() > 64 * 1024) Bytes{}.swap(input);
        } else {
            request_deadline = Clock::now() + std::chrono::seconds(30);
        }
    }
    void respond(std::string_view status, const char* content_type = "text/plain", std::string_view body = {},
            std::string_view extra_headers = {}, std::optional<std::uintmax_t> explicit_length = std::nullopt,
            bool persist = false) {
        const auto length = explicit_length ? *explicit_length : (file_remaining ? file_remaining : body.size());
        keep_alive = persist;
        std::string response = "HTTP/1.1 " + std::string(status) + "\r\nConnection: " +
            (persist ? "keep-alive" : "close") + "\r\nContent-Type: " +
            content_type + "\r\nContent-Length: " + std::to_string(length) + "\r\n";
        response += extra_headers;
        response += "\r\n";
        response += body;
        enqueue(std::make_shared<Bytes>(response.begin(), response.end()));
        if (persist) deadline = Clock::now() + std::chrono::seconds(15);
        else finish();
    }
    void respond_no_body(std::string_view status, std::string_view extra_headers = {}, bool persist = false) {
        keep_alive = persist;
        std::string response = "HTTP/1.1 " + std::string(status) + "\r\nConnection: " +
            (persist ? "keep-alive" : "close") + "\r\n";
        response += extra_headers;
        response += "\r\n";
        enqueue(std::make_shared<Bytes>(response.begin(), response.end()));
        if (persist) deadline = Clock::now() + std::chrono::seconds(15);
        else finish();
    }
    void respond_custom(const WebHttpResponse& res, bool head_only, std::string_view default_cors, bool persist = false) {
        const std::string status_line = std::to_string(res.status) + " " +
            (res.status_text.empty() ? std::string("OK") : res.status_text);
        keep_alive = persist;
        std::string head = "HTTP/1.1 " + status_line + "\r\nConnection: " +
            (persist ? "keep-alive" : "close") + "\r\n";
        if (!res.content_type.empty() && !has_crlf(res.content_type))
            head += "Content-Type: " + res.content_type + "\r\n";
        bool has_cors = false;
        bool has_exposed_headers = false;
        bool has_content_length = false;
        for (const auto& [name, val] : res.headers) {
            if (has_crlf(name) || has_crlf(val)) continue;
            const auto key = lower(name);
            if (key == "access-control-allow-origin") has_cors = true;
            if (key == "access-control-expose-headers") has_exposed_headers = true;
            if (key == "content-length") has_content_length = true;
            head += name + ": " + val + "\r\n";
        }
        if (!has_cors) head += default_cors;
        if (!has_exposed_headers) {
            head += "Access-Control-Expose-Headers: ETag, X-Tile-Width, X-Tile-Height, X-Tile-Format, "
                "X-Tile-Revision, X-Tile-Stride-Bytes\r\n";
        }

        if (res.stream_next && !head_only) {
            head += "Transfer-Encoding: chunked\r\n\r\n";
            enqueue(std::make_shared<Bytes>(head.begin(), head.end()));
            stream_next = res.stream_next;
            deadline = Clock::now() + std::chrono::seconds(15);
            return;
        }
        if (!res.stream_next && !has_content_length && res.status != 204 && res.status != 304)
            head += "Content-Length: " + std::to_string(res.body.size()) + "\r\n";
        head += "\r\n";
        auto packet = std::make_shared<Bytes>(head.begin(), head.end());
        if (!head_only && !res.body.empty()) packet->insert(packet->end(), res.body.begin(), res.body.end());
        enqueue(std::move(packet));
        if (persist) deadline = Clock::now() + std::chrono::seconds(15);
        else finish();
    }
    void close_frame(std::uint16_t code) {
        enqueue(frame(8, {static_cast<std::uint8_t>(code >> 8), static_cast<std::uint8_t>(code)}));
        finish();
    }
};

bool valid_ws_key(std::string_view key) {
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    return key.size() == 24 && key.substr(22) == "==" &&
        key.substr(0, 22).find_first_not_of(alphabet) == std::string_view::npos;
}

std::optional<std::filesystem::path> resolve_static_file(const std::filesystem::path& root, std::string_view path,
        bool& forbidden) {
    forbidden = false;
    std::filesystem::path relative;
    while (!path.empty()) {
        const auto slash = path.find('/');
        const auto segment = path.substr(0, slash);
        if (segment == "..") {
            forbidden = true;
            return {};
        }
#ifdef _WIN32
        // Win32 may strip trailing dots and spaces when opening path components.
        if (!segment.empty() && segment != "." && (segment.back() == '.' || segment.back() == ' ')) {
            forbidden = true;
            return {};
        }
#endif
        if (!segment.empty()) relative /= std::filesystem::u8path(segment);
        if (slash == std::string_view::npos) break;
        path.remove_prefix(slash + 1);
    }
    if (root.empty()) return {};
    if (relative.empty()) relative = "index.html";

    std::error_code error;
    const auto file = std::filesystem::weakly_canonical(root / relative, error);
    if (error) return {};
    const auto prefix = std::mismatch(root.begin(), root.end(), file.begin(), file.end());
    if (prefix.first != root.end()) {
        forbidden = true;
        return {};
    }
    if (!std::filesystem::is_regular_file(file, error)) return {};
    return file;
}

void serve_static(Client& client, const std::filesystem::path& root, std::string_view path, bool head_only,
        bool keep_alive, const std::atomic<bool>& light_color_scheme) {
    bool forbidden = false;
    const auto file = resolve_static_file(root, path, forbidden);
    if (forbidden) return client.respond("403 Forbidden", "text/plain", {}, {}, std::nullopt, keep_alive);
    if (!file) return client.respond("404 Not Found", "text/plain", {}, {}, std::nullopt, keep_alive);

    std::error_code error;
    const auto size = std::filesystem::file_size(*file, error);
    if (error) return client.respond("404 Not Found", "text/plain", {}, {}, std::nullopt, keep_alive);
    const auto ext = lower(file->extension().u8string());
    const bool immutable_asset = path.compare(0, 8, "/assets/") == 0 && ext != ".html" && ext != ".htm";
    std::string extra = "X-Content-Type-Options: nosniff\r\n";
    extra += immutable_asset
        ? "Cache-Control: public, max-age=31536000, immutable\r\n"
        : "Cache-Control: no-cache\r\n";
    constexpr std::string_view marker = R"(id="rmlui-color-scheme" name="color-scheme" content="light dark")";
    const bool inspect_index = (path == "/" || path == "/index.html") && ext == ".html" && size >= marker.size();
    if (head_only && !inspect_index) {
        return client.respond("200 OK", mime_type(*file), {}, extra, size, keep_alive);
    }
    client.file.open(*file, std::ios::binary);
    if (!client.file) return client.respond("404 Not Found", "text/plain", {}, {}, std::nullopt, keep_alive);
    if (inspect_index) {
        // Reuse the bounded preamble as the first GET chunk; HEAD needs the same adjusted length.
        const auto count = static_cast<std::size_t>(std::min<std::uintmax_t>(size, 4096));
        auto prefix = std::make_shared<Bytes>(count);
        auto* data = reinterpret_cast<char*>(prefix->data());
        if (!client.file.read(data, static_cast<std::streamsize>(count))) {
            client.file.close();
            return client.respond("404 Not Found", "text/plain", {}, {}, std::nullopt, keep_alive);
        }
        const auto pos = std::string_view(data, count).find(marker);
        if (pos != std::string_view::npos) {
            const std::string_view omit = light_color_scheme ? " dark" : "light ";
            const auto first = prefix->begin() + static_cast<std::ptrdiff_t>(pos + marker.find(omit));
            prefix->erase(first, first + static_cast<std::ptrdiff_t>(omit.size()));
        }
        client.file_remaining = head_only ? 0 : size - count;
        if (!client.file_remaining) client.file.close();
        client.respond("200 OK", mime_type(*file), {}, extra, size - count + prefix->size(), keep_alive);
        if (!head_only) client.enqueue(std::move(prefix));
        return;
    }
    client.file_remaining = size;
    if (!size) client.file.close();
    client.respond("200 OK", mime_type(*file), {}, extra, std::nullopt, keep_alive);
}

} // namespace

bool valid_utf8(const std::uint8_t* bytes, std::size_t size) {
    for (std::size_t i = 0; i < size;) {
        const auto first = bytes[i++];
        if (first < 0x80) continue;
        if (first < 0xc2 || first > 0xf4) return false;
        const unsigned count = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
        if (size - i < count) return false;
        if ((first == 0xe0 && bytes[i] < 0xa0) || (first == 0xed && bytes[i] > 0x9f) ||
            (first == 0xf0 && bytes[i] < 0x90) || (first == 0xf4 && bytes[i] > 0x8f)) return false;
        for (unsigned n = 0; n < count; ++n)
            if ((bytes[i++] & 0xc0) != 0x80) return false;
    }
    return true;
}

class HttpWsServer::Impl {
public:
    explicit Impl(Config config) : config(std::move(config)) {}

    const Config config;
    std::filesystem::path static_root;
    std::mutex mutex;
    std::vector<WsEvent> events;
    struct Outgoing {
        std::vector<std::uint64_t> clients;
        Packet packet;
    };
    struct PendingHttpJob {
        std::uint64_t client_id = 0;
        WebHttpRequest req;
        bool head_only = false;
        bool keep_alive = false;
        bool authorized = false;
        std::string cors_header;
        std::string request_path;
    };
    struct CompletedHttpJob {
        std::uint64_t client_id = 0;
        std::string method;
        bool head_only = false;
        bool keep_alive = false;
        bool authorized = false;
        std::string cors_header;
        std::string request_path;
        std::optional<WebHttpResponse> custom;
        bool threw = false;
    };
    std::vector<Outgoing> outgoing;
    std::mutex http_mutex;
    std::condition_variable http_cv;
    std::deque<PendingHttpJob> http_requests;
    std::deque<CompletedHttpJob> http_responses;
    static constexpr std::size_t max_http_queue_items = 256;
    static constexpr std::size_t max_http_queue_bytes = 2 * max_http_body;
    std::size_t http_queued_bytes = 0;
    std::size_t total_http_input_bytes = 0;
    std::size_t event_bytes = 0;
    std::atomic<bool> active{false};
    std::atomic<bool> light_color_scheme{false};
    std::atomic<std::uint16_t> port{0};
    std::atomic<std::size_t> count{0};

    // Lifecycle owns the listener. Only the I/O thread uses the client sockets.
    Socket listener = invalid_socket;
    WakeHandle wake_read = invalid_wake;
    WakeHandle wake_write = invalid_wake;
    std::thread worker;
    std::thread http_worker;
    std::uint64_t next_client = 1;
    std::map<Socket, Client> clients;
#ifdef _WIN32
    bool winsock_started = false;
#endif

    bool start(std::string* error);
    void stop();
    void run();
    void run_http_worker();
    void accept_clients();
    void read(Client& client);
    void write(Client& client);
    void handle_http(Client& client);
    void finish_http_request(Client& client, const std::string& method, const std::string& request_path,
        bool head_only, bool keep_alive, const std::string& cors_header);
    void handle_frames(Client& client);
    bool emit(WsEvent::Kind kind, std::uint64_t id, Bytes payload = {}, std::string query = {});
    void sync_http_input(Client& client, bool force_zero = false);
    void deliver_outgoing();
    void enqueue(std::vector<std::uint64_t> targets, const Bytes& payload);
};

bool HttpWsServer::Impl::start(std::string* error) {
    if (error) error->clear();
    if (active) return true;
    stop();
    const auto fail = [&](std::string message) {
        stop();
        if (error) *error = std::move(message);
        return false;
    };
#ifdef _WIN32
    WSADATA data{};
    winsock_started = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    if (!winsock_started) return fail("Could not initialize WinSock");
#endif
    if (!config.static_dir.empty()) {
        std::error_code path_error;
        const auto absolute = std::filesystem::absolute(config.static_dir, path_error);
        if (!path_error) static_root = std::filesystem::weakly_canonical(absolute, path_error);
        if (path_error) return fail("Could not resolve the static directory: " + path_error.message());
    }

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;
    addrinfo* addresses = nullptr;
    const auto service = std::to_string(config.port);
    if (getaddrinfo(config.host.empty() ? nullptr : config.host.c_str(), service.c_str(), &hints, &addresses) != 0)
        return fail("Could not resolve the listen address: " + config.host);
    const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> address_list(addresses, freeaddrinfo);

    for (auto* address = addresses; address; address = address->ai_next) {
        const auto candidate = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (candidate == invalid_socket) continue;
        int enabled = 1;
        setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&enabled), sizeof(enabled));
        if (nonblocking(candidate) &&
            bind(candidate, address->ai_addr, static_cast<AddressSize>(address->ai_addrlen)) == 0 &&
            listen(candidate, SOMAXCONN) == 0) {
            listener = candidate;
            break;
        }
        close_socket(candidate);
    }
    if (listener == invalid_socket) return fail("Could not listen on " + config.host + ":" + service);

    sockaddr_storage actual{};
    AddressSize size = sizeof(actual);
    if (getsockname(listener, reinterpret_cast<sockaddr*>(&actual), &size) != 0)
        return fail("Could not read the bound port");
    port = ntohs(actual.ss_family == AF_INET6 ? reinterpret_cast<const sockaddr_in6*>(&actual)->sin6_port :
        reinterpret_cast<const sockaddr_in*>(&actual)->sin_port);
    (void)create_wake_channel(wake_read, wake_write);
    active = true;
    try {
        if (config.on_http_request) http_worker = std::thread([this] { run_http_worker(); });
        worker = std::thread([this] { run(); });
    } catch (const std::system_error& exception) {
        return fail(exception.what());
    }
    return true;
}

void HttpWsServer::Impl::stop() {
    active = false;
    {
        std::lock_guard<std::mutex> lock(http_mutex);
        http_requests.clear();
        http_queued_bytes = 0;
        http_cv.notify_all();
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        signal_wake(wake_write);
    }
    if (worker.joinable()) worker.join();
    if (http_worker.joinable()) http_worker.join();
    {
        std::lock_guard<std::mutex> lock(http_mutex);
        http_requests.clear();
        http_responses.clear();
        http_queued_bytes = 0;
    }
    close_wake_channel(wake_read, wake_write);
    if (listener != invalid_socket) {
        close_socket(listener);
        listener = invalid_socket;
    }
#ifdef _WIN32
    if (winsock_started) {
        WSACleanup();
        winsock_started = false;
    }
#endif
    port = 0;
    total_http_input_bytes = 0;
    std::lock_guard<std::mutex> lock(mutex);
    events.clear();
    outgoing.clear();
    event_bytes = 0;
}

bool HttpWsServer::Impl::emit(WsEvent::Kind kind, std::uint64_t id, Bytes payload, std::string query) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (kind == WsEvent::BinaryMessage &&
            (events.size() >= 4096 || payload.size() > max_pending_bytes - event_bytes)) return false;
        if (kind == WsEvent::Connected && events.size() >= 4096) return false;
        event_bytes += payload.size();
        events.push_back({kind, id, std::move(payload), std::move(query)});
    }
    if (config.on_wake) config.on_wake();
    return true;
}

void HttpWsServer::Impl::accept_clients() {
    for (int i = 0; i < 16; ++i) {
        const auto socket = accept(listener, nullptr, nullptr);
        if (socket == invalid_socket) return;
        if (clients.size() >= max_connections || !nonblocking(socket)) {
            close_socket(socket);
            continue;
        }
        clients.try_emplace(socket, socket, next_client++);
    }
}

void HttpWsServer::Impl::handle_http(Client& client) {
    if (!client.request_deadline) client.request_deadline = Clock::now() + std::chrono::seconds(30);
    if (client.expected_http_bytes && client.input.size() < *client.expected_http_bytes) return;
    const std::string_view data(reinterpret_cast<const char*>(client.input.data()), client.input.size());
    const std::size_t scanned = std::min(client.header_scanned, data.size());
    const std::size_t search_from = scanned >= 3 ? scanned - 3 : 0;
    const auto end = data.find("\r\n\r\n", search_from);
    if (end == std::string_view::npos) {
        if (data.size() >= max_headers) {
            client.expected_http_bytes.reset();
            client.header_scanned = 0;
            client.respond("431 Request Header Fields Too Large");
            return;
        }
        client.header_scanned = data.size();
        return;
    }
    if (end >= max_headers) {
        client.expected_http_bytes.reset();
        return client.respond("431 Request Header Fields Too Large");
    }

    const auto line_end = data.find("\r\n");
    const auto request = data.substr(0, line_end);
    const auto first = request.find(' ');
    const auto second = first == std::string_view::npos ? first : request.find(' ', first + 1);
    if (second == std::string_view::npos || request.substr(second + 1) != "HTTP/1.1")
        return client.respond("400 Bad Request");
    const auto method = request.substr(0, first);
    if (method != "GET" && method != "HEAD" && method != "POST" && method != "OPTIONS") {
        return client.respond("405 Method Not Allowed", "text/plain", {},
            "Allow: GET, HEAD, POST, OPTIONS\r\n");
    }
    const auto target = request.substr(first + 1, second - first - 1);
    const auto qmark = target.find('?');
    const auto raw_path = target.substr(0, qmark);
    const auto query = qmark == std::string_view::npos ? std::string_view() : target.substr(qmark + 1);
    const auto path = decode_path(raw_path);
    if (!path) return client.respond("403 Forbidden");

    std::map<std::string, std::string, std::less<>> headers;
    for (auto pos = line_end + 2; pos < end;) {
        const auto next = data.find("\r\n", pos);
        const auto line = data.substr(pos, next - pos);
        const auto colon = line.find(':');
        if (colon == std::string_view::npos || !is_token(line.substr(0, colon)))
            return client.respond("400 Bad Request");
        auto& header = headers[lower(line.substr(0, colon))];
        if (!header.empty()) header += ',';
        header += trim(line.substr(colon + 1));
        pos = next + 2;
    }

    if (headers.count("transfer-encoding")) return client.respond("501 Not Implemented");

    std::size_t content_length = 0;
    if (const auto len_header = headers.find("content-length"); len_header != headers.end()) {
        const auto parsed = parse_content_length(len_header->second);
        if (!parsed) return client.respond("400 Bad Request");
        if (*parsed > max_http_body) return client.respond("413 Payload Too Large");
        content_length = *parsed;
        const std::size_t needed = end + 4 + content_length;
        if (client.input.size() < needed) {
            client.expected_http_bytes = needed;
            return;
        }
    }

    const bool keep_alive = !has_token(headers["connection"], "close");
    const std::string cors_header = cors_origin_header(config, headers);

    if (method == "OPTIONS") {
        client.consume_input(end + 4 + content_length);
        return client.respond_no_body("204 No Content",
            cors_header +
            "Access-Control-Allow-Methods: GET, HEAD, POST, OPTIONS\r\n"
            "Access-Control-Allow-Headers: Content-Type, Authorization, If-None-Match\r\n"
            "Access-Control-Max-Age: 86400\r\n", keep_alive);
    }

    if (method == "GET" && (*path == "/" || *path == "/ws") && has_token(headers["upgrade"], "websocket")) {
        if (const auto origin = headers.find("origin"); origin != headers.end() && !origin->second.empty()) {
            const auto host_it = headers.find("host");
            const std::string_view host_hdr = host_it == headers.end() ? std::string_view() : std::string_view(host_it->second);
            if (!is_same_origin(origin->second, host_hdr, is_loopback_host(config.host))) {
                return client.respond("403 Forbidden");
            }
        }
        if (!authorize(config, headers, query)) {
            return client.respond("401 Unauthorized", "text/plain", {}, "WWW-Authenticate: Bearer\r\n");
        }
        const auto& key = headers["sec-websocket-key"];
        if (headers["sec-websocket-version"] != "13")
            return client.respond("426 Upgrade Required", "text/plain", {}, "Sec-WebSocket-Version: 13\r\n");
        if (!has_token(headers["connection"], "upgrade") || !valid_ws_key(key))
            return client.respond("400 Bad Request");

        const auto& protocols = headers["sec-websocket-protocol"];
        const auto protocol = trim(std::string_view(protocols).substr(0, protocols.find(',')));
        if (!protocols.empty() && !is_token(protocol)) return client.respond("400 Bad Request");
        std::string response = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Accept: " + websocket_accept(key) + "\r\n";
        if (!protocol.empty()) response += "Sec-WebSocket-Protocol: " + std::string(protocol) + "\r\n";
        response += "\r\n";

        if (!emit(WsEvent::Connected, client.id, {}, std::string(query)))
            return client.respond("503 Service Unavailable");
        client.enqueue(std::make_shared<Bytes>(response.begin(), response.end()));
        client.upgraded = true;
        ++count;
        client.consume_input(end + 4 + content_length);
        return;
    }

    const bool is_authorized = authorize(config, headers, query);
    const bool head_only = method == "HEAD";
    bool forbidden = false;
    const bool is_builtin_read = (method == "GET" || head_only) &&
        (*path == "/ui-config.json" || resolve_static_file(static_root, *path, forbidden).has_value());
    if (!is_builtin_read && !is_authorized) {
        client.consume_input(end + 4 + content_length);
        return client.respond("401 Unauthorized", "text/plain", {}, "WWW-Authenticate: Bearer\r\n",
            std::nullopt, keep_alive);
    }

    Bytes request_body;
    if (content_length > 0) {
        const auto begin_it = client.input.begin() + static_cast<std::ptrdiff_t>(end + 4);
        request_body.assign(begin_it, begin_it + static_cast<std::ptrdiff_t>(content_length));
    }
    const std::string request_method(method);
    const std::string request_path = *path;
    const std::string request_raw_path(raw_path);
    const std::string request_query(query);
    client.consume_input(end + 4 + content_length);

    if (config.on_http_request && is_authorized) {
        PendingHttpJob job;
        job.client_id = client.id;
        job.req.method = request_method;
        job.req.path = request_path;
        job.req.raw_path = request_raw_path;
        job.req.query = request_query;
        job.req.headers = std::move(headers);
        job.req.auth_required = !config.auth_token.empty();
        job.req.body = std::move(request_body);
        job.head_only = head_only;
        job.keep_alive = keep_alive;
        job.authorized = true;
        job.cors_header = cors_header;
        job.request_path = request_path;
        const std::size_t body_bytes = job.req.body.size();
        {
            std::lock_guard<std::mutex> lock(http_mutex);
            if (http_requests.size() >= max_http_queue_items ||
                    body_bytes > max_http_queue_bytes - http_queued_bytes) {
                return client.respond("503 Service Unavailable", "text/plain", {},
                    "Retry-After: 1\r\n" + cors_header, 0, false);
            }
            http_queued_bytes += body_bytes;
            http_requests.push_back(std::move(job));
        }
        client.pending_http = true;
        client.deadline = Clock::now() + std::chrono::seconds(30);
        http_cv.notify_one();
        return;
    }

    finish_http_request(client, request_method, request_path, head_only, keep_alive, cors_header);
}

void HttpWsServer::Impl::finish_http_request(Client& client, const std::string& method,
        const std::string& request_path, bool head_only, bool keep_alive, const std::string& cors_header) {
    if (method == "POST") {
        return client.respond("405 Method Not Allowed", "text/plain", {}, "Allow: GET, HEAD, POST, OPTIONS\r\n",
            std::nullopt, keep_alive);
    }

    if (request_path == "/ui-config.json") {
        const std::string config_headers = cors_header + "Cache-Control: no-store\r\n";
        constexpr auto content_type = "application/json; charset=utf-8";
        const auto& json = config.ui_config_json;
        if (json) {
            return client.respond("200 OK", content_type, head_only ? std::string_view() : std::string_view(*json),
                config_headers, json->size(), keep_alive);
        }
        return client.respond("404 Not Found", content_type, {}, config_headers, 0, keep_alive);
    }
    serve_static(client, static_root, request_path, head_only, keep_alive, light_color_scheme);
}

void HttpWsServer::Impl::run_http_worker() {
    for (;;) {
        PendingHttpJob job;
        {
            std::unique_lock<std::mutex> lock(http_mutex);
            http_cv.wait(lock, [&] { return !active || !http_requests.empty(); });
            if (!active) return;
            job = std::move(http_requests.front());
            http_requests.pop_front();
            http_queued_bytes -= std::min(http_queued_bytes, job.req.body.size());
        }
        CompletedHttpJob done;
        done.client_id = job.client_id;
        done.head_only = job.head_only;
        done.keep_alive = job.keep_alive;
        done.authorized = job.authorized;
        done.cors_header = std::move(job.cors_header);
        done.request_path = std::move(job.request_path);
        try {
            done.custom = config.on_http_request(job.req);
        } catch (...) {
            done.threw = true;
        }
        done.method = std::move(job.req.method);
        {
            std::lock_guard<std::mutex> lock(http_mutex);
            http_responses.push_back(std::move(done));
        }
        std::lock_guard<std::mutex> lock(mutex);
        signal_wake(wake_write);
    }
}

void HttpWsServer::Impl::handle_frames(Client& client) {
    auto& input = client.input;
    std::size_t consumed = 0;
    while (!client.closing && input.size() - consumed >= 2) {
        const auto* bytes = input.data() + consumed;
        const auto available = input.size() - consumed;
        const bool fin = (bytes[0] & 0x80) != 0;
        const int opcode = bytes[0] & 0x0f;
        const bool control = opcode >= 8;
        const auto indicator = bytes[1] & 0x7f;
        if ((bytes[0] & 0x70) || !(bytes[1] & 0x80) ||
            (control && (!fin || opcode > 10 || indicator > 125)) ||
            (!control && (opcode > 2 || ((opcode == 0) != (client.fragmented_opcode != 0))))) {
            return client.close_frame(1002);
        }
        std::uint64_t length = indicator;
        std::size_t header = 2;
        if (indicator >= 126) {
            const std::size_t extended = indicator == 126 ? 2 : 8;
            if (available < header + extended) break;
            length = 0;
            for (std::size_t i = 0; i < extended; ++i) length = (length << 8) | bytes[header++];
            if (length < (extended == 2 ? 126u : 65536u) || (length >> 63)) return client.close_frame(1002);
        }
        if (!control && length > max_message - client.fragments.size()) return client.close_frame(1009);
        if (available < header + 4 + length) break;
        const auto* mask = bytes + header;
        const auto* content = mask + 4;
        Bytes payload(static_cast<std::size_t>(length));
        for (std::size_t i = 0; i < payload.size(); ++i) payload[i] = content[i] ^ mask[i % 4];
        consumed += header + 4 + payload.size();

        if (opcode == 8) {
            if (payload.size() == 1) return client.close_frame(1002);
            if (payload.size() >= 2) {
                const int code = (payload[0] << 8) | payload[1];
                const bool registered = code >= 1000 && code <= 1014 && code != 1004 && code != 1005 && code != 1006;
                if (!registered && (code < 3000 || code > 4999)) return client.close_frame(1002);
                if (!valid_utf8(payload.data() + 2, payload.size() - 2)) return client.close_frame(1007);
            }
            client.enqueue(frame(8, payload));
            client.finish();
        } else if (opcode == 9) {
            client.enqueue(frame(10, payload));
        } else if (!control) {
            if (opcode == 0) {
                client.fragments.insert(client.fragments.end(), payload.begin(), payload.end());
                if (!fin) continue;
                payload = std::move(client.fragments);
                client.fragments.clear();
                if (client.fragments.capacity() > 64 * 1024) Bytes{}.swap(client.fragments);
            }
            if (fin) {
                const int message_opcode = opcode ? opcode : client.fragmented_opcode;
                client.fragmented_opcode = 0;
                if (message_opcode == 1 && !valid_utf8(payload.data(), payload.size())) return client.close_frame(1007);
                if (!emit(WsEvent::BinaryMessage, client.id, std::move(payload))) return client.close_frame(1013);
            } else {
                client.fragmented_opcode = opcode;
                client.fragments = std::move(payload);
            }
        }
    }
    client.consume_input(consumed);
}

void HttpWsServer::Impl::sync_http_input(Client& client, bool force_zero) {
    const std::size_t next = (force_zero || client.upgraded) ? 0 : client.input.size();
    total_http_input_bytes -= std::min(total_http_input_bytes, client.http_input_counted);
    client.http_input_counted = next;
    total_http_input_bytes += next;
}

void HttpWsServer::Impl::read(Client& client) {
    std::array<std::uint8_t, 16384> buffer;
    std::size_t total_read = 0;
    while (total_read < max_read_per_turn && !client.dead && !client.closing &&
            !(!client.upgraded && (client.pending_http || total_http_input_bytes >= max_total_http_input_bytes))) {
        const auto size = recv(client.socket, reinterpret_cast<char*>(buffer.data()),
            static_cast<int>(buffer.size()), 0);
        if (size == 0) {
            client.read_closed = true;
            if (!client.upgraded && (client.has_output() || client.pending_http)) {
                client.keep_alive = false;
                if (!client.pending_http) client.finish();
            } else if (!client.closing) {
                client.dead = true;
            }
            break;
        }
        if (size < 0) {
            if (!try_again()) client.dead = true;
            break;
        }
        total_read += static_cast<std::size_t>(size);
        const bool was_empty = client.input.empty();
        client.input.insert(client.input.end(), buffer.begin(), buffer.begin() + size);
        client.last_rx = Clock::now();
        if (!client.pending_http) client.deadline = client.last_rx + std::chrono::seconds(15);
        if (!client.upgraded && !client.pending_http && was_empty && !client.request_deadline)
            client.request_deadline = client.last_rx + std::chrono::seconds(30);
        try {
            while (!client.upgraded && !client.closing && !client.dead && !client.pending_http &&
                    !client.has_output() && !client.input.empty()) {
                const auto before = client.input.size();
                handle_http(client);
                if (client.input.size() == before) break;
            }
            if (client.upgraded && !client.closing) handle_frames(client);
        } catch (const std::exception&) {
            if (client.upgraded) client.close_frame(1011);
            else client.respond("500 Internal Server Error");
        }
        sync_http_input(client);
    }
}

void HttpWsServer::Impl::write(Client& client) {
    constexpr int chunk = 64 * 1024;
    if (client.output.empty() && client.file_remaining) {
        const auto count = static_cast<int>(std::min<std::uintmax_t>(client.file_remaining, chunk));
        auto bytes = std::make_shared<Bytes>(count);
        if (!client.file.read(reinterpret_cast<char*>(bytes->data()), count)) {
            client.dead = true;
            return;
        }
        client.file_remaining -= count;
        if (!client.file_remaining) client.file.close();
        client.enqueue(std::move(bytes));
    } else if (client.output.empty() && client.stream_next) {
        Bytes bytes;
        try {
            bytes = client.stream_next();
        } catch (...) {
            client.stream_next = {};
            client.dead = true;
            return;
        }
        if (bytes.empty()) {
            client.stream_next = {};
            constexpr std::string_view done = "0\r\n\r\n";
            client.enqueue(std::make_shared<Bytes>(done.begin(), done.end()));
            if (!client.keep_alive) client.finish();
        } else {
            char size_buf[32];
            const auto conv = std::to_chars(size_buf, size_buf + sizeof(size_buf), bytes.size(), 16);
            const std::size_t hex_len = static_cast<std::size_t>(conv.ptr - size_buf);
            auto packet = std::make_shared<Bytes>();
            packet->reserve(hex_len + 2 + bytes.size() + 2);
            packet->insert(packet->end(), size_buf, size_buf + hex_len);
            packet->push_back('\r');
            packet->push_back('\n');
            packet->insert(packet->end(), bytes.begin(), bytes.end());
            packet->push_back('\r');
            packet->push_back('\n');
            client.enqueue(std::move(packet));
            client.deadline = Clock::now() + std::chrono::seconds(15);
        }
    }
    if (client.output.empty()) return;
    const auto& packet = *client.output.front();
    const auto size = static_cast<int>(std::min<std::size_t>(packet.size() - client.offset, chunk));
    const auto sent = send(client.socket, reinterpret_cast<const char*>(packet.data() + client.offset), size, send_flags);
    if (sent <= 0) {
        client.dead = sent == 0 || !try_again();
        return;
    }
    client.offset += sent;
    client.queued -= sent;
    if (client.offset == packet.size()) {
        client.output.pop_front();
        client.offset = 0;
    }
    if (client.closing) {
        client.finish();
    } else if (!client.upgraded && !client.pending_http && !client.has_output() && !client.input.empty()) {
        try {
            while (!client.upgraded && !client.closing && !client.dead && !client.pending_http &&
                    !client.has_output() && !client.input.empty()) {
                const auto before = client.input.size();
                handle_http(client);
                if (client.input.size() == before) break;
            }
            if (client.upgraded && !client.closing) handle_frames(client);
        } catch (const std::exception&) {
            if (client.upgraded) client.close_frame(1011);
            else client.respond("500 Internal Server Error");
        }
    }
}

void HttpWsServer::Impl::enqueue(std::vector<std::uint64_t> targets, const Bytes& payload) {
    if (targets.empty()) return;
    auto packet = frame(2, payload);
    std::lock_guard<std::mutex> lock(mutex);
    if (active) {
        outgoing.push_back({std::move(targets), std::move(packet)});
        signal_wake(wake_write);
    }
}

void HttpWsServer::Impl::deliver_outgoing() {
    std::deque<CompletedHttpJob> completed_http;
    {
        std::lock_guard<std::mutex> lock(http_mutex);
        completed_http.swap(http_responses);
    }
    for (const auto& done : completed_http) {
        for (auto& [socket, client] : clients) {
            if (client.id != done.client_id) continue;
            client.pending_http = false;
            if (client.dead || client.closing) break;
            const bool persist = done.keep_alive && !client.read_closed;
            if (done.threw) {
                client.respond("500 Internal Server Error");
            } else if (done.custom) {
                client.respond_custom(*done.custom, done.head_only, done.cors_header, persist);
            } else {
                finish_http_request(client, done.method, done.request_path, done.head_only, persist,
                    done.cors_header);
            }
            break;
        }
    }

    std::vector<Outgoing> batch;
    {
        std::lock_guard<std::mutex> lock(mutex);
        batch.swap(outgoing);
    }
    for (const auto& item : batch) {
        for (auto& [socket, client] : clients) {
            if (!client.upgraded || client.closing || client.dead) continue;
            if (std::find(item.clients.begin(), item.clients.end(), client.id) != item.clients.end())
                client.enqueue(item.packet);
        }
    }
}

void HttpWsServer::Impl::run() {
    std::vector<PollFd> sockets;
    while (active) {
        deliver_outgoing();
        sockets.clear();
        sockets.push_back({listener, POLLIN, 0});
        const bool has_wake = wake_read != invalid_wake;
        if (has_wake) sockets.push_back({wake_read, POLLIN, 0});
        for (const auto& [socket, client] : clients) {
            short interest = 0;
            if (!client.closing && !client.read_closed &&
                    (client.upgraded || (!client.pending_http && !client.has_output() &&
                        client.input.size() < max_headers + max_http_body &&
                        total_http_input_bytes < max_total_http_input_bytes)))
                interest |= POLLIN;
            if (client.has_output()) interest |= POLLOUT;
            sockets.push_back({socket, interest, 0});
        }
        if (wait_sockets(sockets) < 0) {
            if (try_again()) continue;
            break;
        }
        if (sockets.front().revents & (POLLERR | POLLHUP | POLLNVAL)) break;
        if (sockets.front().revents & POLLIN) accept_clients();
        const std::size_t client_start = has_wake ? 2u : 1u;
        if (has_wake && (sockets[1].revents & POLLIN)) drain_wake(wake_read);
        const auto now = Clock::now();
        for (std::size_t i = client_start; i < sockets.size(); ++i) {
            const auto& ready = sockets[i];
            auto found = clients.find(ready.fd);
            auto& client = found->second;
            if (ready.revents & (POLLERR | POLLNVAL)) client.dead = true;
            if (!client.dead && !client.closing && !client.read_closed && (ready.revents & (POLLIN | POLLHUP))) read(client);
            if (!client.dead && (ready.revents & POLLOUT)) write(client);
            if (client.upgraded && !client.closing && !client.dead) {
                if (now - client.last_rx >= std::chrono::seconds(90)) {
                    client.dead = true;
                } else if (now - client.last_rx >= std::chrono::seconds(30) &&
                        now - client.last_ping >= std::chrono::seconds(30)) {
                    client.enqueue(frame(9, {}));
                    client.last_ping = now;
                }
            }
            const bool http_request_timed_out =
                !client.upgraded && !client.pending_http && client.request_deadline && now >= *client.request_deadline;
            if (client.dead || (client.closing && !client.has_output()) ||
                ((!client.upgraded || client.closing) && now >= client.deadline) || http_request_timed_out) {
                sync_http_input(client, true);
                if (client.pending_http) {
                    std::lock_guard<std::mutex> lock(http_mutex);
                    for (auto it = http_requests.begin(); it != http_requests.end();) {
                        if (it->client_id == client.id) {
                            http_queued_bytes -= std::min(http_queued_bytes, it->req.body.size());
                            it = http_requests.erase(it);
                        } else {
                            ++it;
                        }
                    }
                }
                if (client.upgraded) {
                    --count;
                    emit(WsEvent::Disconnected, client.id);
                }
                clients.erase(found);
            }
        }
    }
    clients.clear();
    total_http_input_bytes = 0;
    count = 0;
    port = 0;
    active = false;
}

HttpWsServer::HttpWsServer(Config config) : impl_(std::make_unique<Impl>(std::move(config))) {}
HttpWsServer::~HttpWsServer() { stop(); }
bool HttpWsServer::start(std::string* error) { return impl_->start(error); }
void HttpWsServer::stop() { impl_->stop(); }
bool HttpWsServer::running() const { return impl_->active; }
std::uint16_t HttpWsServer::bound_port() const { return impl_->port; }
std::size_t HttpWsServer::client_count() const { return impl_->count; }
void HttpWsServer::set_light_color_scheme(bool light) { impl_->light_color_scheme = light; }

std::vector<WsEvent> HttpWsServer::drain_events() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    std::vector<WsEvent> result;
    result.swap(impl_->events);
    impl_->event_bytes = 0;
    return result;
}

void HttpWsServer::send_binary(std::uint64_t client_id, Bytes payload) {
    impl_->enqueue({client_id}, payload);
}

void HttpWsServer::broadcast_binary_to(const std::vector<std::uint64_t>& clients, const Bytes& payload) {
    impl_->enqueue(clients, payload);
}

} // namespace rmlui_visual::web_bridge_detail
