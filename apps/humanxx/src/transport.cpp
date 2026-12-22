#include "studio.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace hx {
namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr std::size_t maxRequestBody = 16384; // Studio's own limit.
constexpr std::size_t maxHeader = 16384;
constexpr std::size_t maxResponseBody = std::size_t{64} << 20;
constexpr std::uint64_t maxSide = 4096;

constexpr auto connectTimeout = 2s;
constexpr auto transferTimeout = 10s;
// Studio computes the whole reply before its first byte and serves one client
// at a time, so only this wait has to cover acquisitions and rebuilds.
constexpr auto computeTimeout = 180s;
constexpr std::chrono::milliseconds cancelInterval = 100ms;

// Link failures are std::system_error; replies that arrived but report or
// contain an error are plain std::runtime_error.
[[noreturn]] void linkError(std::errc code, const std::string& message) {
    throw std::system_error(std::make_error_code(code), message);
}

[[noreturn]] void malformed(const char* detail) {
    throw std::runtime_error(std::string("Invalid reply from HumanXX Studio: ") + detail);
}

#ifdef _WIN32
using Handle = SOCKET;
constexpr Handle badHandle = INVALID_SOCKET;
constexpr int sendFlags = 0;

void startNetwork() {
    struct Winsock {
        Winsock() {
            WSADATA data{};
            if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
                throw std::runtime_error("Winsock initialization failed");
        }
        ~Winsock() { WSACleanup(); }
    };
    static const Winsock winsock;
}
void closeHandle(Handle s) { closesocket(s); }
bool setNonblocking(Handle s) {
    u_long enabled = 1;
    return ioctlsocket(s, FIONBIO, &enabled) == 0;
}
bool wouldBlock() {
    const int code = WSAGetLastError();
    return code == WSAEWOULDBLOCK || code == WSAEINTR;
}
bool connecting() { return WSAGetLastError() == WSAEWOULDBLOCK; }
#else
using Handle = int;
constexpr Handle badHandle = -1;
#ifdef MSG_NOSIGNAL
constexpr int sendFlags = MSG_NOSIGNAL;
#else
constexpr int sendFlags = 0;
#endif

void startNetwork() {}
void closeHandle(Handle s) { close(s); }
bool setNonblocking(Handle s) {
#ifdef SO_NOSIGPIPE
    const int enabled = 1;
    if (setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) != 0) return false;
#endif
    const int flags = fcntl(s, F_GETFL, 0);
    return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
}
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
bool connecting() { return errno == EINPROGRESS; }
#endif

class Connection {
    const std::atomic_bool& cancelled_;
    Handle socket_ = badHandle;

    void checkCancelled() const {
        if (cancelled_) linkError(std::errc::operation_canceled, "HumanXX Studio request cancelled");
    }

    // False once the deadline passes. Socket errors count as ready so the
    // following call reports them.
    bool wait(bool writing, Clock::time_point deadline) const {
        for (;;) {
            checkCancelled();
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
            if (remaining.count() <= 0) return false;
            const auto left = std::min(remaining, cancelInterval).count();
#ifdef _WIN32
            fd_set ready, failed;
            FD_ZERO(&ready); FD_SET(socket_, &ready);
            FD_ZERO(&failed); FD_SET(socket_, &failed);
            timeval timeout{};
            timeout.tv_usec = static_cast<long>(left * 1000);
            // Windows reports a refused nonblocking connect only as an exception.
            const int n = select(0, writing ? nullptr : &ready, writing ? &ready : nullptr, &failed, &timeout);
            if (n > 0) return true;
            if (n < 0) linkError(std::errc::io_error, "Waiting for HumanXX Studio failed");
#else
            pollfd item{socket_, static_cast<short>(writing ? POLLOUT : POLLIN), 0};
            const int n = poll(&item, 1, static_cast<int>(left));
            if (n > 0) return true;
            if (n < 0 && errno != EINTR) linkError(std::errc::io_error, "Waiting for HumanXX Studio failed");
#endif
        }
    }

public:
    Connection(unsigned short port, const std::atomic_bool& cancelled) : cancelled_(cancelled) {
        checkCancelled();
        startNetwork();
        socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (socket_ == badHandle) throw std::runtime_error("Could not create a TCP socket");
        try {
            if (!setNonblocking(socket_)) throw std::runtime_error("Could not configure the TCP socket");
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_port = htons(port);
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            const auto unreachable = [&](std::errc code) {
                linkError(code, "Cannot reach HumanXX Studio on 127.0.0.1:" + std::to_string(port));
            };
            if (connect(socket_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
                if (!connecting()) unreachable(std::errc::connection_refused);
                if (!wait(true, Clock::now() + connectTimeout)) unreachable(std::errc::timed_out);
                int code = 0;
                socklen_t size = sizeof(code);
                if (getsockopt(socket_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&code), &size) != 0 || code)
                    unreachable(std::errc::connection_refused);
            }
        } catch (...) {
            closeHandle(socket_);
            throw;
        }
    }
    ~Connection() { closeHandle(socket_); }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    void send(std::string_view bytes, Clock::time_point deadline) {
        while (!bytes.empty()) {
            checkCancelled();
            const auto n = ::send(socket_, bytes.data(), static_cast<int>(bytes.size()), sendFlags);
            if (n > 0) bytes.remove_prefix(static_cast<std::size_t>(n));
            else if (n == 0 || !wouldBlock())
                linkError(std::errc::connection_reset, "HumanXX Studio disconnected");
            else if (!wait(true, deadline))
                linkError(std::errc::timed_out, "HumanXX Studio is not accepting requests");
        }
    }

    // Reads at least one byte.
    std::size_t receive(char* out, std::size_t capacity, Clock::time_point deadline) {
        for (;;) {
            checkCancelled();
            const auto size = static_cast<int>(std::min<std::size_t>(capacity, 1 << 20));
            const auto n = recv(socket_, out, size, 0);
            if (n > 0) return static_cast<std::size_t>(n);
            if (n == 0 || !wouldBlock())
                linkError(std::errc::connection_reset, "HumanXX Studio disconnected before completing its reply");
            if (!wait(false, deadline))
                linkError(std::errc::timed_out, "HumanXX Studio stopped responding");
        }
    }
};

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool sameText(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string_view::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

struct Header {
    int status = 0;
    std::size_t length = 0;
};

// `text` holds the status line and fields, each terminated by CRLF.
Header parseHeader(std::string_view text) {
    const auto nextLine = [&] {
        const auto end = text.find("\r\n");
        const auto line = text.substr(0, end);
        text.remove_prefix(end + 2);
        return line;
    };
    Header header;
    const auto line = nextLine();
    const auto version = line.substr(0, 9);
    if (line.size() < 12 || (version != "HTTP/1.1 " && version != "HTTP/1.0 ") ||
        (line.size() > 12 && line[12] != ' '))
        malformed("not an HTTP response");
    const auto status = std::from_chars(line.data() + 9, line.data() + 12, header.status);
    if (status.ec != std::errc{} || status.ptr != line.data() + 12 || header.status < 100)
        malformed("bad HTTP status");

    std::optional<std::size_t> length;
    bool json = false;
    while (!text.empty()) {
        const auto field = nextLine();
        const auto colon = field.find(':');
        if (colon == std::string_view::npos) malformed("bad HTTP header");
        const auto name = field.substr(0, colon);
        const auto value = trim(field.substr(colon + 1));
        if (sameText(name, "Content-Length")) {
            std::size_t n = 0;
            const auto end = value.data() + value.size();
            const auto parsed = std::from_chars(value.data(), end, n);
            if (length || parsed.ec != std::errc{} || parsed.ptr != end) malformed("bad Content-Length");
            length = n;
        } else if (sameText(name, "Content-Type")) {
            json = sameText(trim(value.substr(0, value.find(';'))), "application/json");
        } else if (sameText(name, "Transfer-Encoding") || sameText(name, "Content-Encoding")) {
            malformed("unsupported encoding");
        }
    }
    if (!json) malformed("expected JSON; another service may be using this port");
    if (!length) malformed("missing Content-Length");
    if (*length > maxResponseBody) malformed("response is too large");
    header.length = *length;
    return header;
}

std::pair<int, std::string> receiveReply(Connection& connection, Clock::time_point deadline) {
    std::string head;
    std::size_t end;
    std::array<char, 8192> buffer;
    for (;;) {
        const auto n = connection.receive(buffer.data(), buffer.size(), deadline);
        const auto searchFrom = head.size() < 3 ? 0 : head.size() - 3;
        head.append(buffer.data(), n);
        end = head.find("\r\n\r\n", searchFrom);
        if (end != std::string::npos) break;
        if (head.size() > maxHeader) malformed("HTTP headers are too large");
    }
    const auto header = parseHeader(std::string_view(head).substr(0, end + 2));
    const auto received = head.size() - (end + 4);
    if (received > header.length) malformed("unexpected data after the body");

    std::string body(header.length, '\0');
    std::memcpy(body.data(), head.data() + end + 4, received);
    const auto bodyDeadline = Clock::now() + transferTimeout;
    for (auto offset = received; offset < body.size();)
        offset += connection.receive(body.data() + offset, body.size() - offset, bodyDeadline);
    return {header.status, std::move(body)};
}

constexpr std::uint8_t invalidDigit = 0x80;
constexpr auto base64Digits = [] {
    std::array<std::uint8_t, 256> table{};
    for (std::size_t i = 0; i < table.size(); ++i) table[i] = invalidDigit;
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (std::size_t i = 0; i < alphabet.size(); ++i)
        table[static_cast<unsigned char>(alphabet[i])] = static_cast<std::uint8_t>(i);
    return table;
}();

// Decodes canonical base64 that must hold exactly `size` bytes.
std::vector<std::uint8_t> decodeBase64(std::string_view text, std::size_t size) {
    if (text.size() != (size + 2) / 3 * 4) malformed("image size does not match its dimensions");
    std::vector<std::uint8_t> bytes(size);
    const auto digit = [&](std::size_t i) { return base64Digits[static_cast<unsigned char>(text[i])]; };
    unsigned seen = 0;
    std::size_t in = 0, out = 0;
    for (; size - out >= 3; in += 4, out += 3) {
        const unsigned a = digit(in), b = digit(in + 1), c = digit(in + 2), d = digit(in + 3);
        seen |= a | b | c | d;
        bytes[out] = static_cast<std::uint8_t>(a << 2 | b >> 4);
        bytes[out + 1] = static_cast<std::uint8_t>(b << 4 | c >> 2);
        bytes[out + 2] = static_cast<std::uint8_t>(c << 6 | d);
    }
    if (const auto tail = size - out) {
        const unsigned a = digit(in), b = digit(in + 1), c = tail == 2 ? digit(in + 2) : 0;
        seen |= a | b | c;
        const bool padded = text[in + 3] == '=' && (tail == 2 ? (c & 3) == 0 : text[in + 2] == '=' && (b & 15) == 0);
        if (!padded) malformed("bad image padding");
        bytes[out] = static_cast<std::uint8_t>(a << 2 | b >> 4);
        if (tail == 2) bytes[out + 1] = static_cast<std::uint8_t>(b << 4 | c >> 2);
    }
    if (seen & invalidDigit) malformed("bad image encoding");
    return bytes;
}

int dimension(const Json& metadata, const char* name) {
    const auto it = metadata.find(name);
    if (it == metadata.end() || !it->is_number_unsigned()) malformed("image dimensions are missing");
    const auto n = it->get<std::uint64_t>();
    if (n == 0 || n > maxSide) malformed("image dimensions are out of range");
    return static_cast<int>(n);
}

// Studio's rgbFrame, cameraFrame and section scans all send top-first straight
// RGBA8. Camera columns are already reflected on the wire; don't flip them.
void decodeImage(Reply& reply) {
    const auto image = reply.metadata.find("rgbaBase64");
    if (image == reply.metadata.end()) return;
    if (!image->is_string()) malformed("image is not base64 text");
    reply.width = dimension(reply.metadata, "width");
    reply.height = dimension(reply.metadata, "height");
    reply.pixels = decodeBase64(image->get_ref<const std::string&>(),
                                std::size_t{4} * static_cast<std::size_t>(reply.width) *
                                    static_cast<std::size_t>(reply.height));
    reply.metadata.erase(image);
}
} // namespace

Reply request(unsigned short port, const std::string& path, const Json& body, const std::atomic_bool& cancelled) {
    constexpr std::string_view allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-/";
    if (port == 0) throw std::invalid_argument("Studio port must be in [1, 65535]");
    if (path.compare(0, 5, "/api/") != 0 || path.size() > 128 || path.find_first_not_of(allowed) != std::string::npos)
        throw std::invalid_argument("Invalid Studio endpoint");
    const bool get = body.is_null();
    if (!get && !body.is_object()) throw std::invalid_argument("Studio requests must be JSON objects");

    const auto content = get ? std::string{} : body.dump();
    if (content.size() > maxRequestBody) throw std::invalid_argument("Studio request is too large");
    auto message = (get ? "GET " : "POST ") + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
                   "\r\nAccept: application/json\r\nConnection: close\r\n";
    if (!get) message += "Content-Type: application/json\r\nContent-Length: " + std::to_string(content.size()) + "\r\n";
    message += "\r\n";
    message += content;

    // Never retried: a lost reply doesn't mean the operation didn't run.
    auto [status, text] = [&] {
        Connection connection(port, cancelled);
        connection.send(message, Clock::now() + transferTimeout);
        return receiveReply(connection, Clock::now() + computeTimeout);
    }();

    Reply reply;
    reply.metadata = Json::parse(text, nullptr, false);
    std::string{}.swap(text);
    if (status != 200) {
        if (reply.metadata.is_object()) {
            const auto error = reply.metadata.find("error");
            if (error != reply.metadata.end() && error->is_string() && !error->get_ref<const std::string&>().empty())
                throw std::runtime_error(error->get_ref<const std::string&>());
        }
        throw std::runtime_error("HumanXX Studio request failed (HTTP " + std::to_string(status) + ")");
    }
    if (!reply.metadata.is_object()) malformed("bad JSON");
    decodeImage(reply);
    return reply;
}
} // namespace hx
