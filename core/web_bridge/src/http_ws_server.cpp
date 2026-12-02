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
#include <chrono>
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
using AddressSize = int;
using PollFd = WSAPOLLFD;
constexpr Socket invalid_socket = INVALID_SOCKET;
void close_socket(Socket socket) { closesocket(socket); }
bool nonblocking(Socket socket) {
    u_long enabled = 1;
    return ioctlsocket(socket, FIONBIO, &enabled) == 0;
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
using AddressSize = socklen_t;
using PollFd = pollfd;
constexpr Socket invalid_socket = -1;
void close_socket(Socket socket) { close(socket); }
bool nonblocking(Socket socket) {
    const int flags = fcntl(socket, F_GETFL);
    if (flags == -1 || fcntl(socket, F_SETFL, flags | O_NONBLOCK) == -1) return false;
#ifdef SO_NOSIGPIPE
    int enabled = 1;
    return setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) == 0;
#else
    return true;
#endif
}
bool try_again() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
int wait_sockets(std::vector<PollFd>& sockets) { return poll(sockets.data(), sockets.size(), 10); }
#ifdef MSG_NOSIGNAL
constexpr int send_flags = MSG_NOSIGNAL;
#else
constexpr int send_flags = 0;
#endif
#endif

using Bytes = std::vector<std::uint8_t>;
using Packet = std::shared_ptr<const Bytes>;
using Clock = std::chrono::steady_clock;
constexpr std::size_t max_message = 16 * 1024 * 1024;
constexpr std::size_t max_headers = 16 * 1024;
constexpr std::size_t max_pending_bytes = 64 * 1024 * 1024;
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

const char* mime_type(const std::filesystem::path& path) {
    static const std::map<std::string_view, const char*> types{
        {".html", "text/html; charset=utf-8"}, {".js", "text/javascript"}, {".mjs", "text/javascript"},
        {".css", "text/css"}, {".json", "application/json"}, {".woff2", "font/woff2"}, {".ttf", "font/ttf"},
        {".svg", "image/svg+xml"}, {".png", "image/png"}, {".wasm", "application/wasm"}, {".ico", "image/x-icon"},
    };
    const auto found = types.find(lower(path.extension().u8string()));
    return found == types.end() ? "application/octet-stream" : found->second;
}

bool valid_utf8(const Bytes& bytes, std::size_t begin = 0) {
    for (std::size_t i = begin; i < bytes.size();) {
        const auto first = bytes[i++];
        if (first < 0x80) continue;
        if (first < 0xc2 || first > 0xf4) return false;
        const unsigned count = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
        if (bytes.size() - i < count) return false;
        if ((first == 0xe0 && bytes[i] < 0xa0) || (first == 0xed && bytes[i] > 0x9f) ||
            (first == 0xf0 && bytes[i] < 0x90) || (first == 0xf4 && bytes[i] > 0x8f)) return false;
        for (unsigned n = 0; n < count; ++n)
            if ((bytes[i++] & 0xc0) != 0x80) return false;
    }
    return true;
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
    bool upgraded = false, closing = false, dead = false, read_closed = false;
    Clock::time_point deadline = Clock::now() + std::chrono::seconds(15);

    Client(Socket socket, std::uint64_t id) : socket(socket), id(id) {}
    ~Client() { close_socket(socket); }

    bool has_output() const { return !output.empty() || file_remaining != 0; }
    void enqueue(Packet packet) {
        if (packet->size() > max_pending_bytes - queued) {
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
    void respond(std::string_view status, const char* content_type = "text/plain", std::string_view body = {},
        std::string_view extra_headers = {}) {
        const auto length = file_remaining ? file_remaining : body.size();
        std::string response = "HTTP/1.1 " + std::string(status) + "\r\nConnection: close\r\nContent-Type: " +
            content_type + "\r\nContent-Length: " + std::to_string(length) + "\r\n";
        response += extra_headers;
        response += "\r\n";
        response += body;
        enqueue(std::make_shared<Bytes>(response.begin(), response.end()));
        finish();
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

void serve_static(Client& client, const std::filesystem::path& root, std::string_view path) {
    std::filesystem::path relative;
    while (!path.empty()) {
        const auto slash = path.find('/');
        const auto segment = path.substr(0, slash);
        if (segment == "..") return client.respond("403 Forbidden");
#ifdef _WIN32
        // Win32 may strip trailing dots and spaces when opening path components.
        if (!segment.empty() && segment != "." && (segment.back() == '.' || segment.back() == ' '))
            return client.respond("403 Forbidden");
#endif
        if (!segment.empty()) relative /= std::filesystem::u8path(segment);
        if (slash == std::string_view::npos) break;
        path.remove_prefix(slash + 1);
    }
    if (root.empty()) return client.respond("404 Not Found");
    if (relative.empty()) relative = "index.html";

    std::error_code error;
    const auto file = std::filesystem::weakly_canonical(root / relative, error);
    if (error) return client.respond("404 Not Found");
    const auto prefix = std::mismatch(root.begin(), root.end(), file.begin(), file.end());
    if (prefix.first != root.end()) return client.respond("403 Forbidden");
    if (!std::filesystem::is_regular_file(file, error)) return client.respond("404 Not Found");
    const auto size = std::filesystem::file_size(file, error);
    if (error) return client.respond("404 Not Found");
    client.file.open(file, std::ios::binary);
    if (!client.file) return client.respond("404 Not Found");
    client.file_remaining = size;
    client.respond("200 OK", mime_type(file));
}

}

class HttpWsServer::Impl {
public:
    explicit Impl(Config config) : config(std::move(config)) {}

    Config config;
    std::filesystem::path static_root;
    std::mutex mutex;
    std::vector<WsEvent> events;
    struct Outgoing {
        std::vector<std::uint64_t> clients;
        Packet packet;
        bool all;
    };
    std::vector<Outgoing> outgoing;
    std::size_t event_bytes = 0;
    std::atomic<bool> active{false};
    std::atomic<std::uint16_t> port{0};
    std::atomic<std::size_t> count{0};

    // Lifecycle owns the listener. Only the I/O thread uses the client sockets.
    Socket listener = invalid_socket;
    std::thread worker;
    std::uint64_t next_client = 1;
    std::map<Socket, Client> clients;
#ifdef _WIN32
    bool winsock_started = false;
#endif

    bool start(std::string* error);
    void stop();
    void run();
    void accept_clients();
    void read(Client& client);
    void write(Client& client);
    void handle_http(Client& client);
    void handle_frames(Client& client);
    bool emit(WsEvent::Kind kind, std::uint64_t id, Bytes payload = {});
    void deliver_outgoing();
    void enqueue(std::vector<std::uint64_t> targets, const Bytes& payload, bool all = false);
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
    active = true;
    try {
        worker = std::thread([this] { run(); });
    } catch (const std::system_error& exception) {
        return fail(exception.what());
    }
    return true;
}

void HttpWsServer::Impl::stop() {
    active = false;
    if (worker.joinable()) worker.join();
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
    std::lock_guard<std::mutex> lock(mutex);
    events.clear();
    outgoing.clear();
    event_bytes = 0;
}

bool HttpWsServer::Impl::emit(WsEvent::Kind kind, std::uint64_t id, Bytes payload) {
    std::lock_guard<std::mutex> lock(mutex);
    if (kind == WsEvent::BinaryMessage &&
        (events.size() >= 4096 || payload.size() > max_pending_bytes - event_bytes)) return false;
    if (kind == WsEvent::Connected && events.size() >= 4096) return false;
    event_bytes += payload.size();
    events.push_back({kind, id, std::move(payload)});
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
    const std::string_view data(reinterpret_cast<const char*>(client.input.data()), client.input.size());
    const auto end = data.find("\r\n\r\n");
    if (end == std::string_view::npos || end >= max_headers) {
        if (data.size() >= max_headers) client.respond("431 Request Header Fields Too Large");
        return;
    }
    const auto line_end = data.find("\r\n");
    const auto request = data.substr(0, line_end);
    const auto first = request.find(' ');
    const auto second = first == std::string_view::npos ? first : request.find(' ', first + 1);
    if (second == std::string_view::npos || request.substr(second + 1) != "HTTP/1.1")
        return client.respond("400 Bad Request");
    if (request.substr(0, first) != "GET") return client.respond("405 Method Not Allowed");
    const auto target = request.substr(first + 1, second - first - 1);
    const auto path = decode_path(target.substr(0, target.find('?')));
    if (!path) return client.respond("403 Forbidden");

    std::map<std::string, std::string> headers;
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
    if ((*path == "/" || *path == "/ws") && has_token(headers["upgrade"], "websocket")) {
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

        if (!emit(WsEvent::Connected, client.id)) return client.respond("503 Service Unavailable");
        client.enqueue(std::make_shared<Bytes>(response.begin(), response.end()));
        client.upgraded = true;
        ++count;
        client.input.erase(client.input.begin(), client.input.begin() + end + 4);
        return;
    }
    if (*path == "/ui-config.json") {
        constexpr auto config_headers = "Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\n";
        const auto json = config.ui_config_json ? config.ui_config_json() : std::nullopt;
        if (json) return client.respond("200 OK", "application/json", *json, config_headers);
        return client.respond("404 Not Found", "application/json", {}, config_headers);
    }
    serve_static(client, static_root, *path);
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
                if (!valid_utf8(payload, 2)) return client.close_frame(1007);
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
            }
            if (fin) {
                const int message_opcode = opcode ? opcode : client.fragmented_opcode;
                client.fragmented_opcode = 0;
                if (message_opcode == 1 && !valid_utf8(payload)) return client.close_frame(1007);
                if (!emit(WsEvent::BinaryMessage, client.id, std::move(payload))) return client.close_frame(1013);
            } else {
                client.fragmented_opcode = opcode;
                client.fragments = std::move(payload);
            }
        }
    }
    input.erase(input.begin(), input.begin() + consumed);
}

void HttpWsServer::Impl::read(Client& client) {
    std::array<std::uint8_t, 16384> buffer;
    const auto size = recv(client.socket, reinterpret_cast<char*>(buffer.data()), static_cast<int>(buffer.size()), 0);
    if (size == 0) {
        client.read_closed = true;
        if (!client.closing) client.dead = true;
    } else if (size < 0) {
        client.dead = !try_again();
    } else {
        client.input.insert(client.input.end(), buffer.begin(), buffer.begin() + size);
        try {
            if (!client.upgraded) handle_http(client);
            if (client.upgraded && !client.closing) handle_frames(client);
        } catch (const std::exception&) {
            if (client.upgraded) client.close_frame(1011);
            else client.respond("500 Internal Server Error");
        }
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
        client.enqueue(std::move(bytes));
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
    if (client.closing) client.finish();
}

void HttpWsServer::Impl::enqueue(std::vector<std::uint64_t> targets, const Bytes& payload, bool all) {
    if (!all && targets.empty()) return;
    auto packet = frame(2, payload);
    std::lock_guard<std::mutex> lock(mutex);
    if (active) outgoing.push_back({std::move(targets), std::move(packet), all});
}

void HttpWsServer::Impl::deliver_outgoing() {
    std::vector<Outgoing> batch;
    {
        std::lock_guard<std::mutex> lock(mutex);
        batch.swap(outgoing);
    }
    for (const auto& item : batch) {
        for (auto& [socket, client] : clients) {
            if (!client.upgraded || client.closing || client.dead) continue;
            if (item.all || std::find(item.clients.begin(), item.clients.end(), client.id) != item.clients.end())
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
        for (const auto& [socket, client] : clients) {
            short interest = 0;
            if (!client.closing && !client.read_closed) interest |= POLLIN;
            if (client.has_output()) interest |= POLLOUT;
            sockets.push_back({socket, interest, 0});
        }
        if (wait_sockets(sockets) < 0) {
            if (try_again()) continue;
            break;
        }
        if (sockets.front().revents & (POLLERR | POLLHUP | POLLNVAL)) break;
        if (sockets.front().revents & POLLIN) accept_clients();
        const auto now = Clock::now();
        for (std::size_t i = 1; i < sockets.size(); ++i) {
            const auto& ready = sockets[i];
            auto found = clients.find(ready.fd);
            auto& client = found->second;
            if (ready.revents & (POLLERR | POLLNVAL)) client.dead = true;
            if (!client.dead && !client.closing && (ready.revents & (POLLIN | POLLHUP))) read(client);
            if (!client.dead && (ready.revents & POLLOUT)) write(client);
            if (client.dead || (client.closing && !client.has_output()) ||
                ((!client.upgraded || client.closing) && now >= client.deadline)) {
                if (client.upgraded) {
                    --count;
                    emit(WsEvent::Disconnected, client.id);
                }
                clients.erase(found);
            }
        }
    }
    clients.clear();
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

void HttpWsServer::broadcast_binary(const Bytes& payload) {
    impl_->enqueue({}, payload, true);
}

void HttpWsServer::broadcast_binary_to(const std::vector<std::uint64_t>& clients, const Bytes& payload) {
    impl_->enqueue(clients, payload);
}

}
