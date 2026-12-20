#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/scene_renderer.hpp>
#include <rmlui_visual/viewport.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/SystemInterface.h>
#include <webgpu/webgpu.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>
#include <vector>

using namespace rmlui_visual;

namespace {

using Pixel = std::array<int, 4>;
using Position = std::array<int, 2>;

constexpr int target_width = 160, target_height = 120;

GpuDevice& gpu() {
    static GpuDevice device;
    return device;
}

// Fails with the first device error since the last call.
void check_no_device_errors() {
    const auto errors = gpu().take_errors();
    if (!errors.empty()) throw std::runtime_error("Device error: " + errors.front());
}

Pixel read(WGPUTexture texture, const Position& position) {
    const auto pixels = gpu().read_pixels(texture, position[0], position[1], 1, 1);
    return {pixels[0], pixels[1], pixels[2], pixels[3]};
}

// Whether every color channel is within the tolerance.
bool near(const Pixel& pixel, int r, int g, int b, int tolerance) {
    return std::abs(pixel[0] - r) <= tolerance && std::abs(pixel[1] - g) <= tolerance &&
        std::abs(pixel[2] - b) <= tolerance;
}

// The opaque clear color, (31, 31, 31).
bool background(const Pixel& pixel) { return near(pixel, 31, 31, 31, 1) && pixel[3] == 255; }

// A pixel that differs from the clear color by more than 8 in some channel shows an object.
bool shows_object(const Pixel& pixel) { return !near(pixel, 31, 31, 31, 8); }

// Whether the pixel shows an unselected cube's +Z face seen face on: 255 * 0.78 * (0.35 + 0.65 * n.l), with
// n.l = 0.5 / |(0.3, 0.8, 0.5)|, which is 135. A cube culled the wrong way shows the far face's inside there, which
// faces away from the light, at about 70.
bool shows_lit_front_face(const Pixel& pixel) {
    const auto lit = static_cast<int>(std::lround(255 * 0.78 * (0.35 + 0.65 * 0.5 / std::sqrt(0.98))));
    return near(pixel, lit, lit, lit, 2);
}

// Looks at the origin straight down -Z, so the centre pixel shows a cube's +Z face.
ViewportCamera face_on() {
    ViewportCamera camera;
    camera.yaw_degrees = 0;
    camera.pitch_degrees = 0;
    return camera;
}

// The host state the viewport module reads, with cube-1 at the origin.
struct Fixture {
    Document document;
    UndoStack undo{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, keys};
    Selection selection;
    // Not lent by default, so the module reads through its own view; the renderers of the renderer cases read it.
    EvaluatedView view{document};
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;

    Fixture() {
        scene.attach(context);
        check(operators.run(add_object_operator) && document.contains("cube-1"), "cube-1 was not added");
    }
    ~Fixture() { scene.detach(context); }

    bool move(std::string_view object, const Vec3& translation) {
        Transform moved;
        moved.translation = translation;
        return bool(operators.run(set_transform_operator, {{"object", std::string(object)}, {"transform", moved}}));
    }
    Transform transform(std::string_view object) const {
        return std::get<Transform>(*document.get(object, object_transform_property));
    }
};

// A target with the size and usage that ViewportRenderer documents.
struct Target {
    WGPUTexture texture = nullptr;

    Target() {
        WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
        descriptor.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding |
            WGPUTextureUsage_CopySrc;
        descriptor.dimension = WGPUTextureDimension_2D;
        descriptor.size = {target_width, target_height, 1};
        descriptor.format = WGPUTextureFormat_RGBA8Unorm;
        texture = wgpuDeviceCreateTexture(gpu().device(), &descriptor);
    }
    ~Target() { wgpuTextureRelease(texture); }
    Target(const Target&) = delete;
    Target& operator=(const Target&) = delete;

    Pixel at(const Position& position) const { return read(texture, position); }
};

// RmlUi on a DawnBackend without a workbench, with one host document whose positioned #host element fills the
// context. It records RmlUi's log messages, and shuts RmlUi down before its backend goes.
struct HostContent final : Rml::SystemInterface {
    static constexpr int width = 320, height = 240;
    DawnBackend backend{gpu()};
    std::vector<std::string> messages;
    bool has_warning = false;
    Rml::Context* context = nullptr;
    Rml::Element* host = nullptr;

    explicit HostContent(bool themed = false) {
        Rml::SetSystemInterface(this);
        Rml::SetRenderInterface(&backend.render_interface());
        try {
            check(Rml::Initialise(), "RmlUi did not initialise");
            context = Rml::CreateContext("viewport_test", {width, height});
            check(context, "The content context was not created");
            std::string styles;
            if (themed) {
                check(Rml::LoadFontFace(RMLUI_VISUAL_TEST_FONT, "Viewport", Rml::Style::FontStyle::Normal),
                    "The viewport test font did not load");
                const auto& theme = builtin_color_theme(BuiltinTheme::Dark2026);
                styles = design_tokens_stylesheet(resolve_colors(vscode_color_registry(), theme), theme.type, false);
                styles += "body { font-family: Viewport; }";
            }
            auto* document = context->LoadDocumentFromMemory("<rml><head><style>" + styles +
                "body { display: block; width: 100%; height: 100%; }"
                "#host { display: block; position: relative; width: 100%; height: 100%; }"
                "</style></head><body><div id=\"host\"/></body></rml>");
            check(document, "The host document did not load");
            document->Show();
            host = document->GetElementById("host");
        } catch (...) {
            shut_down();
            throw;
        }
    }
    ~HostContent() override { shut_down(); }
    HostContent(const HostContent&) = delete;
    HostContent& operator=(const HostContent&) = delete;

    void shut_down() {
        Rml::Shutdown();
        Rml::SetRenderInterface(nullptr);
        Rml::SetSystemInterface(nullptr);
    }

    bool LogMessage(Rml::Log::Type level, const Rml::String& message) override {
        has_warning |= level <= Rml::Log::LT_WARNING;
        messages.push_back(message);
        return true;
    }

    // Draws one offscreen frame, which stays readable in gpu().frame().
    void render() {
        context->Update();
        check(gpu().begin_frame(width, height), "No offscreen frame");
        backend.begin_frame(width, height);
        context->Render();
        backend.end_frame();
        gpu().end_frame();
    }
};

void dispatch(Rml::Element& element, const char* type, const Rml::Dictionary& parameters) {
    element.DispatchEvent(type, parameters);
}

// A drag with the primary button from one content pixel to another, in two moves, while the modifier is held.
void drag(Rml::Element& element, const Position& from, const Position& to, const char* modifier = nullptr) {
    Rml::Dictionary parameters;
    if (modifier) parameters[modifier] = 1;
    parameters["mouse_x"] = from[0];
    parameters["mouse_y"] = from[1];
    dispatch(element, "dragstart", parameters);
    parameters["mouse_x"] = (from[0] + to[0]) / 2;
    parameters["mouse_y"] = (from[1] + to[1]) / 2;
    dispatch(element, "drag", parameters);
    parameters["mouse_x"] = to[0];
    parameters["mouse_y"] = to[1];
    dispatch(element, "drag", parameters);
    dispatch(element, "dragend", parameters);
}

// An event with one parameter.
void dispatch(Rml::Element& element, const char* type, const char* name, const Rml::Variant& value) {
    Rml::Dictionary parameters;
    parameters[name] = value;
    dispatch(element, type, parameters);
}

void press(Rml::Element& element, Rml::Input::KeyIdentifier key) {
    dispatch(element, "keydown", "key_identifier", Rml::Variant(static_cast<int>(key)));
}

// The point in normalized device coordinates: x right, y up and depth from 0 at the near plane to 1 at the far one.
std::array<double, 3> ndc(const ViewportCamera& camera, const Vec3& point, double aspect) {
    const auto m = camera.view_projection(aspect);
    double clip[4];
    for (int row = 0; row < 4; ++row)
        clip[row] = m[row] * point.x + m[4 + row] * point.y + m[8 + row] * point.z + m[12 + row];
    return {clip[0] / clip[3], clip[1] / clip[3], clip[2] / clip[3]};
}

// The pixel of the target, counted from its top-left corner, where the point projects.
Position project(const ViewportCamera& camera, const Vec3& point) {
    const auto position = ndc(camera, point, double(target_width) / target_height);
    return {static_cast<int>(std::floor((position[0] + 1) / 2 * target_width)),
        static_cast<int>(std::floor((1 - position[1]) / 2 * target_height))};
}

// A press and release of the primary button at one content pixel, with no move between, while the modifier is held.
void click(Rml::Element& element, const Position& at, const char* modifier = nullptr) {
    Rml::Dictionary parameters;
    if (modifier) parameters[modifier] = 1;
    parameters["button"] = 0;
    parameters["mouse_x"] = at[0];
    parameters["mouse_y"] = at[1];
    dispatch(element, "mousedown", parameters);
    dispatch(element, "mouseup", parameters);
}

// A ViewportRenderer that counts its frames and draws nothing.
struct CountingRenderer final : ViewportRenderer {
    int calls = 0;
    void render(WGPUTexture, const ViewportCamera&, int, int) override { ++calls; }
};

// The view's marquee element, or null.
Rml::Element* marquee(Rml::Element& surface) {
    Rml::ElementList found;
    surface.GetElementsByClassName(found, "viewport-marquee");
    return found.size() == 1 ? found.front() : nullptr;
}

// The module's view, placed over the whole host content at the target's size and drawn once.
ViewportView& placed_view(ViewportModule& viewport, HostContent& content) {
    auto* view = viewport.view();
    check(view && view->element(), "The view is missing");
    view->place({0, 0, target_width, target_height}, 1);
    content.render();
    return *view;
}

// Lends the module the device, the backend and the host content.
void lend(Fixture& f, HostContent& content) {
    f.context.content = content.host;
    f.context.gpu = &gpu();
    f.context.renderer = &content.backend;
}

// The pixel's channels lit as a face seen face on, as in shows_lit_front_face, for a color.
bool shows_lit_color(const Pixel& pixel, double r, double g, double b) {
    const double shade = 0.35 + 0.65 * 0.5 / std::sqrt(0.98);
    const auto lit = [&](double channel) { return static_cast<int>(std::lround(255 * channel * shade)); };
    return near(pixel, lit(r), lit(g), lit(b), 2);
}

using Objects = std::vector<std::string>;

// A click whose pointer moves one pixel to the right while the button is down, as RmlUi sends it: the move starts a
// drag, and the release comes before the drag's end.
void jittery_click(Rml::Element& element, const Position& at, const char* modifier = nullptr) {
    Rml::Dictionary parameters;
    if (modifier) parameters[modifier] = 1;
    parameters["button"] = 0;
    parameters["mouse_x"] = at[0];
    parameters["mouse_y"] = at[1];
    dispatch(element, "mousedown", parameters);
    dispatch(element, "dragstart", parameters);
    parameters["mouse_x"] = at[0] + 1;
    dispatch(element, "drag", parameters);
    dispatch(element, "mouseup", parameters);
    dispatch(element, "dragend", parameters);
}

// A drag through the given content pixels: dragstart at the first, drag at each of the others, dragend at the last.
void drag_through(Rml::Element& element, const std::vector<Position>& path, const char* modifier = nullptr) {
    Rml::Dictionary parameters;
    if (modifier) parameters[modifier] = 1;
    for (std::size_t i = 0; i < path.size(); ++i) {
        parameters["mouse_x"] = path[i][0];
        parameters["mouse_y"] = path[i][1];
        dispatch(element, i == 0 ? "dragstart" : "drag", parameters);
    }
    dispatch(element, "dragend", parameters);
}

// The module's view placed over the host content so that its texture has the target's size at the framebuffer scale,
// with the content's dp ratio at that scale, as the studio keeps it.
ViewportView& placed_view_at(ViewportModule& viewport, HostContent& content, int scale) {
    content.context->SetDensityIndependentPixelRatio(static_cast<float>(scale));
    auto* view = viewport.view();
    check(view && view->element(), "The view is missing");
    view->place({0, 0, float(target_width) / scale, float(target_height) / scale}, float(scale));
    check(view->texture_width() == target_width && view->texture_height() == target_height,
        "The view's texture does not have the target's size");
    content.render();
    return *view;
}

// A provider that drives the object's x translation to *x and keeps the rest of its stored transform. With a commit
// operator, the provider names it for every property.
EvaluationProvider drive_x(std::string object, const double* x, std::string commit = {}) {
    EvaluationProvider provider;
    provider.id = "test.drive." + object;
    provider.evaluate = [object, x](const Document& document, Time, OverrideSink& sink) {
        const auto* stored = document.get(object, object_transform_property);
        auto transform = stored && std::holds_alternative<Transform>(*stored) ? std::get<Transform>(*stored) :
            Transform();
        transform.translation.x = *x;
        sink.set(object, object_transform_property, transform);
    };
    if (!commit.empty()) provider.commit_operator = [commit](std::string_view) { return commit; };
    return provider;
}

// A declared commit operator for a driven transform, as a timeline's would be: it records the time of each run, and
// the transform when transforms is given, and keys the whole transform into the object's "keyed" property, unless
// refuse is set.
constexpr auto key_transform_operator = "test.key_transform";

void add_key_transform(Fixture& f, std::vector<Time>& times, const bool& refuse,
        std::vector<Transform>* transforms = nullptr) {
    f.operators.add(OperatorDefinition({key_transform_operator, "Key Transform", "Test"},
            "Keys an object's transform at a time.",
            {{"object", "The object.", ParameterType::String, true},
                {"transform", "The transform.", ParameterType::Transform, true},
                {"time", "The time.", ParameterType::Time, true},
                {"gesture", "The drag.", ParameterType::Integer, false}}),
        [&times, transforms](const Document&, const OperatorParams& params, const ActionContext&) {
            times.push_back(std::get<Time>(params.at("time")));
            if (transforms) transforms->push_back(std::get<Transform>(params.at("transform")));
            Change change;
            change.set(std::get<std::string>(params.at("object")), "keyed", params.at("transform"));
            return change;
        },
        [&refuse](const Document&, const OperatorParams&, const ActionContext&) {
            ActionStatus status;
            status.enabled = !refuse;
            if (refuse) status.disabled_reason = "Keying is off.";
            return status;
        });
}

// cube-1 animated through the animation core, linear keys at 0 s and 1 s: x from 0 to 4 and the z rotation from 0 to
// 90. The animation provider drives the lent view, and its commit operator test.commit records an edit with
// commit_value(), as a timeline's would. before() reads a copy of the document taken before any drag.
struct Animated {
    Fixture& f;
    std::string sequence;
    std::shared_ptr<AnimationIndex> index;
    std::unique_ptr<Document> original;
    std::unique_ptr<AnimationIndex> original_index;

    explicit Animated(Fixture& fixture) : f(fixture) {
        for (const auto& [time, x, turn] : {std::tuple<Time, double, double>{Time{0}, 0, 0},
                 {Time{flicks_per_second}, 4, 90}}) {
            Transform pose;
            pose.translation.x = x;
            pose.rotation_degrees.z = turn;
            KeyRequest request{"cube-1", object_transform_property, {"translation.x", "rotation_degrees.z"}, pose,
                time};
            request.interpolation = Interpolation::Linear;
            const auto edit = key_property(f.document, request);
            check(edit.refusal.empty(), "The fixture's key was refused");
            f.document.apply(edit.change);
        }
        f.undo.clear();
        for (const auto& root : f.document.roots())
            if (f.document.type(root) == sequence_type) sequence = root;
        index = std::make_shared<AnimationIndex>(f.document, sequence);
        auto provider = animation_provider(index);
        provider.commit_operator = [](std::string_view) { return std::string("test.commit"); };
        f.view.add_provider(provider);
        f.context.evaluated = &f.view;
        const auto edit = [this](const Document& document, const OperatorParams& params) {
            return commit_value(document, *index, {std::get<std::string>(params.at("object")),
                object_transform_property, params.at("transform"), std::get<Time>(params.at("time"))});
        };
        f.operators.add(OperatorDefinition({"test.commit", "Commit at Time", "Test"},
                "Records a transform at a time.",
                {{"object", "The object.", ParameterType::String, true},
                    {"transform", "The transform.", ParameterType::Transform, true},
                    {"time", "The time.", ParameterType::Time, true},
                    {"gesture", "The drag.", ParameterType::Integer, false}}),
            [edit](const Document& document, const OperatorParams& params, const ActionContext&) {
                return edit(document, params).change;
            },
            [edit](const Document& document, const OperatorParams& params, const ActionContext&) {
                ActionStatus status;
                status.disabled_reason = edit(document, params).refusal;
                status.enabled = status.disabled_reason.empty();
                return status;
            });
        original = std::make_unique<Document>(f.document);
        original_index = std::make_unique<AnimationIndex>(*original, sequence);
    }
    static Transform at(const AnimationIndex& from, Time time) {
        return std::get<Transform>(*from.value(time, "cube-1", object_transform_property));
    }
    Transform live(Time time) const { return at(*index, time); }
    Transform before(Time time) const { return at(*original_index, time); }
    bool keyed(Time time) const {
        return index->state(time, "cube-1", object_transform_property, "translation.x") == PropertyState::Keyed;
    }
};

Time seconds(double value) {
    return Time{std::int64_t(std::llround(value * flicks_per_second))};
}

bool near(double a, double b) { return std::abs(a - b) <= 1e-12 * std::max(1.0, std::abs(a)); }

// The centre of the target's tinted pixels, or nothing when none is tinted.
std::optional<std::array<double, 2>> tint_centre(const Target& target) {
    const auto pixels = gpu().read_pixels(target.texture, 0, 0, target_width, target_height);
    double x = 0, y = 0;
    int count = 0;
    for (int row = 0; row < target_height; ++row) {
        for (int column = 0; column < target_width; ++column) {
            const auto at = std::size_t(row * target_width + column) * 4;
            if (pixels[at + 2] <= pixels[at] + 30) continue;
            x += column;
            y += row;
            ++count;
        }
    }
    if (count == 0) return {};
    return std::array<double, 2>{x / count, y / count};
}

double distance(const std::array<double, 2>& point, const Position& pixel) {
    return std::hypot(point[0] - pixel[0], point[1] - pixel[1]);
}

template <typename T>
Blob make_blob(const std::vector<T>& values, BlobDType dtype, std::vector<std::uint64_t> shape = {}) {
    std::vector<std::uint8_t> bytes(values.size() * sizeof(T));
    if (!bytes.empty()) std::memcpy(bytes.data(), values.data(), bytes.size());
    return Blob::from_bytes(std::move(bytes), dtype, std::move(shape));
}

Blob make_solid_png_1x1(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    const auto put_be32 = [](std::vector<std::uint8_t>& out, std::uint32_t v) {
        out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
        out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
        out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
        out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    };
    const auto crc32 = [](const std::uint8_t* data, std::size_t len) {
        std::uint32_t c = 0xFFFFFFFFu;
        for (std::size_t i = 0; i < len; ++i) {
            c ^= data[i];
            for (int bit = 0; bit < 8; ++bit) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        return c ^ 0xFFFFFFFFu;
    };
    const auto append_chunk = [&](std::vector<std::uint8_t>& out, const char tag[4],
                                  const std::vector<std::uint8_t>& payload) {
        put_be32(out, static_cast<std::uint32_t>(payload.size()));
        const std::size_t tag_pos = out.size();
        out.insert(out.end(), tag, tag + 4);
        out.insert(out.end(), payload.begin(), payload.end());
        put_be32(out, crc32(out.data() + tag_pos, 4 + payload.size()));
    };

    std::vector<std::uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<std::uint8_t> ihdr;
    put_be32(ihdr, 1);
    put_be32(ihdr, 1);
    ihdr.push_back(8);  // bit depth
    ihdr.push_back(6);  // RGBA
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    append_chunk(png, "IHDR", ihdr);

    const std::uint8_t raw[5] = {0, r, g, b, a};
    std::uint32_t s1 = 1, s2 = 0;
    for (std::uint8_t byte : raw) {
        s1 = (s1 + byte) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    const std::uint32_t adler = (s2 << 16) | s1;
    std::vector<std::uint8_t> idat = {0x78, 0x01, 0x01, 0x05, 0x00, 0xFA, 0xFF, raw[0], raw[1], raw[2], raw[3], raw[4]};
    put_be32(idat, adler);
    append_chunk(png, "IDAT", idat);
    append_chunk(png, "IEND", {});
    return Blob::from_bytes(std::move(png), BlobDType::Bytes, {}, "image/png");
}

Blob make_minimal_glb(const std::array<float, 4>& base_color) {
    const float verts[12] = {
        -1.f, -1.f, 0.f,
         1.f, -1.f, 0.f,
         1.f,  1.f, 0.f,
        -1.f,  1.f, 0.f,
    };
    const std::uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
    std::vector<std::uint8_t> bin(60, 0);  // 48 bytes pos + 12 bytes uint16 indices
    std::memcpy(bin.data(), verts, sizeof(verts));
    std::memcpy(bin.data() + 48, indices, sizeof(indices));

    std::string json =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0}],\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[" +
        std::to_string(base_color[0]) + "," + std::to_string(base_color[1]) + "," +
        std::to_string(base_color[2]) + "," + std::to_string(base_color[3]) + "]}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"material\":0}]}],"
        "\"buffers\":[{\"byteLength\":60}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48},"
        "{\"buffer\":0,\"byteOffset\":48,\"byteLength\":12}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"}]}";
    while (json.size() % 4 != 0) json.push_back(' ');

    const auto push_u32 = [](std::vector<std::uint8_t>& out, std::uint32_t v) {
        const std::size_t pos = out.size();
        out.resize(pos + 4);
        std::memcpy(out.data() + pos, &v, 4);
    };
    const std::uint32_t total = static_cast<std::uint32_t>(12 + 8 + json.size() + 8 + bin.size());
    std::vector<std::uint8_t> glb;
    push_u32(glb, 0x46546C67u);
    push_u32(glb, 2u);
    push_u32(glb, total);
    push_u32(glb, static_cast<std::uint32_t>(json.size()));
    push_u32(glb, 0x4E4F534Au);
    glb.insert(glb.end(), json.begin(), json.end());
    push_u32(glb, static_cast<std::uint32_t>(bin.size()));
    push_u32(glb, 0x004E4942u);
    glb.insert(glb.end(), bin.begin(), bin.end());
    return Blob::from_bytes(std::move(glb), BlobDType::Bytes, {}, "model/gltf-binary");
}

struct CanonicalScene {
    Document document;
    ObjectTypes types;
    Selection selection;
    EvaluatedView view{document};
    SceneRenderer renderer{gpu(), view, selection};
    Target target;

    CanonicalScene() { register_canonical_scene_types(types); }

    void add(std::string id, std::string type, Properties props = {}, std::string parent = {}) {
        Change c;
        if (parent.empty()) c.create(std::move(id), std::move(type), std::move(props));
        else c.create_child(std::move(parent), std::move(id), std::move(type), std::move(props));
        document.apply(c);
    }

    void render_face_on() { renderer.render(target.texture, face_on(), target_width, target_height); }

    Pixel center() const { return target.at({target_width / 2, target_height / 2}); }

    bool any_matching(const std::function<bool(const Pixel&)>& pred) const {
        const auto pixels = gpu().read_pixels(target.texture, 0, 0, target_width, target_height);
        for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
            if (pred({pixels[i], pixels[i + 1], pixels[i + 2], pixels[i + 3]})) return true;
        }
        return false;
    }
};

}

int main() {
    try {
        gpu();
    } catch (const GpuUnavailable& error) {
        std::cout << "viewport_test: skipped: " << error.what() << '\n';
        return 77;
    } catch (const std::exception& error) {
        std::cerr << "viewport_test: " << error.what() << '\n';
        return 1;
    }
    return run_cases("viewport_test.cpp", {
        {"object_drag_can_close_its_view", [] {
            HostContent content;
            CountingRenderer renderer;
            auto view = std::make_unique<ViewportView>(gpu(), content.backend, renderer);
            view->mount(*content.host, "temporary");
            view->place({0, 0, target_width, target_height}, 1);
            content.context->Update();
            int calls = 0;
            auto lifetime = std::make_shared<int>(0);
            const std::weak_ptr<int> alive = lifetime;
            view->on_object_drag([&, lifetime](const Vec3&, std::int64_t, bool) {
                ++calls;
                view.reset();
                check(!alive.expired(), "The active drag callback was destroyed before it returned");
            });
            lifetime.reset();
            auto* surface = view->element();
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = 40;
            parameters["mouse_y"] = 40;
            dispatch(*surface, "dragstart", parameters);
            parameters["mouse_x"] = 60;
            dispatch(*surface, "drag", parameters);
            check(!view && calls == 1, "Closing the view did not stop the drag notification");
            content.context->Update();
            check_no_device_errors();
        }},
        {"drag_does_not_move_a_recreated_id", [] {
            Fixture f;
            check(bool(f.operators.run(add_object_operator)), "cube-2 was not added");
            f.selection.replace({"cube-1", "cube-2"});
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            auto& element = *view.element();
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = 60;
            parameters["mouse_y"] = 60;
            dispatch(element, "dragstart", parameters);
            parameters["mouse_x"] = 70;
            dispatch(element, "drag", parameters);
            const auto survivor = f.transform("cube-2");
            Transform replacement;
            replacement.translation.x = 50;
            f.operators.add(ActionDefinition{"test.replace_cube", "Replace Cube", "Test"},
                [&](const Document&, const OperatorParams&, const ActionContext&) {
                return Change().remove("cube-1").create("cube-1", "cube",
                    {{object_transform_property, replacement}});
            });
            check(bool(f.operators.run("test.replace_cube")), "The cube was not replaced");
            parameters["mouse_x"] = 90;
            dispatch(element, "drag", parameters);
            dispatch(element, "dragend", parameters);
            check(f.transform("cube-1") == replacement, "The drag moved a replacement object");
            check(f.transform("cube-2") != survivor, "The surviving object left the drag");
            viewport.detach(f.context);
            check_no_device_errors();
        }},
        {"editable_child_moves_when_selected_parent_is_read_only", [] {
            Fixture f;
            check(bool(f.operators.run(add_object_operator)), "cube-2 was not added");
            check(bool(f.operators.run(set_parent_operator,
                {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}})), "The child was not parented");
            check(f.move("cube-2", {}), "The child was not centered");
            f.undo.clear();
            double x = 0;
            f.view.add_provider(drive_x("cube-1", &x));
            f.context.evaluated = &f.view;
            f.selection.replace({"cube-2", "cube-1"});
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            view.camera() = face_on();
            const Position from{80, 60}, to{110, 60};
            drag(*view.element(), from, to, "ctrl_key");
            check(f.transform("cube-1") == Transform{}, "The read-only parent moved");
            const auto moved = project(view.camera(), f.transform("cube-2").translation);
            check(std::abs(moved[0] - to[0]) <= 1 && std::abs(moved[1] - to[1]) <= 1,
                "The editable child did not follow the pointer");
            check(viewport.take_refusal() && !viewport.take_refusal(), "The parent was not refused once");
            check(f.undo.undo() && !f.undo.can_undo() && f.transform("cube-2") == Transform{},
                "Undo did not restore the child in one step");
            viewport.detach(f.context);
            check_no_device_errors();
        }},
        {"drag_materializes_a_missing_transform", [] {
            Fixture f;
            f.document.apply(Change().unset("cube-1", object_transform_property));
            f.undo.clear();
            f.selection.select("cube-1");
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = 80;
            parameters["mouse_y"] = 60;
            dispatch(*view.element(), "dragstart", parameters);
            bool changed = false, identity_created = false;
            const auto token = f.document.subscribe([&](const DocumentChange&) {
                changed = true;
                identity_created = identity_created || f.transform("cube-1") == Transform{};
            });
            parameters["mouse_x"] = 110;
            dispatch(*view.element(), "drag", parameters);
            dispatch(*view.element(), "dragend", parameters);
            f.document.unsubscribe(token);
            check(changed && f.document.get("cube-1", object_transform_property),
                "Movement did not create the missing transform");
            check(!identity_created, "Engagement materialized the identity transform");
            check(f.transform("cube-1").translation != Vec3{}, "Movement created an identity transform");
            check(f.undo.undo() && !f.undo.can_undo() && !f.document.get("cube-1", object_transform_property),
                "Undo did not restore the absent transform");
            viewport.detach(f.context);
            check_no_device_errors();
        }},
        {"camera_centers_its_target", [] {
            ViewportCamera camera;
            camera.yaw_degrees = 0;
            camera.pitch_degrees = 0;
            camera.distance = 5;
            check(camera.eye() == Vec3{0, 0, 5}, "The eye is not 5 units along +Z");
            const auto target = ndc(camera, {0, 0, 0}, 4.0 / 3);
            check(std::abs(target[0]) < 1e-5 && std::abs(target[1]) < 1e-5, "The target does not project to (0, 0)");
            check(target[2] > 0 && target[2] < 1, "The target's depth is outside [0, 1]");
            check(ndc(camera, {1, 0, 0}, 4.0 / 3)[0] > 0, "(1, 0, 0) does not project to x > 0");
            check(ndc(camera, {0, 1, 0}, 4.0 / 3)[1] > 0, "(0, 1, 0) does not project to y > 0");
            // The near plane maps to depth 0 and the far plane to depth 1.
            check(std::abs(ndc(camera, {0, 0, 4.9}, 1)[2]) < 1e-4, "The near plane is not at depth 0");
            check(std::abs(ndc(camera, {0, 0, -995}, 1)[2] - 1) < 1e-4, "The far plane is not at depth 1");
        }},
        {"camera_clamps_pitch_and_zoom", [] {
            ViewportCamera camera;
            camera.orbit(0, 200);
            check(camera.pitch_degrees == 89, "orbit(0, 200) did not clamp the pitch to 89");
            camera.orbit(10, -400);
            check(camera.pitch_degrees == -89 && camera.yaw_degrees == 40, "orbit did not clamp the pitch to -89");
            camera.zoom(-1000);
            check(camera.distance == 500, "zoom(-1000) did not clamp the distance to 500");
            camera.zoom(1000);
            check(camera.distance == 0.5, "zoom(1000) did not clamp the distance to 0.5");
            camera.distance = 8;
            camera.zoom(1);
            check(std::abs(camera.distance - 7.2) < 1e-12, "zoom(1) did not multiply the distance by 0.9");
        }},
        {"test_scene_draws_cubes_where_they_project", [] {
            Fixture f;
            SceneRenderer renderer(gpu(), f.view, f.selection);
            Target target;
            ViewportCamera camera;
            renderer.render(target.texture, camera, target_width, target_height);
            check(shows_object(target.at(project(camera, {0, 0, 0}))), "cube-1's projected centre is background");
            check(background(target.at({2, 2})), "Pixel (2, 2) is not the background color");
            const auto front = face_on();
            renderer.render(target.texture, front, target_width, target_height);
            check(shows_lit_front_face(target.at(project(front, {0, 0, 0}))),
                "The +Z face is not lit as color * (0.35 + 0.65 * max(0, n.l))");
            check_no_device_errors();
        }},
        {"mesh_coverage_at_pixel_centres", [] {
            CanonicalScene s;
            s.add("cube-1", cube_object_type);
            auto camera = face_on();
            camera.fov_y_degrees = 90;
            // Both vertical edges project 0.01 px beyond a sample centre. On the shared
            // 1/16 px grid the left edge includes its centre and the right excludes it.
            constexpr int radius = 10;
            camera.distance = 0.5 + 0.25 * target_height / (radius + 0.51);
            s.renderer.render(s.target.texture, camera, target_width, target_height);
            check(shows_object(s.target.at({target_width / 2 - radius - 1, target_height / 2})) &&
                background(s.target.at({target_width / 2 + radius, target_height / 2})),
                "Opposite edges did not share the same subpixel coverage rule");
            check_no_device_errors();
        }},
        {"opaque_mesh_rounds_illumination_to_nearest_byte", [] {
            CanonicalScene s;
            // The illuminated red and green straddle a half-byte threshold (143.4375 and 143.533125).
            s.add("cube-1", cube_object_type, {{object_color_property, DocumentColor{0.75, 0.7505, 1, 1}}});
            s.add("ambient-1", light_ambient_type, {{"intensity", 0.75}});
            s.render_face_on();
            check(s.center() == Pixel{143, 144, 191, 255}, "Opaque lighting lost precision at UNORM conversion");
            check_no_device_errors();
        }},
        {"mirrored_cube_keeps_its_outer_faces", [] {
            // Scale -1 on X mirrors cube-1, which reverses its winding on screen. Mirroring is a valid transform.
            Fixture f;
            Transform mirrored;
            mirrored.scale = {-1, 1, 1};
            check(bool(f.operators.run(set_transform_operator,
                {{"object", std::string("cube-1")}, {"transform", mirrored}})), "object.set_transform did not run");
            SceneRenderer renderer(gpu(), f.view, f.selection);
            Target target;
            const auto front = face_on();
            renderer.render(target.texture, front, target_width, target_height);
            check(shows_lit_front_face(target.at(project(front, {0, 0, 0}))), "The mirrored cube is drawn inside out");
            check_no_device_errors();
        }},
        {"moving_a_cube_moves_its_pixels", [] {
            Fixture f;
            SceneRenderer renderer(gpu(), f.view, f.selection);
            Target target;
            ViewportCamera camera;
            const auto old_centre = project(camera, {0, 0, 0});
            check(f.move("cube-1", {2, 0, 0}), "object.set_transform did not run");
            renderer.render(target.texture, camera, target_width, target_height);
            check(background(target.at(old_centre)), "The old centre pixel is not background");
            check(shows_object(target.at(project(camera, {2, 0, 0}))), "The new projected centre is background");
            check_no_device_errors();
        }},
        {"selection_tints_the_cube", [] {
            Fixture f;
            SceneRenderer renderer(gpu(), f.view, f.selection);
            Target target;
            ViewportCamera camera;
            const auto centre = project(camera, {0, 0, 0});
            f.selection.select("cube-1");
            renderer.render(target.texture, camera, target_width, target_height);
            const auto tinted = target.at(centre);
            check(tinted[2] > tinted[0] + 30, "The selected cube is not tinted");
            f.selection.clear();
            renderer.render(target.texture, camera, target_width, target_height);
            const auto plain = target.at(centre);
            check(plain[0] == plain[1] && plain[1] == plain[2], "The unselected cube is not grey");
            check_no_device_errors();
        }},
        {"object_color_is_drawn", [] {
            Fixture f;
            const DocumentColor red{1, 0, 0, 1};
            check(bool(f.operators.run(set_color_operator, {{"object", std::string("cube-1")}, {"color", red}})),
                "object.set_color did not run");
            SceneRenderer renderer(gpu(), f.view, f.selection);
            Target target;
            ViewportCamera camera;
            const auto centre = project(camera, {0, 0, 0});
            renderer.render(target.texture, camera, target_width, target_height);
            const auto colored = target.at(centre);
            check(colored[0] > colored[1] + 30 && colored[0] > colored[2] + 30, "The red cube is not drawn red");
            // Each channel is drawn at its own level, so a swapped channel or a wrong scale fails.
            const DocumentColor green{0.2, 0.6, 0.4, 1};
            check(bool(f.operators.run(set_color_operator, {{"object", std::string("cube-1")}, {"color", green}})),
                "object.set_color did not run");
            const auto front = face_on();
            renderer.render(target.texture, front, target_width, target_height);
            check(shows_lit_color(target.at(project(front, {0, 0, 0})), 0.2, 0.6, 0.4),
                "The +Z face of a (0.2, 0.6, 0.4) cube is not drawn as each channel times the shade");
            // A selected object keeps the selected tint.
            f.selection.select("cube-1");
            renderer.render(target.texture, camera, target_width, target_height);
            const auto tinted = target.at(centre);
            check(tinted[2] > tinted[0] + 30, "The selected red cube is not tinted");
            // An object without a color draws in the base color.
            f.selection.clear();
            f.document.apply(Change().unset("cube-1", object_color_property));
            renderer.render(target.texture, camera, target_width, target_height);
            const auto plain = target.at(centre);
            check(plain[0] == plain[1] && plain[1] == plain[2] && shows_object(plain),
                "A cube without a color is not grey");
            check_no_device_errors();
        }},
        {"two_selected_objects_are_both_tinted", [] {
            Fixture f;
            check(f.operators.run(add_object_operator) && f.move("cube-2", {2, 0, 0}), "cube-2 was not added");
            SceneRenderer renderer(gpu(), f.view, f.selection);
            Target target;
            ViewportCamera camera;
            const auto first = project(camera, {0, 0, 0}), second = project(camera, {2, 0, 0});
            const auto tinted = [](const Pixel& pixel) { return pixel[2] > pixel[0] + 30; };
            const auto grey = [](const Pixel& pixel) { return pixel[0] == pixel[1] && pixel[1] == pixel[2]; };
            f.selection.select("cube-1");
            f.selection.add("cube-2");
            renderer.render(target.texture, camera, target_width, target_height);
            check(tinted(target.at(first)) && tinted(target.at(second)), "The two selected cubes are not both tinted");
            f.selection.select("cube-2");
            renderer.render(target.texture, camera, target_width, target_height);
            check(grey(target.at(first)) && tinted(target.at(second)),
                "Only the selected one of two cubes should be tinted");
            check_no_device_errors();
        }},
        {"child_moves_with_its_parent", [] {
            // cube-2 sits at (2, 0, 0) relative to its parent cube-1, so it follows cube-1's transform.
            Fixture f;
            check(f.operators.run(add_object_operator) && f.move("cube-2", {2, 0, 0}), "cube-2 was not added");
            check(bool(f.operators.run(set_parent_operator,
                {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}})), "cube-2 was not parented");
            SceneRenderer renderer(gpu(), f.view, f.selection);
            Target target;
            ViewportCamera camera;
            check(f.move("cube-1", {-2, 0, 0}), "cube-1 did not move");
            renderer.render(target.texture, camera, target_width, target_height);
            check(shows_object(target.at(project(camera, {0, 0, 0}))), "cube-2 did not move with its parent");
            check(background(target.at(project(camera, {2, 0, 0}))), "cube-2 still shows at its local position");
            Transform turned;
            turned.rotation_degrees = {0, 0, 90};
            check(bool(f.operators.run(set_transform_operator,
                {{"object", std::string("cube-1")}, {"transform", turned}})), "cube-1 did not turn");
            renderer.render(target.texture, camera, target_width, target_height);
            check(shows_object(target.at(project(camera, {0, 2, 0}))), "cube-2 did not turn with its parent");
            check(background(target.at(project(camera, {2, 0, 0}))), "cube-2 ignored its parent's rotation");
            // Scaled by 2 at (-2, 0, 0), cube-1 spans -3 to -1, and cube-2 at local 1.5 sits at 1 and spans 0 to 2.
            Transform grown;
            grown.translation = {-2, 0, 0};
            grown.scale = {2, 2, 2};
            Transform child;
            child.translation = {1.5, 0, 0};
            check(bool(f.operators.run(set_transform_operator,
                {{"object", std::string("cube-1")}, {"transform", grown}})) && bool(f.operators.run(
                set_transform_operator, {{"object", std::string("cube-2")}, {"transform", child}})),
                "the scaled transforms were not set");
            const auto front = face_on();
            renderer.render(target.texture, front, target_width, target_height);
            check(shows_object(target.at(project(front, {1, 0, 0}))) &&
                shows_object(target.at(project(front, {1.8, 0, 0}))), "cube-2 did not grow with its parent");
            check(background(target.at(project(front, {-0.5, 0, 0}))), "cube-2 ignored its parent's scale");
            check_no_device_errors();
        }},
        {"viewport_guides_are_local_depth_tested_and_absent_from_captures", [] {
            Fixture f;
            HostContent content;
            lend(f, content);
            f.context.actions = &f.actions;
            ViewportModule viewport([](std::string_view id) { return id != "viewport.rotate"; });
            viewport.attach(f.context);
            f.selection.select("cube-1");
            f.undo.clear();
            const auto revision = f.document.revision();
            viewport.tick(f.context);
            auto& view = placed_view(viewport, content);
            const auto pixels = [&] { return gpu().read_pixels(view.texture(), 0, 0, target_width, target_height); };
            const auto clean = viewport.capture(viewport_view);
            check(view.tool() == ViewportTool::Select && !view.grid_visible() && !view.axes_visible() &&
                f.actions.status("viewport.select").checked && pixels() == clean,
                "The default selected view contains editor guides or handles");
            const auto centre = project(view.camera(), {});
            const auto face = read(view.texture(), centre);
            check(f.actions.invoke("viewport.grid") && viewport.tick(f.context), "Grid did not request a redraw");
            placed_view(viewport, content);
            const auto grid = pixels();
            check(grid != clean && read(view.texture(), centre) == face && viewport.capture(viewport_view) == clean,
                "The XZ grid was absent, showed through the cube or leaked into a capture");
            const auto crossing = project(view.camera(), {2, 0, 2});
            const auto patch = gpu().read_pixels(view.texture(), crossing[0] - 2, crossing[1] - 2, 5, 5);
            bool grey = false;
            for (std::size_t i = 0; i < patch.size(); i += 4)
                grey |= patch[i] > 40 && patch[i] < 65 && patch[i] == patch[i + 1] && patch[i] == patch[i + 2];
            check(grey, "No translucent grid cell at its projected XZ crossing");
            check(f.actions.invoke("viewport.axes") && f.actions.status("viewport.axes").checked,
                "Axes did not turn on");
            placed_view(viewport, content);
            const auto axes = pixels();
            bool red = false, green = false, blue = false;
            for (std::size_t i = 0; i < axes.size(); i += 4) {
                red |= axes[i] > 240 && axes[i + 2] < 10;
                green |= axes[i + 1] > 240 && axes[i + 2] < 10;
                blue |= axes[i + 2] > 240 && axes[i] < 10;
            }
            check(red && green && blue && viewport.capture(viewport_view) == clean && !viewport.tick(f.context),
                "World axes were not visible in RGB, leaked into the capture or kept rendering while idle");
            view.camera().pan(2, 3);
            view.camera().zoom(4);
            view.camera().orbit(10, -20);
            check(f.actions.invoke("viewport.resetView") && view.camera() == ViewportCamera{} && view.grid_visible(),
                "Reset View did not restore the camera independently of the guides");
            check(f.views.split_editor(viewport_view, SplitDirection::Right), "Could not split the viewport");
            auto* copy = viewport.find_view("viewport.2");
            check(copy && !copy->grid_visible() && !copy->axes_visible(), "The split inherited the other view's guides");
            copy->place({target_width, 0, target_width, target_height}, 1);
            content.render();
            check(f.actions.invoke("viewport.translate") && copy->tool() == ViewportTool::Translate &&
                view.tool() == ViewportTool::Select, "A toolbar command did not target the active split alone");
            content.context->ProcessKeyDown(Rml::Input::KI_E, 0);
            check(copy->tool() == ViewportTool::Translate && f.actions.invoke("viewport.rotate") &&
                copy->tool() == ViewportTool::Rotate, "A rebound key still ran, or its command stopped working");
            check(view.element()->Focus(), "Original did not take focus");
            content.context->ProcessKeyDown(Rml::Input::KI_R, 0);
            check(view.tool() == ViewportTool::Scale && copy->tool() == ViewportTool::Rotate,
                "The scale shortcut did not target the focused surface");
            check(f.document.revision() == revision && !f.undo.can_undo(), "View commands edited the document");
            viewport.detach(f.context);
            check(!f.actions.describe("viewport.translate") && !f.actions.describe("viewport.grid"),
                "Viewport actions survived detach");
            check_no_device_errors();
        }},
        {"orbit_origin_previews_and_aims_an_empty_view_without_moving_the_eye", [] {
            Fixture f;
            f.document.replace(Document());
            f.selection.clear();
            f.undo.clear();
            HostContent content;
            lend(f, content);
            f.context.actions = &f.actions;
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = *viewport.view();
            auto& surface = *view.element();
            view.camera().target = {2, 1, -3};
            placed_view(viewport, content);
            const auto plain = viewport.capture(viewport_view);
            check(f.actions.invoke("viewport.orbitOrigin") && viewport.tick(f.context), "Missing camera target tool");
            placed_view(viewport, content);
            const auto point = project(view.camera(), {4, 1, -1});
            const auto patch = gpu().read_pixels(view.texture(), point[0] - 2, point[1] - 2, 5, 5);
            bool pink = false;
            for (std::size_t i = 0; i < patch.size(); i += 4)
                pink |= patch[i] > patch[i + 1] + 5 && patch[i + 2] > patch[i + 1] + 5;
            check(pink && viewport.capture(viewport_view) == plain && !viewport.tick(f.context),
                "The camera grid missed its projected crossing, leaked into capture or kept rendering");

            view.camera() = face_on();
            view.camera().target = {2, 1, -3};
            const auto before = view.camera();
            const auto draw = [&] {
                viewport.tick(f.context);
                view.place({0, 0, HostContent::width, HostContent::height}, 1);
                content.render();
                return gpu().read_pixels(view.texture(), 0, 0, HostContent::width, HostContent::height);
            };
            const auto original = draw();
            // The enlarged X grip reaches 49 px from the target; the ordinary object grip ends near 33 px.
            Rml::Dictionary parameters;
            for (int cancel = 0; cancel < 3; ++cancel) {
                parameters["mouse_x"] = 207;
                parameters["mouse_y"] = 120;
                dispatch(surface, "dragstart", parameters);
                parameters["mouse_x"] = 237;
                dispatch(surface, "drag", parameters);
                dispatch(surface, "mousescroll", "wheel_delta_y", Rml::Variant(-1.f));
                check(draw() != original && view.camera() == before,
                    "A target preview did not move the handles independently of the camera");
                if (cancel == 0) press(surface, Rml::Input::KI_ESCAPE);
                else if (cancel == 1) dispatch(surface, "blur", {});
                else view.end_object_drag();
                dispatch(surface, "dragend", parameters);
                check(draw() == original && view.camera() == before && f.actions.status("viewport.orbitOrigin").checked,
                    "A cancelled target preview moved the camera, retained a preview or lost the tool");
            }
            drag(surface, {207, 120}, {237, 136});
            auto expected = before;
            expected.pan_pixels(-30, 0, HostContent::height);
            const auto eye = view.camera().eye();
            const auto target = view.camera().target;
            check(near(target.x, expected.target.x) && near(target.y, expected.target.y) &&
                near(target.z, expected.target.z) && near(eye.x, before.eye().x) && near(eye.y, before.eye().y) &&
                near(eye.z, before.eye().z) && f.selection.empty() && !f.undo.can_undo(),
                "An empty-scene X grip did not retarget the camera from its original eye");
            press(surface, Rml::Input::KI_ESCAPE);
            check(f.actions.status("viewport.select").checked && !f.actions.status("viewport.orbitOrigin").checked,
                "Escape did not return to neutral selection");
            viewport.detach(f.context);
            check_no_device_errors();
        }},
        {"box_temporarily_masks_either_gizmo_and_only_one_tool_is_active", [] {
            Fixture f;
            check(f.move("cube-1", {-2, 0, 0}), "Could not offset the selected cube");
            f.selection.select("cube-1");
            f.undo.clear();
            const auto revision = f.document.revision(), selection = f.selection.revision();
            HostContent content;
            lend(f, content);
            f.context.actions = &f.actions;
            ViewportModule viewport;
            viewport.attach(f.context);
            viewport.view()->camera() = face_on();
            auto& view = placed_view(viewport, content);
            auto& surface = *view.element();
            const auto clean = viewport.capture(viewport_view);
            const auto pixels = [&] {
                viewport.tick(f.context);
                placed_view(viewport, content);
                return gpu().read_pixels(view.texture(), 0, 0, target_width, target_height);
            };
            const auto active = [&](std::string_view expected) {
                for (const auto* id : {"viewport.select", "viewport.translate", "viewport.rotate", "viewport.scale",
                        "viewport.boxSelect", "viewport.orbitOrigin"})
                    if (f.actions.status(id).checked != (expected == id)) return false;
                return true;
            };
            press(surface, Rml::Input::KI_W);
            const auto objects = pixels();
            check(active("viewport.translate") && objects != clean, "The object gizmo was missing");
            press(surface, Rml::Input::KI_B);
            check(active("viewport.boxSelect") && pixels() == clean, "The box left an object handle active or visible");
            check(f.actions.invoke("viewport.boxSelect") && active("viewport.translate") && pixels() == objects,
                "Toggling Box Select did not restore the object handles");
            check(f.actions.invoke("viewport.orbitOrigin") && active("viewport.orbitOrigin"),
                "Edit Orbit Origin also checked an object mode");
            const auto camera = pixels();
            check(camera != objects && camera != clean && viewport.capture(viewport_view) == clean,
                "The camera target used the selection or appeared in a scene capture");
            press(surface, Rml::Input::KI_B);
            check(active("viewport.boxSelect") && pixels() == clean, "Box selection left camera controls visible");
            press(surface, Rml::Input::KI_ESCAPE);
            check(active("viewport.orbitOrigin") && pixels() == camera, "Escape lost the masked camera tool");
            check(f.actions.invoke("viewport.orbitOrigin") && active("viewport.translate") && pixels() == objects,
                "Dismissing the orbit tool lost the previous transform mode");
            press(surface, Rml::Input::KI_B);
            drag(surface, {37, 55}, {58, 65});
            check(active("viewport.translate") && pixels() == objects, "A completed box did not restore the handles");
            check(f.actions.invoke("viewport.orbitOrigin") && pixels() == camera, "The camera tool did not reopen");
            jittery_click(surface, {102, 60});
            drag(surface, {102, 60}, {114, 64}, "ctrl_key");
            check(view.camera().target.x > 0 && f.selection.revision() == selection &&
                f.document.revision() == revision && !f.undo.can_undo(),
                "A camera gesture selected through the handle or edited the selected object");
            press(surface, Rml::Input::KI_B);
            check(f.actions.invoke("viewport.select") && active("viewport.select") &&
                !surface.IsClassSet("box-select"), "Select did not clear the box and underlying modes");
            viewport.detach(f.context);
            check_no_device_errors();
        }},
        {"statistics_reflect_real_draws_and_belong_to_the_shown_view", [] {
            Fixture f;
            HostContent content(true);
            lend(f, content);
            f.context.actions = &f.actions;
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = *viewport.view();
            const auto panel = [](ViewportView& v) { return v.element()->QuerySelector(".viewport-stats"); };
            const auto draw = [&] {
                viewport.tick(f.context);
                view.place({0, 0, HostContent::width, HostContent::height}, 1);
                content.render();
            };
            check(!f.actions.invoke("viewport.stats") && !f.actions.invoke("viewport.orbitOrigin"),
                "An unplaced viewport accepted a local command");
            draw();
            const auto clean = viewport.capture(viewport_view);
            check(!panel(view) && f.actions.invoke("viewport.stats") && f.actions.status("viewport.stats").checked,
                "Statistics did not opt in on the active view");
            draw();
            auto* stats = panel(view);
            check(stats && stats->IsVisible(true) && stats->GetAttribute<Rml::String>("aria-label", "") ==
                "Rendering statistics", "Missing visible, labelled statistics");
            const auto metric = [&](const char* name, const char* expected) {
                const auto* value = stats->QuerySelector(std::string(".viewport-stats-") + name);
                return value && value->GetInnerRML() == expected;
            };
            check(metric("calls", "1") && metric("triangles", "12") && metric("points", "0") &&
                metric("lines", "0") && metric("geometries", "1") && metric("textures", "0"),
                "Statistics did not describe the rendered cube");
            const auto check_readable = [&](ViewportView& target) {
                auto* overlay = panel(target);
                check(overlay && overlay->GetNumChildren() == 7, "Missing statistics rows");
                const auto origin = target.element()->GetAbsoluteOffset(Rml::BoxArea::Content);
                const auto limit = origin + target.element()->GetBox().GetSize(Rml::BoxArea::Content);
                const auto start = overlay->GetAbsoluteOffset(Rml::BoxArea::Content);
                const auto end = start + overlay->GetBox().GetSize(Rml::BoxArea::Content);
                const auto border = overlay->GetAbsoluteOffset(Rml::BoxArea::Border);
                const auto corner = border + overlay->GetBox().GetSize(Rml::BoxArea::Border);
                check(border.x >= origin.x && border.y >= origin.y && corner.x <= limit.x && corner.y <= limit.y,
                    "Statistics extended outside their view");
                auto* header = overlay->GetFirstChild();
                const int readout = Rml::ElementUtilities::GetStringWidth(header->GetChild(0), "120 FPS") +
                    Rml::ElementUtilities::GetStringWidth(header->GetChild(1), "100.00 ms");
                check(end.x - start.x > readout, "Statistics would shift when the frame rate changes");
                float bottom = start.y;
                for (int i = 0; i < overlay->GetNumChildren(); ++i) {
                    auto* row = overlay->GetChild(i);
                    check(row->GetNumChildren() == 2, "Missing statistics label or value");
                    float right = start.x;
                    const auto top = row->GetAbsoluteOffset(Rml::BoxArea::Content).y;
                    check(top >= bottom, "Statistics rows overlapped");
                    bottom = top + row->GetBox().GetSize(Rml::BoxArea::Content).y;
                    check(bottom > top && bottom <= end.y, "Statistics row was clipped");
                    for (int j = 0; j < 2; ++j) {
                        auto* cell = row->GetChild(j);
                        auto* text = static_cast<Rml::ElementText*>(cell->GetFirstChild());
                        check(text && text->GetLines().size() == 1, "Statistics text was not laid out");
                        const auto& line = text->GetLines().front();
                        const float left = text->GetAbsoluteOffset().x + line.position.x;
                        check(line.width > 0 && line.text == text->GetText() && line.width <= cell->GetClientWidth() &&
                            (j ? left > right : left >= right) && left + line.width <= end.x,
                            "Statistics text was clipped or overlapped");
                        right = left + line.width;
                    }
                }
            };
            check_readable(view);
            const auto size = stats->GetBox().GetSize(Rml::BoxArea::Border);
            const auto center = stats->GetAbsoluteOffset(Rml::BoxArea::Border) + size * .5f;
            check(size.x > 0 && size.y > 0 && content.context->GetElementAtPoint(center) == view.element() &&
                viewport.capture(viewport_view) == clean, "Statistics intercepted input or appeared in capture");
            const auto revision = view.render_revision();
            draw();
            check(!viewport.tick(f.context) && view.render_revision() == revision,
                "Idle statistics forced a new scene render");
            content.context->SetDensityIndependentPixelRatio(1.75f);
            draw();
            check_readable(view);
            check(view.render_revision() == revision && stats->GetClientWidth() > size.x,
                "Zoom did not enlarge statistics independently of the scene");
            content.context->SetDensityIndependentPixelRatio(1);
            check(f.actions.invoke("viewport.grid"), "Grid was unavailable while sampling");
            draw();
            // The cube's 12 triangles plus two per one-pixel grid stroke.
            check(metric("calls", "2") && metric("triangles", "96") && metric("lines", "0") &&
                metric("geometries", "2"), "The statistics did not refresh when the grid appeared");
            check_readable(view);
            view.hide();
            check(!viewport.tick(f.context) && !f.actions.status("viewport.stats").visible &&
                !f.actions.invoke("viewport.stats"), "A hidden view requested a frame or accepted a toggle");
            draw();
            check(f.actions.invoke("viewport.stats") && !panel(view) && !f.actions.status("viewport.stats").checked,
                "Toggling statistics off left the overlay mounted");
            check(f.actions.invoke("viewport.stats") && f.actions.invoke("viewport.orbitOrigin"),
                "Statistics and orbit controls could not coexist");
            draw();
            check(f.views.split_editor(viewport_view, SplitDirection::Right), "Could not split the monitored viewport");
            auto* copy = viewport.find_view("viewport.2");
            check(copy && copy->camera() == view.camera(), "The split lost its source camera");
            copy->place({target_width, 0, target_width, target_height}, 1);
            content.render();
            check(!panel(*copy) && panel(view) && !f.actions.status("viewport.stats").checked &&
                !f.actions.status("viewport.orbitOrigin").checked && viewport.capture(viewport_view) == clean,
                "The split inherited view controls or polluted its source capture");
            check(f.actions.invoke("viewport.stats") && f.actions.invoke("viewport.orbitOrigin"),
                "The split could not use its own tools");
            copy->place({target_width, 0, target_width, target_height}, 1);
            content.render();
            check_readable(*copy);
            const auto short_panel = [&](int height, bool draws, bool resources) {
                copy->place({target_width, 0, target_width, float(height)}, 1);
                content.render();
                auto* overlay = panel(*copy);
                check(overlay->QuerySelector(".viewport-stats-ms")->IsVisible(true) &&
                    overlay->QuerySelector(".viewport-stats-lines")->IsVisible(true) == draws &&
                    overlay->QuerySelector(".viewport-stats-textures")->IsVisible(true) == resources &&
                    overlay->GetScrollHeight() <= overlay->GetClientHeight(), "Partial statistics group in a short view");
            };
            short_panel(90, true, false);
            short_panel(60, false, false);
            short_panel(target_height, true, true);
            check_readable(*copy);
            check(panel(*copy) && f.views.close_editor("viewport.2") && panel(view),
                "Closing the split removed the wrong statistics overlay");
            viewport.detach(f.context);
            content.render();
            check(!content.host->QuerySelector(".viewport-stats") && !f.actions.describe("viewport.stats") &&
                !f.actions.describe("viewport.orbitOrigin"), "A viewport tool survived detach");
            check_no_device_errors();
            check(!content.has_warning, "RmlUi warned while rendering statistics");
        }},
        {"handles_edit_only_the_primary_in_world_and_local_space", [] {
            Fixture f;
            HostContent content;
            lend(f, content);
            Transform parent;
            parent.rotation_degrees.z = 90;
            parent.scale = {2, 3, 1};
            check(f.operators.run(add_object_operator) && f.operators.run(set_parent_operator,
                {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}}) &&
                f.operators.run(set_transform_operator, {{"object", std::string("cube-1")}, {"transform", parent}}),
                "The rotated hierarchy was not created");
            f.selection.replace({"cube-2", "cube-1"}, "cube-2");
            f.undo.clear();
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = *viewport.view();
            view.camera() = face_on();
            auto& surface = *view.element();
            const auto draw = [&] {
                viewport.tick(f.context);
                view.place({0, 0, HostContent::width, HostContent::height}, 1);
                content.render();
            };
            draw();
            const auto selected = viewport.capture(viewport_view);
            const auto clean = viewport.capture(viewport_view, false);
            const auto undo = [&] {
                check(view.camera() == face_on() && f.transform("cube-1") == parent,
                    "Dragging a handle orbited or edited a non-primary ancestor");
                check(f.undo.undo() && !f.undo.can_undo() && f.transform("cube-2") == Transform{},
                    "A handle did not commit as one reversible gesture");
            };
            press(surface, Rml::Input::KI_W);
            draw();
            const auto image = gpu().read_pixels(view.texture(), 0, 0, HostContent::width, HostContent::height);
            check(image != selected && viewport.capture(viewport_view) == selected &&
                viewport.capture(viewport_view, false) == clean, "Handles were absent or leaked into scene captures");
            // At this height the handle extends about 33 px, and its outer rotation ring about 41 px.
            jittery_click(surface, {190, 120});
            check(f.selection.primary() == "cube-2" && f.selection.size() == 2, "A handle click picked through it");
            drag(surface, {190, 120}, {214, 131});
            const auto translated = object_world_matrix(f.view, "cube-2");
            const auto projected = ndc(view.camera(), {translated[12], translated[13], translated[14]}, 4. / 3.);
            check(std::abs(projected[0] * 160 - 24) < 1e-5 && near(translated[13], 0.) && near(translated[14], 0.),
                "X translation did not follow the pointer along the world axis under a scaled and rotated parent");
            undo();
            press(surface, Rml::Input::KI_E);
            draw();
            drag(surface, {201, 120}, {160, 79});
            const auto rotated = f.transform("cube-2");
            check(near(rotated.rotation_degrees.z, 90.) && rotated.scale == Transform{}.scale &&
                rotated.translation == Vec3{}, "Quarter turn of the camera-facing ring was not a pure Z rotation");
            undo();
            press(surface, Rml::Input::KI_R);
            draw();
            drag(surface, {160, 94}, {160, 68});
            const auto scaled = f.transform("cube-2");
            check(near(scaled.scale.x, 2.) && scaled.scale.y == 1 && scaled.scale.z == 1 &&
                scaled.rotation_degrees == Vec3{}, "Dragging local X vertically did not double only local X");
            undo();
            draw();
            drag(surface, {160, 94}, {179, 80}, "ctrl_key");
            const auto moved = f.transform("cube-1");
            check(moved.translation.x > 0 && moved.translation.y > 0 && f.transform("cube-2") == Transform{} &&
                f.undo.undo() && !f.undo.can_undo(), "A handle intercepted Ctrl+drag or moved the selected child twice");
            press(surface, Rml::Input::KI_ESCAPE);
            draw();
            drag(surface, {190, 120}, {214, 131});
            check(view.camera() != face_on() && !f.undo.can_undo(), "Escape left the translation handle active");
            viewport.detach(f.context);
            check_no_device_errors();
        }},
        {"handle_rotation_cancels_keys_across_playback_and_blur", [] {
            Fixture f;
            Animated animated(f);
            HostContent content;
            lend(f, content);
            f.selection.select("cube-1");
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = *viewport.view();
            auto& surface = *view.element();
            view.camera() = face_on();
            press(surface, Rml::Input::KI_E);
            for (bool blur : {false, true}) {
                f.view.set_time(seconds(0));
                viewport.tick(f.context);
                view.place({0, 0, HostContent::width, HostContent::height}, 1);
                content.render();
                Rml::Dictionary parameters;
                parameters["mouse_x"] = 201;
                parameters["mouse_y"] = 120;
                dispatch(surface, "dragstart", parameters);
                parameters["mouse_x"] = 160;
                parameters["mouse_y"] = 79;
                dispatch(surface, "drag", parameters);
                f.view.set_time(seconds(.25));
                viewport.tick(f.context);
                const auto quarter = seconds(.25);
                const auto pose = animated.live(quarter);
                check(near(pose.rotation_degrees.z, animated.before(quarter).rotation_degrees.z + 90.) &&
                    pose.translation == animated.before(quarter).translation,
                    "The ring did not record a rotation relative to the original moving curve");
                if (blur) dispatch(surface, "blur", {});
                else press(surface, Rml::Input::KI_ESCAPE);
                dispatch(surface, "dragend", parameters);
                check(view.tool() == ViewportTool::Rotate && !f.undo.can_undo() && !viewport.take_refusal() &&
                    animated.live(seconds(0)) == animated.before(seconds(0)) &&
                    animated.live(quarter) == animated.before(quarter),
                    "Cancelling a handle left keys or an undo step, or consumed the active tool");
            }
            viewport.detach(f.context);
            check_no_device_errors();
        }},
        {"ctrl_drag_follows_the_pointer_under_a_turned_or_scaled_parent", [] {
            // cube-2 sits at cube-1's origin, so its world position starts at the camera's target.
            Fixture f;
            check(f.operators.run(add_object_operator) && f.operators.run(set_parent_operator,
                {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}}), "cube-2 was not parented");
            HostContent content;
            f.context.content = content.host;
            f.context.gpu = &gpu();
            f.context.renderer = &content.backend;
            ViewportModule viewport;
            viewport.attach(f.context);
            auto* view = viewport.view();
            check(view && view->element(), "The view is missing");
            view->place({0, 0, target_width, target_height}, 1);
            content.render();
            const auto centre = project(view->camera(), {0, 0, 0});
            const Position dropped{centre[0] + 30, centre[1] - 20};
            const auto world = [&] {
                const auto m = object_world_matrix(f.view, "cube-2");
                return Vec3{m[12], m[13], m[14]};
            };
            f.selection.select("cube-2");
            Transform turned, grown, flat;
            turned.rotation_degrees = {0, 0, 90};
            grown.scale = {2, 2, 2};
            flat.scale = {0, 0, 0};
            for (const auto& parent : {turned, grown}) {
                check(bool(f.operators.run(set_transform_operator,
                    {{"object", std::string("cube-1")}, {"transform", parent}})), "cube-1 was not transformed");
                f.undo.clear();
                drag(*view->element(), centre, dropped, "ctrl_key");
                const auto followed = project(view->camera(), world());
                check(std::abs(followed[0] - dropped[0]) <= 1 && std::abs(followed[1] - dropped[1]) <= 1,
                    "cube-2 did not follow the pointer under a turned or scaled parent");
                check(f.undo.undo() && !f.undo.can_undo() && f.transform("cube-2") == Transform{},
                    "the drag under a turned or scaled parent was not one undo step");
            }
            // A parent scaled to nothing has no inverse, so its child stays put instead of moving to NaN.
            check(bool(f.operators.run(set_transform_operator,
                {{"object", std::string("cube-1")}, {"transform", flat}})), "cube-1 was not flattened");
            f.undo.clear();
            drag(*view->element(), centre, dropped, "ctrl_key");
            check(f.transform("cube-2") == Transform{} && !f.undo.can_undo(), "a child of a flat parent moved");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"ctrl_drag_skips_a_selected_child", [] {
            // Transforms are local to the parent, so moving a child whose parent moves too would move it twice.
            Fixture f;
            check(f.operators.run(add_object_operator) && f.move("cube-2", {2, 0, 0}), "cube-2 was not added");
            check(bool(f.operators.run(set_parent_operator,
                {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}})), "cube-2 was not parented");
            HostContent content;
            f.context.content = content.host;
            f.context.gpu = &gpu();
            f.context.renderer = &content.backend;
            ViewportModule viewport;
            viewport.attach(f.context);
            auto* view = viewport.view();
            check(view && view->element(), "The view is missing");
            view->place({0, 0, target_width, target_height}, 1);
            content.render();
            const auto centre = project(view->camera(), {0, 0, 0});
            f.selection.select("cube-2");
            f.selection.add("cube-1");
            f.undo.clear();
            drag(*view->element(), centre, {centre[0] + 30, centre[1]}, "ctrl_key");
            check(f.transform("cube-1").translation != Vec3{}, "Ctrl+drag did not move the parent");
            check(f.transform("cube-2").translation == Vec3{2, 0, 0}, "Ctrl+drag moved the selected child as well");
            check(f.undo.undo() && !f.undo.can_undo() && f.transform("cube-1") == Transform{},
                "Ctrl+drag was not one undo step");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"ctrl_drag_measures_from_the_last_spatial_member", [] {
            // Select All with a non-spatial sequence created last makes it the primary, so the drag plane goes through
            // the last spatial member instead: cube-1 at x = 4, off the plane through the camera's target, moves as
            // it does when it is selected alone.
            ObjectTypes types;
            types.add("sequence", {"Sequence", true, false});
            Fixture f;
            f.context.types = &types;
            check(f.move("cube-1", {4, 0, 0}), "cube-1 was not moved");
            f.document.apply(Change().create("sequence-1", "sequence"));
            f.undo.clear();
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            const auto from = project(view.camera(), {4, 0, 0});
            const Position dropped{from[0] + 25, from[1] + 15};
            f.selection.select("cube-1");
            drag(*view.element(), from, dropped, "ctrl_key");
            const auto alone = f.transform("cube-1");
            const auto landed = project(view.camera(), alone.translation);
            check(std::abs(landed[0] - dropped[0]) <= 1 && std::abs(landed[1] - dropped[1]) <= 1,
                "cube-1 alone did not follow the pointer");
            check(f.undo.undo() && f.transform("cube-1").translation == Vec3{4, 0, 0}, "the first drag did not undo");
            f.selection.replace(shown_objects(f.document, &types));
            check(f.selection.primary() == "sequence-1", "the sequence is not the primary");
            drag(*view.element(), from, dropped, "ctrl_key");
            const auto all = f.transform("cube-1").translation;
            check(std::abs(all.x - alone.translation.x) < 1e-9 && std::abs(all.y - alone.translation.y) < 1e-9 &&
                std::abs(all.z - alone.translation.z) < 1e-9,
                "cube-1 did not move as it does alone under a non-spatial primary");
            check(!f.document.get("sequence-1", object_transform_property) && f.undo.undo() && !f.undo.can_undo(),
                "the drag gave the sequence a transform or was more than one step");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"ctrl_drag_counts_spatial_ancestors_only", [] {
            // cube-1 > sequence-1 > cube-2, as a document may already hold. The selected sequence carries nothing, and
            // it stays put although it stores a transform; without a registry every object is spatial, as before.
            ObjectTypes types;
            types.add("sequence", {"Sequence", true, false});
            Fixture f;
            f.context.types = &types;
            const Properties identity{{object_transform_property, Transform{}}};
            f.document.apply(Change().create_child("cube-1", "sequence-1", "sequence", identity)
                .create_child("sequence-1", "cube-2", cube_object_type, identity));
            f.undo.clear();
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            const auto centre = project(view.camera(), {0, 0, 0});
            const Position dropped{centre[0] + 30, centre[1]};
            f.selection.replace({"sequence-1", "cube-2"});
            drag(*view.element(), centre, dropped, "ctrl_key");
            check(f.transform("cube-2").translation != Vec3{}, "cube-2 was carried by the non-spatial sequence");
            check(f.transform("sequence-1") == Transform{} && f.transform("cube-1") == Transform{},
                "the drag moved the sequence or cube-1");
            check(f.undo.undo() && !f.undo.can_undo() && f.transform("cube-2") == Transform{},
                "the drag was not one undo step");
            // Nothing spatial is selected, so the drag moves nothing and reports nothing.
            f.selection.select("sequence-1");
            drag(*view.element(), centre, dropped, "ctrl_key");
            check(!f.undo.can_undo() && !viewport.take_refusal(), "a drag of the sequence alone did something");
            f.context.types = nullptr;
            f.selection.replace({"sequence-1", "cube-2"});
            drag(*view.element(), centre, dropped, "ctrl_key");
            check(f.transform("sequence-1").translation != Vec3{} && f.transform("cube-2") == Transform{},
                "without a registry the sequence did not carry cube-2");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_drag_start_costs_the_selection", [] {
            // n against 8n selected objects of one document, in pairs of a root and its child, so a drag moves the
            // roots. Finding the objects whose ancestor is selected costs the selection times the depth, where a test
            // of every pair is quadratic.
            constexpr int n = 500;
            Fixture f;
            Change pairs;
            for (int i = 2; i <= 8 * n; ++i) {
                auto id = "cube-" + std::to_string(i);
                const Properties identity{{object_transform_property, Transform{}}};
                if (i % 2) pairs.create(std::move(id), cube_object_type, identity);
                else pairs.create_child("cube-" + std::to_string(i - 1), std::move(id), cube_object_type, identity);
            }
            f.document.apply(pairs);
            const auto all = f.document.preorder();
            const std::vector<std::string> few(all.begin(), all.begin() + n);
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            const auto centre = project(view.camera(), {0, 0, 0});
            const auto dragging = [&](const std::vector<std::string>& selected) {
                return timed([&f, &selected] { f.selection.replace(selected); }, [&f, &view, centre] {
                    const auto before = f.transform("cube-3");
                    drag(*view.element(), centre, {centre[0] + 30, centre[1]}, "ctrl_key");
                    check(f.transform("cube-3") != before && f.transform("cube-2") == Transform{},
                        "the drag did not move the roots alone");
                });
            };
            check(linear_cost(dragging(few), dragging(all)), "a drag start tests every pair of selected objects");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"place_renders_only_on_change", [] {
            HostContent content;
            CountingRenderer renderer;
            ViewportView view(gpu(), content.backend, renderer);
            view.mount(*content.host, "count");
            check(view.needs_render(), "A view that never rendered does not need a render");
            view.place({0, 0, 64, 64}, 1);
            view.place({0, 0, 64, 64}, 1);
            check(renderer.calls == 1 && !view.needs_render(), "rendered an unchanged view");
            view.camera().orbit(10, 0);
            check(view.needs_render(), "A camera change does not need a render");
            view.place({0, 0, 64, 64}, 1);
            view.invalidate();
            check(view.needs_render(), "An invalidated view does not need a render");
            view.place({0, 0, 64, 64}, 1);
            check(renderer.calls == 3, "missed a camera change or an invalidation");
            view.place({0, 0, 32, 64}, 1);
            view.place({0, 0, 32, 64}, 2);
            view.place({0, 0, 32, 64}, 2);
            check(renderer.calls == 5, "missed a resize, or rendered an unchanged one");
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"pick_finds_the_front_cube", [] {
            // cube-2 lies on the view axis in front of cube-1, then behind it.
            Fixture f;
            check(f.operators.run(add_object_operator) && f.move("cube-2", {0, 0, 3}), "cube-2 was not added");
            SceneRenderer renderer(gpu(), f.view, f.selection);
            const auto front = face_on();
            const auto centre = project(front, {0, 0, 0});
            const auto pick = [&](const Position& at) {
                return renderer.pick(front, target_width, target_height, float(at[0]), float(at[1]));
            };
            check(pick(centre) == std::string("cube-2"), "The nearer cube-2 was not picked");
            check(f.move("cube-2", {0, 0, -3}) && pick(centre) == std::string("cube-1"),
                "cube-1 in front of cube-2 was not picked");
            check(!pick({2, 2}), "Empty space picked an object");
            // A cube whose front face is nearer than the near plane is clipped there and shows only culled back
            // faces, so it is not picked.
            check(f.move("cube-2", {0, 0, 7.45}) && pick(centre) == std::string("cube-1"),
                "A cube cut by the near plane was picked");
            // Behind the eye nothing is drawn either.
            check(f.move("cube-2", {0, 0, 12}) && pick(centre) == std::string("cube-1"),
                "A cube behind the eye was picked");
        }},
        {"pick_agrees_with_the_drawn_pixels", [] {
            // A turned, scaled child under a turned parent and a mirrored cube. Every pixel that the
            // drawing shows an object at picks one, and every other pixel picks nothing, apart from pixels on an
            // outline, where rasterization and the ray may round differently.
            Fixture f;
            check(f.operators.run(add_object_operator) && f.operators.run(add_object_operator),
                "the cubes were not added");
            const auto set = [&](const char* object, const Vec3& at, const Vec3& turn, const Vec3& scale) {
                Transform transform;
                transform.translation = at;
                transform.rotation_degrees = turn;
                transform.scale = scale;
                check(bool(f.operators.run(set_transform_operator,
                    {{"object", std::string(object)}, {"transform", transform}})), "a transform was not set");
            };
            set("cube-1", {-1.5, 0, 0}, {0, 30, 0}, {1, 1, 1});
            set("cube-2", {1.5, 0.5, 0}, {20, 0, 45}, {1, 0.5, 1.5});
            set("cube-3", {1.5, -1.5, 0}, {0, 0, 0}, {-1, 1, 1});
            check(bool(f.operators.run(set_parent_operator,
                {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}})), "cube-2 was not parented");
            SceneRenderer renderer(gpu(), f.view, f.selection);
            Target target;
            ViewportCamera camera;
            renderer.render(target.texture, camera, target_width, target_height);
            const auto pixels = gpu().read_pixels(target.texture, 0, 0, target_width, target_height);
            const auto drawn = [&](int x, int y) {
                const auto* at = &pixels[(std::size_t(y) * target_width + x) * 4];
                return shows_object({at[0], at[1], at[2], at[3]});
            };
            int hits = 0;
            for (int y = 1; y + 1 < target_height; ++y) {
                for (int x = 1; x + 1 < target_width; ++x) {
                    const bool picked = renderer.pick(camera, target_width, target_height, float(x), float(y))
                        .has_value();
                    hits += picked;
                    if (picked == drawn(x, y)) continue;
                    const bool outline = drawn(x - 1, y) != drawn(x, y) || drawn(x + 1, y) != drawn(x, y) ||
                        drawn(x, y - 1) != drawn(x, y) || drawn(x, y + 1) != drawn(x, y);
                    check(outline, "A pick inside a drawn area or inside the background disagrees with the drawing");
                }
            }
            check(hits > 500, "The cubes cover too few pixels to compare");
            check_no_device_errors();
        }},
        {"pick_rect_selects_projected_origins", [] {
            // cube-3 sits at (0, 2, 0) relative to cube-2, which sits at (2, 0, 0), so its origin is at (2, 2, 0).
            Fixture f;
            check(f.operators.run(add_object_operator) && f.move("cube-2", {2, 0, 0}) &&
                f.operators.run(add_object_operator) && f.move("cube-3", {0, 2, 0}) &&
                f.operators.run(set_parent_operator,
                    {{"object", std::string("cube-3")}, {"parent", std::string("cube-2")}}), "the cubes were not set up");
            SceneRenderer renderer(gpu(), f.view, f.selection);
            const auto front = face_on();
            const auto around = [&](const Vec3& point) {
                const auto at = project(front, point);
                return Rect{float(at[0] - 3), float(at[1] - 3), 7, 7};
            };
            const auto pick = [&](const Rect& rect) {
                return renderer.pick_rect(front, target_width, target_height, rect);
            };
            check(pick(around({0, 0, 0})) == Objects{"cube-1"}, "The box around the origin did not pick cube-1 alone");
            check(pick(around({2, 2, 0})) == Objects{"cube-3"}, "The child's origin does not compose its parent");
            check(pick({0, 0, target_width, target_height}) == Objects{"cube-1", "cube-2", "cube-3"},
                "The whole target did not pick every cube in document order");
            check(pick({0, 0, 2, 2}).empty(), "An empty corner picked an object");
            // An origin behind the eye projects nowhere.
            check(f.move("cube-1", {0, 0, 12}) &&
                pick({0, 0, target_width, target_height}) == Objects{"cube-2", "cube-3"},
                "An origin behind the eye was picked");
        }},
        {"view_reports_pointer_gestures_in_texture_pixels", [] {
            HostContent content;
            CountingRenderer renderer;
            ViewportView view(gpu(), content.backend, renderer);
            view.mount(*content.host, "pointer");
            view.place({40, 20, target_width, target_height}, 1);
            content.render();
            std::vector<ViewportPointer> reported;
            view.on_pointer([&](const ViewportPointer& pointer) { reported.push_back(pointer); });
            auto& element = *view.element();
            click(element, {50, 25}, "shift_key");
            check(reported.size() == 1 && reported[0].kind == ViewportPointer::Kind::Click && reported[0].x == 10 &&
                reported[0].y == 5 && reported[0].shift && !reported[0].ctrl,
                "A Shift+click was not reported as a Click at its texel");
            // A press and release with a drag between is no click.
            Rml::Dictionary parameters;
            parameters["button"] = 0;
            parameters["mouse_x"] = 60;
            parameters["mouse_y"] = 60;
            dispatch(element, "mousedown", parameters);
            drag(element, {60, 60}, {70, 60});
            dispatch(element, "mouseup", parameters);
            check(reported.size() == 1, "A drag was reported as a click");
            // B arms box selection for the next drag, which shows the marquee instead of orbiting.
            const auto yaw = view.camera().yaw_degrees;
            press(element, Rml::Input::KI_B);
            parameters.clear();
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = 70;
            parameters["mouse_y"] = 50;
            dispatch(element, "dragstart", parameters);
            parameters["mouse_x"] = 50;
            parameters["mouse_y"] = 30;
            dispatch(element, "drag", parameters);
            auto* box = marquee(element);
            content.render();
            check(box && box->IsVisible(true) && box->GetAbsoluteLeft() == 50 && box->GetAbsoluteTop() == 30 &&
                box->GetOffsetWidth() == 21 && box->GetOffsetHeight() == 21,
                "The box drag does not show the marquee over the pixels it covers");
            check(reported.size() == 1, "A box was reported before the drag ended");
            parameters["mouse_x"] = 45;
            dispatch(element, "drag", parameters);
            dispatch(element, "dragend", parameters);
            content.render();
            check(reported.size() == 2 && reported[1].kind == ViewportPointer::Kind::Box && reported[1].ctrl &&
                reported[1].box.x == 5 && reported[1].box.y == 10 && reported[1].box.width == 26 &&
                reported[1].box.height == 21, "The box drag was not reported as the texels from press to release");
            check(!box->IsVisible(true) && view.camera().yaw_degrees == yaw,
                "The box drag left the marquee showing or orbited");
            // The box is spent, so the next drag orbits. Escape disarms an armed box.
            drag(element, {60, 60}, {70, 60});
            check(view.camera().yaw_degrees != yaw, "The drag after a box did not orbit");
            press(element, Rml::Input::KI_B);
            press(element, Rml::Input::KI_ESCAPE);
            const auto turned = view.camera().yaw_degrees;
            drag(element, {60, 60}, {70, 60});
            check(view.camera().yaw_degrees != turned && reported.size() == 2,
                "Escape did not disarm the box, so the drag did not orbit");
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"clicks_and_boxes_select", [] {
            Fixture f;
            check(f.operators.run(add_object_operator) && f.move("cube-2", {2, 0, 0}), "cube-2 was not added");
            f.undo.clear();
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            auto& element = *view.element();
            const auto first = project(view.camera(), {0, 0, 0}), second = project(view.camera(), {2, 0, 0});
            const Position empty{4, 4};
            const auto selected = [&](const Objects& objects, const char* primary) {
                return f.selection.objects() == objects && f.selection.primary() == primary;
            };
            click(element, first);
            check(selected({"cube-1"}, "cube-1"), "A click did not select cube-1");
            click(element, second, "shift_key");
            check(selected({"cube-1", "cube-2"}, "cube-2"), "Shift+click did not add cube-2");
            click(element, first, "ctrl_key");
            check(selected({"cube-2"}, "cube-2"), "Ctrl+click did not toggle cube-1 off");
            click(element, first, "ctrl_key");
            check(selected({"cube-2", "cube-1"}, "cube-1"), "Ctrl+click did not toggle cube-1 on");
            click(element, empty, "shift_key");
            click(element, empty, "ctrl_key");
            check(selected({"cube-2", "cube-1"}, "cube-1"), "A modified click on empty space changed the selection");
            click(element, empty);
            check(f.selection.empty(), "A click on empty space did not clear the selection");
            // A box replaces the selection, and Shift adds to it.
            const auto box = [&](const Position& from, const Position& to, const char* modifier = nullptr) {
                press(element, Rml::Input::KI_B);
                drag(element, from, to, modifier);
            };
            const auto around = [](const Position& at) {
                return std::array<Position, 2>{Position{at[0] - 5, at[1] - 5}, Position{at[0] + 5, at[1] + 5}};
            };
            f.selection.select("cube-2");
            box(around(first)[0], around(first)[1]);
            check(selected({"cube-1"}, "cube-1"), "A box around cube-1 did not replace the selection");
            box(around(second)[1], around(second)[0], "shift_key");
            check(selected({"cube-1", "cube-2"}, "cube-2"), "A Shift+box around cube-2 did not add it");
            box({std::min(first[0], second[0]) - 5, std::min(first[1], second[1]) - 5},
                {std::max(first[0], second[0]) + 5, std::max(first[1], second[1]) + 5});
            check(selected({"cube-1", "cube-2"}, "cube-2"), "A box around both did not select both");
            // A box over the selected set leaves the selection's revision, so the view needs no render.
            const auto revision = f.selection.revision();
            viewport.tick(f.context);
            view.place({0, 0, target_width, target_height}, 1);
            check(!view.needs_render() && !viewport.tick(f.context), "The view needs a render after it was placed");
            box({std::min(first[0], second[0]) - 5, std::min(first[1], second[1]) - 5},
                {std::max(first[0], second[0]) + 5, std::max(first[1], second[1]) + 5});
            check(selected({"cube-1", "cube-2"}, "cube-2") && f.selection.revision() == revision,
                "A box over the selected set changed the selection's revision");
            check(!view.needs_render(), "A box over the selected set invalidated the view");
            check(!viewport.tick(f.context), "A box over the selected set asked for a frame");
            box(empty, {empty[0] + 3, empty[1] + 3});
            check(f.selection.empty(), "A box around nothing did not clear the selection");
            check(!f.undo.can_undo(), "Selecting changed the document");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"replace_ends_the_object_drag", [] {
            Fixture f;
            check(bool(f.operators.run(add_object_operator)), "cube-2 was not added");
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& element = *placed_view(viewport, content).element();
            const auto centre = project(viewport.view()->camera(), {0, 0, 0});
            f.selection.select("cube-2");
            f.selection.add("cube-1");
            const auto loaded = [] {
                Document document;
                document.apply(Change().create("cube-1", cube_object_type, {{object_transform_property, Transform{}}}));
                return document;
            };
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = centre[0];
            parameters["mouse_y"] = centre[1];
            dispatch(element, "dragstart", parameters);
            parameters["mouse_x"] = centre[0] + 20;
            dispatch(element, "drag", parameters);
            check(f.transform("cube-1").translation != Vec3{}, "The Ctrl+drag did not move cube-1");
            f.document.replace(loaded());
            check(f.selection.objects() == Objects{"cube-1"} && f.selection.primary() == "cube-1",
                "The replace did not prune the selection to cube-1");
            parameters["mouse_x"] = centre[0] + 40;
            dispatch(element, "drag", parameters);
            dispatch(element, "dragend", parameters);
            check(f.transform("cube-1") == Transform{} && !f.undo.can_undo(),
                "The drag moved the replaced document's cube-1");
            // A replace between the press and the first move ends the drag too.
            parameters["mouse_x"] = centre[0];
            dispatch(element, "dragstart", parameters);
            f.document.replace(loaded());
            parameters["mouse_x"] = centre[0] + 40;
            dispatch(element, "drag", parameters);
            dispatch(element, "dragend", parameters);
            check(f.transform("cube-1") == Transform{} && !f.undo.can_undo(),
                "A drag that began before the replace moved the new cube-1");
            // A Ctrl+press still inside the click slop ends as well, so its release toggles nothing.
            parameters["button"] = 0;
            parameters["mouse_x"] = centre[0];
            dispatch(element, "mousedown", parameters);
            dispatch(element, "dragstart", parameters);
            f.document.replace(loaded());
            dispatch(element, "mouseup", parameters);
            dispatch(element, "dragend", parameters);
            check(f.selection.objects() == Objects{"cube-1"} && f.transform("cube-1") == Transform{},
                "A Ctrl+press that began before the replace toggled or moved the new cube-1");
            // The next drag moves the new cube-1.
            drag(element, centre, {centre[0] + 30, centre[1]}, "ctrl_key");
            check(f.transform("cube-1").translation.x > 0, "A drag after the replace did not move cube-1");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"module_tick_invalidates_after_an_edit", [] {
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            const auto place = [&] { view.place({0, 0, target_width, target_height}, 1); };
            check(!viewport.tick(f.context), "A rendered view asked for a frame");
            check(bool(f.operators.run(set_color_operator,
                {{"object", std::string("cube-1")}, {"color", DocumentColor{1, 0, 0, 1}}})), "Set Color did not run");
            check(viewport.tick(f.context), "tick did not ask for a frame after an edit");
            place();
            check(!viewport.tick(f.context), "tick asked for a frame after the edit was rendered");
            f.selection.select("cube-1");
            check(viewport.tick(f.context), "tick did not ask for a frame after a selection change");
            place();
            check(!viewport.tick(f.context), "tick asked for a frame after the selection was rendered");
            viewport.set_clear_color({0, 0, 0, 1});
            check(viewport.tick(f.context), "tick did not ask for a frame after a clear color change");
            place();
            viewport.set_clear_color({0, 0, 0, 1});
            check(!viewport.tick(f.context), "An unchanged clear color asked for a frame");
            f.document.replace(Document());
            check(viewport.tick(f.context), "tick did not ask for a frame after a replace");
            place();
            check(!viewport.tick(f.context), "tick asked for a frame after the replace was rendered");
            viewport.detach(f.context);
            check(!viewport.tick(f.context), "A detached module asked for a frame");
            check_no_device_errors();
        }},
        {"ctrl_drag_follows_the_pointer_nearer_and_farther_than_the_target", [] {
            // The drag plane goes through the dragged object, so an object off the target's depth still follows the
            // pointer, and under a scaled parent the offset still goes into the parent's space.
            Fixture f;
            check(bool(f.operators.run(add_object_operator)), "cube-2 was not added");
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto* view = viewport.view();
            view->camera() = face_on();
            placed_view(viewport, content);
            const auto world = [&](const char* object) {
                const auto m = object_world_matrix(f.view, object);
                return Vec3{m[12], m[13], m[14]};
            };
            const auto follows = [&](const char* object) {
                f.undo.clear();
                f.selection.select(object);
                const auto from = project(view->camera(), world(object));
                const Position dropped{from[0] + 30, from[1] - 20};
                drag(*view->element(), from, dropped, "ctrl_key");
                const auto landed = project(view->camera(), world(object));
                return std::abs(landed[0] - dropped[0]) <= 1 && std::abs(landed[1] - dropped[1]) <= 1;
            };
            check(f.move("cube-1", {0, 0, 4}) && follows("cube-1"), "A cube nearer than the target did not follow");
            check(f.move("cube-1", {0, 0, -8}) && follows("cube-1"), "A cube farther than the target did not follow");
            Transform grown;
            grown.translation = {0, 0, 3};
            grown.scale = {2, 2, 2};
            check(bool(f.operators.run(set_transform_operator,
                {{"object", std::string("cube-1")}, {"transform", grown}})) &&
                bool(f.operators.run(set_parent_operator,
                {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}})), "cube-2 was not parented");
            check(follows("cube-2"), "A child nearer than the target under a scaled parent did not follow");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_slight_move_is_still_a_click", [] {
            // Below the click slop of 3 dp the pointer's travel changes nothing, at framebuffer scale 1 and 2.
            for (const int scale : {1, 2}) {
                Fixture f;
                check(f.operators.run(add_object_operator) && f.move("cube-2", {2, 0, 0}), "cube-2 was not added");
                f.undo.clear();
                HostContent content;
                lend(f, content);
                ViewportModule viewport;
                viewport.attach(f.context);
                auto& view = placed_view_at(viewport, content, scale);
                auto& element = *view.element();
                const auto camera = view.camera();
                const auto first = project(camera, {0, 0, 0}), second = project(camera, {2, 0, 0});
                jittery_click(element, first);
                check(f.selection.objects() == Objects{"cube-1"} && view.camera() == camera,
                    "A click that moved one pixel did not select cube-1, or it orbited");
                jittery_click(element, second, "ctrl_key");
                check(f.selection.objects() == Objects{"cube-1", "cube-2"} && !f.undo.can_undo() &&
                    f.transform("cube-1") == Transform{}, "A Ctrl+click that moved one pixel dragged instead of toggling");
                press(element, Rml::Input::KI_B);
                jittery_click(element, first);
                check(f.selection.objects() == Objects{"cube-1"} && f.selection.primary() == "cube-1",
                    "With B armed, a click that moved one pixel did not select cube-1");
                press(element, Rml::Input::KI_ESCAPE);
                // At scale 2 the slop is 6 pixels, so a 5 pixel travel is still a click.
                if (scale == 2) {
                    drag_through(element, {first, {first[0] + 5, first[1]}});
                    check(view.camera() == camera, "A 5 pixel travel at scale 2 orbited");
                }
                // Past the slop the drag orbits from the press, so the first step includes the travel so far.
                const int far = 4 * scale;
                drag_through(element, {{100, 60}, {101, 60}, {100 + far, 60}});
                check(std::abs(view.camera().yaw_degrees - (camera.yaw_degrees - 0.4 * far)) < 1e-9,
                    "A drag past the slop did not orbit by its whole travel");
                view.camera() = camera;
                // A Ctrl+drag past the slop keeps the object under the pointer.
                f.selection.select("cube-2");
                const Position dropped{second[0] + 30, second[1] - 20};
                drag_through(element, {second, {second[0] + 1, second[1]}, dropped}, "ctrl_key");
                const auto m = object_world_matrix(f.view, "cube-2");
                const auto landed = project(camera, {m[12], m[13], m[14]});
                check(std::abs(landed[0] - dropped[0]) <= 1 && std::abs(landed[1] - dropped[1]) <= 1 &&
                    f.undo.undo() && !f.undo.can_undo(), "A Ctrl+drag past the slop did not follow the pointer");
                // A box past the slop selects.
                press(element, Rml::Input::KI_B);
                drag_through(element, {{first[0] - 8, first[1] - 8}, {first[0] - 7, first[1] - 8},
                    {first[0] + 8, first[1] + 8}});
                check(f.selection.objects() == Objects{"cube-1"}, "A box past the slop did not select cube-1");
                viewport.detach(f.context);
                check_no_device_errors();
                check(content.messages.empty(), "RmlUi logged a message");
            }
        }},
        {"escape_cancels_a_box_and_armed_state_shows", [] {
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            auto& element = *view.element();
            const auto armed = [&] {
                return element.IsClassSet("box-select") &&
                    element.GetProperty<Rml::String>("cursor") == Rml::String("cross");
            };
            check(!armed(), "The view shows box selection before B");
            press(element, Rml::Input::KI_B);
            check(armed(), "B does not show on the surface");
            press(element, Rml::Input::KI_ESCAPE);
            check(!armed(), "Escape left the armed state showing");
            // Escape during the box drag cancels it: the marquee goes and the selection stays.
            f.selection.select("cube-1");
            const auto centre = project(view.camera(), {0, 0, 0});
            const auto camera = view.camera();
            press(element, Rml::Input::KI_B);
            Rml::Dictionary parameters;
            parameters["mouse_x"] = 2;
            parameters["mouse_y"] = 2;
            dispatch(element, "dragstart", parameters);
            parameters["mouse_x"] = 20;
            parameters["mouse_y"] = 20;
            dispatch(element, "drag", parameters);
            content.render();
            check(armed() && marquee(element)->IsVisible(true), "The box drag does not show");
            press(element, Rml::Input::KI_ESCAPE);
            parameters["mouse_x"] = centre[0] + 10;
            parameters["mouse_y"] = centre[1] + 10;
            dispatch(element, "drag", parameters);
            dispatch(element, "dragend", parameters);
            content.render();
            check(!armed() && !marquee(element)->IsVisible(true), "Escape did not end the box drag");
            check(f.selection.objects() == Objects{"cube-1"} && view.camera() == camera,
                "A cancelled box changed the selection or orbited");
            viewport.detach(f.context);
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"view_reports_pointer_gestures_at_framebuffer_scale_2", [] {
            // The view sits at logical (40, 20), so its texture starts at content pixel (80, 40), and texels and the
            // marquee's box are content pixels.
            HostContent content;
            content.context->SetDensityIndependentPixelRatio(2);
            CountingRenderer renderer;
            ViewportView view(gpu(), content.backend, renderer);
            view.mount(*content.host, "pointer");
            view.place({40, 20, 80, 60}, 2);
            content.render();
            check(view.texture_width() == 160 && view.texture_height() == 120, "The texture is not 160 x 120");
            std::vector<ViewportPointer> reported;
            view.on_pointer([&](const ViewportPointer& pointer) { reported.push_back(pointer); });
            auto& element = *view.element();
            click(element, {90, 45});
            check(reported.size() == 1 && reported[0].kind == ViewportPointer::Kind::Click && reported[0].x == 10 &&
                reported[0].y == 5, "The click was not reported at texel (10, 5)");
            press(element, Rml::Input::KI_B);
            Rml::Dictionary parameters;
            parameters["mouse_x"] = 100;
            parameters["mouse_y"] = 50;
            dispatch(element, "dragstart", parameters);
            parameters["mouse_x"] = 140;
            parameters["mouse_y"] = 70;
            dispatch(element, "drag", parameters);
            content.render();
            auto* box = marquee(element);
            check(box && box->IsVisible(true) && box->GetAbsoluteLeft() == 100 && box->GetAbsoluteTop() == 50 &&
                box->GetOffsetWidth() == 41 && box->GetOffsetHeight() == 21,
                "The marquee does not cover content pixels (100, 50) to (140, 70)");
            dispatch(element, "dragend", parameters);
            check(reported.size() == 2 && reported[1].kind == ViewportPointer::Kind::Box && reported[1].box.x == 20 &&
                reported[1].box.y == 10 && reported[1].box.width == 41 && reported[1].box.height == 21,
                "The box was not reported as texels (20, 10) to (60, 30)");
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"ctrl_drag_moves_objects_at_different_depths_by_the_primary_offset", [] {
            // The drag plane goes through the primary, and every selected object moves by its world offset.
            Fixture f;
            check(f.operators.run(add_object_operator) && f.operators.run(add_object_operator) &&
                f.move("cube-1", {0, 0, 4}) && f.move("cube-2", {1.5, 0, -6}) && f.move("cube-3", {-1, 1, 1}),
                "the cubes were not set up");
            f.undo.clear();
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto* view = viewport.view();
            view->camera() = face_on();
            placed_view(viewport, content);
            f.selection.select("cube-2");
            f.selection.add("cube-3");
            f.selection.add("cube-1");
            const auto from = project(view->camera(), {0, 0, 4});
            const Position dropped{from[0] + 25, from[1] + 15};
            drag(*view->element(), from, dropped, "ctrl_key");
            const auto moved = f.transform("cube-1").translation;
            const auto landed = project(view->camera(), moved);
            check(std::abs(landed[0] - dropped[0]) <= 1 && std::abs(landed[1] - dropped[1]) <= 1,
                "The primary did not follow the pointer");
            const Vec3 offset{moved.x, moved.y, moved.z - 4};
            const auto by = [&](const char* object, const Vec3& start) {
                const auto at = f.transform(object).translation;
                return std::abs(at.x - start.x - offset.x) < 1e-9 && std::abs(at.y - start.y - offset.y) < 1e-9 &&
                    std::abs(at.z - start.z - offset.z) < 1e-9;
            };
            check(by("cube-2", {1.5, 0, -6}) && by("cube-3", {-1, 1, 1}),
                "The other selected cubes did not move by the primary's offset");
            check(f.undo.undo() && !f.undo.can_undo() && f.transform("cube-1").translation == Vec3{0, 0, 4} &&
                f.transform("cube-2").translation == Vec3{1.5, 0, -6} &&
                f.transform("cube-3").translation == Vec3{-1, 1, 1}, "The drag was not one undo step");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"module_without_gpu_contributes_nothing", [] {
            Fixture f;
            f.context.actions = &f.actions;
            ViewportModule viewport;
            check(viewport.id() == "viewport", "The module ID is not viewport");
            viewport.attach(f.context);
            check(!viewport.view(), "A module attached without a GPU has a view");
            check(!f.actions.describe("viewport.translate") && !f.actions.describe("viewport.axes") &&
                !f.actions.describe("viewport.orbitOrigin") && !f.actions.describe("viewport.stats"),
                "A module without a GPU registered editing commands");
            viewport.detach(f.context);
            check(!viewport.view(), "A detached module has a view");
            // A device without a renderer or content is not enough either.
            f.context.gpu = &gpu();
            viewport.attach(f.context);
            check(!viewport.view(), "A module attached without a renderer or content has a view");
            viewport.detach(f.context);
        }},
        {"view_composites_its_texture_and_maps_input", [] {
            Fixture f;
            HostContent content;
            f.context.content = content.host;
            f.context.gpu = &gpu();
            f.context.renderer = &content.backend;
            ViewportModule viewport;
            viewport.attach(f.context);
            auto* view = viewport.view();
            check(view && view->element() && !view->texture(), "The view is missing, or has a texture before place()");
            view->place({40, 20, target_width, target_height}, 1);
            check(view->texture_width() == target_width && view->texture_height() == target_height,
                "place() did not size the texture to the bounds");
            content.render();
            const auto centre = project(view->camera(), {0, 0, 0});
            const auto texel = read(view->texture(), centre);
            check(shows_object(texel) && read(gpu().frame().texture, {40 + centre[0], 20 + centre[1]}) == texel,
                "The frame does not show the view's texture texel for pixel at its bounds");

            // Ctrl+drag moves the selected cube with the pointer, one undo step per drag.
            auto& element = *view->element();
            f.selection.select("cube-1");
            f.undo.clear();
            const Position dropped{centre[0] + 40, centre[1] - 30};
            drag(element, centre, dropped, "ctrl_key");
            const auto moved = f.transform("cube-1");
            const auto followed = project(view->camera(), moved.translation);
            check(std::abs(followed[0] - dropped[0]) <= 1 && std::abs(followed[1] - dropped[1]) <= 1,
                "The dragged cube did not follow the pointer");
            check(f.undo.undo_label() == "Set Transform", "Ctrl+drag did not run object.set_transform");
            drag(element, centre, dropped, "ctrl_key");
            check(f.undo.undo() && f.transform("cube-1") == moved, "The second drag merged with the first");
            check(f.undo.undo() && f.transform("cube-1") == Transform{} && !f.undo.can_undo(),
                "The first drag was not one undo step");
            f.selection.clear();
            drag(element, centre, dropped, "ctrl_key");
            check(f.transform("cube-1") == Transform{} && !f.undo.can_undo(), "Ctrl+drag without a selection ran");

            // With two objects selected, one Ctrl+drag moves both by the same offset as one undo step.
            check(f.operators.run(add_object_operator) && f.move("cube-2", {2, 0, 0}), "cube-2 was not added");
            f.undo.clear();
            f.selection.select("cube-2");
            f.selection.add("cube-1");
            drag(element, centre, dropped, "ctrl_key");
            const auto offset = f.transform("cube-1").translation, second = f.transform("cube-2").translation;
            check(offset == moved.translation && second.x == 2 + offset.x && second.y == offset.y &&
                second.z == offset.z, "Ctrl+drag did not move both selected cubes by the same offset");
            check(f.undo.undo() && f.transform("cube-1") == Transform{} && f.transform("cube-2").translation.x == 2 &&
                !f.undo.can_undo(), "Ctrl+drag of two cubes was not one undo step");
            check(bool(f.operators.run(delete_object_operator, {{"object", std::string("cube-2")}})),
                "cube-2 was not deleted");
            f.undo.clear();

            // Camera input is view state: it changes the camera and never the document.
            auto& camera = view->camera();
            drag(element, {100, 100}, {110, 100});
            check(std::abs(camera.yaw_degrees - 26) < 1e-9 && camera.pitch_degrees == 25,
                "Dragging 10 pixels right did not orbit by -4 degrees of yaw");
            drag(element, {100, 100}, {100, 110}, "shift_key");
            check(camera.target.y > 0 && camera.yaw_degrees == 26 && camera.distance == 8,
                "Shift+dragging down did not pan the target up");
            dispatch(element, "mousescroll", "wheel_delta_y", Rml::Variant(-1.f));
            check(std::abs(camera.distance - 7.2) < 1e-12, "Scrolling up did not zoom in by one step");
            press(element, Rml::Input::KI_LEFT);
            press(element, Rml::Input::KI_UP);
            check(std::abs(camera.yaw_degrees - 11) < 1e-9 && camera.pitch_degrees == 40,
                "The arrow keys did not orbit by 15 degrees");
            dispatch(element, "textinput", "text", Rml::Variant(Rml::String("-")));
            check(std::abs(camera.distance - 8) < 1e-12, "- did not zoom out by one step");
            check(!f.undo.can_undo() && f.transform("cube-1") == Transform{}, "Camera input changed the document");

            // The texture follows the framebuffer size of the bounds.
            view->place({40, 20, 100.4f, 50.2f}, 2);
            check(view->texture_width() == 201 && view->texture_height() == 100,
                "The texture is not round(bounds x framebuffer scale)");
            content.render();
            viewport.detach(f.context);
            check(!viewport.view(), "The detached module kept its view");
            content.render();
            check(read(gpu().frame().texture, {40 + centre[0], 20 + centre[1]}) == Pixel{0, 0, 0, 255},
                "The view still draws after detach");
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_hidden_view_requests_no_frame", [] {
            // A view that is not shown never asks for a frame, so a hidden tab does not keep the host awake. It
            // renders what it missed when it shows again.
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            check(!viewport.tick(f.context), "A view that was never placed asked for a frame");
            auto& view = placed_view(viewport, content);
            check(!viewport.tick(f.context), "A rendered view asked for a frame");
            view.hide();
            check(bool(f.operators.run(set_color_operator,
                {{"object", std::string("cube-1")}, {"color", DocumentColor{1, 0, 0, 1}}})), "Set Color did not run");
            check(!viewport.tick(f.context) && view.needs_render(),
                "A hidden view asked for a frame after an edit, or was not invalidated");
            view.place({0, 0, target_width, target_height}, 1);
            const auto centre = project(view.camera(), {0, 0, 0});
            const auto shown = read(view.texture(), centre);
            check(!view.needs_render() && shown[0] > shown[1] + 30 && shown[0] > shown[2] + 30,
                "The view that showed again did not render the edit it missed");
            check(!viewport.tick(f.context), "A view that caught up asked for a frame");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_release_off_the_surface_reports_no_click", [] {
            // RmlUi sends a mouseup to the element under the pointer, so a press released just off the surface,
            // inside the click slop, never reaches the view. Its drag's end does, and it ends the press.
            HostContent content;
            CountingRenderer renderer;
            ViewportView view(gpu(), content.backend, renderer);
            view.mount(*content.host, "edge");
            view.place({0, 0, target_width, target_height}, 1);
            content.render();
            std::vector<ViewportPointer> reported;
            view.on_pointer([&](const ViewportPointer& pointer) { reported.push_back(pointer); });
            auto& context = *content.context;
            context.ProcessMouseMove(target_width - 1, 60, 0);
            context.ProcessMouseButtonDown(0, 0);
            context.ProcessMouseMove(target_width + 1, 60, 0);
            context.ProcessMouseButtonUp(0, 0);
            check(reported.empty(), "A press released off the surface reported a click");
            // A press that began on another element and is released on the surface is no click either.
            context.ProcessMouseMove(target_width + 40, 60, 0);
            context.ProcessMouseButtonDown(0, 0);
            context.ProcessMouseMove(80, 60, 0);
            context.ProcessMouseButtonUp(0, 0);
            check(reported.empty(), "A release on the surface of a press that began elsewhere reported a click");
            context.ProcessMouseButtonDown(0, 0);
            context.ProcessMouseButtonUp(0, 0);
            check(reported.size() == 1 && reported.front().kind == ViewportPointer::Kind::Click &&
                reported.front().x == 80 && reported.front().y == 60, "A click on the surface was not reported");
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"duplicate_makes_an_independent_camera", [] {
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto* first = viewport.view();
            check(first && viewport.views() == std::vector<ViewportView*>{first} &&
                f.views.editors().location(viewport_view), "The module did not open its view as an editor tab");
            first->camera().orbit(10, 0);
            check(f.views.split_editor(viewport_view, SplitDirection::Right), "Split Right did not copy the view");
            const auto views = viewport.views();
            check(views.size() == 2 && views.front() == first && views.back()->element(),
                "The copy is not the second view, or it is not mounted");
            auto* copy = views.back();
            check(f.views.editors().location("viewport.2") && f.views.editors().active_groups().size() == 2,
                "The copy is not viewport.2 in a group of its own");
            check(copy->camera() == first->camera(), "The copy did not start with the first view's camera");
            const auto camera = first->camera();
            copy->camera().orbit(40, 0);
            check(first->camera() == camera && copy->camera() != camera,
                "Orbiting the copy changed the first view's camera, or did not orbit the copy");
            // Both render the same document, each through its own camera.
            const auto place = [&] {
                first->place({0, 0, target_width, target_height}, 1);
                copy->place({target_width, 0, target_width, target_height}, 1);
                content.render();
            };
            place();
            const Vec3 moved{2, 0, 0};
            const auto shows_cube_at = [&](ViewportView& view, const Vec3& at) {
                const auto texel = project(view.camera(), at);
                return texel[0] >= 0 && texel[1] >= 0 && texel[0] < target_width && texel[1] < target_height &&
                    shows_object(read(view.texture(), texel));
            };
            check(shows_cube_at(*first, {}) && shows_cube_at(*copy, {}) &&
                project(first->camera(), moved) != project(copy->camera(), moved),
                "The views do not both show cube-1, or their cameras project alike");
            check(f.move("cube-1", moved) && viewport.tick(f.context), "An edit did not ask for a frame");
            place();
            check(shows_cube_at(*first, moved) && shows_cube_at(*copy, moved) &&
                !shows_object(read(first->texture(), project(first->camera(), {}))) &&
                !shows_object(read(copy->texture(), project(copy->camera(), {}))),
                "The views do not both show the moved cube-1");
            check(!viewport.tick(f.context), "Both views rendered, but the module asked for a frame");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"copies_take_the_smallest_free_number", [] {
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto* first = viewport.view();
            check(f.views.split_editor(viewport_view, SplitDirection::Right) &&
                f.views.split_editor(viewport_view, SplitDirection::Down) && viewport.views().size() == 3,
                "Two splits did not make two copies");
            auto* third = viewport.views().back();
            third->place({0, 0, target_width, target_height}, 1);
            content.render();
            // Closing a copy unregisters and destroys it, which removes its pane.
            check(f.views.close_editor("viewport.2") && viewport.views() == std::vector<ViewportView*>{first, third} &&
                !f.views.open_editor("viewport.2") && content.host->GetNumChildren() == 2,
                "Closing viewport.2 did not unregister and destroy it");
            check(f.views.split_editor(viewport_view, SplitDirection::Right) && viewport.views().size() == 3 &&
                f.views.editors().location("viewport.2") && f.views.editors().location("viewport.3"),
                "A new copy did not take the free number 2");
            content.render();
            // Detaching unregisters every view.
            viewport.detach(f.context);
            check(viewport.views().empty() && !viewport.view() && !f.views.open_editor(viewport_view) &&
                !f.views.open_editor("viewport.2") && !f.views.open_editor("viewport.3"),
                "Detach left a view registered");
            content.render();
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"two_views_drag_as_two_undo_steps", [] {
            // Each view counts its own gestures from 1, and the merge key holds no object ID, so the module numbers
            // the drags of every view apart.
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            check(f.views.split_editor(viewport_view, SplitDirection::Right), "Split Right did not copy the view");
            auto* first = viewport.views().front();
            auto* copy = viewport.views().back();
            first->place({0, 0, target_width, target_height}, 1);
            copy->place({target_width, 0, target_width, target_height}, 1);
            content.render();
            f.selection.select("cube-1");
            f.undo.clear();
            const auto centre = project(first->camera(), {0, 0, 0});
            // The first view's drag is interrupted: it never ends, as when the pointer leaves the window.
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = centre[0];
            parameters["mouse_y"] = centre[1];
            dispatch(*first->element(), "dragstart", parameters);
            parameters["mouse_x"] = centre[0] + 20;
            dispatch(*first->element(), "drag", parameters);
            const auto once = f.transform("cube-1");
            check(once != Transform{}, "The first view's drag did not move cube-1");
            const auto at = project(copy->camera(), once.translation);
            drag(*copy->element(), {target_width + at[0], at[1]}, {target_width + at[0], at[1] + 20}, "ctrl_key");
            check(f.transform("cube-1") != once && f.undo.undo() && f.transform("cube-1") == once && f.undo.undo() &&
                f.transform("cube-1") == Transform{} && !f.undo.can_undo(),
                "The drags in two views were not two undo steps");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"viewport_keyboard_focus_follows_input_on_the_same_surface", [] {
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            auto& context = *content.context;
            const auto visible = [&] { return view.element()->IsPseudoClassSet("focus-visible"); };
            context.ProcessKeyDown(Rml::Input::KI_TAB, 0);
            check(context.GetFocusElement() == view.element() && visible(), "Tab did not indicate viewport focus");
            content.render();
            context.ProcessMouseMove(target_width - 1, target_height - 1, 0);
            check(visible(), "Hover hid keyboard focus");
            context.ProcessMouseButtonDown(0, 0);
            check(context.GetFocusElement() == view.element() && !visible(), "An edge press kept keyboard focus visible");
            context.ProcessMouseButtonUp(0, 0);
            context.ProcessKeyDown(Rml::Input::KI_W, Rml::Input::KM_CTRL);
            check(!visible() && view.tool() == ViewportTool::Select, "An unrelated shortcut indicated viewport focus");
            context.ProcessKeyDown(Rml::Input::KI_W, 0);
            check(visible() && view.tool() == ViewportTool::Translate, "W after a click did not indicate viewport focus");
            view.hide();
            check(context.GetFocusElement() != view.element() && !visible(), "A hidden viewport retained keyboard focus");
            viewport.detach(f.context);
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"keys_act_on_the_focused_view_only", [] {
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            check(f.views.split_editor(viewport_view, SplitDirection::Right), "Split Right did not copy the view");
            auto* first = viewport.views().front();
            auto* copy = viewport.views().back();
            first->place({0, 0, target_width, target_height}, 1);
            copy->place({target_width, 0, target_width, target_height}, 1);
            content.render();
            const auto camera = first->camera();
            auto& context = *content.context;
            check(copy->element()->Focus(), "The copy did not take focus");
            context.ProcessKeyDown(Rml::Input::KI_LEFT, 0);
            check(first->camera() == camera && copy->camera() != camera,
                "An arrow key did not orbit the focused copy alone");
            context.ProcessKeyDown(Rml::Input::KI_B, 0);
            check(copy->element()->IsClassSet("box-select") && !first->element()->IsClassSet("box-select"),
                "B did not arm the focused copy alone");
            check(first->element()->Focus(), "The first view did not take focus");
            check(!copy->element()->IsClassSet("box-select"), "The copy stayed armed when it lost focus");
            context.ProcessKeyDown(Rml::Input::KI_B, 0);
            check(copy->element()->Focus(), "The copy did not take focus again");
            check(!first->element()->IsClassSet("box-select"), "The first view stayed armed when it lost focus");
            context.ProcessKeyDown(Rml::Input::KI_B, 0);
            context.ProcessKeyDown(Rml::Input::KI_LEFT, 0);
            check(copy->element()->IsClassSet("box-select"), "An arrow key disarmed the copy");
            context.ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
            check(!copy->element()->IsClassSet("box-select"), "Escape did not disarm the focused copy");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_failed_drag_commit_ends_the_drag", [] {
            // A Ctrl+drag commits inside RmlUi's event dispatch, which an exception must not cross. A commit that
            // throws ends the drag, so the move events after it neither commit nor fail again.
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& element = *placed_view(viewport, content).element();
            const auto centre = project(viewport.view()->camera(), {0, 0, 0});
            f.selection.select("cube-1");
            int calls = 0;
            const auto token = f.document.subscribe([&](const DocumentChange&) {
                ++calls;
                throw std::runtime_error("Listener failed");
            });
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = centre[0];
            parameters["mouse_y"] = centre[1];
            try {
                dispatch(element, "dragstart", parameters);
                for (const int step : {20, 30, 40}) {
                    parameters["mouse_x"] = centre[0] + step;
                    dispatch(element, "drag", parameters);
                }
                dispatch(element, "dragend", parameters);
            } catch (const std::exception&) {
                f.document.unsubscribe(token);
                check(false, "A listener's exception left the view's event dispatch");
            }
            f.document.unsubscribe(token);
            const auto refused = viewport.take_refusal();
            check(calls == 1 && f.transform("cube-1").translation.x > 0 && !f.undo.can_undo() && refused &&
                refused->reason == "Listener failed. The change was made, and the undo history was cleared." &&
                refused->error == "Listener failed" && !viewport.take_refusal(),
                "The failed commit did not end the drag with one refusal");
            // The next drag commits again.
            const auto moved = f.transform("cube-1");
            drag(element, project(viewport.view()->camera(), moved.translation),
                {centre[0] + 60, centre[1]}, "ctrl_key");
            check(f.transform("cube-1") != moved && f.undo.can_undo(),
                "A drag after the failed one did not move cube-1");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_failed_copy_is_refused", [] {
            // Split Right asks for a copy from the controller's dispatch, so a copy that cannot be made is a refusal.
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            // A parent outside a document cannot hold the copy's pane.
            auto outside = content.host->GetOwnerDocument()->CreateElement("div");
            f.context.content = outside.get();
            check(!f.views.split_editor(viewport_view, SplitDirection::Right) && viewport.views().size() == 1 &&
                f.views.editors().active_groups().size() == 1 && !f.views.open_editor("viewport.2"),
                "A copy that could not mount was registered or split");
            const auto refused = viewport.take_refusal();
            check(refused && refused->reason == "The view could not be copied." && !refused->error.empty(),
                "A copy that could not mount was not refused with its error");
            f.context.content = content.host;
            check(f.views.split_editor(viewport_view, SplitDirection::Right) && viewport.views().size() == 2,
                "Split Right did not copy the view after the failure");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_second_refusal_waits_for_the_next_take", [] {
            // Two copies that fail before the host takes a refusal give two refusals, one per take, so both reasons
            // and both errors reach the host.
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto outside = content.host->GetOwnerDocument()->CreateElement("div");
            f.context.content = outside.get();
            check(!f.views.split_editor(viewport_view, SplitDirection::Right) &&
                !f.views.split_editor(viewport_view, SplitDirection::Down), "A copy that could not mount was split");
            f.context.content = content.host;
            const auto first = viewport.take_refusal();
            const auto second = viewport.take_refusal();
            check(first && second && first->reason == "The view could not be copied." &&
                second->reason == first->reason && !first->error.empty() && second->error == first->error &&
                !viewport.take_refusal(), "Two failed copies did not give two refusals, one per take");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"focus_waits_for_the_first_place", [] {
            // The controller focuses a new copy before its first layout, so a view focused before it is mounted takes
            // the focus when it is first placed.
            HostContent content;
            CountingRenderer renderer;
            ViewportView view(gpu(), content.backend, renderer);
            view.focus();
            view.mount(*content.host, "late");
            check(content.context->GetFocusElement() != view.element(), "The view took focus before it was placed");
            view.place({0, 0, target_width, target_height}, 1);
            check(content.context->GetFocusElement() == view.element(), "The view did not take focus when placed");
            ViewportView other(gpu(), content.backend, renderer);
            other.mount(*content.host, "now");
            other.focus();
            check(content.context->GetFocusElement() == other.element(), "A mounted view did not take focus at once");
            content.render();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"replace_ends_a_ctrl_press_before_it_moves", [] {
            Fixture f;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& element = *placed_view(viewport, content).element();
            const auto centre = project(viewport.view()->camera(), {0, 0, 0});
            const auto loaded = [] {
                Document document;
                document.apply(Change().create("cube-1", cube_object_type, {{object_transform_property, Transform{}}}));
                return document;
            };
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["button"] = 0;
            parameters["mouse_x"] = centre[0];
            parameters["mouse_y"] = centre[1];
            // The release of a Ctrl+press made before the replace toggles nothing.
            dispatch(element, "mousedown", parameters);
            f.document.replace(loaded());
            dispatch(element, "mouseup", parameters);
            check(f.selection.empty(), "A Ctrl+press made before the replace toggled the new cube-1");
            // The drag of a Ctrl+press made before the replace moves nothing.
            dispatch(element, "mousedown", parameters);
            f.selection.select("cube-1");
            f.document.replace(loaded());
            dispatch(element, "dragstart", parameters);
            parameters["mouse_x"] = centre[0] + 40;
            dispatch(element, "drag", parameters);
            dispatch(element, "mouseup", parameters);
            dispatch(element, "dragend", parameters);
            check(f.transform("cube-1") == Transform{} && !f.undo.can_undo(),
                "The drag of a Ctrl+press made before the replace moved the new cube-1");
            // The next gesture moves the new cube-1.
            drag(element, centre, {centre[0] + 30, centre[1]}, "ctrl_key");
            check(f.transform("cube-1").translation.x > 0, "A drag after the replace did not move cube-1");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"the_renderer_draws_evaluated_transforms", [] {
            Fixture f;
            double x = 3;
            f.view.add_provider(drive_x("cube-1", &x));
            SceneRenderer renderer(gpu(), f.view, f.selection);
            Target target;
            const auto front = face_on();
            f.selection.select("cube-1");
            renderer.render(target.texture, front, target_width, target_height);
            const auto centre = tint_centre(target);
            const auto driven = project(front, {3, 0, 0}), stored = project(front, {0, 0, 0});
            check(centre && distance(*centre, driven) < 6 && distance(*centre, stored) > 30,
                "The tint's centre is not where x = 3 projects");
            check(renderer.pick(front, target_width, target_height, float(driven[0]), float(driven[1])) == "cube-1" &&
                !renderer.pick(front, target_width, target_height, float(stored[0]), float(stored[1])),
                "The pick did not find cube-1 where the view places it");
            check_no_device_errors();
        }},
        {"picks_use_the_matrices_of_the_drawn_frame", [] {
            Fixture f;
            double x = 3;
            f.view.add_provider(drive_x("cube-1", &x));
            SceneRenderer renderer(gpu(), f.view, f.selection);
            Target target;
            const auto front = face_on();
            const auto right = project(front, {3, 0, 0}), left = project(front, {-3, 0, 0});
            const auto pick = [&](const Position& at) {
                return renderer.pick(front, target_width, target_height, float(at[0]), float(at[1]));
            };
            const auto boxed = [&](const Position& at) {
                return renderer.pick_rect(front, target_width, target_height,
                    {float(at[0] - 4), float(at[1] - 4), 8, 8});
            };
            renderer.render(target.texture, front, target_width, target_height);
            x = -3;
            f.view.set_time(Time{1});
            check(pick(right) == "cube-1" && !pick(left) && boxed(right) == Objects{"cube-1"} && boxed(left).empty(),
                "A pick after a time change that no frame drew yet did not find cube-1 where the frame shows it");
            renderer.render(target.texture, front, target_width, target_height);
            check(pick(left) == "cube-1" && !pick(right) && boxed(left) == Objects{"cube-1"},
                "A pick after the frame was drawn did not find cube-1 where it now shows");
            // After a document change the drawn frame is outdated, so the pick reads where the view places the cube.
            check(f.move("cube-1", {0, 1, 0}), "cube-1 was not moved");
            const auto moved = project(front, {-3, 1, 0});
            check(pick(moved) == "cube-1" && !pick(left), "A pick after a document change read the drawn frame");
            check_no_device_errors();
        }},
        {"the_module_renders_when_the_view_changes", [] {
            Fixture f;
            double x = 0;
            f.view.add_provider(drive_x("cube-1", &x));
            f.context.evaluated = &f.view;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            const auto place = [&] { view.place({0, 0, target_width, target_height}, 1); };
            const auto renders = [&] { return viewport.renderer()->render_count(); };
            const auto shows_at = [&](const Vec3& point) {
                const auto at = project(view.camera(), point);
                return viewport.renderer()->pick(view.camera(), target_width, target_height, float(at[0]),
                    float(at[1])) == "cube-1";
            };
            const auto rendered = renders();
            for (int i = 0; i < 3; ++i) {
                check(!viewport.tick(f.context), "An unchanged view asked for a frame");
                place();
            }
            check(renders() == rendered, "An unchanged view rendered");
            x = 2;
            f.view.set_time(Time{1});
            check(viewport.tick(f.context), "A time change did not ask for a frame");
            place();
            check(renders() == rendered + 1 && !viewport.tick(f.context) && shows_at({2, 0, 0}),
                "A time change was not rendered once at the view's value");
            // Another view lent between frames, and then none, which leaves the module its own view.
            EvaluatedView other(f.document);
            f.context.evaluated = &other;
            check(viewport.tick(f.context), "Lending another view did not ask for a frame");
            place();
            check(renders() == rendered + 2 && shows_at({0, 0, 0}) && !viewport.tick(f.context),
                "The module did not draw through the newly lent view");
            f.context.evaluated = &f.view;
            check(viewport.tick(f.context), "Lending the first view again did not ask for a frame");
            place();
            check(shows_at({2, 0, 0}), "The module did not draw through the view lent again");
            f.context.evaluated = nullptr;
            check(viewport.tick(f.context), "Lending no view did not ask for a frame");
            place();
            check(shows_at({0, 0, 0}) && !viewport.tick(f.context), "The module did not draw through its own view");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_drag_leaves_out_an_object_driven_without_a_commit_operator", [] {
            Fixture f;
            check(f.operators.run(add_object_operator) && f.move("cube-2", {2, 0, 0}), "cube-2 was not added");
            f.undo.clear();
            double x = 0;
            f.view.add_provider(drive_x("cube-1", &x));
            f.context.evaluated = &f.view;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            f.selection.select("cube-1");
            f.selection.add("cube-2");
            const auto from = project(view.camera(), {2, 0, 0});
            drag(*view.element(), from, {from[0] + 30, from[1]}, "ctrl_key");
            check(f.transform("cube-1") == Transform{} && f.transform("cube-2").translation.x > 2,
                "The drag moved the driven cube-1 or did not move cube-2");
            const auto refusal = viewport.take_refusal();
            check(refusal && refusal->reason == "The property is animated. Edit its keys instead." &&
                !viewport.take_refusal(), "The drag did not report the driven object once");
            check(f.undo.undo() && !f.undo.can_undo() && f.transform("cube-2").translation.x == 2,
                "The drag was not one undo step");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_refusal_asks_for_a_frame", [] {
            // A drag that leaves out the driven cube-1 moves nothing, so no view needs a render, and the tick asks for
            // one frame to show the refusal, taken or not.
            Fixture f;
            double x = 0;
            f.view.add_provider(drive_x("cube-1", &x));
            f.context.evaluated = &f.view;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            f.selection.select("cube-1");
            viewport.tick(f.context);
            view.place({0, 0, target_width, target_height}, 1);
            check(!viewport.tick(f.context), "A rendered view asked for a frame");
            const auto from = project(view.camera(), {0, 0, 0});
            drag(*view.element(), from, {from[0] + 30, from[1]}, "ctrl_key");
            check(!view.needs_render() && viewport.tick(f.context), "A refusal asked for no frame");
            check(!viewport.tick(f.context), "A refusal asked for a second frame");
            check(viewport.take_refusal() && !viewport.tick(f.context), "The refusal was not queued");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_mixed_drag_commits_through_the_driver_as_one_step", [] {
            Fixture f;
            check(f.operators.run(add_object_operator) && f.move("cube-2", {2, 0, 0}), "cube-2 was not added");
            f.undo.clear();
            std::vector<Time> times;
            bool refuse = false;
            add_key_transform(f, times, refuse);
            double x = 0;
            f.view.add_provider(drive_x("cube-1", &x, key_transform_operator));
            f.view.set_time(Time{5});
            f.context.evaluated = &f.view;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            f.selection.select("cube-1");
            f.selection.add("cube-2");
            const auto from = project(view.camera(), {2, 0, 0});
            const auto keyed = [&] {
                const auto* value = f.document.get("cube-1", "keyed");
                return value ? std::get_if<Transform>(value) : nullptr;
            };
            // The polls refuse the driver's commit, so nothing moves.
            refuse = true;
            drag(*view.element(), from, {from[0] + 30, from[1]}, "ctrl_key");
            const auto refusal = viewport.take_refusal();
            check(!keyed() && f.transform("cube-2").translation.x == 2 && !f.undo.can_undo() && refusal &&
                refusal->reason == "Keying is off." && !viewport.take_refusal(),
                "A drag whose driver commit was refused moved something or did not report it once");
            refuse = false;
            drag(*view.element(), from, {from[0] + 30, from[1]}, "ctrl_key");
            const auto moved_by = f.transform("cube-2").translation.x - 2;
            check(keyed() && moved_by > 0 && std::abs(keyed()->translation.x - moved_by) < 1e-9 &&
                f.transform("cube-1") == Transform{} && !viewport.take_refusal(),
                "The drag did not key cube-1 by the offset that moved cube-2, or it wrote cube-1's stored transform");
            check(!times.empty() && std::all_of(times.begin(), times.end(), [](Time time) { return time == Time{5}; }),
                "The driver's commit operator did not get the view's time");
            check(f.undo.undo() && !f.undo.can_undo() && !keyed() && f.transform("cube-2").translation.x == 2,
                "The mixed drag was not one undo step");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_child_of_a_driven_parent_follows_the_pointer", [] {
            // cube-1 is turned in the document and driven to x = 3, and its child cube-2 is not driven. The drag
            // starts from the evaluated world matrix and writes the child's stored transform.
            Fixture f;
            Transform turned;
            turned.rotation_degrees = {0, 0, 90};
            check(f.operators.run(add_object_operator) && f.operators.run(set_parent_operator,
                {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}}) &&
                f.operators.run(set_transform_operator, {{"object", std::string("cube-1")}, {"transform", turned}}),
                "cube-2 was not parented under a turned cube-1");
            f.undo.clear();
            double x = 3;
            f.view.add_provider(drive_x("cube-1", &x));
            f.context.evaluated = &f.view;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            const auto world = [&] {
                const auto m = object_world_matrix(f.view, "cube-2");
                return Vec3{m[12], m[13], m[14]};
            };
            f.selection.select("cube-2");
            const auto from = project(view.camera(), world());
            const Position dropped{from[0] + 30, from[1] - 20};
            drag(*view.element(), from, dropped, "ctrl_key");
            const auto landed = project(view.camera(), world());
            check(std::abs(landed[0] - dropped[0]) <= 1 && std::abs(landed[1] - dropped[1]) <= 1,
                "The child of a driven parent did not follow the pointer");
            check(f.transform("cube-1") == turned && f.transform("cube-2").translation != Vec3{} &&
                !viewport.take_refusal() && f.undo.undo() && !f.undo.can_undo(),
                "The drag changed the parent or was not one step of the child's stored transform");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_child_of_an_animated_parent_follows_the_pointer_across_a_time_change", [] {
            // cube-1 turns about Z by 90 degrees per second through a provider, and its child cube-2 is not driven.
            // The time moves to half a second between two moves of the drag, so the second move goes into the
            // parent's space as the parent stands then, and cube-2 lands under the pointer at that time.
            Fixture f;
            check(f.operators.run(add_object_operator) && f.operators.run(set_parent_operator,
                {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}}), "cube-2 was not parented");
            f.undo.clear();
            EvaluationProvider provider;
            provider.id = "test.spin";
            provider.evaluate = [](const Document& document, Time time, OverrideSink& sink) {
                const auto* stored = document.get("cube-1", object_transform_property);
                auto transform = stored && std::holds_alternative<Transform>(*stored) ? std::get<Transform>(*stored) :
                    Transform();
                transform.rotation_degrees.z = 90 * double(time.flicks) / flicks_per_second;
                sink.set("cube-1", object_transform_property, transform);
            };
            f.view.add_provider(provider);
            f.context.evaluated = &f.view;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            view.camera() = face_on();
            placed_view(viewport, content);
            const auto world = [&] {
                const auto m = object_world_matrix(f.view, "cube-2");
                return Vec3{m[12], m[13], m[14]};
            };
            f.selection.select("cube-2");
            const auto from = project(view.camera(), world());
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = from[0];
            parameters["mouse_y"] = from[1];
            dispatch(*view.element(), "dragstart", parameters);
            parameters["mouse_x"] = from[0] + 15;
            dispatch(*view.element(), "drag", parameters);
            f.view.set_time(seconds(0.5));
            const Position dropped{from[0] + 30, from[1] - 20};
            parameters["mouse_x"] = dropped[0];
            parameters["mouse_y"] = dropped[1];
            dispatch(*view.element(), "drag", parameters);
            dispatch(*view.element(), "dragend", parameters);
            const auto landed = project(view.camera(), world());
            check(std::abs(landed[0] - dropped[0]) <= 1 && std::abs(landed[1] - dropped[1]) <= 1,
                "The child of an animated parent drifted off the pointer after a time change");
            check(f.transform("cube-1") == Transform{} && !viewport.take_refusal() && f.undo.undo() &&
                !f.undo.can_undo(), "The drag changed the parent or was not one step");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_drag_keys_the_time_of_each_move", [] {
            // The provider turns cube-1 about Z by 90 degrees per second and lifts it by one unit per second. The time
            // moves to half a second between two moves of the drag, so the second move keys half a second, with the
            // components the drag leaves alone at their values there.
            Fixture f;
            f.undo.clear();
            std::vector<Time> times;
            std::vector<Transform> keyed;
            const bool refuse = false;
            add_key_transform(f, times, refuse, &keyed);
            EvaluationProvider provider;
            provider.id = "test.turn";
            provider.evaluate = [](const Document& document, Time time, OverrideSink& sink) {
                const auto* stored = document.get("cube-1", object_transform_property);
                auto transform = stored && std::holds_alternative<Transform>(*stored) ? std::get<Transform>(*stored) :
                    Transform();
                const double seconds = double(time.flicks) / flicks_per_second;
                transform.rotation_degrees.z = 90 * seconds;
                transform.translation.y = seconds;
                sink.set("cube-1", object_transform_property, transform);
            };
            provider.commit_operator = [](std::string_view) { return std::string(key_transform_operator); };
            f.view.add_provider(provider);
            f.context.evaluated = &f.view;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            view.camera() = face_on();
            placed_view(viewport, content);
            f.selection.select("cube-1");
            const auto from = project(view.camera(), {0, 0, 0});
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = from[0];
            parameters["mouse_y"] = from[1];
            dispatch(*view.element(), "dragstart", parameters);
            parameters["mouse_x"] = from[0] + 15;
            dispatch(*view.element(), "drag", parameters);
            f.view.set_time(seconds(0.5));
            parameters["mouse_x"] = from[0] + 30;
            dispatch(*view.element(), "drag", parameters);
            dispatch(*view.element(), "dragend", parameters);
            check(times == std::vector<Time>{Time{0}, seconds(0.5)} && keyed.size() == 2,
                "The moves did not key the view's time at each move");
            check(keyed[0].rotation_degrees == Vec3{} && keyed[1].rotation_degrees == Vec3{0, 0, 45} &&
                    keyed[0].translation.y == 0 && keyed[1].translation.y == 0.5 &&
                    keyed[1].scale == Vec3{1, 1, 1}, "A move keyed components the drag leaves alone off their values");
            check(keyed[1].translation.x > keyed[0].translation.x && keyed[0].translation.x > 0 &&
                    !viewport.take_refusal(), "The second move did not move further, or the drag was refused");
            check(f.undo.undo() && !f.undo.can_undo() && !f.document.get("cube-1", "keyed"),
                "The drag across a time change was not one undo step");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_drag_keys_a_new_time_with_the_pose_it_sent", [] {
            // A provider that holds cube-1's rotation, whatever the time. A move keys at 0; with the pointer still,
            // the time moves to 1 s and the next tick keys the same pose there, because the time is new; a second
            // tick at that time keys nothing; a move back to the drag-start pose is keyed too.
            Fixture f;
            f.undo.clear();
            std::vector<Time> times;
            std::vector<Transform> keyed;
            const bool refuse = false;
            add_key_transform(f, times, refuse, &keyed);
            EvaluationProvider provider;
            provider.id = "test.hold";
            provider.evaluate = [](const Document& document, Time, OverrideSink& sink) {
                const auto* stored = document.get("cube-1", object_transform_property);
                auto transform = stored && std::holds_alternative<Transform>(*stored) ? std::get<Transform>(*stored) :
                    Transform();
                transform.rotation_degrees.z = 10;
                sink.set("cube-1", object_transform_property, transform);
            };
            provider.commit_operator = [](std::string_view) { return std::string(key_transform_operator); };
            f.view.add_provider(provider);
            f.context.evaluated = &f.view;
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            view.camera() = face_on();
            placed_view(viewport, content);
            f.selection.select("cube-1");
            const auto from = project(view.camera(), {0, 0, 0});
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = from[0];
            parameters["mouse_y"] = from[1];
            dispatch(*view.element(), "dragstart", parameters);
            parameters["mouse_x"] = from[0] + 15;
            dispatch(*view.element(), "drag", parameters);
            f.view.set_time(Time{flicks_per_second});
            viewport.tick(f.context);
            viewport.tick(f.context);
            check(times == std::vector<Time>{Time{0}, Time{flicks_per_second}} && keyed.size() == 2 &&
                    keyed[0] == keyed[1] && keyed[0].translation.x > 0,
                "A tick at a new time did not key the same pose once");
            parameters["mouse_x"] = from[0];
            dispatch(*view.element(), "drag", parameters);
            dispatch(*view.element(), "dragend", parameters);
            check(keyed.size() == 3 && keyed[2].translation.x == 0 && times[2] == Time{flicks_per_second},
                "A driven move back to the drag-start pose was not keyed");
            check(f.undo.undo() && !f.undo.can_undo() && !f.document.get("cube-1", "keyed") && !viewport.take_refusal(),
                "The driven drag was not one undo step");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_drag_while_playing_records_from_the_curve_it_began_with", [] {
            // A drag that begins at 0.25 s holds the pointer still while the time moves to 0.5 s and 0.75 s, one tick
            // each, as playback does. Each time is keyed through the animation core with the curve as it stood when
            // the drag began plus one constant offset, never the drag's own earlier keys again, and the rotation it
            // leaves alone keeps its curve. One undo takes every key back.
            Fixture f;
            Animated animated(f);
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            view.camera() = face_on();
            placed_view(viewport, content);
            f.selection.select("cube-1");
            f.view.set_time(seconds(0.25));
            placed_view(viewport, content);
            const auto from = project(view.camera(), animated.live(seconds(0.25)).translation);
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = from[0];
            parameters["mouse_y"] = from[1];
            dispatch(*view.element(), "dragstart", parameters);
            parameters["mouse_x"] = from[0] + 30;
            dispatch(*view.element(), "drag", parameters);
            for (const double time : {0.5, 0.75}) {
                f.view.set_time(seconds(time));
                viewport.tick(f.context);
            }
            dispatch(*view.element(), "dragend", parameters);
            check(!viewport.take_refusal(), "The drag was refused");
            const auto first = seconds(0.25);
            const auto offset = animated.live(first).translation.x - animated.before(first).translation.x;
            check(offset > 0.1, "The drag did not move cube-1");
            for (const double time : {0.25, 0.5, 0.75}) {
                const auto now = animated.live(seconds(time)), then = animated.before(seconds(time));
                check(animated.keyed(seconds(time)), "A tick of playback was not keyed");
                check(near(now.translation.x - then.translation.x, offset) &&
                        near(now.translation.y, then.translation.y) && near(now.translation.z, then.translation.z),
                    "A recorded frame is not the original curve plus the drag's one offset");
                check(now.rotation_degrees == then.rotation_degrees && now.scale == then.scale,
                    "A component the drag leaves alone left its curve");
            }
            check(f.undo.undo() && !f.undo.can_undo(), "The recording drag was not one undo step");
            for (const double time : {0.25, 0.5, 0.75})
                check(animated.live(seconds(time)) == animated.before(seconds(time)) && !animated.keyed(seconds(time)),
                    "Undo did not take back every recorded key");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"a_cancelled_drag_takes_back_what_it_recorded", [] {
            // Escape during a recording drag, Ctrl still held, takes back every key it made, with no undo step and no
            // refusal; the rest of the gesture does nothing. A blur cancels a drag of a stored transform the same way.
            Fixture f;
            Animated animated(f);
            HostContent content;
            lend(f, content);
            ViewportModule viewport;
            viewport.attach(f.context);
            auto& view = placed_view(viewport, content);
            view.camera() = face_on();
            placed_view(viewport, content);
            f.selection.select("cube-1");
            f.view.set_time(seconds(0.25));
            placed_view(viewport, content);
            const auto from = project(view.camera(), animated.live(seconds(0.25)).translation);
            Rml::Dictionary parameters;
            parameters["ctrl_key"] = 1;
            parameters["mouse_x"] = from[0];
            parameters["mouse_y"] = from[1];
            dispatch(*view.element(), "dragstart", parameters);
            parameters["mouse_x"] = from[0] + 30;
            dispatch(*view.element(), "drag", parameters);
            f.view.set_time(seconds(0.5));
            viewport.tick(f.context);
            check(animated.keyed(seconds(0.25)) && animated.keyed(seconds(0.5)), "The drag did not record");
            Rml::Dictionary escape;
            escape["key_identifier"] = static_cast<int>(Rml::Input::KI_ESCAPE);
            escape["ctrl_key"] = 1;
            dispatch(*view.element(), "keydown", escape);
            parameters["mouse_x"] = from[0] + 60;
            dispatch(*view.element(), "drag", parameters);
            f.view.set_time(seconds(0.75));
            viewport.tick(f.context);
            dispatch(*view.element(), "dragend", parameters);
            for (const double time : {0.25, 0.5, 0.75})
                check(animated.live(seconds(time)) == animated.before(seconds(time)) && !animated.keyed(seconds(time)),
                    "Escape did not take back every recorded key");
            check(!f.undo.can_undo() && !viewport.take_refusal(), "The cancelled drag left an undo step or a refusal");
            // A blur during a drag of a stored transform puts it back.
            f.view.remove_provider("animation");
            const auto stored = f.transform("cube-1");
            const auto at = project(view.camera(), stored.translation);
            parameters["mouse_x"] = at[0];
            parameters["mouse_y"] = at[1];
            dispatch(*view.element(), "dragstart", parameters);
            parameters["mouse_x"] = at[0] + 30;
            dispatch(*view.element(), "drag", parameters);
            check(f.transform("cube-1") != stored, "The stored drag did not move cube-1");
            dispatch(*view.element(), "blur", parameters);
            parameters["mouse_x"] = at[0] + 60;
            dispatch(*view.element(), "drag", parameters);
            dispatch(*view.element(), "dragend", parameters);
            check(f.transform("cube-1") == stored && !f.undo.can_undo() && !viewport.take_refusal(),
                "A blur did not take back the stored drag");
            viewport.detach(f.context);
            check_no_device_errors();
            check(content.messages.empty(), "RmlUi logged a message");
        }},
        {"renders_box_with_dimensions_alpha_and_wireframe", [] {
            CanonicalScene s;
            s.add("box-1", box_object_type, {
                {"dimensions", Vec3{3.0, 2.0, 1.0}},
                {object_color_property, DocumentColor{0.9, 0.2, 0.2, 1.0}},
            });
            s.render_face_on();
            const Pixel c = s.center();
            check(c[0] > c[1] + 50 && c[0] > c[2] + 50, "Red box did not render red at center");
            // Half-width 1.5 projects wide horizontally: pixel offset 20 px right still hits box-1.
            check(s.renderer.pick(face_on(), target_width, target_height, target_width / 2 + 12.f,
                target_height / 2.f) == std::optional<std::string>{"box-1"}, "Wide box pick missed");

            // Translucent box blends over opaque cube behind it.
            s.add("back-cube", cube_object_type, {
                {object_transform_property, Transform{{0, 0, -2.0}, {0, 0, 0}, {1, 1, 1}}},
                {object_color_property, DocumentColor{0.1, 0.2, 0.9, 1.0}},
            });
            s.document.apply(Change().set("box-1", "opacity", 0.5));
            s.render_face_on();
            const Pixel blended = s.center();
            check(blended[0] > 45 && blended[2] > 45, "Translucent box did not blend over blue cube");

            // Wireframe mode leaves face interior clear (away from triangle diagonal) and renders red edges.
            s.document.apply(Change().set("box-1", "wireframe", true));
            s.document.apply(Change().remove("back-cube"));
            s.render_face_on();
            check(background(s.target.at({target_width / 2 - 6, target_height / 2 + 2})),
                "Wireframe box face interior should show background");
            check(s.any_matching([](const Pixel& p) { return p[0] > p[1] + 50; }),
                "Wireframe box edges were not drawn");
            check_no_device_errors();
        }},
        {"renders_icosphere_and_cylinder_with_picking", [] {
            CanonicalScene s;
            s.add("ico-1", icosphere_object_type, {
                {"radius", 1.2},
                {"subdivisions", std::int64_t(2)},
                {"flat_shading", true},
                {object_color_property, DocumentColor{0.2, 0.85, 0.3, 1.0}},
            });
            s.render_face_on();
            check(s.center()[1] > s.center()[0] + 40, "Green icosphere did not render at center");
            check(s.renderer.pick(face_on(), target_width, target_height, target_width / 2.f,
                target_height / 2.f) == std::optional<std::string>{"ico-1"}, "Icosphere pick missed");

            s.add("cyl-1", cylinder_object_type, {
                {object_transform_property, Transform{{2.2, 0, 0}, {0, 0, 0}, {1, 1, 1}}},
                {"radius", 0.7},
                {"height", 1.8},
                {"radial_segments", std::int64_t(16)},
                {object_color_property, DocumentColor{0.2, 0.4, 0.95, 1.0}},
            });
            s.render_face_on();
            const auto cyl_px = project(face_on(), {2.2, 0, 0});
            const Pixel p = s.target.at(cyl_px);
            check(p[2] > p[0] + 50, "Blue cylinder did not render at its projected center");
            check(s.renderer.pick(face_on(), target_width, target_height, static_cast<float>(cyl_px[0]),
                static_cast<float>(cyl_px[1])) == std::optional<std::string>{"cyl-1"}, "Cylinder pick missed");
            check_no_device_errors();
        }},
        {"renders_user_mesh_with_indices_normals_and_vertex_colors", [] {
            CanonicalScene s;
            const auto verts = make_blob<float>({
                -1.f, -1.f, 0.f,
                 1.f, -1.f, 0.f,
                 1.f,  1.f, 0.f,
                -1.f,  1.f, 0.f,
            }, BlobDType::Float32, {4, 3});
            const auto faces = make_blob<std::uint16_t>({0, 1, 2, 0, 2, 3}, BlobDType::UInt16, {2, 3});
            const auto colors = make_blob<std::uint8_t>({
                0, 255, 0, 255,
                0, 255, 0, 255,
                0, 255, 0, 255,
                0, 255, 0, 255,
            }, BlobDType::UInt8, {4, 4});
            s.add("mesh-1", mesh_object_type, {
                {"vertices", verts},
                {"faces", faces},
                {"colors", colors},
                {object_color_property, DocumentColor{1.0, 1.0, 1.0, 1.0}},
            });
            s.render_face_on();
            const Pixel c = s.center();
            check(c[1] > c[0] + 60 && c[1] > c[2] + 60, "Vertex-colored mesh did not render green");
            check(s.renderer.pick(face_on(), target_width, target_height, target_width / 2.f,
                target_height / 2.f) == std::optional<std::string>{"mesh-1"}, "User mesh pick missed");
            check_no_device_errors();
        }},
        {"renders_native_glb_v2_asset", [] {
            CanonicalScene s;
            s.add("glb-1", glb_object_type, {
                {"data", make_minimal_glb({0.95f, 0.5f, 0.1f, 1.0f})},
                {"scale", 1.5},
            });
            s.render_face_on();
            const Pixel c = s.center();
            check(c[0] > c[1] && c[1] > c[2] && c[0] > 80, "GLB asset did not render warm orange");
            check(s.renderer.pick(face_on(), target_width, target_height, target_width / 2.f,
                target_height / 2.f) == std::optional<std::string>{"glb-1"}, "GLB asset pick missed");
            check_no_device_errors();
        }},
        {"renders_point_cloud_shapes_and_colors", [] {
            CanonicalScene s;
            const auto pts = make_blob<float>({0.f, 0.f, 0.f, 1.5f, 0.f, 0.f}, BlobDType::Float32, {2, 3});
            const auto cols = make_blob<std::uint8_t>({255, 40, 40, 40, 255, 40}, BlobDType::UInt8, {2, 3});
            s.add("pc-1", point_cloud_object_type, {
                {"points", pts},
                {"colors", cols},
                {"point_size", 1.2},
                {"point_shape", std::string("circle")},
            });
            s.render_face_on();
            const Pixel p0 = s.target.at(project(face_on(), {0, 0, 0}));
            const Pixel p1 = s.target.at(project(face_on(), {1.5, 0, 0}));
            check(p0[0] > p0[1] + 100 && p1[1] > p1[0] + 100, "Colored point cloud instances did not match");
            check(s.renderer.pick(face_on(), target_width, target_height, target_width / 2.f,
                target_height / 2.f) == std::optional<std::string>{"pc-1"}, "Point cloud pick missed");
            check_no_device_errors();
        }},
        {"renders_depth_sorted_gaussian_splats", [] {
            CanonicalScene s;
            const auto centers = make_blob<float>({0.f, 0.f, -0.5f, 0.f, 0.f, 0.5f}, BlobDType::Float32, {2, 3});
            const auto rgbs = make_blob<float>({0.f, 0.f, 1.f, 1.f, 0.f, 0.f}, BlobDType::Float32, {2, 3});
            const auto opacities = make_blob<float>({0.9f, 0.5f}, BlobDType::Float32, {2});
            const auto covs = make_blob<float>({
                0.25f, 0.f, 0.f, 0.25f, 0.f, 0.25f,
                0.25f, 0.f, 0.f, 0.25f, 0.f, 0.25f,
            }, BlobDType::Float32, {2, 6});
            s.add("splat-1", gaussian_splats_object_type, {
                {"centers", centers},
                {"rgbs", rgbs},
                {"opacities", opacities},
                {"covariances", covs},
            });
            s.render_face_on();
            const Pixel c = s.center();
            // Sorted back-to-front: near semi-transparent red composites over far blue -> reddish-violet mix.
            check(c[0] > 90 && c[2] > 60, "Depth-sorted Gaussian splats did not composite red over blue");
            check_no_device_errors();
        }},
        {"renders_line_segments_and_splines", [] {
            CanonicalScene s;
            const auto seg_pts = make_blob<float>({-2.f, 0.f, 0.f, 2.f, 0.f, 0.f}, BlobDType::Float32, {2, 3});
            s.add("lines-1", line_segments_object_type, {
                {"points", seg_pts},
                {object_color_property, DocumentColor{0.1, 0.95, 0.95, 1.0}},
            });
            const auto cr_pts = make_blob<float>({-2.f, 0.5f, 0.f, 0.f, 0.5f, 0.f, 2.f, 0.5f, 0.f},
                BlobDType::Float32, {3, 3});
            s.add("cr-1", spline_catmull_rom_type, {
                {"points", cr_pts},
                {"segments", std::int64_t(16)},
                {object_color_property, DocumentColor{0.95, 0.95, 0.1, 1.0}},
            });
            const auto bz_pts = make_blob<float>({-2.f, -0.5f, 0.f, 2.f, -0.5f, 0.f}, BlobDType::Float32, {2, 3});
            const auto bz_ctrl = make_blob<float>({-1.f, -0.5f, 0.f, 1.f, -0.5f, 0.f}, BlobDType::Float32, {2, 3});
            s.add("bz-1", spline_cubic_bezier_type, {
                {"points", bz_pts},
                {"control_points", bz_ctrl},
                {"segments", std::int64_t(16)},
                {object_color_property, DocumentColor{0.95, 0.2, 0.95, 1.0}},
            });
            s.render_face_on();
            check(s.any_matching([](const Pixel& p) { return p[1] > 150 && p[2] > 150 && p[0] < 80; }),
                "Cyan line_segments missing");
            check(s.any_matching([](const Pixel& p) { return p[0] > 150 && p[1] > 150 && p[2] < 80; }),
                "Yellow spline_catmull_rom missing");
            check(s.any_matching([](const Pixel& p) { return p[0] > 150 && p[2] > 150 && p[1] < 80; }),
                "Magenta spline_cubic_bezier missing");
            check_no_device_errors();
        }},
        {"renders_frame_grid_and_camera_frustum", [] {
            CanonicalScene s;
            s.add("frame-1", frame_object_type, {
                {"axes_length", 1.5},
                {"origin_radius", 0.25},
                {"origin_color", DocumentColor{0.95, 0.9, 0.1, 1.0}},
            });
            s.add("grid-1", grid_object_type, {
                {"width", 6.0},
                {"height", 6.0},
                {"plane", std::string("xy")},
                {"cell_color", DocumentColor{0.2, 0.8, 0.3, 1.0}},
                {"section_color", DocumentColor{0.2, 0.8, 0.3, 1.0}},
            });
            s.add("cam-1", camera_frustum_type, {
                {object_transform_property, Transform{{-2.0, 0, 0}, {0, 0, 0}, {1, 1, 1}}},
                {"scale", 0.8},
                {object_color_property, DocumentColor{0.9, 0.3, 0.8, 1.0}},
            });
            s.render_face_on();
            check(s.center()[0] > 150 && s.center()[1] > 150, "Frame origin sphere did not render yellow");
            check(s.any_matching([](const Pixel& p) { return p[1] > 140 && p[0] < 80; }), "Grid lines missing");
            check(s.any_matching([](const Pixel& p) { return p[0] > 140 && p[2] > 140 && p[1] < 100; }),
                "Camera frustum lines missing");
            check_no_device_errors();
        }},
        {"renders_image_raw_and_png_plus_label", [] {
            CanonicalScene s;
            const auto raw_img = make_blob<std::uint8_t>({255, 20, 20, 255}, BlobDType::UInt8, {1, 1, 4});
            s.add("img-raw", image_object_type, {
                {"data", raw_img},
                {"render_width", 2.0},
                {"render_height", 2.0},
            });
            s.render_face_on();
            Pixel c = s.center();
            check(c[0] > 200 && c[1] < 40 && c[2] < 40, "Raw RGBA image quad did not render red");

            s.document.apply(Change().set("img-raw", "data", make_solid_png_1x1(20, 230, 40, 255)));
            s.render_face_on();
            c = s.center();
            check(c[1] > 180 && c[0] < 50 && c[2] < 60, "WIC PNG-decoded image quad did not render green");

            s.add("lbl-1", label_object_type, {
                {object_transform_property, Transform{{0, 0, 1.0}, {0, 0, 0}, {1, 1, 1}}},
                {"text", std::string("HI")},
                {"font_size_mode", std::string("scene")},
                {"font_size_scene", 1.0},
                {"depth_test", false},
            });
            s.render_face_on();
            check(s.any_matching([](const Pixel& p) { return p[0] > 200 && p[1] > 200 && p[2] > 200; }),
                "Rasterized overlay label glyph text missing");
            check_no_device_errors();
        }},
        {"renders_dynamic_scene_lights_and_restores_default_light", [] {
            CanonicalScene s;
            s.add("cube-1", cube_object_type, {{object_color_property, DocumentColor{1.0, 1.0, 1.0, 1.0}}});
            s.add("dir-1", light_directional_type, {
                {object_transform_property, Transform{{0, 0, 5.0}, {0, 0, 0}, {1, 1, 1}}},
                {object_color_property, DocumentColor{0.0, 1.0, 0.0, 1.0}},
                {"intensity", 1.0},
            });
            s.render_face_on();
            const Pixel green_lit = s.center();
            check(green_lit[1] > 200 && green_lit[0] < 10 && green_lit[2] < 10,
                "Directional green light did not illuminate white cube green");

            // Hiding the light restores exact default key lighting when no visible lights remain.
            s.document.apply(Change().set("cube-1", object_color_property, default_object_color));
            s.document.apply(Change().set("dir-1", object_visible_property, false));
            s.render_face_on();
            check(shows_lit_front_face(s.center()),
                "Removing/hiding all lights did not restore exact default shows_lit_front_face lighting");
            check_no_device_errors();
        }},
        {"hides_subtree_when_ancestor_visible_false", [] {
            CanonicalScene s;
            s.add("grp-1", group_object_type, {{object_visible_property, true}});
            s.add("cube-1", cube_object_type, {}, "grp-1");
            s.render_face_on();
            check(shows_lit_front_face(s.center()), "Child cube under visible group missing");
            check(s.renderer.pick(face_on(), target_width, target_height, target_width / 2.f,
                target_height / 2.f) == std::optional<std::string>{"cube-1"}, "Visible child pick missed");

            s.document.apply(Change().set("grp-1", object_visible_property, false));
            s.render_face_on();
            check(background(s.center()), "Child cube remained visible when parent group visible=false");
            check(!s.renderer.pick(face_on(), target_width, target_height, target_width / 2.f,
                target_height / 2.f).has_value(), "Hidden subtree child was still picked");
            check(s.renderer.pick_rect(face_on(), target_width, target_height,
                {0, 0, target_width, target_height}).empty(), "Hidden subtree child appeared in pick_rect");
            check_no_device_errors();
        }},
        {"renders_and_picks_ephemeral_stream_overrides_without_undo", [] {
            CanonicalScene s;
            UndoStack undo{s.document};
            s.add("cube-1", cube_object_type);
            const auto undo_before = undo.state();
            s.render_face_on();
            check(shows_lit_front_face(s.center()), "Cube should start at center");

            StreamOverrides streams;
            streams["cube-1"][object_transform_property] = Transform{{2.5, 0, 0}, {0, 0, 0}, {1, 1, 1}};
            s.renderer.set_stream_overrides(&streams, 1);
            s.render_face_on();
            check(background(s.center()), "Streamed transform did not move cube away from center");
            const auto shifted_px = project(face_on(), {2.5, 0, 0});
            check(shows_object(s.target.at(shifted_px)), "Cube missing at streamed position");
            check(s.renderer.pick(face_on(), target_width, target_height, static_cast<float>(shifted_px[0]),
                static_cast<float>(shifted_px[1])) == std::optional<std::string>{"cube-1"},
                "Pick did not follow streamed transform");
            check(undo.state() == undo_before, "Stream overrides altered UndoStack");

            streams.clear();
            s.renderer.set_stream_overrides(&streams, 2);
            s.render_face_on();
            check(shows_lit_front_face(s.center()), "Clearing stream overrides did not restore stored position");
            check_no_device_errors();
        }},
        {"renders_scene_environment_fog_and_exposure", [] {
            CanonicalScene s;
            s.add("cube-1", cube_object_type);
            s.add("env-1", scene_environment_type, {
                {"background", true},
                {"background_color", DocumentColor{0.9, 0.1, 0.1, 1.0}},
                {"enable_default_lights", false},
            });
            s.render_face_on();
            const Pixel bg_Corner = s.target.at({2, 2});
            check(bg_Corner[0] > 200 && bg_Corner[1] < 40 && bg_Corner[2] < 40,
                "Environment background_color did not change clear color");
            const Pixel unlit = s.center();
            check(unlit[0] < 5 && unlit[1] < 5 && unlit[2] < 5,
                "Disabling default lights with no light objects did not darken cube");

            // Re-enable default lights, remove red background, and enable cyan distance fog (camera at z=8).
            s.document.apply(Change().set("env-1", "enable_default_lights", true));
            s.document.apply(Change().set("env-1", "background", false));
            s.add("fog-1", scene_fog_type, {
                {"enabled", true},
                {object_color_property, DocumentColor{0.0, 0.9, 0.9, 1.0}},
                {"near", 1.0},
                {"far", 6.0},
            });
            s.render_face_on();
            const Pixel fogged = s.center();
            check(fogged[1] > 200 && fogged[2] > 200 && fogged[0] < 20,
                "Linear distance fog did not blend cube toward cyan fog color");

            // Disable fog and verify exposure scales brightness down proportionally.
            s.document.apply(Change().set("fog-1", "enabled", false));
            s.add("post-1", viewport_post_fx_type, {{"exposure", 0.25}});
            s.render_face_on();
            const Pixel dim = s.center();
            check(dim[0] > 20 && dim[0] < 45 && dim[1] > 20 && dim[1] < 45,
                "Post-fx exposure=0.25 did not scale lit cube brightness down");

            // Removing settings restores exact shows_lit_front_face baseline.
            s.document.apply(Change().remove("post-1"));
            s.document.apply(Change().remove("fog-1"));
            s.document.apply(Change().remove("env-1"));
            s.render_face_on();
            check(shows_lit_front_face(s.center()),
                "Removing environment/fog/post_fx did not restore exact default shows_lit_front_face");
            check_no_device_errors();
        }},
    });
}
