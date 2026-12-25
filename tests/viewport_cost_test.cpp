#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/viewport.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/SystemInterface.h>

#include <array>
#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace rmlui_visual;

namespace {

using Position = std::array<int, 2>;

constexpr int target_width = 160, target_height = 120;

GpuDevice& gpu() {
    static GpuDevice device;
    return device;
}

void check_no_device_errors() {
    const auto errors = gpu().take_errors();
    if (!errors.empty()) throw std::runtime_error("Device error: " + errors.front());
}

struct Fixture {
    Document document;
    UndoStack undo{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, keys};
    Selection selection;
    EvaluatedView view{document};
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;

    Fixture() {
        scene.attach(context);
        check(operators.run(add_object_operator) && document.contains("cube-1"), "cube-1 was not added");
    }
    ~Fixture() { scene.detach(context); }

    Transform transform(std::string_view object) const {
        return std::get<Transform>(*document.get(object, object_transform_property));
    }
};

struct HostContent final : Rml::SystemInterface {
    static constexpr int width = 320, height = 240;
    DawnBackend backend{gpu()};
    std::vector<std::string> messages;
    bool has_warning = false;
    Rml::Context* context = nullptr;
    Rml::Element* host = nullptr;

    HostContent() {
        Rml::SetSystemInterface(this);
        Rml::SetRenderInterface(&backend.render_interface());
        try {
            check(Rml::Initialise(), "RmlUi did not initialise");
            context = Rml::CreateContext("viewport_cost_test", {width, height});
            check(context, "The content context was not created");
            auto* document = context->LoadDocumentFromMemory("<rml><head><style>"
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

std::array<double, 3> ndc(const ViewportCamera& camera, const Vec3& point, double aspect) {
    const auto m = camera.view_projection(aspect);
    double clip[4];
    for (int row = 0; row < 4; ++row)
        clip[row] = m[row] * point.x + m[4 + row] * point.y + m[8 + row] * point.z + m[12 + row];
    return {clip[0] / clip[3], clip[1] / clip[3], clip[2] / clip[3]};
}

Position project(const ViewportCamera& camera, const Vec3& point) {
    const auto position = ndc(camera, point, double(target_width) / target_height);
    return {static_cast<int>(std::floor((position[0] + 1) / 2 * target_width)),
        static_cast<int>(std::floor((1 - position[1]) / 2 * target_height))};
}

ViewportView& placed_view(ViewportModule& viewport, HostContent& content) {
    auto* view = viewport.view();
    check(view && view->element(), "The view is missing");
    view->place({0, 0, target_width, target_height}, 1);
    content.render();
    return *view;
}

void lend(Fixture& f, HostContent& content) {
    f.context.content = content.host;
    f.context.gpu = &gpu();
    f.context.renderer = &content.backend;
}

}

int main() {
    try {
        gpu();
    } catch (const GpuUnavailable& error) {
        std::cout << "viewport_cost_test: skipped: " << error.what() << '\n';
        return 77;
    } catch (const std::exception& error) {
        std::cerr << "viewport_cost_test: " << error.what() << '\n';
        return 1;
    }
    return run_cases("viewport_cost_test.cpp", {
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
    });
}
