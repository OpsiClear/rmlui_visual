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
#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/session.hpp>
#include <rmlui_visual/sha256.hpp>
#include <rmlui_visual/web_bridge.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>

namespace {

using namespace rmlui_visual;
using Json = nlohmann::json;
using Bytes = std::vector<std::uint8_t>;
using Clock = std::chrono::steady_clock;

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket invalid_socket = INVALID_SOCKET;
void close_socket(Socket socket) { closesocket(socket); }
#else
using Socket = int;
constexpr Socket invalid_socket = -1;
void close_socket(Socket socket) { close(socket); }
#endif

void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

struct Sockets {
    Sockets() {
#ifdef _WIN32
        WSADATA data{};
        check(WSAStartup(MAKEWORD(2, 2), &data) == 0, "WSAStartup failed");
#endif
    }
    ~Sockets() {
#ifdef _WIN32
        WSACleanup();
#endif
    }
};

struct StaticFiles {
    std::filesystem::path root;
    explicit StaticFiles() {
        root = std::filesystem::current_path() /
            ("web-bridge-fixture-" + std::to_string(Clock::now().time_since_epoch().count()));
        check(std::filesystem::create_directory(root), "create static fixture");
        check(std::filesystem::create_directory(root / "static"), "create static child");
        std::ofstream(root / "static/index.html") << "<h1>bridge</h1>";
        std::ofstream(root / "static/test file.mjs") << "export {};";
        std::ofstream(root / "secret.txt") << "private";
        std::error_code error;
        std::filesystem::create_symlink(root / "secret.txt", root / "static/escape.txt", error);
    }
    ~StaticFiles() {
        std::error_code error;
        for (const auto* child : {"static/index.html", "static/test file.mjs", "static/escape.txt", "static",
                 "secret.txt"})
            std::filesystem::remove(root / child, error);
        std::filesystem::remove(root, error);
    }
};

struct Frame {
    int opcode;
    Bytes payload;
};

class Client {
public:
    explicit Client(WebBridge& bridge) : bridge_(bridge) {
        socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        check(socket_ != invalid_socket, "create loopback socket");
        sockaddr_in peer{};
        peer.sin_family = AF_INET;
        peer.sin_port = htons(bridge.port());
        peer.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (connect(socket_, reinterpret_cast<const sockaddr*>(&peer), sizeof(peer)) != 0) {
            close_socket(socket_);
            throw std::runtime_error("connect loopback socket");
        }
#ifdef _WIN32
        DWORD timeout = 5000;
#else
        timeval timeout{5, 0};
#endif
        setsockopt(socket_, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    }
    ~Client() { close_socket(socket_); }
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    void send_text(std::string_view text) { send_all(text.data(), text.size()); }

    std::string headers() {
        const auto deadline = Clock::now() + std::chrono::seconds(5);
        for (;;) {
            const auto end = buffer_.find("\r\n\r\n", offset_);
            if (end != std::string::npos) return take(end + 4 - offset_);
            check(receive(deadline), "EOF while reading headers");
        }
    }

    std::string body_until_close() {
        const auto deadline = Clock::now() + std::chrono::seconds(5);
        while (receive(deadline)) {}
        return take(buffer_.size() - offset_);
    }

    void upgrade(std::string_view path, std::string_view extra_headers = {}) {
        std::string request = "GET " + std::string(path) + " HTTP/1.1\r\nHost: localhost\r\n"
            "Connection: keep-alive, Upgrade\r\nUpgrade: WebSocket\r\nSec-WebSocket-Version: 13\r\n"
            "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
            "Sec-WebSocket-Protocol: viser-v1.0.0, alternative\r\n";
        request += extra_headers;
        request += "\r\n";
        send_text(request);
        const auto response = headers();
        check(response.find("HTTP/1.1 101 Switching Protocols\r\n") == 0, "HTTP upgrade failed: " + response);
        check(response.find("\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n") != std::string::npos,
            "RFC WebSocket accept mismatch");
        check(response.find("\r\nSec-WebSocket-Protocol: viser-v1.0.0\r\n") != std::string::npos,
            "Viser protocol was not echoed");
    }

    void send_frame(int opcode, const Bytes& payload, bool fin = true) {
        Bytes bytes{static_cast<std::uint8_t>((fin ? 0x80 : 0) | opcode)};
        const std::uint64_t size = payload.size();
        if (size <= 125) {
            bytes.push_back(static_cast<std::uint8_t>(0x80 | size));
        } else {
            bytes.push_back(size <= 65535 ? 0xfe : 0xff);
            for (int shift = size <= 65535 ? 8 : 56; shift >= 0; shift -= 8)
                bytes.push_back(static_cast<std::uint8_t>(size >> shift));
        }
        constexpr std::array<std::uint8_t, 4> mask{0x15, 0xe4, 0xa3, 0x6f};
        bytes.insert(bytes.end(), mask.begin(), mask.end());
        for (std::size_t i = 0; i < payload.size(); ++i) bytes.push_back(payload[i] ^ mask[i % mask.size()]);
        send_all(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }

    void send_message(const Json& message) { send_frame(2, Json::to_msgpack(message)); }

    Frame read_frame() {
        const auto deadline = Clock::now() + std::chrono::seconds(5);
        const auto header = read_exactly(2, deadline);
        check((header[0] & 0xf0) == 0x80 && (header[1] & 0x80) == 0, "invalid server frame flags");
        std::uint64_t length = header[1] & 0x7f;
        if (length >= 126) {
            const auto extended = read_exactly(length == 126 ? 2 : 8, deadline);
            length = 0;
            for (unsigned char byte : extended) length = (length << 8) | byte;
        }
        check(length <= 16 * 1024 * 1024, "invalid server frame size");
        const auto payload = read_exactly(static_cast<std::size_t>(length), deadline);
        return {header[0] & 0xf, Bytes(payload.begin(), payload.end())};
    }

    Json raw_batch() {
        const auto frame = read_frame();
        check(frame.opcode == 2, "expected binary frame");
        return Json::from_msgpack(frame.payload);
    }

    Json batch(bool replay = false, bool allow_same_generation = false) {
        const auto data = raw_batch();
        check(data.at("messages").is_array() && data.at("timestampSec").is_number_float(), "invalid batch");
        check(replay ? data.at("replayBroadcast") == true : !data.contains("replayBroadcast"), "invalid replay flag");
        const auto generation = data.at("broadcastGeneration").get<std::uint64_t>();
        check(allow_same_generation ? generation >= generation_ : generation > generation_,
            "broadcast generation did not advance");
        generation_ = generation;
        return data.at("messages");
    }

private:
    WebBridge& bridge_;
    Socket socket_;
    std::string buffer_;
    std::size_t offset_ = 0;
    std::uint64_t generation_ = 0;

    void send_all(const char* bytes, std::size_t size) {
        while (size) {
#ifdef MSG_NOSIGNAL
            constexpr int flags = MSG_NOSIGNAL;
#else
            constexpr int flags = 0;
#endif
            const auto sent = send(socket_, bytes, static_cast<int>(std::min<std::size_t>(size, 65536)), flags);
            check(sent > 0, "TCP send failed");
            bytes += sent;
            size -= sent;
        }
    }

    bool receive(Clock::time_point deadline) {
        while (Clock::now() < deadline) {
            bridge_.poll();
#ifdef _WIN32
            WSAPOLLFD ready{socket_, POLLIN, 0};
            const int result = WSAPoll(&ready, 1, 5);
#else
            pollfd ready{socket_, POLLIN, 0};
            const int result = poll(&ready, 1, 5);
#endif
            check(result >= 0, "socket poll failed");
            if (result == 0) continue;
            std::array<char, 64 * 1024> chunk;
            const auto received = recv(socket_, chunk.data(), static_cast<int>(chunk.size()), 0);
            check(received >= 0, "TCP receive failed");
            buffer_.append(chunk.data(), static_cast<std::size_t>(received));
            return received != 0;
        }
        throw std::runtime_error("TCP receive timed out");
    }

    std::string take(std::size_t length) {
        auto result = buffer_.substr(offset_, length);
        offset_ += length;
        if (offset_ == buffer_.size()) {
            buffer_.clear();
            offset_ = 0;
        }
        return result;
    }

    std::string read_exactly(std::size_t length, Clock::time_point deadline) {
        while (buffer_.size() - offset_ < length) check(receive(deadline), "EOF while reading frame");
        return take(length);
    }
};

Json message(const Json& batch, std::string_view type) {
    for (const auto& item : batch)
        if (item.at("type").get_ref<const std::string&>() == type) return item;
    throw std::runtime_error("Missing " + std::string(type));
}

std::pair<std::string, std::string> get(WebBridge& bridge, std::string_view path) {
    Client client(bridge);
    client.send_text("GET " + std::string(path) + " HTTP/1.1\r\nHost: localhost\r\n\r\n");
    auto headers = client.headers();
    return {std::move(headers), client.body_until_close()};
}

template <typename Condition>
void pump(WebBridge& bridge, Condition condition, const char* failure) {
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    while (!condition() && Clock::now() < deadline) {
        bridge.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(condition(), failure);
}

void test(const std::filesystem::path& config_path) {
    Sockets sockets;
    StaticFiles files;
    auto loaded = load_ui_config_file(config_path);
    check(bool(loaded), loaded.error);
    auto layout = build_view_layout(*loaded.config);
    Document document;
    document.apply(Change().create("world", "scene").create_child("world", "camera", "camera"));
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    operators.add({"doc.createObject", "Create", "Document"},
        [](const Document&, const OperatorParams& params, const ActionContext& context) {
            check(context.view == "scene.tree", "operator context was not passed through");
            return Change().create_child("world", std::get<std::string>(params.at("id")), "mesh");
        });
    operators.add({"doc.setProperty", "Set Property", "Document"},
        [](const Document&, const OperatorParams& params, const ActionContext&) {
            Change change;
            for (const auto& [name, value] : params) change.set("world", name, value);
            return change;
        });
    actions.add({"action.layout", "Move Sidebar", "Layout"}, [&] { layout.set_sidebar_position(SideBarPosition::Left); });

    EvaluatedView evaluated(document);
    double override_x = 12.5;
    evaluated.add_provider({"test.driver", 100, [&](const Document& doc, Time time, OverrideSink& sink) {
        if (!doc.contains("camera") || time.flicks == 0) return;
        sink.set("camera", "offset", override_x + static_cast<double>(time.flicks));
    }});
    document.apply(Change().set("camera", "offset", 1.0));

    WebBridgeOptions options;
    options.port = 0;
    options.static_dir = files.root / "static";
    options.ui_config = std::move(loaded.config);
    WebBridgeHost host;
    host.document = &document;
    host.undo = &undo;
    host.actions = &actions;
    host.operators = &operators;
    host.layout = &layout;
    host.evaluated = &evaluated;
    std::atomic<int> wakes{0};
    host.on_wake = [&] { ++wakes; };
    unsigned layout_changes = 0;
    host.on_layout_changed = [&] { ++layout_changes; };
    std::string property, interaction;
    host.on_property_change = [&](auto view, auto field, auto value, auto draft) {
        property = std::string(view) + '/' + std::string(field) + '/' + std::string(value) + '/' + std::string(draft);
    };
    host.on_collection_interaction = [&](auto view, auto row, bool expand) {
        interaction = std::string(view) + '/' + std::string(row) + (expand ? "/expand" : "");
    };
    WebSelectionState last_selection;
    host.on_selection_change = [&](const WebSelectionState& next) { last_selection = next; };
    WebTimelineCommand last_timeline_command;
    host.on_timeline_command = [&](const WebTimelineCommand& command) { last_timeline_command = command; };
    Bytes custom;
    host.on_custom_message = [&](std::uint64_t, const Bytes& bytes) { custom = bytes; };
    const auto base_listeners = document.listener_count();
    WebBridge bridge(std::move(options), std::move(host));
    std::string error;
    if (!bridge.start(&error)) throw std::runtime_error(error);
    check(bridge.running() && bridge.port() != 0, "ephemeral port was not opened");

    const auto index = get(bridge, "/");
    check(index.first.find("HTTP/1.1 200 OK\r\n") == 0 && index.second == "<h1>bridge</h1>", "index response");
    const auto script = get(bridge, "/test%20file.mjs?cache=1");
    check(script.first.find("Content-Type: text/javascript\r\n") != std::string::npos && script.second == "export {};",
        "encoded static path or script MIME type");
    const auto config = get(bridge, "/ui-config.json");
    check(config.first.find("Content-Type: application/json; charset=utf-8\r\n") != std::string::npos &&
        config.first.find("Access-Control-Allow-Origin: *\r\n") != std::string::npos &&
        config.first.find("Cache-Control: no-store\r\n") != std::string::npos &&
        Json::parse(config.second).at("schemaVersion") == 1, "config response");
    for (const auto* path : {"/../secret.txt", "/%2e%2E/secret.txt", "/%5c..%5csecret.txt", "/escape.txt"}) {
        const auto response = get(bridge, path);
        check(response.first.find("HTTP/1.1 403 ") == 0 || response.first.find("HTTP/1.1 404 ") == 0,
            std::string("private file path was served: ") + path);
    }

    CollectionSnapshot collection;
    collection.id = "scene.tree";
    collection.label = "Scene";
    bridge.publish_collection(collection);
    UiPropertyFieldConfig field;
    field.id = "amount";
    field.label = "Amount";
    field.kind = UiPropertyKind::Integer;
    field.value_json = "7";
    bridge.publish_property_panel("inspector.properties", {field});
    bridge.publish_selection({"camera", {"camera"}});
    bridge.publish_timeline({"seq-1", 100, 0, 1000, 24, 1, false, true, {100, 500}});

    Client a(bridge);
    a.upgrade("/");
    const auto initial = a.batch(true);
    check(wakes.load() > 0, "on_wake did not fire on client connect");
    check(message(initial, "WorkbenchConfigMessage").at("config") == Json::parse(config.second), "replayed config");
    check(message(initial, "ThemeTokensMessage").at("theme").at("type") == "dark", "replayed theme");
    check(message(initial, "LayoutSnapshotMessage").at("snapshot") == layout.serialize(), "replayed layout");
    check(message(initial, "DocumentSnapshotMessage").at("objects").at("world").at("children") ==
        Json::array({"camera"}), "replayed document");
    check(message(initial, "CollectionSnapshotMessage").at("snapshot").at("id") == "scene.tree", "replayed collection");
    check(message(initial, "PropertyPanelMessage").at("fields").at(0).at("value") == 7, "replayed property panel");
    check(message(initial, "SelectionSnapshotMessage").at("primary") == "camera" &&
        message(initial, "SelectionSnapshotMessage").at("objects") == Json::array({"camera"}), "replayed selection");
    check(message(initial, "TimelineStateMessage").at("sequenceId") == "seq-1" &&
        message(initial, "TimelineStateMessage").at("keyTimesFlicks") == Json::array({100, 500}), "replayed timeline");
    check(message(initial, "EvaluatedValuesMessage").at("values").empty(), "initial evaluated values should be empty");

    Client b(bridge);
    b.upgrade("/ws?resume_broadcast_generation=99");
    b.batch(true);
    check(bridge.client_count() == 2, "two upgraded clients");

    const auto patch_both = [&] {
        const auto first = message(a.batch(), "DocumentPatchMessage");
        const auto second = message(b.batch(), "DocumentPatchMessage");
        check(first == second && first.at("revision") == document.revision(), "patch fan-out or revision mismatch");
        return first;
    };
    a.send_message({{"type", "WorkbenchOperatorInvokeMessage"}, {"id", "doc.createObject"},
        {"params", {{"id", "mesh"}}}, {"context", {{"view", "scene.tree"}}}});
    auto patch = patch_both();
    check(document.contains("mesh") && patch.at("objects").at("mesh").at("parent") == "world" &&
        patch.at("objects").at("world").at("children") == Json::array({"camera", "mesh"}), "created child patch");

    document.apply(Change().set("world", "label", std::string("native")));
    patch = patch_both();
    check(!patch.at("objects").contains("world") &&
        patch.at("propertyPatches").at("world").at("label") == "native", "native property patch");

    document.apply(Change().unset("world", "label"));
    patch = patch_both();
    check(!patch.at("objects").contains("world") &&
        patch.at("propertyPatches").at("world").at("label").is_null(), "unset property patch");

    auto updated_layout = layout;
    updated_layout.set_sidebar_position(SideBarPosition::Right);
    a.send_message({{"type", "WorkbenchLayoutUpdateMessage"}, {"snapshot", updated_layout.serialize()}});
    check(message(a.batch(), "LayoutSnapshotMessage") == message(b.batch(), "LayoutSnapshotMessage") &&
        layout.sidebar_position() == SideBarPosition::Right && layout_changes == 1, "layout update");
    a.send_message({{"type", "WorkbenchActionInvokeMessage"}, {"id", "action.layout"}});
    check(message(a.batch(), "LayoutSnapshotMessage") == message(b.batch(), "LayoutSnapshotMessage") &&
        layout.sidebar_position() == SideBarPosition::Left && layout_changes == 2, "layout action");

    a.send_message({{"type", "WorkbenchUndoRedoMessage"}, {"operation", "undo"}});
    patch = patch_both();
    check(!document.contains("mesh") && patch.at("changes").at(0).at("removed") == true &&
        patch.at("objects").at("world").at("children") == Json::array({"camera"}), "undo patch");
    a.send_message({{"type", "WorkbenchUndoRedoMessage"}, {"operation", "redo"}});
    patch = patch_both();
    check(document.contains("mesh") && patch.at("changes").at(0).at("created") == true, "redo patch");

    const auto params = Json{{"integer", {{"$type", "int"}, {"value", -13}}}, {"real", 1.25}, {"flag", true},
        {"vector", {{"$type", "vec3"}, {"value", {1, 2, 3}}}},
        {"transform", {{"$type", "transform"}, {"translation", {1, 2, 3}}, {"rotation", {4, 5, 6}},
            {"scale", {1, 1, 1}}}},
        {"color", {{"$type", "color"}, {"value", "#FF00FF80"}}},
        {"target", {{"$type", "ref"}, {"id", "camera"}}}, {"time", {{"$type", "time"}, {"flicks", 200}}},
        {"label", std::string(256, 'a')}};
    const auto encoded = Json::to_msgpack(
        Json{{"type", "WorkbenchOperatorInvokeMessage"}, {"id", "doc.setProperty"}, {"params", params}});
    const auto middle = encoded.begin() + encoded.size() / 2;
    a.send_frame(2, Bytes(encoded.begin(), middle), false);
    a.send_frame(9, {1, 2, 3});
    const auto pong = a.read_frame();
    check(pong.opcode == 10 && pong.payload == Bytes({1, 2, 3}), "interleaved ping/pong");
    a.send_frame(0, Bytes(middle, encoded.end()));
    patch = patch_both();
    check(!patch.at("objects").contains("world") &&
        patch.at("propertyPatches").at("world") == params, "fragmented typed parameters propertyPatches");

    a.send_message({{"type", "WorkbenchPropertyChangeMessage"}, {"viewId", "inspector"}, {"fieldId", "amount"},
        {"value", 7}, {"draft", "007"}});
    a.send_message({{"type", "WorkbenchCollectionInteractionMessage"}, {"viewId", "scene"}, {"rowId", "mesh"},
        {"expandToggle", true}});
    const int wakes_before = wakes.load();
    a.send_message({{"type", "WorkbenchSelectionUpdateMessage"}, {"primary", "mesh"}, {"objects", {"camera", "mesh"}}});
    pump(bridge, [&] { return last_selection.primary == "mesh"; }, "selection callback");
    check(wakes.load() > wakes_before && last_selection.objects == std::vector<std::string>({"camera", "mesh"}),
        "selection objects or wake");
    a.send_message({{"type", "WorkbenchTimelineCommandMessage"}, {"command", "seek"}, {"timeFlicks", 250},
        {"frames", -2}});
    pump(bridge, [&] { return last_timeline_command.command == "seek"; }, "timeline command callback");
    check(last_timeline_command.time_flicks == 250 && last_timeline_command.frames == -2, "timeline command payload");

    evaluated.set_time(Time{5});
    bridge.publish_evaluated();
    for (auto* client : {&a, &b}) {
        const auto ev = message(client->batch(), "EvaluatedValuesMessage");
        check(ev.at("timeFlicks") == 5 && ev.at("values").at("camera").at("offset") == 17.5,
            "broadcast evaluated overrides");
    }

    bridge.publish_status_bar({{"studio.status", "Ready", "Status tooltip", "action.layout", 50, false, false}});
    for (auto* client : {&a, &b}) {
        const auto status = message(client->batch(), "StatusBarSnapshotMessage");
        check(status.at("items").size() == 1 && status.at("items").at(0).at("id") == "studio.status" &&
            status.at("items").at(0).at("text") == "Ready", "broadcast status bar snapshot");
    }

    const auto passthrough = Json::to_msgpack(Json{{"type", "CustomMessage"}, {"payload", Json::binary(Bytes(70000, 4))}});
    a.send_frame(2, passthrough);
    pump(bridge, [&] { return custom == passthrough; }, "custom message with 64-bit frame length");
    check(property == "inspector/amount/7/007" && interaction == "scene/mesh/expand", "owner-thread callbacks");

    // Queue more than a typical socket send buffer before either client reads.
    const auto large = Json{{"payload", Json::binary(Bytes(4 * 1024 * 1024, 0xb7))}};
    bridge.broadcast_viser_message_msgpack("CustomMessage", Json::to_msgpack(large));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    for (auto* client : {&a, &b}) {
        const auto custom_message = message(client->batch(), "CustomMessage");
        check(custom_message.at("payload") == large.at("payload"), "large partially written outbound frame");
    }

    Document replacement;
    replacement.apply(Change().create("replacement", "scene"));
    document.replace(std::move(replacement));
    patch = patch_both();
    check(patch.at("replaced") == true && patch.at("objects").size() == 1 &&
        patch.at("objects").contains("replacement"), "replacement patch");

    a.send_frame(8, {3, 232});
    const auto closed = a.read_frame();
    check(closed.opcode == 8 && closed.payload == Bytes({3, 232}) && a.body_until_close().empty(), "close handshake");
    pump(bridge, [&] { return bridge.client_count() == 1; }, "disconnect count");
    bridge.stop();
    check(!bridge.running() && bridge.port() == 0 && bridge.client_count() == 0 &&
        document.listener_count() == base_listeners, "stop or document unsubscription");
    check(bridge.start(), "restart");
    Client restarted(bridge);
    restarted.upgrade("/");
    const auto restarted_batch = restarted.batch(true);
    check(message(restarted_batch, "DocumentSnapshotMessage").at("objects").contains("replacement"),
        "restarted snapshot");
    check(message(restarted_batch, "StatusBarSnapshotMessage").at("items").at(0).at("id") == "studio.status",
        "restarted status bar replay");
}

std::string decode_chunked_body(std::string_view raw) {
    std::string out;
    std::size_t pos = 0;
    while (pos < raw.size()) {
        const auto crlf = raw.find("\r\n", pos);
        check(crlf != std::string_view::npos, "invalid chunk header");
        std::size_t len = 0;
        for (const char c : raw.substr(pos, crlf - pos)) {
            len <<= 4;
            if (c >= '0' && c <= '9') len |= static_cast<std::size_t>(c - '0');
            else if (c >= 'a' && c <= 'f') len |= static_cast<std::size_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') len |= static_cast<std::size_t>(c - 'A' + 10);
            else check(false, "invalid chunk hex size");
        }
        pos = crlf + 2;
        if (len == 0) break;
        check(pos + len + 2 <= raw.size(), "truncated chunk payload");
        out.append(raw.substr(pos, len));
        pos += len + 2;
    }
    return out;
}

void test_http_and_resume(const std::filesystem::path& config_path) {
    Document document;
    document.apply(Change().create("world", "scene"));
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);

    WebBridgeOptions options;
    options.host = "127.0.0.1";
    options.port = 0;
    options.auth_token = "top-secret-token";
    auto loaded = load_ui_config_file(config_path);
    check(static_cast<bool>(loaded), "ui config fixture");
    options.ui_config = std::move(loaded.config);

    WebBridgeHost host;
    host.document = &document;
    host.undo = &undo;
    host.operators = &operators;
    host.actions = &actions;
    host.on_http_request = [](const WebHttpRequest& req) -> std::optional<WebHttpResponse> {
        if (req.method == "POST" && req.path == "/api/echo") {
            WebHttpResponse res;
            res.content_type = "application/octet-stream";
            res.body = req.body;
            return res;
        }
        if (req.method == "GET" && req.path == "/api/stream") {
            auto count = std::make_shared<int>(0);
            WebHttpResponse res;
            res.content_type = "text/plain";
            res.stream_next = [count]() -> Bytes {
                if (*count == 0) {
                    ++(*count);
                    const std::string part = "hello-";
                    return Bytes(part.begin(), part.end());
                }
                if (*count == 1) {
                    ++(*count);
                    const std::string part = "stream";
                    return Bytes(part.begin(), part.end());
                }
                return {};
            };
            return res;
        }
        return std::nullopt;
    };

    WebBridge bridge(std::move(options), std::move(host));
    check(bridge.start(), "start secured bridge");

    // CORS preflight OPTIONS
    {
        Client client(bridge);
        client.send_text("OPTIONS /api/echo HTTP/1.1\r\nHost: localhost\r\n\r\n");
        const auto h = client.headers();
        check(h.find("HTTP/1.1 204 No Content\r\n") == 0 &&
            h.find("Access-Control-Allow-Methods: GET, HEAD, POST, OPTIONS") != std::string::npos,
            "CORS OPTIONS preflight");
    }

    // HEAD /ui-config.json
    {
        Client client(bridge);
        client.send_text("HEAD /ui-config.json HTTP/1.1\r\nHost: localhost\r\n\r\n");
        const auto h = client.headers();
        const auto body = client.body_until_close();
        check(h.find("HTTP/1.1 200 OK\r\n") == 0 && h.find("Content-Length:") != std::string::npos && body.empty(),
            "HEAD ui-config.json returns headers without body");
    }

    // Unauthorized POST fails with 401
    {
        Client client(bridge);
        client.send_text("POST /api/echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\nping");
        const auto h = client.headers();
        check(h.find("HTTP/1.1 401 Unauthorized\r\n") == 0, "unauthenticated POST denied");
    }

    // Authorized POST round-trip
    {
        Client client(bridge);
        client.send_text("POST /api/echo HTTP/1.1\r\nHost: localhost\r\n"
            "Authorization: Bearer top-secret-token\r\nContent-Length: 7\r\n\r\npayload");
        const auto h = client.headers();
        const auto body = client.body_until_close();
        check(h.find("HTTP/1.1 200 OK\r\n") == 0 && body == "payload", "POST body round-trip");
    }

    // Streaming chunked HTTP response via ?token=
    {
        Client client(bridge);
        client.send_text("GET /api/stream?token=top-secret-token HTTP/1.1\r\nHost: localhost\r\n\r\n");
        const auto h = client.headers();
        const auto body = client.body_until_close();
        check(h.find("Transfer-Encoding: chunked") != std::string::npos &&
            decode_chunked_body(body) == "hello-stream", "chunked HTTP response stream");
    }

    // Unauthorized WebSocket fails with 401
    {
        Client client(bridge);
        client.send_text("GET / HTTP/1.1\r\nHost: localhost\r\nConnection: Upgrade\r\n"
            "Upgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n");
        const auto h = client.headers();
        check(h.find("HTTP/1.1 401 Unauthorized\r\n") == 0, "unauthenticated WS denied");
    }

    // Authorized WebSocket + resume_broadcast_generation
    Client initial(bridge);
    initial.upgrade("/?token=top-secret-token");
    const auto first_batch = initial.raw_batch();
    const auto gen1 = first_batch.at("broadcastGeneration").get<std::uint64_t>();
    check(first_batch.at("replayBroadcast") == true && gen1 == 1, "initial generation");

    // Exact up-to-date resume
    {
        Client resumed(bridge);
        resumed.upgrade("/?token=top-secret-token&resume_broadcast_generation=1");
        const auto batch = resumed.raw_batch();
        check(batch.at("replayBroadcast") == false && batch.at("broadcastGeneration") == 1 &&
            batch.at("messages").empty(), "exact up-to-date resume");
    }

    // Apply two changes -> generations 2 and 3, then resume from generation 1
    document.apply(Change().set("world", "a", std::int64_t{1}));
    bridge.poll();
    document.apply(Change().set("world", "b", std::int64_t{2}));
    bridge.poll();

    {
        Client resumed(bridge);
        resumed.upgrade("/?token=top-secret-token&resume_broadcast_generation=1");
        const auto ack = resumed.raw_batch();
        check(ack.at("replayBroadcast") == false && ack.at("broadcastGeneration") == 1 && ack.at("messages").empty(),
            "delta resume handshake");
        const auto miss2 = resumed.raw_batch();
        const auto miss3 = resumed.raw_batch();
        check(!miss2.contains("replayBroadcast") && miss2.at("broadcastGeneration") == 2 &&
            miss2.at("messages").at(0).at("propertyPatches").at("world").at("a").at("value") == 1,
            "replayed missed generation 2");
        check(!miss3.contains("replayBroadcast") && miss3.at("broadcastGeneration") == 3 &&
            miss3.at("messages").at(0).at("propertyPatches").at("world").at("b").at("value") == 2,
            "replayed missed generation 3");
    }

    // Overflow ring buffer (>256 broadcasts) -> stale generation falls back to full replay
    for (int i = 0; i < 270; ++i) {
        document.apply(Change().set("world", "counter", std::int64_t{i}));
        bridge.poll();
    }
    {
        Client fallback(bridge);
        fallback.upgrade("/?token=top-secret-token&resume_broadcast_generation=1");
        const auto batch = fallback.raw_batch();
        check(batch.at("replayBroadcast") == true && batch.at("broadcastGeneration").get<std::uint64_t>() > 270 &&
            message(batch.at("messages"), "DocumentSnapshotMessage").at("objects").at("world").at("properties")
                .at("counter").at("value") == 269,
            "stale generation fell back to full snapshot replay");
    }
}

void test_blobs(const std::filesystem::path& config_path) {
    Sockets sockets;
    Document document;
    document.apply(Change().create("world", "scene"));
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    operators.add({"blob.set", "Set Blob", "Blob"},
        [](const Document&, const OperatorParams& params, const ActionContext&) {
            return Change().set(std::get<std::string>(params.at("object")), "data", params.at("data"));
        });

    auto loaded = load_ui_config_file(config_path);
    check(static_cast<bool>(loaded), "blob test ui config fixture");
    WebBridgeOptions options;
    options.host = "127.0.0.1";
    options.port = 0;
    options.auth_token = "blob-secret";
    options.ui_config = std::move(loaded.config);

    WebBridgeHost host;
    host.document = &document;
    host.undo = &undo;
    host.operators = &operators;
    host.actions = &actions;

    WebBridge bridge(std::move(options), std::move(host));
    check(bridge.start(), "start blob bridge");

    // 72,000 bytes (> 64 KiB chunk size) to test streamed GET /blobs/<hash>.
    std::string raw(72000, '\0');
    for (std::size_t i = 0; i < raw.size(); ++i) {
        raw[i] = static_cast<char>((i * 131 + 17) & 0xff);
    }
    const std::string expected_hash = sha256_hex(
        reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size());

    // 1. Unauthorized POST /blobs denied with 401.
    {
        Client client(bridge);
        client.send_text("POST /blobs HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\nping");
        check(client.headers().find("HTTP/1.1 401 Unauthorized\r\n") == 0, "unauthenticated POST /blobs denied");
    }

    // 2. Authorized POST /blobs returns SHA-256 hash and byteSize.
    std::string returned_hash;
    {
        Client client(bridge);
        client.send_text("POST /blobs HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer blob-secret\r\n"
            "Content-Type: application/octet-stream\r\nContent-Length: " + std::to_string(raw.size()) +
            "\r\n\r\n" + raw);
        const auto h = client.headers();
        const auto body = Json::parse(client.body_until_close());
        check(h.find("HTTP/1.1 200 OK\r\n") == 0, "POST /blobs succeeded");
        returned_hash = body.at("hash").get<std::string>();
        check(returned_hash == expected_hash && body.at("byteSize") == raw.size(),
            "POST /blobs returned matching hash and byteSize");
    }

    // 3. Invoke operator referencing uploaded hash via WS and verify DocumentPatchMessage metadata.
    Client ws(bridge);
    ws.upgrade("/?token=blob-secret");
    (void)ws.batch(true);

    const std::int64_t float_count = static_cast<std::int64_t>(raw.size() / 4);
    ws.send_frame(2, Json::to_msgpack(Json{
        {"type", "WorkbenchOperatorInvokeMessage"},
        {"id", "blob.set"},
        {"params", {
            {"object", "world"},
            {"data", {
                {"$type", "blob"},
                {"hash", returned_hash},
                {"dtype", "float32"},
                {"shape", {float_count, 1}},
                {"mime", "application/octet-stream"},
            }},
        }},
    }));
    pump(bridge, [&] {
        const auto* val = document.get("world", "data");
        return val && std::holds_alternative<Blob>(*val);
    }, "operator stored blob by uploaded hash");

    const auto patch_msg = message(ws.batch(), "DocumentPatchMessage");
    const auto& blob_meta = patch_msg.at("propertyPatches").at("world").at("data");
    check(blob_meta.at("$type") == "blob" && blob_meta.at("hash") == expected_hash &&
        blob_meta.at("dtype") == "float32" && blob_meta.at("byteSize") == raw.size() &&
        blob_meta.at("mime") == "application/octet-stream" && blob_meta.at("shape").at(0) == float_count,
        "DocumentPatchMessage carries blob metadata");

    // 4. HEAD /blobs/<hash> returns immutable Cache-Control and exact Content-Length without body.
    {
        Client client(bridge);
        client.send_text("HEAD /blobs/" + expected_hash +
            " HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer blob-secret\r\n\r\n");
        const auto h = client.headers();
        const auto body = client.body_until_close();
        check(h.find("HTTP/1.1 200 OK\r\n") == 0 &&
            h.find("Cache-Control: public, max-age=31536000, immutable") != std::string::npos &&
            h.find("Content-Length: " + std::to_string(raw.size())) != std::string::npos &&
            body.empty(),
            "HEAD /blobs/<hash> headers and empty body");
    }

    // 5. GET /blobs/<hash> streams exact bytes chunked.
    {
        Client client(bridge);
        client.send_text("GET /blobs/" + expected_hash + "?token=blob-secret HTTP/1.1\r\nHost: localhost\r\n\r\n");
        const auto h = client.headers();
        const auto body = decode_chunked_body(client.body_until_close());
        check(h.find("HTTP/1.1 200 OK\r\n") == 0 &&
            h.find("Cache-Control: public, max-age=31536000, immutable") != std::string::npos &&
            body == raw,
            "GET /blobs/<hash> streamed exact bytes");
    }

    // 6. Missing blob hash returns 404 Not Found.
    {
        Client client(bridge);
        client.send_text("GET /blobs/" + std::string(64, '0') +
            "?token=blob-secret HTTP/1.1\r\nHost: localhost\r\n\r\n");
        check(client.headers().find("HTTP/1.1 404 Not Found\r\n") == 0, "missing blob returns 404");
    }

    // 7. Inline MessagePack binary blob creates Blob and becomes fetchable via GET /blobs/<hash>.
    const Bytes inline_bytes = {1, 2, 3, 4};
    const std::string inline_hash = sha256_hex(inline_bytes.data(), inline_bytes.size());
    ws.send_frame(2, Json::to_msgpack(Json{
        {"type", "WorkbenchOperatorInvokeMessage"},
        {"id", "blob.set"},
        {"params", {
            {"object", "world"},
            {"data", {
                {"$type", "blob"},
                {"dtype", "uint8"},
                {"shape", {4}},
                {"data", Json::binary(inline_bytes)},
            }},
        }},
    }));
    pump(bridge, [&] {
        const auto* val = document.get("world", "data");
        const auto* b = val ? std::get_if<Blob>(val) : nullptr;
        return b && b->hash == inline_hash;
    }, "inline msgpack binary blob applied");

    const auto inline_patch = message(ws.batch(), "DocumentPatchMessage");
    check(inline_patch.at("propertyPatches").at("world").at("data").at("hash") == inline_hash,
        "inline msgpack blob patch broadcasted new hash");

    {
        Client client(bridge);
        client.send_text("GET /blobs/" + inline_hash + "?token=blob-secret HTTP/1.1\r\nHost: localhost\r\n\r\n");
        const auto h = client.headers();
        const auto body = decode_chunked_body(client.body_until_close());
        const Bytes got(body.begin(), body.end());
        check(h.find("HTTP/1.1 200 OK\r\n") == 0 && got == inline_bytes,
            "GET /blobs/<inline_hash> returned inline binary payload");
    }
}

void test_stream_channel(const std::filesystem::path& config_path) {
    Sockets sockets;
    Document document;
    document.apply(Change().create("world", "scene"));
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);

    std::string stream_object, stream_prop;
    std::optional<DocumentValue> stream_value;
    int stream_callbacks = 0;

    auto loaded = load_ui_config_file(config_path);
    check(static_cast<bool>(loaded), "stream test ui config fixture");
    WebBridgeOptions options;
    options.host = "127.0.0.1";
    options.port = 0;
    options.ui_config = std::move(loaded.config);

    WebBridgeHost host;
    host.document = &document;
    host.undo = &undo;
    host.operators = &operators;
    host.actions = &actions;
    host.on_stream_override = [&](std::string_view obj, std::string_view prop, std::optional<DocumentValue> val) {
        stream_object = std::string(obj);
        stream_prop = std::string(prop);
        stream_value = std::move(val);
        ++stream_callbacks;
    };

    WebBridge bridge(std::move(options), std::move(host));
    check(bridge.start(), "start stream bridge");

    Client ws(bridge);
    ws.upgrade("/");
    (void)ws.batch(true);

    // Outbound WorkbenchStreamOverrideMessage routes to on_stream_override.
    ws.send_frame(2, Json::to_msgpack(Json{
        {"type", "WorkbenchStreamOverrideMessage"},
        {"object", "world"},
        {"property", "transform"},
        {"value", {
            {"$type", "transform"},
            {"translation", {1.5, 2.5, 3.5}},
            {"rotation", {0.0, 0.0, 0.0}},
            {"scale", {1.0, 1.0, 1.0}},
        }},
    }));
    pump(bridge, [&] { return stream_callbacks == 1; }, "WorkbenchStreamOverrideMessage delivered");
    const auto* streamed_t = stream_value ? std::get_if<Transform>(&*stream_value) : nullptr;
    check(stream_object == "world" && stream_prop == "transform" && streamed_t && streamed_t->translation.x == 1.5,
        "stream override callback received transform");

    // Publish StreamFrameMessage containing a Transform and a streamed Blob; verify WS broadcast + replay + GET /blobs.
    const Bytes frame_bytes = {10, 20, 30, 40, 50, 60};
    const Blob frame_blob = Blob::from_bytes(frame_bytes, BlobDType::UInt8, {6}, "application/octet-stream");
    std::map<std::string, Properties, std::less<>> overrides;
    overrides["world"]["transform"] = Transform{{2.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {1.0, 1.0, 1.0}};
    overrides["world"]["points"] = frame_blob;
    bridge.publish_stream_frame(7, overrides);

    const auto stream_msg = message(ws.batch(), "StreamFrameMessage");
    check(stream_msg.at("sequence") == 7 &&
        stream_msg.at("overrides").at("world").at("transform").at("translation").at(0) == 2.0 &&
        stream_msg.at("overrides").at("world").at("points").at("hash") == frame_blob.hash,
        "StreamFrameMessage broadcasted sequence, transform, and blob metadata");

    {
        Client http(bridge);
        http.send_text("GET /blobs/" + frame_blob.hash + " HTTP/1.1\r\nHost: localhost\r\n\r\n");
        const auto h = http.headers();
        const auto body = decode_chunked_body(http.body_until_close());
        const Bytes got(body.begin(), body.end());
        check(h.find("HTTP/1.1 200 OK\r\n") == 0 && got == frame_bytes,
            "streamed blob indexed in BlobStore before broadcast");
    }

    // Reconnecting client receives StreamFrameMessage inside initial replay.
    {
        Client reconnected(bridge);
        reconnected.upgrade("/");
        const auto replay_batch = reconnected.batch(true);
        const auto replayed = message(replay_batch, "StreamFrameMessage");
        check(replayed.at("sequence") == 7 &&
            replayed.at("overrides").at("world").at("points").at("hash") == frame_blob.hash,
            "reconnecting client replayed latest StreamFrameMessage");
    }
}

void test_operator_result_acks(const std::filesystem::path& config_path) {
    Sockets sockets;
    StaticFiles files;
    auto loaded = load_ui_config_file(config_path);
    check(bool(loaded), loaded.error);
    Document document;
    document.apply(Change().create("world", "scene"));
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    operators.add({"doc.createObject", "Create", "Document"},
        [](const Document& doc, const OperatorParams& params, const ActionContext&) {
            const auto id = std::get<std::string>(params.at("id"));
            if (doc.contains(id)) throw std::invalid_argument("Already exists.");
            return Change().create_child("world", id, "mesh");
        });

    WebBridgeOptions options;
    options.port = 0;
    options.static_dir = files.root / "static";
    options.ui_config = std::move(loaded.config);
    WebBridgeHost host;
    host.document = &document;
    host.undo = &undo;
    host.actions = &actions;
    host.operators = &operators;

    WebBridge bridge(std::move(options), std::move(host));
    check(bridge.start(), "start failed");
    Client ws(bridge);
    ws.upgrade("/");
    (void)ws.batch(true);

    // 1. Successful operator with requestId sends patch first, then ack with done=true and created list.
    ws.send_message({{"type", "WorkbenchOperatorInvokeMessage"}, {"id", "doc.createObject"},
        {"requestId", "r-ok"}, {"params", {{"id", "box-1"}}}});
    const auto patch = message(ws.batch(), "DocumentPatchMessage");
    check(patch.at("objects").contains("box-1"), "patch arrived before result ack");
    const auto ack_ok = message(ws.batch(false, true), "WorkbenchOperatorResultMessage");
    check(ack_ok.at("requestId") == "r-ok" && ack_ok.at("done") == true &&
        ack_ok.at("created") == Json::array({"box-1"}), "operator ok ack mismatch");

    // 2. Refused operator with requestId returns immediate done=false ack without hanging.
    ws.send_message({{"type", "WorkbenchOperatorInvokeMessage"}, {"id", "doc.createObject"},
        {"requestId", "r-refuse"}, {"params", {{"id", "box-1"}}}});
    const auto ack_refuse = message(ws.batch(false, true), "WorkbenchOperatorResultMessage");
    check(ack_refuse.at("requestId") == "r-refuse" && ack_refuse.at("done") == false &&
        !ack_refuse.at("error").get<std::string>().empty(), "operator refusal ack mismatch");

    // 3. Undo succeeds and redo returns done=false on empty redo stack immediately.
    ws.send_message({{"type", "WorkbenchUndoRedoMessage"}, {"operation", "undo"}, {"requestId", "r-undo"}});
    (void)message(ws.batch(), "DocumentPatchMessage");
    const auto ack_undo = message(ws.batch(false, true), "WorkbenchOperatorResultMessage");
    check(ack_undo.at("requestId") == "r-undo" && ack_undo.at("done") == true, "undo ok ack mismatch");

    ws.send_message({{"type", "WorkbenchUndoRedoMessage"}, {"operation", "undo"}, {"requestId", "r-empty"}});
    const auto ack_empty = message(ws.batch(false, true), "WorkbenchOperatorResultMessage");
    check(ack_empty.at("requestId") == "r-empty" && ack_empty.at("done") == false &&
        ack_empty.at("reason") == "Nothing to undo.", "empty undo ack mismatch");
}

void test_layer1_views_and_tiles() {
    Sockets sockets;
    Session session;
    WebBridgeOptions options;
    options.port = 0;
    options.auth_token = "tile-test";
    SessionWebHooks hooks;
    std::optional<WebTableInteraction> table_interaction;
    std::optional<WebJobCommand> job_command;
    std::optional<DialogResponse> dialog_response;
    std::optional<WebViewport2DCommand> viewport_command;
    hooks.on_table_interaction = [&](const auto& item) { table_interaction = item; };
    hooks.on_job_command = [&](const auto& item) { job_command = item; };
    unsigned dialog_responses = 0;
    hooks.on_dialog_response = [&](const auto& item) { dialog_response = item; ++dialog_responses; };
    hooks.on_viewport2d_command = [&](const auto& item) { viewport_command = item; };
    hooks.on_http_request = make_tile_http_handler(
        [](std::string_view layer, const TileCoord2D& coord, std::optional<std::uint64_t> rev)
                -> std::optional<TileData2D> {
            if (layer == "large" && coord == TileCoord2D{0, 0, 0, 0, 0})
                return TileData2D{4096, 4096, 16384, TilePixelFormat::RGBA8, 1, Bytes(64u * 1024 * 1024, 173)};
            if ((layer != "base map" && layer != "project/image") || coord != TileCoord2D{2, 3, 4, 5, 6} || rev != 7) return std::nullopt;
            return TileData2D{3, 2, 3, TilePixelFormat::R8UInt, 7, {0, 1, 2, 3, 4, 255}};
        });
    const auto public_tile = hooks.on_http_request({"GET", "/tiles/base map/2/3/4", "z=5&t=6&rev=7"});
    check(public_tile && public_tile->headers.at("Cache-Control") == "public, max-age=60, must-revalidate",
        "public tile caching");
    std::string error;
    check(session.start_web(std::move(options), std::move(hooks), &error), error);
    auto& bridge = *session.web_bridge();

    TableModel table("metrics");
    table.set_columns({{"score", "Score", true}});
    table.set_rows({{"row-1", {{"Nine", 9}}}});
    bridge.publish_table(table.snapshot());
    JobsSnapshot jobs{"tasks", 1, {{"build", "Build", "working", "", 0.5, true, false, true, false}}};
    jobs.entries.push_back({"nan", "Invalid", "", "", std::numeric_limits<double>::quiet_NaN()});
    jobs.entries.push_back({"overflow", "Overflow", "", "", 2.0});
    jobs.entries.push_back({"negative", "Negative", "", "", -1.0});
    bridge.publish_jobs(jobs);
    DialogState dialog;
    dialog.id = "save";
    dialog.revision = 9;
    dialog.kind = DialogKind::File;
    dialog.file_mode = DialogFileMode::SaveFile;
    dialog.open = true;
    dialog.actions = {{"apply", "Save", true, false}};
    bridge.publish_dialog(dialog);
    Viewport2DState viewport;
    viewport.view_id = "map";
    viewport.active_tool = Viewport2DTool::VertexEdit;
    viewport.layers.emplace_back().id = "base map";
    viewport.layers[0].channels.emplace_back().tint = {0, 128, 255, 255};
    viewport.vectors.emplace_back().layer_id = "base map";
    bridge.publish_viewport2d(viewport);
    bridge.invalidate_viewport2d("map", "base map", 6);

    Client client(bridge);
    client.upgrade("/ws?token=tile-test");
    const auto initial = client.raw_batch();
    const auto& messages = initial.at("messages");
    check(initial.at("replayBroadcast") == true &&
        message(messages, "TableSnapshotMessage").at("rows")[0].at("cells")[0].at("numericValue") == 9 &&
        message(messages, "JobsSnapshotMessage").at("entries")[0].at("fraction") == 0.5 &&
        message(messages, "DialogStateMessage").at("fileMode") == "saveFile", "retained view replay");
    const auto entries = message(messages, "JobsSnapshotMessage").at("entries");
    check(entries.size() == 4 && entries[1].at("fraction") == 0 && entries[2].at("fraction") == 1 &&
        entries[3].at("fraction") == 0, "job progress is finite and clamped");
    const auto view = message(messages, "Viewport2DStateMessage");
    check(view.at("layers")[0].at("revision") == 6 && view.at("activeTool") == "vertexEdit" &&
        view.at("layers")[0].at("channels")[0].at("tint") == Json::array({0, 128, 255, 255}) &&
        view.at("vectors")[0].at("hitTestable") == true, "viewport retained revision and state");

    table.select("row-1");
    bridge.publish_table(table.snapshot());
    check(message(client.raw_batch().at("messages"), "TableSnapshotMessage").at("primaryId") == "row-1",
        "live table selection");
    bridge.invalidate_viewport2d("map", "base map", 7, Viewport2DBounds{0, 1, 20, 30});
    check(message(client.raw_batch().at("messages"), "Viewport2DInvalidateMessage")
        .at("dirtyWorldBounds").at("maxY") == 30, "live dirty bounds");

    Client resumed(bridge);
    resumed.upgrade("/ws?token=tile-test&resume_broadcast_generation=" + initial.at("broadcastGeneration").dump());
    check(resumed.raw_batch().at("messages").empty(), "resume acknowledgement");
    check(message(resumed.raw_batch().at("messages"), "TableSnapshotMessage").at("primaryId") == "row-1" &&
        message(resumed.raw_batch().at("messages"), "Viewport2DInvalidateMessage").at("revision") == 7,
        "resume replays missed published messages");

    client.send_message({{"type", "WorkbenchTableInteractionMessage"}, {"viewId", "metrics"}, {"rowId", "row-1"},
        {"ctrl", true}, {"shift", true}, {"query", {{"sortColumn", "score"}, {"filterText", "NINE"},
            {"ascending", false}, {"offset", 4}, {"limit", 5}}}});
    client.send_message({{"type", "WorkbenchJobCommandMessage"}, {"viewId", "tasks"}, {"jobId", "build"},
        {"command", "cancel"}});
    client.send_message({{"type", "WorkbenchDialogResponseMessage"}, {"dialogId", "save"}, {"revision", 8},
        {"actionId", "stale"}});
    client.send_message({{"type", "WorkbenchDialogResponseMessage"}, {"dialogId", "save"}, {"revision", 9},
        {"actionId", "apply"},
        {"inputText", "Output"}, {"selectedPath", "result.dat"}, {"cancelled", true}});
    client.send_message({{"type", "WorkbenchViewport2DCommandMessage"}, {"viewId", "map"}, {"command", "edit"},
        {"layerId", "base map"}, {"itemId", "area"}, {"tool", "brush"}, {"visible", false}, {"opacity", 0.25},
        {"camera", {{"centerX", 20}, {"centerY", 30}, {"zoom", 0.5}, {"rotationDeg", 45}, {"planeZ", 5}, {"planeT", 6}}},
        {"geometry", {{"kind", "polygon"}, {"label", "Area"}, {"points", Json::array()},
            {"holes", Json::array({Json::array({{{"x", 2}, {"y", 3}}, {{"x", 4}, {"y", 5}}})})}}}});
    pump(bridge, [&] { return table_interaction && job_command && dialog_response && viewport_command; },
        "new commands must reach the session hooks");
    check(table_interaction->view_id == "metrics" && table_interaction->row_id == "row-1" &&
        table_interaction->ctrl && table_interaction->shift && table_interaction->query &&
        table_interaction->query->filter_text == "NINE" && table_interaction->query->sort_column == "score" &&
        !table_interaction->query->ascending && table_interaction->query->offset == 4 &&
        table_interaction->query->limit == 5, "table callback data");
    check(job_command->view_id == "tasks" && job_command->job_id == "build" && job_command->command == "cancel",
        "jobs callback data");
    check(dialog_responses == 1 && dialog_response->dialog_id == "save" && dialog_response->action_id == "apply" &&
        dialog_response->input_text == "Output" && dialog_response->selected_path == "result.dat" &&
        dialog_response->cancelled, "dialog callback data");
    check(viewport_command->view_id == "map" && viewport_command->command == "edit" &&
        viewport_command->item_id == "area" && viewport_command->layer_id == "base map" &&
        viewport_command->tool == Viewport2DTool::Brush && viewport_command->camera->plane_t == 6 &&
        viewport_command->geometry->holes.at(0).at(1).x == 4 && viewport_command->visible == false &&
        viewport_command->opacity == 0.25, "viewport callback data");

    bridge.invalidate_viewport2d("map", "base map", 5);
    viewport.layers[0].revision = 2;
    bridge.publish_viewport2d(viewport);
    check(message(client.raw_batch().at("messages"), "Viewport2DStateMessage").at("layers")[0].at("revision") == 7,
        "stale invalidation and camera snapshot cannot lower the live layer revision");
    bridge.remove_table("metrics");
    check(message(client.raw_batch().at("messages"), "TableSnapshotMessage").at("removed") == true, "table clear");
    jobs.entries.clear();
    bridge.publish_jobs(jobs);
    check(message(client.raw_batch().at("messages"), "JobsSnapshotMessage").at("entries").empty(), "jobs clear");
    bridge.clear_dialog();
    check(message(client.raw_batch().at("messages"), "DialogStateMessage").at("open") == false, "dialog clear");
    bridge.publish_dialog(dialog);
    (void)client.raw_batch();
    dialog.open = false;
    bridge.publish_dialog(dialog);
    check(message(client.raw_batch().at("messages"), "DialogStateMessage").at("open") == false, "dialog close");
    Client late(bridge);
    late.upgrade("/ws?token=tile-test");
    const auto latest = late.raw_batch().at("messages");
    for (const auto& item : latest)
        check(item.at("type") != "DialogStateMessage" && item.at("type") != "TableSnapshotMessage",
            "closed state is omitted from new replay");
    check(message(latest, "Viewport2DStateMessage").at("layers")[0].at("revision") == 7, "replay uses new revision");
    viewport.layers.clear();
    bridge.publish_viewport2d(viewport);
    check(message(client.raw_batch().at("messages"), "Viewport2DStateMessage").at("layers").empty(), "viewport clear");

    viewport.layers.emplace_back().id = "base map";
    viewport.layers.back().revision = 0;
    bridge.publish_viewport2d(viewport);
    check(message(client.raw_batch().at("messages"), "Viewport2DStateMessage").at("layers")[0].at("revision") == 0,
        "removing a layer resets its revision floor");

    const auto request = [&](std::string_view method, std::string_view target, std::string_view headers = {}) {
        Client http(bridge);
        http.send_text(std::string(method) + " " + std::string(target) + " HTTP/1.1\r\nHost: localhost\r\n" +
            std::string(headers) + "\r\n");
        auto head = http.headers();
        return std::make_pair(std::move(head), http.body_until_close());
    };
    constexpr std::string_view route = "/tiles/base%20map/2/3/4?token=tile-test&z=5&t=6&rev=7";
    const auto [head, data] = request("GET", route);
    check(head.find("200 OK") != head.npos && data == std::string("\0\1\2\3\4\xff", 6), "binary tile GET");
    for (const auto field : {"Content-Type: application/octet-stream", "Cache-Control: private, no-cache",
             "X-Tile-Width: 3", "X-Tile-Height: 2", "X-Tile-Format: R8UInt", "X-Tile-Revision: 7",
             "Access-Control-Expose-Headers: ETag, X-Tile-Width, X-Tile-Height, X-Tile-Format, X-Tile-Revision"})
        check(head.find(field) != head.npos, field);
    const auto [encoded_head, encoded_data] = request("GET",
        "/tiles/project%2Fimage/2/3/4?token=tile-test&z=5&t=6&rev=7");
    check(encoded_head.find("200 OK") != encoded_head.npos && encoded_data == data, "encoded slash in layer ID");
    const auto [large_head, large_data] = request("GET", "/tiles/large/0/0/0?token=tile-test");
    check(large_head.find("200 OK") != large_head.npos &&
        large_head.find("Transfer-Encoding: chunked") != large_head.npos, "large tile is streamed");
    const auto decoded = decode_chunked_body(large_data);
    check(decoded.size() == 64u * 1024 * 1024 && decoded.find_first_not_of(char(173)) == decoded.npos,
        "large tile stream contains the complete payload");

    const auto etag_begin = head.find("\r\nETag: ");
    check(etag_begin != head.npos, "ETag present");
    const auto etag = head.substr(etag_begin + 8, head.find("\r\n", etag_begin + 8) - (etag_begin + 8));
    const auto [head_only, no_data] = request("HEAD", route);
    check(head_only.find("200 OK") != head_only.npos && head_only.find("Content-Length: 6") != head_only.npos &&
        no_data.empty(), "HEAD tile metadata and no body");
    for (const auto method : {"GET", "HEAD"}) {
        const auto [cached, no_changes] = request(method, route, "If-None-Match: \"other\", W/" + etag + "\r\n");
        check(cached.find("304 Not Modified") != cached.npos && no_changes.empty(), "conditional tile request");
    }
    check(request("GET", "/tiles/base%20map/2/3/5?token=tile-test").first.find("404 Not Found") != head.npos,
        "missing tile");
    check(request("HEAD", "/tiles/base%20map/2/3/4?token=tile-test&z=bad").first.find("404 Not Found") != head.npos,
        "malformed tile query");
    check(request("GET", "/tiles/base%20map/2/3/4").first.find("401 Unauthorized") != head.npos, "tile auth");
    check(request("OPTIONS", route).first.find("If-None-Match") != head.npos, "tile preflight");
    check(request("GET", "/schema.json?token=tile-test").first.find("200 OK") != head.npos, "session schema routing");
}

}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected path to the UI config fixture");
        const auto config_path = std::filesystem::u8path(argv[1]);
        test(config_path);
        test_http_and_resume(config_path);
        test_blobs(config_path);
        test_stream_channel(config_path);
        test_operator_result_acks(config_path);
        test_layer1_views_and_tiles();
        std::cout << "web_bridge_test: 6 cases passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
