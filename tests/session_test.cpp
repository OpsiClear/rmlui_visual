#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/project.hpp>
#include <rmlui_visual/session.hpp>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace {

using namespace rmlui_visual;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(double a, double b, double tolerance = 1e-6) { return std::abs(a - b) <= tolerance; }

void scene_and_undo() {
    Session session;
    const auto add = session.operators().run(add_object_operator);
    check(add && add.created.size() == 1, "object.add created one cube");
    const auto cube = add.created.front();
    session.selection().select(cube);

    check(session.operators().run(rename_object_operator, {{"object", cube}, {"name", "Hero"}}).done, "rename");
    const auto outliner = session.outliner();
    check(outliner && outliner->rows.size() == 1 && outliner->rows.front().title == "Hero", "outliner title");

    Transform moved;
    moved.translation = {3.0, -2.0, 5.0};
    check(session.operators().run(set_transform_operator, {{"object", cube}, {"transform", moved}}).done,
        "set transform");
    const auto* evaluated = std::get_if<Transform>(session.evaluated().get(cube, object_transform_property));
    check(evaluated && near(evaluated->translation.x, 3.0) && near(evaluated->translation.z, 5.0),
        "evaluated transform");

    const auto child = session.operators().run(add_object_operator, {{"name", "Child"}}).created.front();
    session.selection().replace({child, cube}, cube);
    check(session.operators().run(set_parent_operator).done, "set parent");
    check(session.document().parent(child) == cube, "child parented under Hero");

    session.selection().select(child);
    check(session.operators().run(clear_parent_operator).done, "clear parent");
    check(session.document().parent(child).empty(), "child cleared parent");

    check(session.undo().undo(), "undo clear parent");
    check(session.document().parent(child) == cube, "undo restored parent");
    check(session.undo().redo(), "redo clear parent");
    check(session.document().parent(child).empty(), "redo cleared parent");

    session.selection().select(child);
    check(session.operators().run(delete_object_operator).done, "delete child");
    check(!session.document().contains(child), "child removed");

    CollectionInteraction interaction;
    interaction.row = cube;
    interaction.action = CollectionAction::Select;
    session.interact_outliner(interaction);
    check(session.selection().primary() == cube, "outliner interaction selected Hero");
}

void inspector_timeline_and_project() {
    double fake_now = 0.0;
    SessionOptions session_options;
    session_options.clock = [&fake_now] { return fake_now; };
    Session session(std::move(session_options));
    const auto cube = session.operators().run(add_object_operator).created.front();
    session.selection().select(cube);

    check(session.commit_inspector_property("inspector-location-x", "4.5").done, "commit inspector location x");
    const auto fields = session.inspector_fields();
    check(fields.size() >= 2 && fields[1].id == "inspector-location" && fields[1].components[0].draft == "4.5",
        "inspector fields reflect committed value");

    check(session.key_inspector_property("inspector-location-x-key").done, "key location x");
    check(!session.timeline().sequence().empty(), "keying created sequence");

    const auto* rate_num = std::get_if<std::int64_t>(
        session.document().get(session.timeline().sequence(), frame_rate_numerator_property));
    const auto* rate_den = std::get_if<std::int64_t>(
        session.document().get(session.timeline().sequence(), frame_rate_denominator_property));
    const FrameRate rate{rate_num ? *rate_num : 24, rate_den ? *rate_den : 1};
    const auto frame11 = *frame_time(11, rate);
    check(session.timeline().seek(frame11, true), "seek frame 11");
    check(session.commit_inspector_property("inspector-location-x", "14.5").done, "commit keyed x at frame 11");

    const auto frame6 = *frame_time(6, rate);
    check(session.timeline().seek(frame6, true), "seek frame 6");
    const auto* mid = std::get_if<Transform>(session.evaluated().get(cube, object_transform_property));
    check(mid && near(mid->translation.x, 9.5, 0.25), "evaluated midpoint interpolated between keys");

    check(session.timeline().set_playing(true), "start playback");
    fake_now = 0.25;
    check(session.tick(), "session tick while playing");
    check(session.timeline().transport().playhead() > frame6, "playhead advanced on deterministic clock");
    check(session.timeline().set_playing(false), "pause playback");

    const auto temp = std::filesystem::temp_directory_path() / ("rmlui_visual_session_test" + std::string(project_extension));
    std::string error;
    check(session.save_project_as(temp, &error), error.c_str());
    check(!session.undo().modified(), "save marked undo stack clean");

    session.new_project();
    check(session.document().roots().empty(), "new project cleared document");
    check(session.open_project(temp, &error), error.c_str());
    check(session.document().contains(cube), "open_project restored cube");
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
}

void canonical_types_and_binary_project() {
    Session session;
    check(session.types().find(mesh_object_type) != nullptr, "mesh type registered");
    check(session.types().find(point_cloud_object_type) != nullptr, "point_cloud type registered");
    check(session.types().find(gaussian_splats_object_type) != nullptr, "gaussian_splats type registered");
    check(session.types().find(frame_object_type) != nullptr, "frame type registered");
    check(session.types().find(grid_object_type) != nullptr, "grid type registered");
    check(session.types().find(light_directional_type) != nullptr, "light_directional type registered");
    check(session.types().find(gui_slider_type) != nullptr, "gui_slider type registered");

    const std::string schema = session.scene_schema_json();
    check(schema.find("\"id\":\"mesh\"") != std::string::npos, "schema JSON includes mesh");
    check(schema.find("\"id\":\"gaussian_splats\"") != std::string::npos, "schema JSON includes gaussian_splats");
    check(schema.find("\"id\":\"gui_slider\"") != std::string::npos, "schema JSON includes gui_slider");
    check(schema.find("\"scene.add_object\"") != std::string::npos, "schema JSON includes scene.add_object");

    const std::vector<float> coords = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f};
    std::vector<std::uint8_t> coord_bytes(coords.size() * sizeof(float));
    std::memcpy(coord_bytes.data(), coords.data(), coord_bytes.size());
    const Blob initial_points = Blob::from_bytes(std::move(coord_bytes), BlobDType::Float32, {2, 3},
        "application/octet-stream");

    const auto add_cloud = session.operators().run(scene_add_object_operator, {
        {"type", std::string(point_cloud_object_type)},
        {"name", std::string("Scan")},
        {"points", initial_points},
    });
    check(add_cloud && add_cloud.created.size() == 1, "scene.add_object created point_cloud");
    const std::string cloud_id = add_cloud.created.front();

    check(session.operators().run(scene_set_property_operator, {
        {"object", cloud_id},
        {"property", std::string("point_size")},
        {"value", std::int64_t{2}},
    }).done, "scene.set_property coerced integer to Real for point_size");
    const auto* ps = std::get_if<double>(session.document().get(cloud_id, "point_size"));
    check(ps && near(*ps, 2.0), "coerced point_size stored as double 2.0");

    const std::vector<float> coords2 = {6.0f, 7.0f, 8.0f, 9.0f, 10.0f, 11.0f};
    std::vector<std::uint8_t> coord_bytes2(coords2.size() * sizeof(float));
    std::memcpy(coord_bytes2.data(), coords2.data(), coord_bytes2.size());
    const Blob points = Blob::from_bytes(std::move(coord_bytes2), BlobDType::Float32, {2, 3},
        "application/octet-stream");
    check(session.operators().run(scene_set_property_operator, {
        {"object", cloud_id},
        {"property", std::string("points")},
        {"value", points},
    }).done, "scene.set_property updated points blob");

    const auto add_folder = session.operators().run(scene_add_object_operator, {
        {"type", std::string(gui_folder_type)},
        {"label", std::string("Controls")},
    });
    check(add_folder && add_folder.created.size() == 1, "scene.add_object created gui_folder");
    const std::string folder_id = add_folder.created.front();

    const auto add_slider = session.operators().run(scene_add_object_operator, {
        {"type", std::string(gui_slider_type)},
        {"parent", folder_id},
        {"label", std::string("Gain")},
        {"value", std::int64_t{1}},
    });
    check(add_slider && add_slider.created.size() == 1, "gui_slider parented under gui_folder");

    check(session.operators().run(scene_set_visible_operator, {
        {"object", cloud_id},
        {"visible", false},
    }).done, "scene.set_visible updated visible property");

    check(session.document().contains(cloud_id), "point_cloud object exists");
    const auto* vis = std::get_if<bool>(session.document().get(cloud_id, object_visible_property));
    check(vis && !*vis, "point_cloud hidden");

    const auto temp = std::filesystem::temp_directory_path() /
        ("rmlui_visual_session_v3_test" + std::string(project_extension));
    std::string error;
    check(session.save_project_as(temp, &error), error.c_str());

    std::ifstream in(temp, std::ios::binary);
    char magic[4] = {};
    in.read(magic, 4);
    in.close();
    check(magic[0] == 'R' && magic[1] == 'V' && magic[2] == 'I' && magic[3] == 'S',
        "session saved RVIS v3 binary container for document with Blob");

    session.new_project();
    check(session.document().roots().empty(), "new_project cleared document");
    check(session.open_project(temp, &error), error.c_str());
    check(session.document().contains(cloud_id), "open_project restored point_cloud");
    const auto* reloaded_points = std::get_if<Blob>(session.document().get(cloud_id, "points"));
    check(reloaded_points && *reloaded_points == points && *reloaded_points->data == *points.data,
        "reloaded points blob matches SHA-256 and bytes");

    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
}

void stream_overrides_bypass_undo_and_prune() {
    Session session;
    const auto add = session.operators().run(scene_add_object_operator, {
        {"type", std::string(box_object_type)},
        {"name", std::string("Rig")},
    });
    check(add && add.created.size() == 1, "added rig box");
    const std::string rig = add.created.front();

    session.undo().mark_saved(session.undo().state());
    const auto saved_state = session.undo().state();
    const auto doc_rev = session.document().revision();

    Transform live;
    live.translation = {4.0, 5.0, 6.0};
    session.set_stream_override(rig, object_transform_property, live);
    check(session.stream_revision() == 1, "stream revision incremented");
    check(session.document().revision() == doc_rev, "stream override did not bump document revision");
    check(session.undo().state() == saved_state && !session.undo().modified(),
        "stream override left undo stack and dirty state untouched");

    const auto* effective = std::get_if<Transform>(session.effective_property(rig, object_transform_property));
    check(effective && near(effective->translation.x, 4.0) && near(effective->translation.z, 6.0),
        "effective_property reads streamed transform");

    const auto* stored = std::get_if<Transform>(session.evaluated().get(rig, object_transform_property));
    check(stored && near(stored->translation.x, 0.0), "evaluated view remains untouched");

    check(session.clear_stream_override(rig, object_transform_property), "clear_stream_override returned true");
    check(session.stream_overrides().empty(), "stream_overrides cleared");
    const auto* restored = std::get_if<Transform>(session.effective_property(rig, object_transform_property));
    check(restored && near(restored->translation.x, 0.0), "effective_property fell back to evaluated transform");

    session.set_stream_override(rig, object_transform_property, live);
    check(session.operators().run(delete_object_operator, {{"object", rig}}).done, "remove rigged object");
    check(session.stream_overrides().empty(), "removing object pruned its stream overrides");
}

#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
void web_bridge_lifecycle() {
    Session session;
    const auto cube = session.operators().run(add_object_operator).created.front();
    session.selection().select(cube);

    std::string error;
    WebBridgeOptions options;
    options.host = "127.0.0.1";
    options.port = 0;
    check(session.start_web(std::move(options), &error), error.c_str());
    check(session.web_running() && session.web_port() > 0, "web bridge started on ephemeral port");
    check(!session.web_url().empty(), "web_url non-empty");
    session.tick();
    session.stop_web();
    check(!session.web_running(), "web bridge stopped cleanly");
}
#endif

} // namespace

int main() {
    try {
        scene_and_undo();
        inspector_timeline_and_project();
        canonical_types_and_binary_project();
        stream_overrides_bypass_undo_and_prune();
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        web_bridge_lifecycle();
#endif
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
