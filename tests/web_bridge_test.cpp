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
#include <future>
#include <iostream>
#include <limits>
#include <memory>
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
    static constexpr std::string_view custom_index =
        R"(<!doctype html><meta name="color-scheme" content="light dark"><h1>bridge</h1>)";
    std::filesystem::path root;
    explicit StaticFiles(std::string_view index = custom_index) {
        root = std::filesystem::current_path() /
            ("web-bridge-fixture-" + std::to_string(Clock::now().time_since_epoch().count()));
        check(std::filesystem::create_directory(root), "create static fixture");
        check(std::filesystem::create_directory(root / "static"), "create static child");
        std::ofstream(root / "static/index.html", std::ios::binary) << index;
        std::ofstream(root / "static/test file.mjs") << "export {};";
        std::ofstream(root / "static/empty.css");
        std::ofstream(root / "secret.txt") << "private";
        std::error_code error;
        std::filesystem::create_symlink(root / "secret.txt", root / "static/escape.txt", error);
    }
    ~StaticFiles() {
        std::error_code error;
        for (const auto* child : {"static/index.html", "static/test file.mjs", "static/empty.css",
                 "static/escape.txt", "static", "secret.txt"})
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

    std::string read_body_bytes(std::size_t length) {
        return read_exactly(length, Clock::now() + std::chrono::seconds(5));
    }

    void upgrade(std::string_view path, std::string_view extra_headers = {}) {
        std::string request = "GET " + std::string(path) + " HTTP/1.1\r\nHost: localhost\r\n"
            "Connection: keep-alive, Upgrade\r\nUpgrade: WebSocket\r\nSec-WebSocket-Version: 13\r\n"
            "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
            "Sec-WebSocket-Protocol: rmlui-visual-v1.0.0, alternative\r\n";
        request += extra_headers;
        request += "\r\n";
        send_text(request);
        const auto response = headers();
        check(response.find("HTTP/1.1 101 Switching Protocols\r\n") == 0, "HTTP upgrade failed: " + response);
        check(response.find("\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n") != std::string::npos,
            "RFC WebSocket accept mismatch");
        check(response.find("\r\nSec-WebSocket-Protocol: rmlui-visual-v1.0.0\r\n") != std::string::npos,
            "WebSocket subprotocol was not echoed");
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

std::pair<std::string, std::string> http_request(WebBridge& bridge, std::string_view method,
        std::string_view target, std::string_view headers = {}) {
    Client client(bridge);
    client.send_text(std::string(method) + " " + std::string(target) +
        " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n" + std::string(headers) + "\r\n");
    auto head = client.headers();
    return {std::move(head), client.body_until_close()};
}

std::pair<std::string, std::string> get(WebBridge& bridge, std::string_view path) {
    return http_request(bridge, "GET", path);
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

void test_index_color_scheme() {
    Sockets sockets;
    const auto page = [](const std::string& scheme) {
        return R"(<!doctype html><meta id="rmlui-color-scheme" name="color-scheme" content=")" +
            scheme + R"("><main>)" + std::string(8192, 'x') + "</main>";
    };
    StaticFiles files(page("light dark"));
    WebBridgeOptions options;
    options.port = 0;
    options.static_dir = files.root / "static";
    options.ui_config.emplace().theme.builtin = BuiltinTheme::HighContrastDark;
    options.auth_token = "test-token";
    const ColorTheme initial{"Host", ColorThemeType::Light, {}};
    WebBridgeHost host;
    host.theme = &initial;
    WebBridge bridge(std::move(options), std::move(host));
    check(bridge.start(), "start color scheme bridge");

    const auto check_index = [&](const std::string& path, const std::string& scheme) {
        const auto [headers, body] = get(bridge, path);
        check(headers.find("HTTP/1.1 200 OK\r\n") == 0 && body == page(scheme),
            "index must serve the current " + scheme + " scheme and preserve the streamed tail");
        check(headers.find("\r\nContent-Length: " + std::to_string(body.size()) + "\r\n") != std::string::npos &&
            headers.find("Cache-Control: no-cache\r\n") != std::string::npos, "index length and cache policy");
        Client head(bridge);
        head.send_text("HEAD " + path + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
        check(head.headers() == headers && head.body_until_close().empty(), "index HEAD must match GET without a body");
    };
    check_index("/", "light");
    bridge.publish_theme(&builtin_color_theme(BuiltinTheme::Dark2026));
    check_index("/index.html", "dark");
    bridge.publish_theme(&builtin_color_theme(BuiltinTheme::HighContrastLight));
    check_index("/?reload=1", "light");
    bridge.publish_theme(nullptr);
    check_index("/index.html?reload=1", "dark");
}

void test(const std::filesystem::path& config_path) {
    Sockets sockets;
    StaticFiles files;
    auto loaded = load_ui_config_file(config_path);
    check(bool(loaded), loaded.error);
    ContainerPolicy form_policy;
    form_policy.host_managed = true;
    loaded.config->containers.push_back({{"setup", ViewArea::Panel, {"account", "billing"}, "Setup", form_policy}});
    loaded.config->views.push_back({{"account", ViewArea::Panel}});
    loaded.config->views.push_back({{"billing", ViewArea::Panel, false}});
    loaded.config->theme.builtin = BuiltinTheme::TomorrowNightBlue;
    loaded.config->theme.inline_colors["editor.background"] = {7, 8, 9};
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
    bool local_ran = false;
    actions.add({"action.local", "Window Settings", "View"}, [&] { local_ran = true; });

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
    options.allow_action = [](std::string_view id) { return id != "action.local"; };
    WebBridgeHost host;
    host.document = &document;
    host.undo = &undo;
    host.actions = &actions;
    host.operators = &operators;
    host.layout = &layout;
    host.evaluated = &evaluated;
    host.preset_colors["light-2026"]["editor.background"] = {17, 34, 51, .5};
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
    unsigned timeline_calls = 0;
    host.on_timeline_command = [&](const WebTimelineCommand& command) {
        ++timeline_calls;
        last_timeline_command = command;
    };
    Bytes custom;
    host.on_custom_message = [&](std::uint64_t, const Bytes& bytes) { custom = bytes; };
    const auto base_listeners = document.listener_count();
    WebBridge bridge(std::move(options), std::move(host));
    std::string error;
    if (!bridge.start(&error)) throw std::runtime_error(error);
    check(bridge.running() && bridge.port() != 0, "ephemeral port was not opened");

    const auto index = get(bridge, "/");
    check(index.first.find("HTTP/1.1 200 OK\r\n") == 0 && index.second == StaticFiles::custom_index,
        "index without the workbench marker keeps its own color scheme");
    const auto script = get(bridge, "/test%20file.mjs?cache=1");
    check(script.first.find("Content-Type: text/javascript\r\n") != std::string::npos && script.second == "export {};",
        "encoded static path or script MIME type");
    {
        Client client(bridge);
        const auto check_asset = [&](const std::string& path, std::string_view expected) {
            client.send_text("GET " + path + " HTTP/1.1\r\nHost: localhost\r\n\r\n");
            const auto headers = client.headers();
            check(headers.find("HTTP/1.1 200 OK\r\n") == 0, "keep-alive status for " + path);
            check(headers.find("\r\nContent-Length: " + std::to_string(expected.size()) + "\r\n") != std::string::npos,
                "keep-alive content length for " + path);
            check(client.read_body_bytes(expected.size()) == expected, "keep-alive body for " + path);
        };
        check_asset("/", StaticFiles::custom_index);
        check_asset("/test%20file.mjs", "export {};");
        check_asset("/empty.css", "");
        check_asset("/index.html", StaticFiles::custom_index);
    }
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

    CollectionSnapshot collection{"scene.tree", "Scene", CollectionState::Ready, {}, {{"camera", "Camera"}}};
    collection.row_activation = true;
    bridge.publish_collection(collection);
    UiPropertyFieldConfig field;
    field.id = "amount";
    field.label = "Amount";
    field.kind = UiPropertyKind::Integer;
    field.value_json = "7";
    UiPropertyFieldConfig image;
    image.id = "sample";
    image.label = "Sample";
    image.kind = UiPropertyKind::ImagePreview;
    image.enabled = false;
    image.image = UiPropertyImagePreview{2, 1, {0, 90, 255, 13, 42, 0}, "Two color swatches"};
    bridge.publish_property_panel("inspector.properties", {field, image});
    image.image->rgb.pop_back();
    bool refused = false;
    try {
        bridge.publish_property_panel("inspector.properties", {image});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    check(refused, "truncated image must not replace the panel on reconnect");
    bridge.publish_selection({"camera", {"camera"}});
    bridge.publish_timeline({"seq-1", 100, 0, 1000, 24, 1, false, true, {100, 500}});

    Client a(bridge);
    a.upgrade("/");
    const auto initial = a.batch(true);
    check(wakes.load() > 0, "on_wake did not fire on client connect");
    check(message(initial, "WorkbenchConfigMessage").at("config") == Json::parse(config.second), "replayed config");
    const auto initial_theme = message(initial, "ThemeTokensMessage");
    const auto& palette = initial_theme.at("theme");
    check(palette.at("type") == "dark" && palette.at("name") == "Tomorrow Night Blue" &&
        palette.at("colors").at("editor.background") == "#070809ff" &&
        palette.at("colors").at("sideBar.background") == "#001c40ff",
        "replay preserves the configured preset and its resolved overrides");
    const auto& presets = initial_theme.at("theme").at("presetColors");
    check(presets.at("light-2026") == Json{{"editor.background", "#11223380"}}, "sparse preset colors with alpha");
    check(message(initial, "LayoutSnapshotMessage").at("snapshot") == layout.serialize(), "replayed layout");
    const auto replayed = message(initial, "ActionStateSnapshotMessage");
    check(replayed.at("states").contains("action.layout") && !replayed.at("states").contains("action.local"),
        "replayed local action state");
    check(message(initial, "DocumentSnapshotMessage").at("objects").at("world").at("children") ==
        Json::array({"camera"}), "replayed document");
    const auto plain = message(initial, "CollectionSnapshotMessage").at("snapshot");
    check(plain.at("id") == "scene.tree" && plain.at("rowActivation") == true &&
        !plain.contains("gallery") && !plain.contains("activityBadge") && !plain.contains("activityBadgeAlert"),
        "collection replay advertises activation independently of gallery metadata");
    const auto initial_properties = message(initial, "PropertyPanelMessage");
    const auto& fields = initial_properties.at("fields");
    check(fields.at(0).at("value") == 7 && !fields.at(0).contains("image"), "replayed property panel");
    check(fields.at(1).at("image").at("rgb") == Json::binary({0, 90, 255, 13, 42, 0}) &&
        fields.at(1).at("image").at("alt") == "Two color swatches", "replayed binary property preview");
    check(message(initial, "SelectionSnapshotMessage").at("primary") == "camera" &&
        message(initial, "SelectionSnapshotMessage").at("objects") == Json::array({"camera"}), "replayed selection");
    const auto legacy_timeline = message(initial, "TimelineStateMessage");
    check(legacy_timeline.at("sequenceId") == "seq-1" && legacy_timeline.at("keyTimesFlicks") == Json::array({100, 500}) &&
        !legacy_timeline.contains("selection"), "transport-only hosts must not advertise timeline editing");
    check(message(initial, "EvaluatedValuesMessage").at("values").empty(), "initial evaluated values should be empty");

    const ColorTheme live_theme{"Host", ColorThemeType::Light, {{"editor.background", {68, 85, 102}}}};
    bridge.publish_theme(&live_theme, {{"editor.background", std::nullopt}});
    const auto live = message(a.batch(), "ThemeTokensMessage");
    check(live.at("theme").at("colors").at("editor.background") == "#445566ff" &&
        live.at("theme").at("presetColors") == presets && live.at("customizations").at("editor.background").is_null(),
        "live colors, local presets and explicit defaults stay independent");

    Client b(bridge);
    b.upgrade("/ws?resume_broadcast_generation=99");
    check(message(b.batch(true), "ThemeTokensMessage") == live, "late client lost host preset colors");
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
    auto stale = updated_layout;
    stale.close("account");
    stale.reveal("billing");
    stale.set_stacked("setup", true);
    a.send_message({{"type", "WorkbenchLayoutUpdateMessage"}, {"snapshot", stale.serialize()}});
    check(message(a.batch(), "LayoutSnapshotMessage") == message(b.batch(), "LayoutSnapshotMessage") &&
        layout.sidebar_position() == SideBarPosition::Right && layout_changes == 1, "layout update");
    check(layout.open("account") && !layout.open("billing") && !layout.stacked("setup"),
        "a layout update cannot replace the provider's active form");
    a.send_message({{"type", "WorkbenchActionInvokeMessage"}, {"id", "action.local"}});
    a.send_message({{"type", "WorkbenchActionInvokeMessage"}, {"id", "action.layout"}});
    check(message(a.batch(), "LayoutSnapshotMessage") == message(b.batch(), "LayoutSnapshotMessage") &&
        layout.sidebar_position() == SideBarPosition::Left && layout_changes == 2, "layout action");
    check(!local_ran, "bridge ran a local action");

    bridge.sync_layout();
    const auto moved = updated_layout.serialize();
    a.send_message({{"type", "WorkbenchLayoutUpdateMessage"}, {"snapshot", "  " + moved}, {"requestId", "first"}});
    const auto ack = a.raw_batch();
    const auto generation = ack.at("broadcastGeneration").get<std::uint64_t>();
    const auto reply = message(ack.at("messages"), "LayoutSnapshotMessage");
    const auto peer = message(b.batch(), "LayoutSnapshotMessage");
    check(reply.at("requestId") == "first" && reply.at("snapshot") == moved &&
        peer.at("snapshot") == moved && !peer.contains("requestId"), "canonical sender-only layout acknowledgement");

    // Studio checks for native changes after polling commands. An extra untagged echo here can undo a newer click.
    bridge.sync_layout();
    a.send_message({{"type", "WorkbenchLayoutUpdateMessage"}, {"snapshot", moved}, {"requestId", "same"}});
    const auto same = a.raw_batch();
    check(same.at("broadcastGeneration") == generation &&
        message(same.at("messages"), "LayoutSnapshotMessage").at("requestId") == "same",
        "an unchanged request needs one private acknowledgement, not another shared layout");
    a.send_message({{"type", "WorkbenchLayoutUpdateMessage"}, {"snapshot", "broken"}, {"requestId", "invalid"}});
    const auto correction = message(a.batch(false, true), "LayoutSnapshotMessage");
    check(correction.at("requestId") == "invalid" && correction.at("snapshot") == moved,
        "a refused edit must restore the current layout to its sender");
    layout.set_sidebar_position(SideBarPosition::Left);
    bridge.sync_layout();
    const auto native = message(a.batch(), "LayoutSnapshotMessage");
    check(native == message(b.batch(), "LayoutSnapshotMessage") && !native.contains("requestId") &&
        native.at("snapshot") == layout.serialize(), "native reversal after a web update must reach all clients");
    bridge.publish_layout();
    check(message(a.batch(), "LayoutSnapshotMessage") == native && message(b.batch(), "LayoutSnapshotMessage") == native,
        "explicit layout publish must still force a snapshot");
    {
        Client resumed(bridge);
        resumed.upgrade("/ws?resume_broadcast_generation=" + std::to_string(generation - 1));
        check(resumed.raw_batch().at("replayBroadcast") == false &&
            message(resumed.batch(), "LayoutSnapshotMessage") == peer &&
            message(resumed.batch(), "LayoutSnapshotMessage") == native,
            "layout resume must retain shared changes without private request IDs or repeated syncs");
    }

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
    a.send_message({{"type", "WorkbenchCollectionInteractionMessage"}, {"viewId", "scene.tree"}, {"rowId", "camera"},
        {"activate", true}});
    const int wakes_before = wakes.load();
    a.send_message({{"type", "WorkbenchSelectionUpdateMessage"}, {"primary", "mesh"}, {"objects", {"camera", "mesh"}}});
    pump(bridge, [&] { return last_selection.primary == "mesh"; }, "selection callback");
    check(wakes.load() > wakes_before && last_selection.objects == std::vector<std::string>({"camera", "mesh"}),
        "selection objects or wake");
    a.send_message({{"type", "WorkbenchTimelineCommandMessage"}, {"command", "chooseSequence"}, {"sequenceId", "seq-2"}});
    a.send_message({{"type", "WorkbenchTimelineCommandMessage"}, {"command", "selectItems"}, {"sequenceId", "seq-1"},
        {"selection", {{"primary", ""}, {"objects", Json::array()}}}});
    a.send_message({{"type", "WorkbenchTimelineCommandMessage"}, {"command", "unknown"}});
    a.send_message({{"type", "WorkbenchTimelineCommandMessage"}, {"command", "seek"}, {"timeFlicks", 250},
        {"frames", -2}});
    pump(bridge, [&] { return last_timeline_command.command == "seek"; }, "timeline command callback");
    check(timeline_calls == 1 && last_timeline_command.time_flicks == 250 && last_timeline_command.frames == -2,
        "only supported timeline commands should reach a transport-only host");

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
    bool rejected_status = false;
    try {
        bridge.publish_status_bar({{"invalid.status", "Invalid", "Bad tooltip \xC3"}});
    } catch (const Json::type_error& error) {
        rejected_status = error.id == 316;
    }
    check(rejected_status, "malformed status text must not replace the snapshot on reconnect");

    const auto passthrough = Json::to_msgpack(Json{{"type", "CustomMessage"}, {"payload", Json::binary(Bytes(70000, 4))}});
    a.send_frame(2, passthrough);
    pump(bridge, [&] { return custom == passthrough; }, "custom message with 64-bit frame length");
    check(property == "inspector/amount/7/007" && interaction == "scene/mesh/expand",
        "a legacy collection callback receives disclosure but must not receive activation as a selection");

    // Queue more than a typical socket send buffer before either client reads.
    const auto large = Json{{"payload", Json::binary(Bytes(4 * 1024 * 1024, 0xb7))}};
    bridge.broadcast_message_msgpack("CustomMessage", Json::to_msgpack(large));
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
        client.send_text("HEAD /ui-config.json HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
        const auto h = client.headers();
        const auto body = client.body_until_close();
        check(h.find("HTTP/1.1 200 OK\r\n") == 0 && h.find("Content-Length:") != std::string::npos && body.empty(),
            "HEAD ui-config.json returns headers without body");
    }

    // Unauthorized POST fails with 401
    {
        Client client(bridge);
        client.send_text("POST /api/echo HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nContent-Length: 4\r\n\r\nping");
        const auto h = client.headers();
        check(h.find("HTTP/1.1 401 Unauthorized\r\n") == 0, "unauthenticated POST denied");
    }

    // Authorized POST round-trip
    {
        Client client(bridge);
        client.send_text("POST /api/echo HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n"
            "Authorization: Bearer top-secret-token\r\nContent-Length: 7\r\n\r\npayload");
        const auto h = client.headers();
        const auto body = client.body_until_close();
        check(h.find("HTTP/1.1 200 OK\r\n") == 0 && body == "payload", "POST body round-trip");
    }

    // Streaming chunked HTTP response via ?token=
    {
        Client client(bridge);
        client.send_text("GET /api/stream?token=top-secret-token HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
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
    check(!message(first_batch.at("messages"), "ThemeTokensMessage").at("theme").contains("presetColors"),
        "hosts without preset colors retain the original theme shape");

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
        client.send_text("POST /blobs HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nContent-Length: 4\r\n\r\nping");
        check(client.headers().find("HTTP/1.1 401 Unauthorized\r\n") == 0, "unauthenticated POST /blobs denied");
    }

    // 2. Authorized POST /blobs returns SHA-256 hash and byteSize.
    std::string returned_hash;
    {
        Client client(bridge);
        client.send_text("POST /blobs HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nAuthorization: Bearer blob-secret\r\n"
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
            " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nAuthorization: Bearer blob-secret\r\n\r\n");
        const auto h = client.headers();
        const auto body = client.body_until_close();
        check(h.find("HTTP/1.1 200 OK\r\n") == 0 &&
            h.find("Cache-Control: private, max-age=31536000, immutable") != std::string::npos &&
            h.find("Content-Length: " + std::to_string(raw.size())) != std::string::npos &&
            body.empty(),
            "HEAD /blobs/<hash> headers and empty body");
    }

    // 5. GET /blobs/<hash> streams exact bytes chunked.
    {
        Client client(bridge);
        client.send_text("GET /blobs/" + expected_hash + "?token=blob-secret HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
        const auto h = client.headers();
        const auto body = decode_chunked_body(client.body_until_close());
        check(h.find("HTTP/1.1 200 OK\r\n") == 0 &&
            h.find("Cache-Control: private, max-age=31536000, immutable") != std::string::npos &&
            body == raw,
            "GET /blobs/<hash> streamed exact bytes");
    }

    // 6. Missing blob hash returns 404 Not Found.
    {
        Client client(bridge);
        client.send_text("GET /blobs/" + std::string(64, '0') +
            "?token=blob-secret HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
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
        client.send_text("GET /blobs/" + inline_hash + "?token=blob-secret HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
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
        http.send_text("GET /blobs/" + frame_blob.hash + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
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

void test_timeline_playback() {
    Sockets sockets;
    const auto exercise = [](bool attached, std::int64_t rate, bool playable) {
        SessionOptions options;
        options.job_workers = 1;
        options.attach_builtin_controllers = attached;
        options.clock = [] { return 0.0; };
        Session session(std::move(options));
        if (attached) {
            session.document().apply(Change().create("sequence", sequence_type, {{start_property, Time{}},
                {duration_property, Time{flicks_per_second}}, {frame_rate_numerator_property, rate},
                {frame_rate_denominator_property, std::int64_t(1)}}));
        }
        WebBridgeOptions web;
        web.port = 0;
        check(session.start_web(std::move(web)), "start playback bridge");
        Client client(*session.web_bridge());
        client.upgrade("/");
        const auto initial = message(client.batch(true), "TimelineStateMessage");
        const auto status = session.timeline().action_status(play_pause_action);
        check(initial.at("playing") == false && initial.at("canPlay") == playable && status.enabled == playable,
            "web Play availability differs from the native action");
        const auto command = [&](const char* name) {
            client.send_message({{"type", "WorkbenchTimelineCommandMessage"}, {"command", name}});
            return message(client.batch(), "TimelineStateMessage");
        };
        const auto played = command("play");
        if (!playable) {
            check(played == initial && !session.timeline().transport().playing(),
                "a rejected Play must republish the unchanged paused transport");
            session.sync_web();
            const auto alert = message(client.batch(), "StatusBarSnapshotMessage").at("items").at(0);
            check(alert.at("id") == "status.alert" && alert.at("text") != "" &&
                (!attached || alert.at("text") == status.disabled_reason), "Play refusal was not reported");
            return;
        }
        check(played.at("playing") == true && session.timeline().transport().playing(),
            "Play did not acknowledge the running transport");
        check(command("pause") == initial && !session.timeline().transport().playing(),
            "Pause did not restore the paused transport");
    };
    exercise(false, 24, false);
    exercise(true, 11, false);
    exercise(true, 24, true);
}

void test_timeline_selection() {
    Sockets sockets;
    Session session(SessionOptions{{}, {}, 1});
    const auto cube = session.operators().run(add_object_operator).created.front();
    session.selection().select(cube);
    check(session.key_inspector_property("inspector-location-x-key").done, "key a cube for timeline selection");
    auto& timeline = session.timeline();
    const auto& document = session.document();
    const auto sequence = timeline.sequence();
    const auto track = document.children(sequence).front();
    const auto clip = document.children(track).front();
    const auto channel = document.children(clip).front();
    const auto key = document.children(channel).front();
    const auto other = session.operators().run(add_sequence_operator).created.front();
    const auto foreign = document.children(other).front();
    const auto start = *frame_time(500, {24, 1});
    check(session.operators().run(set_sequence_range_operator,
        {{"sequence", other}, {"start", start}, {"duration", *frame_time(10, {24, 1})}}).done, "second range");
    const auto revision = document.revision();
    WebBridgeOptions options;
    options.port = 0;
    check(session.start_web(std::move(options)), "start editable timeline bridge");
    auto& bridge = *session.web_bridge();
    Client a(bridge), b(bridge);
    a.upgrade("/");
    const Json empty{{"primary", ""}, {"objects", Json::array()}};
    check(message(a.batch(true), "TimelineStateMessage").at("selection") == empty,
        "keying a scene object must not select a timeline item");
    const Json picked{{"primary", clip}, {"objects", {track, clip, key}}};
    const auto pick = [&](Client& client, const std::string& scope, const Json& selection) {
        client.send_message({{"type", "WorkbenchTimelineCommandMessage"}, {"command", "selectItems"},
            {"sequenceId", scope}, {"selection", selection}});
    };
    pick(a, sequence, picked);
    pump(bridge, [&] { return timeline.selection().primary() == clip; }, "timeline pick");
    session.sync_web();
    check(message(a.batch(), "TimelineStateMessage").at("selection") == picked,
        "selection-only changes must reach the sender in order");
    b.upgrade("/");
    const auto replay = b.batch(true);
    check(message(replay, "TimelineStateMessage").at("selection") == picked &&
        message(replay, "SelectionSnapshotMessage").at("primary") == cube, "late peer lost independent selections");

    const auto refuse_handle = [&](Json params, bool scoped = true) {
        Json request{{"type", "WorkbenchOperatorInvokeMessage"}, {"id", set_key_handles_operator},
            {"params", std::move(params)}, {"requestId", "bad-handle"}};
        if (scoped) request["context"] = {{"view", "timeline"}, {"scope", sequence}};
        b.send_message(request);
        check(message(b.batch(false, true), "WorkbenchOperatorResultMessage").at("done") == false &&
            document.revision() == revision, "an invalid or unscoped handle edit changed the document");
    };
    refuse_handle({{"key", key}, {"left_value", 3.5}}, false);
    refuse_handle({{"key", key}, {"right_time", 50}});
    refuse_handle({{"key", key}, {"left_value", {{"$type", "time"}, {"flicks", 100}}}});
    refuse_handle({{"key", key}, {"unknown", 1.5}});
    refuse_handle({{"key", key}, {"left_value", 1.5}, {"right_value", 2.5}});
    refuse_handle({{"key", foreign}, {"right_value", 2.5}});

    const auto selected = timeline.selection().revision();
    for (const auto& invalid : {cube, sequence, channel, foreign, key, std::string("removed")})
        pick(b, sequence, {{"primary", key}, {"objects", {key, invalid}}});
    pick(b, sequence, {{"primary", cube}, {"objects", {key}}});
    pick(b, sequence, {{"primary", ""}});
    pick(b, other, empty);
    b.send_message({{"type", "WorkbenchTimelineCommandMessage"}, {"command", "chooseSequence"}, {"sequenceId", track}});
    b.send_message({{"type", "WorkbenchOperatorInvokeMessage"}, {"id", delete_object_operator},
        {"context", {{"view", "timeline"}, {"scope", sequence}}}});
    b.send_message({{"type", "WorkbenchOperatorInvokeMessage"}, {"id", delete_timeline_items_operator},
        {"context", {{"view", "timeline"}, {"scope", sequence}}}, {"params", {{"item", foreign}}}});
    b.send_message({{"type", "WorkbenchOperatorInvokeMessage"}, {"id", delete_timeline_items_operator},
        {"context", {{"view", "timeline"}, {"scope", other}}}, {"params", {{"item", key}}}});
    b.send_message({{"type", "WorkbenchOperatorInvokeMessage"}, {"id", delete_timeline_items_operator},
        {"context", {{"view", "timeline"}, {"scope", sequence}, {"item", picked.at("objects").dump()}}},
        {"params", {{"item", foreign}}}});
    b.send_message({{"type", "WorkbenchOperatorInvokeMessage"}, {"id", delete_timeline_items_operator},
        {"requestId", "stale"}, {"context", {{"view", "timeline"}, {"scope", sequence},
            {"item", Json::array({key, clip}).dump()}}}});
    check(message(b.batch(false, true), "WorkbenchOperatorResultMessage").at("done") == false &&
        timeline.sequence() == sequence && timeline.selection().revision() == selected &&
        document.revision() == revision, "an invalid list or stale gesture changed the timeline");

    timeline.selection().select(key);
    session.sync_web();
    for (auto* peer : {&a, &b})
        check(message(peer->batch(), "TimelineStateMessage").at("selection").at("primary") == key,
            "native timeline pick did not reach both peers");
    pick(b, sequence, empty);
    pump(bridge, [&] { return timeline.selection().empty(); }, "clear timeline selection");
    session.sync_web();
    for (auto* peer : {&a, &b})
        check(message(peer->batch(), "TimelineStateMessage").at("selection") == empty, "peer clear was not shared");

    timeline.selection().select(track);
    check(timeline.set_playing(true), "play before sequence switch");
    a.send_message({{"type", "WorkbenchTimelineCommandMessage"}, {"command", "chooseSequence"}, {"sequenceId", other}});
    pump(bridge, [&] { return timeline.sequence() == other; }, "switch active sequence");
    check(timeline.selection().empty() && !timeline.transport().playing() && session.evaluated().time() == start &&
        session.selection().primary() == cube && document.revision() == revision,
        "sequence switch must pause and follow the new range without editing the scene");
    session.sync_web();
    Client late(bridge);
    late.upgrade("/");
    const auto switched = message(late.batch(true), "TimelineStateMessage");
    check(switched.at("sequenceId") == other && switched.at("timeFlicks") == start.flicks &&
        switched.at("keyTimesFlicks").empty() && switched.at("selection") == empty,
        "new sequence replay kept previous keys or playhead");
}

void test_editor_session() {
    Sockets sockets;
    WebBridgeOptions options;
    options.port = 0;
    WebBridgeHost host;
    std::optional<WebEditorSession> accepted;
    std::string current = "map:1";
    unsigned undos = 0, deletes = 0, seeks = 0;
    ActionRegistry actions;
    actions.add({"object.delete", "Delete"}, [&] { ++deletes; });
    host.actions = &actions;
    host.on_undo_redo = [&](bool) { ++undos; return true; };
    host.on_timeline_command = [&](const WebTimelineCommand&) { ++seeks; };
    host.allow_editor_command = [&](std::string_view id) { return !accepted && (id.empty() || id == current); };
    host.on_editor_session_change = [&](const WebEditorSession& change) {
        accepted = change;
        return true;
    };
    WebBridge bridge(std::move(options), std::move(host));
    check(bridge.start(), "start editor bridge");
    WebEditorSession session;
    session.view_id = "map";
    session.source_view = "project";
    session.revision = 5;
    session.grid = "rmlui-visual-grid/1 B H 2 0.25 L 30 0.75 L 31";
    session.groups.resize(2);
    for (std::size_t i = 0; i < 2; ++i) {
        auto& group = session.groups[i];
        auto& tab = group.tabs.emplace_back();
        tab.source_item = std::to_string(i + 1);
        group.active = tab.id = "map:" + tab.source_item;
        tab.title = "Same image";
        if (i == 1) tab.breadcrumb_labels.emplace("map.layers", "Layers (3)");
        tab.selected = i == session.focused;
        Viewport2DState view;
        view.view_id = tab.id;
        view.camera.zoom = 2. + i;
        bridge.publish_viewport2d(view);
    }
    bridge.publish_editor_session(session);
    Client client(bridge);
    client.upgrade("/ws");
    auto snapshot = message(client.batch(true), "LayoutSnapshotMessage");
    check(snapshot.at("snapshot") == "" && snapshot.at("editorSession").at("grid") == session.grid,
        "replayed host editors must not replace the dock layout");
    auto& layout = snapshot["editorSession"];
    layout["focused"] = 1;
    auto& tabs = layout["groups"][1]["tabs"];
    auto& tab = tabs[0];
    check(!layout["groups"][0]["tabs"][0].contains("breadcrumbLabels") &&
        tab.at("breadcrumbLabels").at("map.layers") == "Layers (3)", "captions belong to one document, not its title");
    tab["breadcrumbLabels"]["map.layers"] = "untrusted label";
    tab["pinned"] = true;
    tab["title"] = "untrusted title";
    tab["sourceItem"] = "wrong image";
    tab["selected"] = true;
    layout["groups"][0]["tabs"][0]["selected"] = false;
    client.send_message({{"type", "WorkbenchLayoutUpdateMessage"}, {"snapshot", ""}, {"editorSession", layout}});
    pump(bridge, [&] { return accepted.has_value(); }, "editor focus must reach the native session");
    const auto& restored = accepted->groups[1].tabs.front();
    check(accepted->focused == 1 && restored.pinned && restored.title == "Same image" && restored.source_item == "2" &&
        restored.breadcrumb_labels == session.groups[1].tabs.front().breadcrumb_labels,
        "only structural fields on a known document are editable");
    const auto edit = [&](const char* id) {
        client.send_message({{"type", "WorkbenchActionInvokeMessage"}, {"id", "object.delete"}, {"editorId", id}});
        client.send_message({{"type", "WorkbenchTimelineCommandMessage"}, {"command", "seek"},
            {"timeFlicks", 100}, {"editorId", id}});
        client.send_message({{"type", "WorkbenchUndoRedoMessage"}, {"operation", "undo"},
            {"requestId", "undo"}, {"editorId", id}});
        return message(client.batch(false, true), "WorkbenchOperatorResultMessage").at("done").get<bool>();
    };
    check(!edit("map:2") && !undos && !deletes && !seeks, "edits during activation must not mutate the previous document");
    accepted.reset();
    current = "map:2";
    check(!edit("map:1") && !undos && !deletes && !seeks, "late gestures must not mutate the newly active document");
    check(edit("map:2") && undos == 1 && deletes == 1 && seeks == 1, "active editor actions resume after activation");
    layout["revision"] = 4;
    client.send_message({{"type", "WorkbenchLayoutUpdateMessage"}, {"snapshot", ""}, {"editorSession", layout}});
    check(message(client.batch(false, true), "LayoutSnapshotMessage").at("editorSession").at("focused") == 0 && !accepted,
        "stale editor gestures must return authoritative focus");
    layout["revision"] = 5;
    tab["id"] = "map:1";
    client.send_message({{"type", "WorkbenchLayoutUpdateMessage"}, {"snapshot", ""}, {"editorSession", layout}});
    check(message(client.batch(false, true), "LayoutSnapshotMessage").at("editorSession").at("focused") == 0 && !accepted,
        "one document cannot be injected into two editor groups");
    bridge.remove_viewport2d("map:1");
    check(message(client.batch(), "Viewport2DStateMessage").at("removed") == true,
        "closing a document retires its viewport");
    bridge.clear_editor_session();
    check(message(client.batch(), "LayoutSnapshotMessage").at("editorSession").is_null(),
        "closing the last editor restores local tabs");
    Client late(bridge);
    late.upgrade("/ws");
    const auto replay = late.batch(true);
    for (const auto& entry : replay) {
        check(!entry.contains("editorSession") && entry.value("viewId", "") != "map:1", "retired editor replay");
    }
    check(message(replay, "Viewport2DStateMessage").at("camera").at("zoom") == 3., "independent camera replay");
    check(web_action_items("[\"1\",\"2\"]") == std::vector<std::string>{"1", "2"} &&
        web_action_items("[\"1\", 2]").empty(), "multi-open must not truncate invalid row ids into a partial selection");
}

void test_agent_editor_guard() {
    Sockets sockets;
    WebBridgeOptions options;
    options.port = 0;
    options.auth_token = "editor-test";
    WebBridgeHost host;
    std::vector<std::string> delivered;
    host.allow_editor_command = [](std::string_view id) { return id == "map:2"; };
    host.on_agent_command = [&](std::string_view json) { delivered.push_back(parse_agent_command_json(json).op); };
    WebBridge bridge(std::move(options), std::move(host));
    check(bridge.start(), "start assistant bridge");
    AgentSnapshot state;
    state.phase = "approval";
    state.approval = AgentApproval{"edit-1", "add_cube", "{}"};
    bridge.publish_agent(agent_snapshot_json(state));

    Client sender(bridge), observer(bridge);
    sender.upgrade("/ws?token=editor-test");
    observer.upgrade("/ws?token=editor-test");
    const auto pending = message(sender.batch(true), "AgentSnapshotMessage").at("state");
    check(message(observer.batch(true), "AgentSnapshotMessage").at("state") == pending,
        "the shared approval must reach both editors");
    const auto send = [&](Json editor, Json command) {
        sender.send_message({{"type", "WorkbenchAgentCommandMessage"}, {"editorId", std::move(editor)},
            {"command", std::move(command)}});
    };
    send("map:1", {{"op", "approve"}, {"approval", "edit-1"}});
    send("map:1", {{"op", "allow"}, {"approval", "edit-1"}});
    send("map:1", {{"op", "send"}, {"text", "Describe it"}, {"selection", true}});
    send("map:1", {{"op", "undo"}});
    send("map:1", {{"op", "send"}, {"text", "/undo"}});
    send(42, {{"op", "approve"}, {"approval", "edit-1"}});
    send("map:1", {{"op", "cancel"}});
    pump(bridge, [&] { return !delivered.empty(); }, "switching editors must not block cancellation");
    check(delivered == std::vector<std::string>{"cancel"}, "an assistant edit targeted the wrong document");
    for (int i = 0; i < 6; ++i) {
        const auto refused = message(sender.batch(false, true), "AgentSnapshotMessage").at("state");
        check(refused.at("phase") == "approval" && refused.at("approval") == pending.at("approval") &&
            refused.at("status").get<std::string>().find("editor") != std::string::npos,
            "the sender must see the editor refusal without losing the pending approval");
    }
    ++state.revision;
    state.phase = "cancelled";
    state.approval.reset();
    bridge.publish_agent(agent_snapshot_json(state));
    check(message(observer.batch(), "AgentSnapshotMessage").at("state").at("phase") == "cancelled",
        "a private editor refusal leaked to another client");
    send("map:2", {{"op", "send"}, {"text", "Describe it"}, {"selection", true}});
    pump(bridge, [&] { return delivered.size() > 1; }, "the active editor must be able to share its selection");
    check(delivered.back() == "send", "the active editor's assistant request was dropped");
}

Json tool_registration() {
    return {{"type", "WorkbenchAgentToolMessage"}, {"op", "register"}, {"id", "r1"}, {"name", "lookup"},
        {"description", "Look up a record"}, {"schema", R"({"type":"object"})"}, {"approval", true}};
}

void test_agent_tool_permissions() {
    Sockets sockets;
    WebBridgeOptions options;
    options.port = 0;
    WebBridgeHost host;
    bool misrouted = false;
    host.on_agent_tool = [&](std::uint64_t, std::string_view) { misrouted = true; };
    WebBridge unprotected(options, std::move(host));
    std::string error;
    check(!unprotected.start(&error) && error.find("token") != std::string::npos,
        "tool access without a web token must be refused even without an assistant command hook");

    for (bool share_agent : {false, true}) {
        WebBridgeHost disabled;
        if (share_agent) {
            options.auth_token = "tool-test";
            disabled.on_agent_command = [&](std::string_view) { misrouted = true; };
        }
        disabled.on_custom_message = [&](std::uint64_t, const Bytes&) { misrouted = true; };
        WebBridge bridge(options, std::move(disabled));
        check(bridge.start(), "start bridge without peer tools");
        Client sender(bridge), observer(bridge);
        const auto path = share_agent ? "/ws?token=tool-test" : "/ws";
        sender.upgrade(path);
        observer.upgrade(path);
        sender.batch(true);
        observer.batch(true);

        sender.send_message({{"type", "AgentToolMessage"}, {"op", "registered"}, {"id", "r1"}, {"ok", true}});
        sender.send_message({{"type", "WorkbenchAgentToolMessage"}, {"op", "result"}, {"id", "r1"}});
        sender.send_message(tool_registration());
        sender.send_message({{"type", "WorkbenchAgentToolMessage"}, {"op", "unregister"}, {"id", "r1"}});
        for (const auto* op : {"registered", "unregistered"}) {
            const auto reply = message(sender.batch(false, true), "AgentToolMessage");
            check(reply.at("op") == op && reply.at("id") == "r1" && reply.at("ok") == false &&
                reply.at("text").get<std::string>().find("disabled") != std::string::npos,
                "disabled registration or removal must return a private failure");
        }
        check(!misrouted, "reserved tool messages reached unrelated host callbacks");
        for (const auto* type : {"AgentToolMessage", "WorkbenchAgentToolMessage"})
            bridge.broadcast_message_msgpack(type, Json::to_msgpack(tool_registration()));
        bridge.publish_selection({"marker", {"marker"}});
        for (auto* peer : {&sender, &observer})
            check(message(peer->batch(), "SelectionSnapshotMessage").at("primary") == "marker",
                "private tool messages leaked through broadcasts");
    }
}

void test_shared_agent_permissions() {
    Sockets sockets;
    Session session(SessionOptions{{}, {}, 1});
    AgentOptions assistant;
    assistant.dangerous_access = AgentDangerousAccess::Available;
    assistant.tool_policy = [](std::string_view name, std::string_view source) {
        if (source == "remote" && name == "private_lookup") return AgentToolPolicy::Deny;
        if (source == "remote" && name == "review") return AgentToolPolicy::RequireApproval;
        return AgentToolPolicy::Inherit;
    };
    auto& agent = session.enable_agent(std::move(assistant));
    WebBridgeOptions options;
    options.port = 0;
    options.auth_token = "shared-tools";
    SessionWebHooks hooks;
    hooks.share_agent = true;
    hooks.share_agent_tools = true;
    std::string error;
    check(session.start_web(std::move(options), std::move(hooks), &error), error);
    auto& bridge = *session.web_bridge();
    const auto& state = agent.snapshot();
    Client owner(bridge), observer(bridge);
    owner.upgrade("/ws?token=shared-tools");
    observer.upgrade("/ws?token=shared-tools");
    const auto shared = [&](bool replay = false) {
        session.sync_web();
        const auto shown = message(owner.batch(replay), "AgentSnapshotMessage").at("state");
        check(shown.at("revision") == state.revision &&
            message(observer.batch(replay), "AgentSnapshotMessage").at("state") == shown,
            "native and web clients did not see the same assistant revision");
        return shown;
    };
    const auto lookup = [](const Json& snapshot, const char* name = "lookup") -> const Json& {
        for (const auto& tool : snapshot.at("tools"))
            if (tool.at("name") == name) return tool;
        throw std::runtime_error(std::string("Missing remote tool: ") + name);
    };
    const auto initial = shared(true);
    check(initial.at("dangerousAvailable") == true && initial.at("access") == "standard",
        "an available host failed to offer dangerous access without activating it");
    const auto& tools = initial.at("tools");
    check(std::any_of(tools.begin(), tools.end(), [](const Json& tool) {
        return tool.at("name") == "run_command" && tool.at("alwaysAsk") == true && tool.at("effective") == "ask";
    }), "web clients could not distinguish mandatory command review");
    auto forbidden = tool_registration();
    forbidden["name"] = "private_lookup";
    forbidden["approval"] = false;
    owner.send_message(forbidden);
    const auto denied = message(owner.batch(false, true), "AgentToolMessage");
    check(denied.at("op") == "registered" && denied.at("id") == "r1" && denied.at("ok") == false &&
        initial.at("revision") == state.revision, "an authenticated peer bypassed host registration policy");
    auto forged = tool_registration();
    forged["rule"] = "allow";
    owner.send_message(forged);
    check(message(owner.batch(false, true), "AgentToolMessage").at("ok") == false,
        "a registration supplied its own grant");
    const auto add = [&](const Json& registration) {
        owner.send_message(registration);
        // An SDK may set a permission by name as soon as the registration promise resolves.
        auto updated = shared();
        check(message(owner.batch(false, true), "AgentToolMessage").at("ok") == true, "remote registration failed");
        return updated;
    };
    const auto registered = add(tool_registration());
    const auto& info = lookup(registered);
    const auto id = info.at("id").get<std::string>();
    check(!id.empty() && id != "r1" && info.at("description") == "Look up a record" &&
        info.at("source") == "remote" && info.at("rule") == "default" && info.at("effective") == "ask" &&
        info.at("alwaysAsk") == false && !info.contains("schema"), "wrong remote registration metadata");

    const Json grant = {{"type", "WorkbenchAgentCommandMessage"},
        {"command", {{"op", "permission"}, {"tool", id}, {"rule", "allow"}}}};
    observer.send_message(grant);
    pump(bridge, [&] {
        return std::any_of(state.tools.begin(), state.tools.end(), [&](const AgentToolInfo& tool) {
            return tool.id == id && tool.rule == "allow" && tool.effective == "allow";
        });
    }, "an authenticated web grant did not reach the native assistant");
    check(lookup(shared()).at("effective") == "allow", "a web grant did not reach the tool owner");
    agent.dispatch(parse_agent_command_json(R"({"op":"access","access":"ask"})"));
    const auto restricted = shared();
    check(restricted.at("access") == "ask" && lookup(restricted).at("rule") == "allow" &&
        lookup(restricted).at("effective") == "ask", "native restrictions did not override the shared grant");

    agent.dispatch(parse_agent_command_json(R"({"op":"access","access":"standard"})"));
    check(lookup(shared()).at("effective") == "allow", "a native override discarded the remote grant");
    owner.send_message({{"type", "WorkbenchAgentToolMessage"}, {"op", "unregister"}, {"id", "r1"}});
    check(shared().at("tools") == tools, "unregister left stale remote permissions");
    check(message(owner.batch(false, true), "AgentToolMessage").at("ok") == true, "remote removal failed");
    const auto replacement = add(tool_registration());
    check(lookup(replacement).at("id") != id && lookup(replacement).at("rule") == "default" &&
        lookup(replacement).at("effective") == "ask", "a replacement inherited the former owner's grant");
    observer.send_message(grant);
    const auto refused = message(observer.batch(false, true), "AgentSnapshotMessage").at("state");
    check(refused.at("phase") == "error" && lookup(refused).at("rule") == "default",
        "a stale registration ID authorized its replacement");

    auto review = tool_registration();
    review["name"] = "review";
    review["id"] = "r2";
    review["approval"] = false;
    const auto updated = add(review);
    const auto& guarded = lookup(updated, "review");
    check(guarded.at("alwaysAsk") == true && guarded.at("effective") == "ask",
        "a remote approval=false registration overrode required host review");
    auto bypass = grant;
    bypass["command"]["tool"] = guarded.at("id");
    observer.send_message(bypass);
    const auto blocked = message(observer.batch(false, true), "AgentSnapshotMessage").at("state");
    check(blocked.at("phase") == "error" && lookup(blocked, "review").at("effective") == "ask" &&
        blocked.at("revision") == state.revision, "a trusted peer weakened host-required review");

    observer.send_message({{"type", "WorkbenchAgentCommandMessage"},
        {"command", {{"op", "access"}, {"access", "dangerous"}}}});
    check(message(observer.batch(false, true), "AgentSnapshotMessage").at("state").at("phase") == "error" &&
        state.access == "standard", "a normal access command enabled dangerous mode");
    observer.send_message({{"type", "WorkbenchAgentCommandMessage"},
        {"command", {{"op", "dangerouslySkipPermissions"}}}});
    pump(bridge, [&] { return state.access == "dangerous"; }, "confirmed access did not reach the host");
    const auto automatic = shared();
    check(automatic.at("access") == "dangerous" && lookup(automatic).at("effective") == "allow" &&
        lookup(automatic, "review").at("effective") == "ask" &&
        lookup(automatic, "run_command").at("alwaysAsk") == true &&
        lookup(automatic, "run_command").at("effective") == "allow",
        "web clients could not distinguish automatic dispatch from mandatory host review");
    agent.dispatch({"resetPermissions"});
    check(lookup(shared()).at("effective") == "ask", "a native reset left remote tools automatically authorized");

    owner.send_frame(8, {3, 232});
    check(owner.read_frame().opcode == 8, "remote owner close handshake");
    pump(bridge, [&] { return state.tools.size() == tools.size(); },
        "disconnect left a registered tool on the native assistant");
    session.sync_web();
    check(message(observer.batch(), "AgentSnapshotMessage").at("state").at("tools") == tools,
        "disconnect failed to publish tool removal");
}

void test_shared_agent_actions() {
    struct Backend final : AgentBackend {
        Json request;
        std::vector<std::string> events;
        void send(std::string line) override { request = Json::parse(line); }
        std::vector<std::string> drain() override { return std::exchange(events, {}); }
        void stop() noexcept override { events.clear(); }
    };

    Sockets sockets;
    bool exported = true;
    int shared_runs = 0, private_runs = 0;
    Session session(SessionOptions{{}, {}, 1});
    session.actions().add({"bridgecase.shared", "Shared", "Tools", {}, {}, {{"palette"}}}, [&] { ++shared_runs; });
    session.actions().add({"bridgecase.private", "Private", "Tools", {}, {}, {{"palette"}}}, [&] { ++private_runs; });
    const auto cube = session.operators().run(add_object_operator).created.at(0);
    session.selection().select(cube);
    auto& agent = session.enable_agent();
    auto backend = std::make_unique<Backend>();
    auto& provider = *backend;
    agent.register_backend({"events", "Local events", false}, std::move(backend));
    agent.dispatch({"configure", {}, "events"});

    WebBridgeOptions options;
    options.port = 0;
    options.auth_token = "shared-actions";
    options.allow_action = [&](std::string_view id) { return exported && id == "bridgecase.shared"; };
    SessionWebHooks hooks;
    hooks.share_agent = true;
    std::string error;
    check(session.start_web(std::move(options), std::move(hooks), &error), error);
    auto& bridge = *session.web_bridge();
    Client client(bridge);
    client.upgrade("/ws?token=shared-actions");
    check(message(client.batch(true), "AgentSnapshotMessage").at("state").at("dangerousAvailable") == false,
        "a default host advertised dangerous access");
    client.send_message({{"type", "WorkbenchAgentCommandMessage"},
        {"command", {{"op", "dangerouslySkipPermissions"}}}});
    const auto denied = message(client.batch(false, true), "AgentSnapshotMessage").at("state");
    check(denied.at("phase") == "error" && agent.snapshot().access == "standard" && provider.request.is_null(),
        "an authenticated peer could authorize itself on a default host");
    const auto palette = session.actions().actions_at("palette");
    check(std::any_of(palette.begin(), palette.end(), [](const ActionPresentation& action) {
        return action.definition.id == "bridgecase.private" && action.status.visible && action.status.enabled;
    }), "sharing the assistant hid a private command in the native palette");
    client.send_message({{"type", "WorkbenchAgentCommandMessage"},
        {"command", {{"op", "send"}, {"text", "Inspect commands"}}}});
    pump(bridge, [&] { return !provider.request.is_null(); }, "shared assistant did not start a web turn");

    // Approval in the native UI must not expand a web-initiated turn's command surface.
    int calls = 0;
    const auto request = [&](const char* name, Json args) {
        provider.events.push_back(Json{{"id", provider.request.at("id")}, {"event", "tool"},
            {"callId", std::to_string(++calls)}, {"name", name}, {"args", std::move(args)}}.dump());
        agent.poll();
        AgentCommand approve{"approve"};
        approve.approval = agent.snapshot().approval.value().id;
        return approve;
    };
    const auto approve = [&](const AgentCommand& decision, bool ok) {
        agent.dispatch(decision);
        check(provider.request.at("op") == "result" && provider.request.at("callId") == std::to_string(calls) &&
            provider.request.at("ok") == ok, "unexpected shared command approval result");
    };
    const auto list = [&](std::string_view query) {
        approve(request("list_commands", {{"query", query}}), true);
        return Json::parse(provider.request.at("text").get_ref<const std::string&>()).at("commands");
    };
    const auto shared = list("bridgecase");
    check(shared.size() == 1 && shared.at(0).at("id") == "bridgecase.shared",
        "the shared assistant exposed a private palette command or hid the exported one");
    approve(request("run_command", {{"id", "bridgecase.private"}}), false);
    approve(request("run_command", {{"id", "bridgecase.shared"}}), true);
    const auto pending = request("run_command", {{"id", "bridgecase.shared"}});
    exported = false;
    approve(pending, false);
    check(!private_runs && shared_runs == 1, "approval bypassed a private or newly revoked action");

    const auto operators = list(set_color_operator);
    check(!operators.empty() && operators.at(0).at("id") == set_color_operator,
        "the generic web action filter hid a declared operator");
    approve(request("run_command", {{"id", set_color_operator},
        {"params", {{"object", cube}, {"color", "#00FF00"}}}}), true);

    request("list_commands", {{"query", "bridgecase"}});
    session.stop_web();
    check(!agent.snapshot().approval && agent.snapshot().phase == "cancelled" && provider.request.at("op") == "cancel",
        "closing the bridge left a shared request pending without its action filter");
    agent.dispatch({"send", "Inspect local commands"});
    check(list("bridgecase").size() == 2, "the web action filter persisted into an unshared local turn");
}

void test_agent_tool_peers() {
    Sockets sockets;
    Document document;
    document.apply(Change().create("world", "scene"));
    WebBridgeOptions options;
    options.port = 0;
    options.auth_token = "tool-test";
    WebBridgeHost host;
    host.document = &document;
    const auto owner = std::this_thread::get_id();
    std::vector<std::pair<std::uint64_t, Json>> events;
    host.on_agent_tool = [&](std::uint64_t client, std::string_view json) {
        check(std::this_thread::get_id() == owner, "tool message off owner thread");
        events.emplace_back(client, Json::parse(json));
    };
    host.on_disconnect = [&](std::uint64_t client) {
        check(std::this_thread::get_id() == owner, "disconnect off owner thread");
        events.emplace_back(client, nullptr);
    };
    WebBridge bridge(std::move(options), std::move(host));
    check(bridge.start(), "start peer tool bridge");
    Client sender(bridge), observer(bridge);
    sender.upgrade("/ws?token=tool-test");
    observer.upgrade("/ws?token=tool-test");
    const auto initial = sender.raw_batch().at("broadcastGeneration").get<std::uint64_t>();
    observer.batch(true);
    const auto registration = tool_registration();
    sender.send_message(registration);
    pump(bridge, [&] { return !events.empty(); }, "missing registration");
    const auto peer = events.front().first;
    check(events.front().second == registration, "tool hook did not receive the full registration");

    const Json call = {{"type", "AgentToolMessage"}, {"op", "call"}, {"id", "r1"}, {"callId", "c1"},
        {"arguments", R"({"record":"private"})"}};
    document.apply(Change().set("world", "step", std::int64_t{1}));
    bridge.send_agent_tool(peer, call.dump());
    const auto patch = sender.raw_batch();
    const auto request = sender.raw_batch();
    check(patch.at("messages") == observer.batch() && patch.at("broadcastGeneration") == initial + 1 &&
        message(patch.at("messages"), "DocumentPatchMessage").at("propertyPatches").contains("world"),
        "a private call overtook a queued document edit");
    check(request.at("messages") == Json::array({call}) && request.at("broadcastGeneration") == initial + 1 &&
        !request.contains("replayBroadcast"), "tool calls must not advance the broadcast generation");

    Json result = {{"type", "WorkbenchAgentToolMessage"}, {"op", "result"}, {"id", "r1"}, {"callId", "c1"},
        {"ok", true}, {"text", std::string(1, '\xff')}};
    sender.send_message(result);
    pump(bridge, [&] { return events.size() >= 2; }, "invalid UTF-8 stranded a tool call");
    const auto& malformed = events[1].second;
    check(events[1].first == peer && malformed.at("op") == "result" && malformed.at("id") == "r1" &&
        malformed.at("callId") == "c1" && !malformed.value("ok", false),
        "an invalid tool result must retain its routing but cannot report success");
    events.clear();
    result["text"] = std::string(65537, 'x');
    sender.send_message(result);
    sender.send_frame(8, {3, 232});
    check(sender.read_frame().opcode == 8, "tool owner close handshake");
    pump(bridge, [&] { return events.size() >= 2; }, "missing tool result or disconnect");
    check(events[0].first == peer && events[0].second == result && events[1].first == peer && events[1].second.is_null(),
        "the host must receive even an oversized result before its owner's disconnect");

    Client resumed(bridge);
    resumed.upgrade("/ws?token=tool-test&resume_broadcast_generation=" + std::to_string(initial));
    const auto ack = resumed.raw_batch();
    check(ack.at("replayBroadcast") == false && ack.at("messages").empty() &&
        resumed.batch() == patch.at("messages"), "resume did not restore the public document edit");
    resumed.send_message(registration);
    pump(bridge, [&] { return events.size() >= 3; }, "missing resumed peer registration");
    const auto replacement = events[2].first;
    check(replacement != peer && events[2].second == registration, "resume reused a tool owner's identity");
    bridge.send_agent_tool(peer, call.dump());
    bridge.publish_selection({"marker", {"marker"}});
    for (auto* client : {&resumed, &observer})
        check(message(client->batch(), "SelectionSnapshotMessage").at("primary") == "marker",
            "a private tool call reached a different peer or was saved in history");
    bridge.stop();
    check(events.size() == 5 && events[3].second.is_null() && events[4].second.is_null() &&
        events[3].first != events[4].first && (events[3].first == replacement || events[4].first == replacement),
        "stop did not notify the host about both remaining peers");
}

void test_agent_tool_shutdown() {
    Sockets sockets;
    std::vector<std::uint64_t> disconnected;
    std::vector<std::uint64_t> requests;
    std::promise<void> queued;
    auto batch_ready = queued.get_future();
    int wakes = 0;
    bool restarted = false;
    {
        std::optional<WebBridge> bridge;
        WebBridgeOptions options;
        options.port = 0;
        options.auth_token = "shutdown-test";
        WebBridgeHost host;
        // Wait for both requests after the connection event, without polling either request early.
        host.on_wake = [&] { if (++wakes == 3) queued.set_value(); };
        host.on_agent_tool = [&](std::uint64_t client, std::string_view) {
            requests.push_back(client);
            if (requests.size() == 1) {
                bridge->stop();
                restarted = bridge->start();
            }
        };
        host.on_disconnect = [&](std::uint64_t client) {
            disconnected.push_back(client);
            if (disconnected.size() == 2) throw 1;
        };
        bridge.emplace(std::move(options), std::move(host));
        check(bridge->start(), "start bridge for shutdown during dispatch");
        Client sender(*bridge);
        sender.upgrade("/ws?token=shutdown-test");
        sender.batch(true);
        auto registration = tool_registration();
        sender.send_message(registration);
        registration["id"] = "r2";
        sender.send_message(registration);
        check(batch_ready.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "two tool messages did not queue");
        bridge->poll();
        check(restarted && requests.size() == 1 && disconnected == requests,
            "a queued registration reached the host after its owner's disconnect");

        Client first(*bridge), second(*bridge);
        first.upgrade("/ws?token=shutdown-test");
        second.upgrade("/ws?token=shutdown-test");
        first.batch(true);
        second.batch(true);
    }
    check(disconnected.size() == 3 && disconnected[1] != disconnected[2],
        "a throwing disconnect handler prevented cleanup of the other peer during destruction");
}

void test_client_command_scope() {
    Sockets sockets;
    WebBridgeOptions options;
    options.port = 0;
    options.auth_token = "scope-test";
    WebBridgeHost host;
    std::vector<std::string> calls;
    std::uint64_t peer = 0;
    host.on_agent_tool = [&](std::uint64_t client, std::string_view) {
        peer = client;
        calls.emplace_back("tool");
    };
    host.on_agent_command = [&](std::string_view) { calls.emplace_back("assistant"); };
    host.on_client_command = [&](std::uint64_t client, bool begin) {
        check(client == peer, "command attributed to a different peer");
        calls.emplace_back(begin ? "begin" : "end");
    };
    host.on_selection_change = [&](const WebSelectionState& selection) {
        calls.push_back(selection.primary);
        if (selection.primary == "refused") throw std::invalid_argument("Selection refused");
    };
    WebBridge bridge(std::move(options), std::move(host));
    check(bridge.start(), "start bridge for command attribution");
    Client client(bridge);
    client.upgrade("/ws?token=scope-test");
    client.batch(true);
    client.send_message(tool_registration());
    for (const auto* id : {"refused", "selected"})
        client.send_message({{"type", "WorkbenchSelectionUpdateMessage"}, {"primary", id}});
    client.send_message({{"type", "WorkbenchAgentCommandMessage"}, {"command", {{"op", "cancel"}}}});
    pump(bridge, [&] { return std::find(calls.begin(), calls.end(), "assistant") != calls.end(); },
        "assistant command missing after refused edit");
    check(calls == std::vector<std::string>{"tool", "begin", "refused", "end", "begin", "selected", "end", "assistant"},
        "peer edit boundaries must balance on exceptions and exclude assistant traffic");
}

void test_private_dialogs() {
    Sockets sockets;
    WebBridgeOptions options;
    options.port = 0;
    ActionRegistry actions;
    WebBridgeHost host;
    host.actions = &actions;
    std::vector<std::uint64_t> owners, replies;
    unsigned shared_replies = 0;
    host.on_dialog_response = [&](const DialogResponse&) { ++shared_replies; };
    WebBridge bridge(std::move(options), std::move(host));
    actions.add({"ask", "Ask"}, [&] {
        owners.push_back(bridge.current_client().value_or(0));
        DialogState question{"new", DialogKind::Confirm, "New", "Discard changes?"};
        question.actions = {{"cancel", "Cancel", true, false}, {"discard", "Discard", false, true}};
        bridge.request_dialog(std::move(question), [&](const DialogResponse& response) {
            if (!response.cancelled && response.action_id == "discard")
                replies.push_back(bridge.current_client().value_or(0));
        });
    });
    check(bridge.start(), "start private dialog bridge");
    Client sender(bridge), observer(bridge);
    sender.upgrade("/ws");
    observer.upgrade("/ws");
    const auto generation = sender.raw_batch().at("broadcastGeneration").get<std::uint64_t>();
    observer.batch(true);
    const auto ask = [&](Client& client) {
        client.send_message({{"type", "WorkbenchActionInvokeMessage"}, {"id", "ask"}, {"clientId", 99}});
        const auto batch = client.raw_batch();
        const auto dialog = message(batch.at("messages"), "DialogStateMessage");
        check(batch.at("broadcastGeneration") == generation && !batch.contains("replayBroadcast") &&
            dialog.at("open") && dialog.at("kind") == "confirm" && !bridge.current_client(),
            "private dialog was retained, closed or leaked dispatch ownership");
        return Json{{"type", "WorkbenchDialogResponseMessage"}, {"dialogId", dialog.at("id")},
            {"revision", dialog.at("revision")}, {"actionId", "discard"}};
    };
    const auto closed = [](Client& client, const Json& reply) {
        const auto dialog = message(client.batch(false, true), "DialogStateMessage");
        check(dialog.at("open") == false && dialog.at("id") == reply.at("dialogId") &&
            dialog.at("revision") == reply.at("revision"), "wrong private dialog closed");
    };

    const auto first = ask(sender);
    auto forged = first;
    forged["clientId"] = owners.front();
    observer.send_message(forged);
    const auto second = ask(observer);
    check(owners.size() == 2 && owners[0] != 0 && owners[1] != 0 && owners[0] != owners[1] &&
        replies.empty() && first != second, "another client received or answered the request");
    const auto latest = ask(sender);
    sender.send_message(first);
    sender.send_message(second);
    auto mismatch = latest;
    mismatch["dialogId"] = "other";
    sender.send_message(mismatch);
    mismatch = latest;
    mismatch.erase("revision");
    sender.send_message(mismatch);
    auto cancelled = latest;
    cancelled["cancelled"] = true;
    sender.send_message(cancelled);
    closed(sender, latest);
    sender.send_message(latest);
    const auto abandoned = ask(sender);
    check(replies.empty() && !shared_replies, "stale, mismatched or cancelled response was accepted");
    observer.send_message(second);
    closed(observer, second);
    check(replies == std::vector<std::uint64_t>{owners[1]}, "one peer cancelled another peer's dialog");

    Client fresh(bridge);
    fresh.upgrade("/ws");
    for (const auto& item : fresh.batch(true))
        check(item.at("type") != "DialogStateMessage", "private dialog leaked into replay");
    sender.send_frame(8, {3, 232});
    check(sender.read_frame().opcode == 8, "private dialog owner close handshake");
    Client resumed(bridge);
    resumed.upgrade("/ws?resume_broadcast_generation=" + std::to_string(generation));
    const auto ack = resumed.raw_batch();
    check(ack.at("replayBroadcast") == false && ack.at("messages").empty(), "expected resume acknowledgement");
    resumed.send_message(abandoned);
    const auto next = ask(resumed);
    resumed.send_message(next);
    closed(resumed, next);
    check(owners.back() != owners.front() && replies == std::vector<std::uint64_t>{owners[1], owners.back()} &&
        !shared_replies && !bridge.current_client(), "resume retained a private request or its ownership");
}

void test_collection_activation() {
    Sockets sockets;
    CollectionSnapshot files{"files", "Files", CollectionState::Ready, {},
        {{"one", "First"}, {"two", "Second"}, {"offline", "Missing"}}};
    files.rows.back().disabled_reason = "Unavailable";
    files.selected_ids = {"one"};
    files.primary_id = "one";
    files.row_activation = true;
    files.scope = "project:A";
    WebBridgeOptions options;
    options.port = 0;
    auto& binding = options.ui_config.emplace().view_bindings[files.id];
    binding.kind = UiViewKind::Collection;
    binding.collection = files;
    std::vector<WebCollectionInteraction> events;
    SessionWebHooks hooks;
    hooks.on_collection_event = [&](const WebCollectionInteraction& item) { events.push_back(item); };
    Session session(SessionOptions{{}, {}, 1});
    check(session.start_web(std::move(options), std::move(hooks)), "start collection bridge");
    auto& bridge = *session.web_bridge();
    Client client(bridge);
    client.upgrade("/ws");
    const auto initial = client.batch(true);
    check(message(initial, "WorkbenchConfigMessage").at("config").at("views").at("files")
        .at("collection").at("rowActivation") == true, "configured collection advertises activation");

    Json activate{{"type", "WorkbenchCollectionInteractionMessage"}, {"viewId", "files"}, {"rowId", "two"},
        {"activate", true}, {"scope", files.scope}, {"ctrl", true}, {"shift", true}};
    client.send_message(activate);
    pump(bridge, [&] { return !events.empty(); }, "configured activation");
    check(events.size() == 1 && events[0].activate && !events[0].expand_toggle && events[0].ctrl && events[0].shift &&
        events[0].view_id == "files" && events[0].row_id == "two" && events[0].scope == files.scope,
        "session must deliver the scoped cursor and modifiers, not the provider selection");
    events.clear();

    files.scope = "project:B";
    bridge.publish_collection(files);
    const auto live = message(client.batch(), "CollectionSnapshotMessage").at("snapshot");
    check(live.at("rowActivation") == true && live.at("scope") == files.scope && live.at("primaryId") == "one",
        "live activation and provider selection are independent");
    client.send_message(activate); // Same row ID in the previous scope.
    activate.erase("scope");
    client.send_message(activate);
    activate["scope"] = files.scope;
    for (const auto& patch : Json::array({
            {{"rowId", "offline"}}, {{"rowId", "removed"}}, {{"viewId", "unknown"}},
            {{"expandToggle", true}}, {{"activate", "true"}}, {{"activate", 1}}, {{"scope", false}}})) {
        auto invalid = activate;
        invalid.update(patch);
        client.send_message(invalid);
    }
    client.send_message(activate);
    const auto select = [&] {
        client.send_message({{"type", "WorkbenchCollectionInteractionMessage"}, {"viewId", "files"},
            {"rowId", "one"}, {"scope", files.scope}});
        pump(bridge, [&] { return !events.empty() && events.back().row_id == "one"; }, "selection after activation");
    };
    select();
    check(events.size() == 2 && events[0].activate && events[0].scope == files.scope &&
        !events[1].activate && !events[1].expand_toggle, "only the valid activation and selection may reach the host");
    events.clear();

    files.row_activation = false;
    files.scope = "project:A";
    activate["scope"] = files.scope;
    bridge.publish_collection(files);
    check(!message(client.batch(), "CollectionSnapshotMessage").at("snapshot").contains("rowActivation"),
        "a selection-only collection preserves the legacy wire shape");
    client.send_message(activate);
    select();
    check(events.size() == 1 && !events.front().activate, "live opt-out overrides the configured capability");
}

void test_table_source_scope() {
    Sockets sockets;
    TableModel table("metrics");
    table.set_columns({{"name", "Name"}});
    table.set_rows({{"shared", {{"Current", std::nullopt}}}});
    const std::string current = "source/B:2";
    std::vector<std::string> scopes;
    Session session;
    SessionWebHooks hooks;
    hooks.on_table_interaction = [&](const WebTableInteraction& item) {
        scopes.push_back(item.scope);
        if (item.scope == current) {
            if (item.query) table.set_query(*item.query);
            if (!item.row_id.empty()) table.select(item.row_id);
        }
        session.web_bridge()->publish_table(table.snapshot());
    };
    WebBridgeOptions options;
    options.port = 0;
    check(session.start_web(std::move(options), std::move(hooks)), "start scoped table bridge");
    auto& bridge = *session.web_bridge();
    bridge.publish_table(table.snapshot());
    Client client(bridge);
    client.upgrade("/ws");
    client.batch(true);

    Json query{{"type", "WorkbenchTableInteractionMessage"}, {"viewId", "metrics"}, {"scope", "source/A:1"},
        {"query", {{"filterText", "Previous"}}}};
    client.send_message(query);
    const auto refresh = message(client.batch(), "TableSnapshotMessage");
    check(scopes == std::vector<std::string>{"source/A:1"} && refresh.at("query").at("filterText") == "" &&
        refresh.at("rows").at(0).at("id") == "shared", "late query must let the host refresh the current table");

    for (const auto& invalid : Json::array({nullptr, 0, false, Json::array(), Json::object()})) {
        query["scope"] = invalid;
        client.send_message(query);
    }
    client.send_message({{"type", "WorkbenchTableInteractionMessage"}, {"viewId", "metrics"},
        {"scope", current}, {"rowId", "shared"}});
    check(message(client.batch(), "TableSnapshotMessage").at("primaryId") == "shared" &&
        scopes == std::vector<std::string>{"source/A:1", current},
        "invalid scopes must not reach the host or prevent the next scoped row selection");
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
    unsigned viewport_commands = 0;
    hooks.on_viewport2d_command = [&](const auto& item) { viewport_command = item; ++viewport_commands; };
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
    viewport.vectors[0].label = "<ROI> $(info)";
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
    check(!view.contains("reportSize") && !view.contains("readOnly") && !view.contains("emptyMessage") &&
        !view.contains("fitLayerId") && !view.contains("modified") &&
        !view.at("layers")[0].contains("overviewSourcePixelLimit") && !view.at("vectors")[0].contains("labelAnchor"),
        "ordinary viewport snapshots omit optional flags");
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
    Json resize = {{"type", "WorkbenchViewport2DCommandMessage"}, {"viewId", "map"}, {"command", "resize"},
        {"width", 989}, {"height", 571}};
    client.send_message(resize);
    client.send_message({{"type", "WorkbenchViewport2DCommandMessage"}, {"viewId", "map"}, {"command", "edit"},
        {"layerId", "base map"}, {"itemId", "area"}, {"tool", "brush"}, {"visible", false}, {"opacity", 0.25},
        {"camera", {{"centerX", 20}, {"centerY", 30}, {"zoom", 0.5}, {"rotationDeg", 45}, {"planeZ", 5}, {"planeT", 6}}},
        {"geometry", {{"kind", "polygon"}, {"label", "Area"}, {"points", Json::array()},
            {"holes", Json::array({Json::array({{{"x", 2}, {"y", 3}}, {{"x", 4}, {"y", 5}}})})}}}});
    pump(bridge, [&] { return table_interaction && job_command && dialog_response && viewport_command; },
        "new commands must reach the session hooks");
    check(table_interaction->view_id == "metrics" && table_interaction->row_id == "row-1" &&
        table_interaction->scope.empty() && table_interaction->ctrl && table_interaction->shift &&
        table_interaction->query && table_interaction->query->filter_text == "NINE" &&
        table_interaction->query->sort_column == "score" &&
        !table_interaction->query->ascending && table_interaction->query->offset == 4 &&
        table_interaction->query->limit == 5, "table callback data");
    check(job_command->view_id == "tasks" && job_command->job_id == "build" && job_command->command == "cancel",
        "jobs callback data");
    check(dialog_responses == 1 && dialog_response->dialog_id == "save" && dialog_response->action_id == "apply" &&
        dialog_response->input_text == "Output" && dialog_response->selected_path == "result.dat" &&
        dialog_response->cancelled, "dialog callback data");
    check(viewport_commands == 1 && viewport_command->view_id == "map" && viewport_command->command == "edit" &&
        viewport_command->item_id == "area" && viewport_command->layer_id == "base map" &&
        viewport_command->tool == Viewport2DTool::Brush && viewport_command->camera->plane_t == 6 &&
        viewport_command->geometry->holes.at(0).at(1).x == 4 && viewport_command->visible == false &&
        viewport_command->opacity == 0.25, "viewport callback data");

    bridge.invalidate_viewport2d("map", "base map", 5);
    viewport.layers[0].revision = 2;
    viewport.layers[0].overview_source_pixel_limit = 8 * 1024 * 1024;
    viewport.unit_name = "um";
    viewport.units_per_world = .25;
    viewport.microns_per_world = Point2D{.25, .5};
    viewport.source_scale_caption = "Source 2:1";
    viewport.camera_epoch = 7;
    viewport.report_size = true;
    viewport.read_only = true;
    viewport.modified = true;
    viewport.vectors[0].label_anchor = Point2D{-1.25, 12.5};
    viewport.vectors.emplace_back().label_anchor = Point2D{0, std::numeric_limits<double>::infinity()};
    bridge.publish_viewport2d(viewport);
    const auto readonly_view = message(client.raw_batch().at("messages"), "Viewport2DStateMessage");
    check(readonly_view.at("layers")[0].at("revision") == 7,
        "stale invalidation and camera snapshot cannot lower the live layer revision");
    check(readonly_view.at("reportSize") == true && readonly_view.at("readOnly") == true,
        "viewport can request CSS dimensions while read-only");
    check(readonly_view.at("modified") == true, "live viewport reports unsaved changes");
    const auto& vectors = readonly_view.at("vectors");
    check(vectors[0].at("label") == "<ROI> $(info)" && vectors[0].at("labelAnchor").at("x") == -1.25 &&
        vectors[0].at("labelAnchor").at("y") == 12.5 && !vectors[1].contains("labelAnchor"),
        "only finite world anchors opt into captions and labels remain literal");
    check(readonly_view.at("sourceScaleCaption") == "Source 2:1", "acquisition caption is independent of camera zoom");
    check(readonly_view.at("unitName") == "px" && readonly_view.at("unitsPerWorld") == 1 &&
        readonly_view.at("micronsPerWorld").at("x") == .25 && readonly_view.at("micronsPerWorld").at("y") == .5,
        "physical axes reach compatible clients without claiming a scalar distance");
    for (const auto bad : {Point2D{0, .5}, Point2D{.5, std::numeric_limits<double>::infinity()}}) {
        viewport.microns_per_world = bad;
        bool rejected = false;
        try {
            bridge.publish_viewport2d(viewport);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        check(rejected, "invalid physical axes must not replace the retained viewport");
    }
    viewport.microns_per_world.reset();
    viewport.source_scale_caption.clear();
    check(readonly_view.at("layers")[0].at("overviewSourcePixelLimit") == 8 * 1024 * 1024,
        "live viewport carries the layer's navigator budget");
    for (auto invalid : {0, 64 * 1024 * 1024 + 1}) {
        viewport.layers[0].overview_source_pixel_limit = invalid;
        bool rejected = false;
        try {
            bridge.publish_viewport2d(viewport);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        check(rejected, "invalid navigator budget must not replace the retained viewport");
    }
    client.send_message({{"type", "WorkbenchViewport2DCommandMessage"}, {"viewId", "map"},
        {"command", "createGeometry"}, {"tool", "brush"}});
    for (const auto& invalid : Json::array({0, -1, 100.5, "400", 65536, 4294967297ULL})) {
        auto bad = resize;
        bad["width"] = invalid;
        client.send_message(bad);
    }
    auto incomplete = resize;
    incomplete.erase("height");
    client.send_message(incomplete);
    incomplete["height"] = 0;
    client.send_message(incomplete);
    client.send_message(resize);
    pump(bridge, [&] { return viewport_command->command == "resize" && viewport_command->height == 571 &&
        viewport_command->width == 989; }, "valid viewport size reaches the host");
    check(viewport_commands == 2 && viewport_command->view_id == "map", "invalid sizes and edits are ignored");

    Json move = {{"type", "WorkbenchViewport2DCommandMessage"}, {"viewId", "map"},
        {"command", "setCamera"}, {"camera", readonly_view.at("camera")}};
    client.send_message(move);
    pump(bridge, [&] { return viewport_command->command == "setCamera"; }, "legacy camera navigation remains available");
    check(viewport_commands == 3 && !viewport_command->camera_epoch, "legacy camera command has no epoch");
    for (const auto& stale : Json::array({6, 7.5, "7", 4294967303ULL})) {
        move["cameraEpoch"] = stale;
        client.send_message(move);
    }
    move["cameraEpoch"] = readonly_view.at("cameraEpoch");
    move["camera"]["zoom"] = 2;
    client.send_message(move);
    pump(bridge, [&] { return viewport_command->camera && viewport_command->camera->zoom == 2; },
        "navigation resumes from the host camera");
    check(viewport_commands == 4 && viewport_command->camera_epoch == viewport.camera_epoch,
        "late or malformed input must not overwrite a host camera override");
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
    const auto replayed_view = message(latest, "Viewport2DStateMessage");
    check(replayed_view.at("layers")[0].at("revision") == 7, "replay uses new revision");
    check(replayed_view.at("modified") == true, "replay preserves unsaved changes");
    check(replayed_view.at("micronsPerWorld") == readonly_view.at("micronsPerWorld") &&
        replayed_view.at("sourceScaleCaption") == "Source 2:1" && replayed_view.at("unitName") == "px",
        "rejected spacing cannot replace the last valid calibration or its legacy fallback");
    check(replayed_view.at("layers")[0].at("overviewSourcePixelLimit") == 8 * 1024 * 1024,
        "replay preserves the last valid navigator budget");
    viewport.modified = false;
    viewport.layers.clear();
    viewport.empty_message = "Open an image";
    bridge.publish_viewport2d(viewport);
    const auto cleared = message(client.raw_batch().at("messages"), "Viewport2DStateMessage");
    check(cleared.at("layers").empty() && cleared.at("emptyMessage") == "Open an image", "viewport clear");
    check(!cleared.contains("modified"), "cleared viewport no longer reports unsaved changes");
    check(!cleared.contains("sourceScaleCaption") && !cleared.contains("micronsPerWorld"),
        "cleared viewport no longer reports the previous source's acquisition scale");
    viewport.empty_message.clear();

    viewport.layers.emplace_back().id = "base map";
    viewport.layers.back().revision = 0;
    viewport.fit_layer_id = "base map";
    viewport.report_size = viewport.read_only = false;
    bridge.publish_viewport2d(viewport);
    const auto fitted = message(client.raw_batch().at("messages"), "Viewport2DStateMessage");
    check(fitted.at("layers")[0].at("revision") == 0, "removing a layer resets its revision floor");
    check(fitted.at("fitLayerId") == "base map" && !fitted.contains("reportSize"),
        "clients fit the named layer without reporting dimensions");

    const auto request = [&](std::string_view method, std::string_view target, std::string_view headers = {}) {
        return http_request(bridge, method, target, headers);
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

void test_revisioned_tiles() {
    Sockets sockets;
    WebBridgeOptions options;
    options.port = 0;
    WebBridgeHost host;
    host.on_http_request = make_revisioned_tile_http_handler(
        [](std::string_view layer, const TileCoord2D& coord, std::optional<std::uint64_t> rev) -> TileFetchResult {
            if (layer != "slide/1" || coord != TileCoord2D{0, 1, 2, 3, 4} || !rev || *rev > 5)
                return TileUnavailable::Missing;
            if (*rev < 5) return TileUnavailable::Superseded;
            return TileData2D{1, 1, 1, TilePixelFormat::R8, 5, {42}};
        });
    WebBridge bridge(std::move(options), std::move(host));
    check(bridge.start(), "start revisioned tile bridge");

    constexpr std::string_view current = "/tiles/slide%2F1/0/1/2?z=3&t=4&rev=5";
    constexpr std::string_view stale = "/tiles/slide%2F1/0/1/2?z=3&t=4&rev=4";
    constexpr std::string_view conditional = "If-None-Match: *\r\n";
    for (std::string_view method : {"GET", "HEAD"}) {
        const auto [retired, empty] = http_request(bridge, method, stale, conditional);
        check(retired.find("HTTP/1.1 204 No Content\r\n") == 0 && empty.empty() &&
            retired.find("\r\nCache-Control: no-store\r\n") != retired.npos &&
            retired.find("\r\nETag:") == retired.npos && retired.find("\r\nX-Tile-") == retired.npos &&
            retired.find("\r\nContent-Length:") == retired.npos && retired.find("\r\nTransfer-Encoding:") == retired.npos,
            "a superseded tile must have no payload, validators or framing");
        const auto [head, body] = http_request(bridge, method, current);
        check(head.find("HTTP/1.1 200 OK\r\n") == 0 && head.find("\r\nX-Tile-Revision: 5\r\n") != head.npos &&
            head.find("\r\nETag: ") != head.npos && head.find("\r\nContent-Length: 1\r\n") != head.npos &&
            (method == "GET" ? body == "*" : body.empty()), "matching revision must serve the current tile");
        const auto [cached, unchanged] = http_request(bridge, method, current, conditional);
        check(cached.find("HTTP/1.1 304 Not Modified\r\n") == 0 && unchanged.empty(), "matching conditional tile");
        for (const auto missing : {"/tiles/slide%2F1/0/1/2?z=3&t=4&rev=6", "/tiles/other/0/1/2?z=3&t=4&rev=4",
                 "/tiles/slide%2F1/0/1/3?z=3&t=4&rev=4", "/tiles/slide%2F1/0/1/2?z=0&t=4&rev=4",
                 "/tiles/slide%2F1/0/1/2?z=3&t=4&rev=4&rev=5"}) {
            const auto [absent, no_tile] = http_request(bridge, method, missing, conditional);
            check(absent.find("HTTP/1.1 404 Not Found\r\n") == 0 && no_tile.empty(),
                std::string("missing or malformed tile: ") + missing);
        }
    }
}

void test_wave2_features(const std::filesystem::path& config_path) {
    Sockets sockets;
    Document document;
    UndoStack undo(document);
    ContextKeyService context_keys;
    context_keys.set("toolMode", std::string("rect"));
    ActionRegistry actions;
    actions.use_context_keys(&context_keys);
    bool action_enabled = false;
    actions.add({"test.local", "Local Action", "View"}, [&] { action_enabled = true; });
    actions.add({"test.action", "Test Action", "Edit", "", "", {}, "", ""}, [] {},
        [&]() -> ActionStatus { return {true, action_enabled, false, action_enabled ? "" : "Locked"}; });

    auto loaded = load_ui_config_file(config_path);
    check(static_cast<bool>(loaded), "wave2 ui config fixture");
    const Bytes preview{0, 32, 255, 128, 7, 8, 9, 0};
    auto& gallery = loaded.config->view_bindings.at("scene.tree").collection->gallery.emplace();
    gallery.thumbnails.push_back({"camera", 2, 1, preview});
    WebBridgeOptions options;
    options.host = "127.0.0.1";
    options.port = 0;
    options.auth_token = "wave2-token";
    options.allow_action = [](std::string_view id) { return id == "test.action"; };
    options.ui_config = std::move(loaded.config);

    std::optional<WebCollectionInteraction> collection_event;
    WebBridgeHost host;
    host.document = &document;
    host.undo = &undo;
    host.actions = &actions;
    host.context_keys = &context_keys;
    host.on_collection_event = [&](const WebCollectionInteraction& ev) { collection_event = ev; };

    WebBridge bridge(std::move(options), std::move(host));
    CollectionSnapshot col;
    col.id = "scene.tree";
    col.label = "Scene";
    col.state = CollectionState::Ready;
    col.rows = {{"r1", "Row 1"}, {"r2", "Row 2"}};
    col.selected_ids = {"r2"};
    col.primary_id = "r2";
    col.gallery = CollectionGallery{"Assets", "Filter assets", "Images", "Information",
        {{"", "Row 2"}, {"Type", "Lens"}}, {{"r2", 2, 1, preview}}, {{"r2", "lens zoom"}}};
    col.activity_badge = "2";
    col.activity_badge_alert = true;
    check(bridge.start(), "start wave2 bridge");
    bridge.publish_collection(col);
    bridge.publish_action_states();
    bridge.publish_context_keys();

    // 1. Cross-origin WebSocket rejected, matching Origin accepted.
    {
        Client evil(bridge);
        evil.send_text("GET /ws?token=wave2-token HTTP/1.1\r\nHost: localhost\r\nOrigin: https://evil.example\r\n"
            "Connection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n"
            "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n");
        check(evil.headers().find("HTTP/1.1 403 Forbidden\r\n") == 0, "cross-origin WS rejected");
    }

    Client ws(bridge);
    ws.upgrade("/ws?token=wave2-token", "Origin: http://localhost\r\n");
    const auto initial = ws.raw_batch();
    const auto sid1 = initial.at("sessionId").get<std::string>();
    check(!sid1.empty(), "sessionId included in batch");
    const auto& msgs = initial.at("messages");
    const auto configured = message(msgs, "WorkbenchConfigMessage").at("config").at("views").at("scene.tree");
    check(configured.at("collection").at("gallery").at("thumbnails").at(0).at("rgba") == Json::binary(preview),
        "config replay uses MessagePack binary previews");
    const auto collection = message(msgs, "CollectionSnapshotMessage").at("snapshot");
    check(collection.at("selectedIds") == Json::array({"r2"}) && collection.at("primaryId") == "r2",
        "collection selection serialized");
    const auto& projected = collection.at("gallery");
    check(projected.at("filterHint") == "Filter assets" && projected.at("detailsTitle") == "Information" &&
        projected.at("details").at(0) == Json::array({"", "Row 2"}) &&
        projected.at("search").at(0) == Json::array({"r2", "lens zoom"}) &&
        projected.at("thumbnails").at(0).at("rgba") == Json::binary(preview) &&
        collection.at("activityBadge") == "2" && collection.at("activityBadgeAlert") == true,
        "collection replay retains gallery metadata, binary pixels and badge");
    check(message(msgs, "ActionStateSnapshotMessage").at("states").at("test.action").at("enabled") == false &&
        message(msgs, "ActionStateSnapshotMessage").at("states").at("test.action").at("disabledReason") == "Locked",
        "action states replayed");
    check(message(msgs, "ContextKeysSnapshotMessage").at("keys").at("toolMode") == "rect",
        "context keys replayed");

    // 2. Live dedup + updates on ActionState & ContextKeys.
    const auto gen_before = initial.at("broadcastGeneration").get<std::uint64_t>();
    bridge.publish_action_states();
    action_enabled = true;
    bridge.publish_action_states();
    const auto act_batch = ws.raw_batch();
    check(act_batch.at("broadcastGeneration") == gen_before + 1 &&
        message(act_batch.at("messages"), "ActionStateSnapshotMessage").at("states").at("test.action").at("enabled") == true,
        "action state published once on change");
    check(!message(act_batch.at("messages"), "ActionStateSnapshotMessage").at("states").contains("test.local"),
        "published local action state");

    // 3. Collection ctrl/shift modifiers routed via on_collection_event.
    ws.send_message({{"type", "WorkbenchCollectionInteractionMessage"}, {"viewId", "scene.tree"},
        {"rowId", "r1"}, {"ctrl", true}, {"shift", true}});
    pump(bridge, [&] { return collection_event.has_value(); }, "collection event delivered");
    check(collection_event->view_id == "scene.tree" && collection_event->row_id == "r1" &&
        collection_event->ctrl && collection_event->shift && !collection_event->expand_toggle,
        "collection modifiers preserved");

    col.gallery->thumbnails.front().rgba.front() = 255;
    col.activity_badge.clear();
    col.activity_badge_alert = false;
    bridge.publish_collection(col);
    const auto updated = message(ws.batch(), "CollectionSnapshotMessage").at("snapshot");
    check(updated.at("gallery").at("thumbnails").at(0).at("rgba") == Json::binary(col.gallery->thumbnails.front().rgba) &&
        !updated.contains("activityBadge") && !updated.contains("activityBadgeAlert"), "live preview and badge update");

    col.gallery->thumbnails.front().rgba.pop_back();
    bool rejected = false;
    try {
        bridge.publish_collection(col);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    check(rejected, "invalid native preview must not replace a replayable collection");

    // 4. Mismatched resume_session_id forces full replay.
    {
        Client stale_sid(bridge);
        stale_sid.upgrade("/ws?token=wave2-token&resume_session_id=wrong-session&resume_broadcast_generation=" +
            act_batch.at("broadcastGeneration").dump());
        const auto batch = stale_sid.raw_batch();
        check(batch.at("replayBroadcast") == true && batch.at("sessionId") == sid1,
            "mismatched resume_session_id forces replay");
        check(message(batch.at("messages"), "CollectionSnapshotMessage").at("snapshot") == updated,
            "refused preview preserved previous snapshot");
    }

    // 5. Authenticated CORS omits wildcard for untrusted origin.
    {
        Client untrusted(bridge);
        untrusted.send_text("OPTIONS /ui-config.json HTTP/1.1\r\nHost: localhost\r\nOrigin: https://evil.example\r\n"
            "Connection: close\r\n\r\n");
        const auto h = untrusted.headers();
        check(h.find("HTTP/1.1 204 No Content\r\n") == 0 &&
            h.find("Access-Control-Allow-Origin:") == std::string::npos,
            "authenticated CORS omits wildcard for untrusted origin");
    }

    // 6. HTTP/1.1 Keep-Alive serves two sequential requests over one socket.
    {
        Client ka(bridge);
        auto parse_len = [](const std::string& h) -> std::size_t {
            const auto pos = h.find("Content-Length: ");
            check(pos != std::string::npos, "missing Content-Length on keep-alive");
            return static_cast<std::size_t>(std::stoull(h.substr(pos + 16)));
        };
        ka.send_text("GET /ui-config.json HTTP/1.1\r\nHost: localhost\r\n\r\n");
        const auto h1 = ka.headers();
        check(h1.find("HTTP/1.1 200 OK\r\n") == 0 && h1.find("Connection: keep-alive\r\n") != std::string::npos,
            "first keep-alive response");
        const auto b1 = ka.read_body_bytes(parse_len(h1));
        const auto config = Json::parse(b1);
        check(config.at("schemaVersion") == 1, "first keep-alive body");
        check(config.at("views").at("scene.tree").at("collection").at("gallery")
            .at("thumbnails").at(0).at("rgba") == Json(preview), "HTTP config carries JSON byte arrays");

        ka.send_text("GET /ui-config.json HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
        const auto h2 = ka.headers();
        check(h2.find("HTTP/1.1 200 OK\r\n") == 0 && h2.find("Connection: close\r\n") != std::string::npos,
            "second keep-alive response");
        const auto b2 = ka.read_body_bytes(parse_len(h2));
        check(b1 == b2, "second keep-alive body");
    }
}

}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected path to the UI config fixture");
        const auto config_path = std::filesystem::u8path(argv[1]);
        test(config_path);
        test_index_color_scheme();
        test_http_and_resume(config_path);
        test_blobs(config_path);
        test_stream_channel(config_path);
        test_operator_result_acks(config_path);
        test_timeline_playback();
        test_timeline_selection();
        test_collection_activation();
        test_table_source_scope();
        test_layer1_views_and_tiles();
        test_revisioned_tiles();
        test_editor_session();
        test_agent_editor_guard();
        test_agent_tool_permissions();
        test_shared_agent_permissions();
        test_shared_agent_actions();
        test_agent_tool_peers();
        test_agent_tool_shutdown();
        test_client_command_scope();
        test_private_dialogs();
        test_wave2_features(config_path);
        std::cout << "web_bridge_test: 22 cases passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
