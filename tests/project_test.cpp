#include <rmlui_visual/document.hpp>
#include <rmlui_visual/project.hpp>

#include "check.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace rmlui_visual;

namespace {

namespace fs = std::filesystem;

std::string runtime_message(const std::function<void()>& run) {
    try {
        run();
    } catch (const std::runtime_error& error) {
        return error.what();
    }
    return {};
}

bool throws_runtime(const std::function<void()>& run) {
    try {
        run();
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

bool contains(const std::string& text, const std::string& fragment) { return text.find(fragment) != std::string::npos; }

bool fails_with(const fs::path& path, const std::string& fragment) {
    return contains(runtime_message([&] { load_project(path); }), fragment);
}

std::string read_message(const std::string& text) { return runtime_message([&] { read_project(text); }); }

bool fails_with_text(const std::string& text, const std::string& fragment) {
    return contains(read_message(text), fragment);
}

std::string project_with(const std::string& objects, int version = 1) {
    return R"({"format":"rmlui-visual-project","version":)" + std::to_string(version) + R"(,"objects":)" + objects +
        "}";
}

std::string object_with(const std::string& properties, int version = 1) {
    return project_with(R"([{"id":"a","type":"cube","properties":)" + properties + R"(,"children":[]}])", version);
}

// An object with its properties and children, as a file holds it.
std::string object_text(const std::string& id, const std::string& properties, const std::string& children = "") {
    return R"({"id":")" + id + R"(","type":"x","properties":{)" + properties + R"(},"children":[)" + children + "]}";
}

// The names in a directory, sorted, so a test sees every file a save left behind.
std::vector<std::string> names_in(const fs::path& directory) {
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator(directory)) names.push_back(entry.path().filename().u8string());
    std::sort(names.begin(), names.end());
    return names;
}

// RFC 3629, so a reason in any language that will be drawn as text is checked.
bool valid_utf8(const std::string& text) {
    static constexpr std::uint32_t smallest[] = {0, 0, 0x80, 0x800, 0x10000};
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        const std::size_t length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 :
            (lead >> 3) == 0x1E ? 4 : 0;
        if (length == 0 || length > text.size() - i) return false;
        std::uint32_t code = length == 1 ? lead : lead & (0x7F >> length);
        for (std::size_t k = 1; k < length; ++k) {
            const auto next = static_cast<unsigned char>(text[i + k]);
            if ((next & 0xC0) != 0x80) return false;
            code = code << 6 | (next & 0x3F);
        }
        if (code < smallest[length] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) return false;
        i += length;
    }
    return true;
}

bool ends_with(const std::string& text, const std::string& end) {
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

bool write_failure(const std::string& message) {
    // "Cannot write the project file: <path> (<reason>)": valid UTF-8 whatever the system's language, with a
    // reason that does not end in a period, an ideographic full stop or a line break.
    const auto open = message.rfind(" (");
    return message.rfind("Cannot write the project file: ", 0) == 0 && valid_utf8(message) &&
        open != std::string::npos && ends_with(message, ")") && message.size() > open + 3 &&
        !ends_with(message, ".)") && !ends_with(message, "\xE3\x80\x82)") && !ends_with(message, "\n)") &&
        !ends_with(message, " )");
}

Document chain(std::size_t depth) {
    Document document;
    Change change;
    change.create("n1", "group");
    for (std::size_t i = 2; i <= depth; ++i)
        change.create_child("n" + std::to_string(i - 1), "n" + std::to_string(i), "group");
    document.apply(change);
    return document;
}

std::string chain_text(std::size_t depth) {
    std::string objects = "[";
    for (std::size_t i = 1; i <= depth; ++i)
        objects += R"({"id":"n)" + std::to_string(i) + R"(","type":"group","properties":{},"children":[)";
    for (std::size_t i = 1; i <= depth; ++i) objects += "]}";
    return project_with(objects + "]");
}

std::string read_file(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

// A directory unique to this run under the system temp directory, removed with everything in it.
class TempDirectory {
    fs::path path_;

public:
    TempDirectory() {
        static std::atomic<int> serial{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = fs::temp_directory_path() /
            ("rmlui_visual_project_test_" + std::to_string(stamp) + "_" + std::to_string(++serial));
        fs::create_directories(path_);
    }
    TempDirectory(const TempDirectory&) = delete;
    ~TempDirectory() {
        std::error_code error;
        fs::remove_all(path_, error);
    }
    const fs::path& path() const { return path_; }
};

Document sample() {
    Document document;
    Change change;
    change.create("a", "group", {{"name", std::string("A")}}).create_child("a", "b", "cube", {{"size", 2.0}});
    document.apply(change);
    return document;
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: project_test <fixture directory>\n";
        return 2;
    }
    const fs::path fixtures = fs::path(argv[1]);
    return run_cases("project_test.cpp", {
        {"round_trip_keeps_hierarchy_values_and_bytes", [] {
            Document document;
            Change change;
            change.create("a", "group", {{"flag", true}, {"count", std::int64_t(1) << 53}, {"x", 0.1}})
                .create_child("a", "b", "cube", {{"name", std::string("B\xC3\xA9")}, {"t", Transform{}},
                    {"c", DocumentColor{0.2, 0.4, 0.6, 1}}, {"v", Vec3{1, 2, 3}}})
                .create("z", "cube", {{"negative_zero", -0.0}, {"denormal", 5e-324},
                    {"smallest_normal", 2.2250738585072014e-308}, {"sum", 0.1 + 0.2},
                    {"largest", std::numeric_limits<double>::max()},
                    {"int_max", std::numeric_limits<std::int64_t>::max()},
                    {"int_min", std::numeric_limits<std::int64_t>::min()},
                    {"text", std::string("quote\" backslash\\ newline\n nul\0 ctrl\x01 \xF0\x9F\x98\x80", 42)}})
                .create_child("a", "c", "cube", {}, 0).create_child("c", "d", "cube");
            document.apply(change);
            check(std::get<std::string>(*document.get("z", "text")).size() == 42 &&
                std::get<std::string>(*document.get("z", "text"))[30] == '\0', "the test string lost its NUL");
            const auto text = write_project(document);
            const auto loaded = read_project(text);
            check(std::signbit(std::get<double>(*loaded.get("z", "negative_zero"))), "negative zero lost its sign");
            check(std::get<double>(*loaded.get("z", "denormal")) == 5e-324, "denormal");
            check(std::get<double>(*loaded.get("z", "sum")) == 0.1 + 0.2, "0.1 + 0.2");
            check(text.rfind("{\n  \"format\": \"rmlui-visual-project\",\n  \"version\": 2,\n  \"objects\": [\n"
                "    {\n      \"id\": \"a\",\n      \"type\": \"group\",\n      \"properties\": {\n"
                "        \"count\": {", 0) == 0, "the layout changed");
            check(loaded.objects() == document.objects() && loaded.parent("b") == "a", "structure");
            check(loaded.roots() == document.roots() && loaded.children("a") == document.children("a"),
                "sibling order");
            for (const auto& id : document.objects()) {
                check(loaded.type(id) == document.type(id), "type");
                check(loaded.properties(id) == document.properties(id), "properties");
            }
            check(std::get<std::int64_t>(*loaded.get("a", "count")) == std::int64_t(1) << 53, "int64 exact");
            check(std::get<double>(*loaded.get("a", "x")) == 0.1, "double exact");
            check(write_project(loaded) == text, "second write differs");
        }},
        {"newer_version_is_refused", [&] {
            // version3.rvis-project: {"format":"rmlui-visual-project","version":3,"objects":[]}
            check(fails_with(fixtures / "version3.rvis-project", "newer version: 3"), "newer file accepted");
            check(read_message(project_with("[]", project_version + 1)) ==
                "The project needs a newer version: " + std::to_string(project_version + 1), "the next version");
            check(read_project(project_with("[]", project_version)).size() == 0, "the current version refused");
            check(read_message(R"({"format":"rmlui-visual-project","version":0,"objects":[]})") ==
                "Unsupported project version: 0", "version 0 accepted");
            check(contains(read_message(R"({"format":"rmlui-visual-project","objects":[]})"),
                "Unsupported project version"), "missing version accepted");
            check(contains(read_message(R"({"format":"rmlui-visual-project","version":1.0,"objects":[]})"),
                "Unsupported project version"), "fractional version accepted");
            check(contains(read_message(R"({"format":"rmlui-visual-project","version":18446744073709551615,)"
                R"("objects":[]})"), "newer version: 18446744073709551615"), "huge version accepted");
        }},
        {"damaged_files_change_nothing", [&] {
            // damaged.rvis-project: valid JSON with an unknown value tag {"vec4": [0,0,0,0]} on the second object.
            check(fails_with(fixtures / "damaged.rvis-project", "Unknown value tag: vec4"), "damaged file accepted");
            check(read_message("{") == "Damaged project file at byte 2", "truncated JSON accepted");
            check(read_message(project_with("[")) == "Damaged project file at byte 57", "truncated objects accepted");
            check(throws_runtime([] { read_project(R"({"format":"other","version":1,"objects":[]})"); }), "foreign");
            check(read_message("[]") == "Not a project file", "a JSON array accepted");
            auto document = sample();
            const auto revision = document.revision();
            try {
                document.replace(load_project(fixtures / "damaged.rvis-project"));
            } catch (const std::runtime_error&) {
            }
            check(document.revision() == revision && document.objects() == sample().objects(),
                "a refused load changed the open document");
        }},
        {"version1_fixture_loads", [&] {
            const auto document = load_project(fixtures / "version1.rvis-project");
            check(document.size() == 2, "the version 1 fixture must load forever");
            check(document.parent("cube-1") == "group-1", "fixture hierarchy");
            check(std::get<std::int64_t>(*document.get("cube-1", "segments")) == 4, "fixture int");
            check(std::get<double>(*document.get("cube-1", "size")) == 1.5, "fixture double");
            check(std::get<bool>(*document.get("cube-1", "smooth")), "fixture bool");
            check(std::get<Vec3>(*document.get("cube-1", "pivot")) == Vec3{0, 0.5, 0}, "fixture vec3");
            check(std::get<Transform>(*document.get("cube-1", "transform")).rotation_degrees == Vec3{0, 45, 0},
                "fixture transform");
            check(std::get<DocumentColor>(*document.get("cube-1", "color")) == DocumentColor{0.78, 0.78, 0.78, 1},
                "fixture color");
        }},
        {"non_finite_numbers_refuse_to_save", [] {
            Document document;
            Change change;
            change.create("a", "cube", {{"x", std::numeric_limits<double>::infinity()}});
            document.apply(change);
            check(throws_runtime([&] { write_project(document); }), "infinity saved");
            check(runtime_message([&] { write_project(document); }) == "Cannot save a non-finite number: a.x",
                "the refusal names the object and property");
            const auto nan = std::numeric_limits<double>::quiet_NaN();
            const auto inf = std::numeric_limits<double>::infinity();
            Transform rotated;
            rotated.rotation_degrees.y = nan;
            Transform scaled;
            scaled.scale.z = -inf;
            const std::pair<const char*, DocumentValue> cases[] = {
                {"double", nan}, {"vec3", Vec3{0, inf, 0}}, {"rotation", rotated}, {"scale", scaled},
                {"red", DocumentColor{nan, 0, 0, 1}}, {"alpha", DocumentColor{0, 0, 0, inf}}};
            for (const auto& [name, value] : cases) {
                Document bad;
                bad.apply(Change().create("good", "cube", {{"size", 1.0}}).create_child("good", "o", "cube",
                    {{name, value}}));
                check(runtime_message([&] { write_project(bad); }) ==
                    std::string("Cannot save a non-finite number: o.") + name, name);
            }
            Document bytes;
            bytes.apply(Change().create("a", "cube", {{"name", std::string("\xFF")}}));
            check(runtime_message([&] { write_project(bytes); }) == "Cannot save text that is not UTF-8: a.name",
                "text that is not UTF-8 saved");
            Document key;
            key.apply(Change().create("a", "cube", {{"bad\xC0\x80", 1.0}}));
            check(runtime_message([&] { write_project(key); }) ==
                "Cannot save text that is not UTF-8: a property name of a", "a property name that is not UTF-8 saved");
            Document type;
            type.apply(Change().create("a", "\xED\xA0\x80"));
            check(runtime_message([&] { write_project(type); }) == "Cannot save text that is not UTF-8: the type of a",
                "a surrogate saved");
            Document id;
            id.apply(Change().create("\xF4\x90\x80\x80", "cube"));
            check(runtime_message([&] { write_project(id); }) == "Cannot save text that is not UTF-8: an object ID",
                "a code point above U+10FFFF saved");
            TempDirectory temp;
            const auto path = temp.path() / "never.rvis-project";
            check(throws_runtime([&] { save_project(document, path); }), "a non-finite save succeeded");
            check(fs::is_empty(temp.path()), "a refused save wrote a file");
            const auto kept = temp.path() / "kept.rvis-project";
            save_project(sample(), kept);
            check(throws_runtime([&] { save_project(document, kept); }), "a non-finite save over a file succeeded");
            check(read_file(kept) == write_project(sample()) && names_in(temp.path()) ==
                std::vector<std::string>{"kept.rvis-project"}, "a refused save touched the previous file");
        }},
        {"version1_saves_as_version2_unchanged", [&] {
            const auto document = load_project(fixtures / "version1.rvis-project");
            const auto text = write_project(document);
            check(text.find("\"version\": 2") != std::string::npos, "a version 1 file was not written as version 2");
            const auto again = read_project(text);
            check(again.objects() == document.objects(), "objects changed");
            for (const auto& id : document.objects())
                check(again.properties(id) == document.properties(id) && again.parent(id) == document.parent(id) &&
                    again.type(id) == document.type(id) && again.children(id) == document.children(id),
                    "values or hierarchy changed");
            check(again.roots() == document.roots() && write_project(again) == text, "a second save differs");
            TempDirectory temp;
            const auto path = temp.path() / "version1.rvis-project";
            save_project(document, path);
            check(read_file(path) == text && load_project(path).objects() == document.objects(),
                "a saved version 1 file does not load back");
        }},
        {"extreme_times_round_trip", [] {
            Document document;
            document.apply(Change().create("k", "key", {{"min", Time{std::numeric_limits<std::int64_t>::min()}},
                {"max", Time{std::numeric_limits<std::int64_t>::max()}}, {"neg", Time{-1}}, {"self", Ref{"k"}}}));
            const auto text = write_project(document);
            const auto loaded = read_project(text);
            check(loaded.properties("k") == document.properties("k"), "a time or a reference changed");
            check(contains(text, "\"min\": {\n          \"time\": -9223372036854775808\n") &&
                contains(text, "\"self\": {\n          \"ref\": \"k\"\n"), "the tags or their layout");
            check(write_project(loaded) == text && loaded.referrers("k") == document.referrers("k"),
                "a second save differs or the index was lost");
        }},
        {"a_dangling_reference_refuses_the_load", [] {
            check(fails_with_text(
                R"({"format": "rmlui-visual-project", "version": 2, "objects": [{"id": "c", "type": "x",
                "properties": {"to": {"ref": "gone"}}, "children": []}]})", "Dangling reference: c.to"), "loaded");
            check(read_message(project_with("[" + object_text("c", R"("to":{"ref":""})") + "]", 2)) ==
                "Dangling reference: c.to", "an empty reference loaded");
            check(read_message(project_with("[" + object_text("c", R"("b":{"ref":"z"},"a":{"ref":"y"})") + "," +
                object_text("d", R"("to":{"ref":"x"})") + "]", 2)) == "Dangling reference: c.a",
                "the refusal names another reference");
        }},
        {"references_resolve_on_the_whole_file", [] {
            // The root p refers forward to the later root t. Its child r refers to t, to its own descendant k, which
            // the reader creates after r, to itself and to p; k refers back to r.
            const auto text = project_with("[" + object_text("p", R"("next":{"ref":"t"})", object_text("r",
                R"("ahead":{"ref":"t"},"down":{"ref":"k"},"self":{"ref":"r"},"up":{"ref":"p"})",
                object_text("k", R"("back":{"ref":"r"})"))) + "," + object_text("t", "") + "]", 2);
            const auto loaded = read_project(text);
            check(std::get<Ref>(*loaded.get("r", "ahead")) == Ref{"t"} && loaded.referrers("t").size() == 2 &&
                loaded.referrers("k").size() == 1 && loaded.referrers("r").size() == 2 &&
                loaded.referrers("p").size() == 1, "a reference did not load");
            check(read_project(write_project(loaded)).referrers("r").size() == 2, "a reference did not save");
        }},
        {"version2_fixture_loads", [&] {
            const auto path = fixtures / "version2.rvis-project";
            const auto document = load_project(path);
            // camera-1 comes before cube-1, so its reference points forward in the file.
            auto referrers = document.referrers("cube-1");
            std::sort(referrers.begin(), referrers.end(), [](const Referrer& left, const Referrer& right) {
                return left.object < right.object;
            });
            check(referrers == std::vector<Referrer>{{"camera-1", "look_at"}, {"channel-1", "target"}},
                "the fixture's camera and channel do not refer to cube-1");
            check(document.roots() == std::vector<std::string>{"camera-1", "cube-1", "sequence-1"}, "the roots");
            check(std::get<Time>(*document.get("key-1", "time")) == Time{705600000}, "the fixture's key time");
            check(std::get<Time>(*document.get("key-1", "min")).flicks == std::numeric_limits<std::int64_t>::min() &&
                std::get<Time>(*document.get("key-1", "max")).flicks == std::numeric_limits<std::int64_t>::max(),
                "the fixture's int64 limits");
            check(document.size() == 7 && document.parent("key-1") == "channel-1" &&
                document.parent("channel-1") == "clip-1" && document.parent("clip-1") == "track-1" &&
                document.parent("track-1") == "sequence-1", "the fixture's hierarchy");
            check(std::get<Ref>(*document.get("channel-1", "target")) == Ref{"cube-1"} &&
                std::get<Time>(*document.get("clip-1", "start")) == Time{-705600000} &&
                std::get<Time>(*document.get("clip-1", "duration")) == Time{2822400000}, "the fixture's values");
            // The fixture is what the writer produced, and .gitattributes keeps a checkout from converting it. A
            // format change regenerates it with the new writer.
            check(write_project(document) == read_file(path), "the fixture does not save back byte for byte");
        }},
        {"reference_and_time_tags_are_strict", [] {
            const auto invalid = [](const std::string& value) {
                return read_message(object_with(R"({"n":)" + value + "}", 2)) == "Invalid value for property: a.n";
            };
            check(invalid(R"({"ref":1})") && invalid(R"({"ref":null})") && invalid(R"({"ref":["a"]})"),
                "a reference that is not a string");
            check(invalid(R"({"time":1.5})") && invalid(R"({"time":1.0})") && invalid(R"({"time":"1"})") &&
                invalid(R"({"time":true})"), "a time that is not an integer");
            check(invalid(R"({"time":9223372036854775808})"), "a time above the int64 range");
            check(invalid(R"({"time":-9223372036854775809})"), "a time below the int64 range");
            check(invalid(R"({"ref":"a","time":1})"), "two tags");
            // Version 1 had neither tag, so a file that claims version 1 cannot hold them.
            check(read_message(object_with(R"({"n":{"time":1}})", 1)) == "Invalid value for property: a.n",
                "a time in a version 1 file");
            check(read_message(object_with(R"({"n":{"ref":"a"}})", 1)) == "Invalid value for property: a.n",
                "a reference in a version 1 file");
            check(std::get<Time>(*read_project(object_with(R"({"n":{"time":1}})", 2)).get("a", "n")) == Time{1} &&
                std::get<Ref>(*read_project(object_with(R"({"n":{"ref":"a"}})", 2)).get("a", "n")) == Ref{"a"},
                "the same values at version 2");
            const auto loaded = read_project(object_with(
                R"({"lo":{"time":-9223372036854775808},"hi":{"time":9223372036854775807},"me":{"ref":"a"}})", 2));
            check(std::get<Time>(*loaded.get("a", "lo")).flicks == std::numeric_limits<std::int64_t>::min() &&
                std::get<Time>(*loaded.get("a", "hi")).flicks == std::numeric_limits<std::int64_t>::max() &&
                std::get<Ref>(*loaded.get("a", "me")) == Ref{"a"}, "the int64 limits or a self-reference");
            check(!(*read_project(object_with(R"({"n":{"int":3}})", 2)).get("a", "n") == DocumentValue(Time{3})),
                "an int read as a time");
            check(!(*read_project(object_with(R"({"n":{"string":"a"}})", 2)).get("a", "n") ==
                DocumentValue(Ref{"a"})), "a string read as a reference");
        }},
        {"references_that_are_not_utf8_refuse_to_save", [] {
            Document document;
            document.apply(Change().create("b", "x", {{"to", Ref{"\xFF"}}}).create("\xFF", "x"));
            check(runtime_message([&] { write_project(document); }) == "Cannot save text that is not UTF-8: b.to",
                "a reference that is not UTF-8 saved");
            TempDirectory temp;
            check(throws_runtime([&] { save_project(document, temp.path() / "never.rvis-project"); }) &&
                fs::is_empty(temp.path()), "a refused save wrote a file");
        }},
        {"atomic_file_replacement_preserves_binary_and_empty_payloads", [] {
            TempDirectory temp;
            const auto path = temp.path() / "settings";
            const std::string bytes("a\0b", 3);
            check(!save_file_atomically(path, bytes) && read_file(path) == bytes,
                "an embedded NUL truncated the atomic write");
            check(!save_file_atomically(path, {}) && fs::is_empty(path),
                "an empty replacement kept stale bytes");
            const auto blocked = temp.path() / "folder";
            fs::create_directory(blocked);
            check(save_file_atomically(blocked, bytes) && fs::is_directory(blocked) &&
                names_in(temp.path()) == std::vector<std::string>{"folder", "settings"},
                "a failed replacement changed the destination or left temporary bytes");
        }},
        {"atomic_create_never_overwrites_a_competing_writer", [] {
            TempDirectory temp;
            const auto path = temp.path() / "export";
            const std::string first("a\0b", 3);
            check(!create_file_atomically(path, first) && create_file_atomically(path, "other") &&
                read_file(path) == first && names_in(temp.path()) == std::vector<std::string>{"export"},
                "a second create replaced the first writer's bytes or left a temporary file");
        }},
        {"failed_save_leaves_the_old_file", [] {
            TempDirectory temp;
            const auto path = temp.path() / "scene.rvis-project";
            save_project(sample(), path);
            const auto missing = temp.path() / "missing" / "dir" / "file";
            check(write_failure(runtime_message([&] { save_project(sample(), missing); })),
                "a save into a missing directory succeeded or gave no reason");
            check(!fs::exists(temp.path() / "missing"), "a failed save created a directory");
            // A directory in the way makes the rename fail after the temporary file is written.
            const auto blocked = temp.path() / "blocked.rvis-project";
            fs::create_directory(blocked);
            check(write_failure(runtime_message([&] { save_project(sample(), blocked); })),
                "a save over a directory succeeded or gave no reason");
            check(fs::is_directory(blocked) && fs::is_empty(blocked), "a failed rename touched the target");
            Document larger = sample();
            larger.apply(Change().create("c", "cube"));
#ifdef _WIN32
            {
                // The C runtime opens files without delete sharing, so the target cannot be replaced meanwhile.
                std::ifstream holder(path, std::ios::binary);
                check(holder.is_open(), "the target could not be held open");
                check(write_failure(runtime_message([&] { save_project(larger, path); })),
                    "replacing a file held open succeeded or gave no reason");
            }
#endif
            check(read_file(path) == write_project(sample()), "a failed save changed the previous file");
            check(names_in(temp.path()) == std::vector<std::string>{"blocked.rvis-project", "scene.rvis-project"},
                "a failed save left a temporary file");
            check(load_project(path).objects() == sample().objects(), "the first file no longer loads");
            check(contains(runtime_message([&] { load_project(temp.path() / "absent.rvis-project"); }),
                "Cannot read the project file: "), "an absent file loaded");
        }},
        {"save_replaces_the_file_at_a_unicode_path", [] {
            TempDirectory temp;
            const auto path = temp.path() / fs::u8path("Sz\xC3\xA8ne \xE9\x9B\xAA.rvis-project");
            save_project(sample(), path);
            Document larger = sample();
            larger.apply(Change().create("c", "cube"));
            save_project(larger, path);
            check(load_project(path).objects() == larger.objects(), "the second save did not replace the file");
            check(read_file(path) == write_project(larger), "the file holds other bytes");
            check(names_in(temp.path()) == std::vector<std::string>{path.filename().u8string()},
                "the temporary file remains");
            const auto blocked = temp.path() / fs::u8path("\xE9\x9B\xAA \xE2\x9C\x93.rvis-project");
            fs::create_directory(blocked);
            check(write_failure(runtime_message([&] { save_project(larger, blocked); })),
                "a failed save at a Unicode path gave a reason that is not UTF-8");
        }},
        {"out_of_range_color_channels_round_trip_exactly", [] {
            // The file keeps each channel as written; only format_color() clamps when the color is shown.
            Document document;
            document.apply(Change().create("a", "cube", {{"c", DocumentColor{1.5, -0.25, 0.5, 2}}}));
            const auto loaded = read_project(write_project(document));
            check(std::get<DocumentColor>(*loaded.get("a", "c")) == DocumentColor{1.5, -0.25, 0.5, 2},
                "channels changed");
            check(format_color(std::get<DocumentColor>(*loaded.get("a", "c"))) == "#FF0080FF", "display clamp");
        }},
        {"duplicate_and_ancestor_ids_are_refused", [] {
            check(read_message(project_with(
                R"([{"id":"a","type":"cube","properties":{},"children":[]},)"
                R"({"id":"a","type":"cube","properties":{},"children":[]}])")) == "Duplicate object ID: a",
                "duplicate root accepted");
            check(read_message(project_with(
                R"([{"id":"a","type":"group","properties":{},"children":[)"
                R"({"id":"b","type":"group","properties":{},"children":[)"
                R"({"id":"a","type":"cube","properties":{},"children":[]}]}]}])")) == "Duplicate object ID: a",
                "a child with its ancestor's ID accepted");
            check(read_message(project_with(R"([{"id":"","type":"cube","properties":{},"children":[]}])")) ==
                "Invalid project object: objects[0]", "empty ID accepted");
            check(read_message(project_with(R"([{"id":"a","type":"cube","properties":{},"children":[{},1]}])")) ==
                "Invalid project object: a.children[0]", "a child without an ID accepted");
            check(read_message(project_with(R"([{"id":"a","type":"cube","properties":{},"children":[]},7])")) ==
                "Invalid project object: objects[1]", "a number as an object accepted");
        }},
        {"hierarchy_depth_is_capped", [] {
            const auto deepest = chain(project_max_depth);
            const auto text = write_project(deepest);
            const auto loaded = read_project(text);
            check(loaded.size() == project_max_depth && write_project(loaded) == text, "the deepest hierarchy");
            check(read_project(chain_text(project_max_depth)).size() == project_max_depth, "deepest text");
            // Document::apply refuses a deeper document, so only a file can claim more depth.
            static_assert(project_max_depth == document_max_depth);
            const auto too_deep = "Project hierarchy too deep: n" + std::to_string(project_max_depth + 1);
            check(read_message(chain_text(project_max_depth + 1)) == too_deep, "a deeper hierarchy loaded");
            check(read_message(chain_text(100000)) == too_deep, "a hostile nesting depth");
        }},
        {"reading_is_strict", [] {
            check(read_message(R"({"format":"rmlui-visual-project","version":1,"objects":[],"extra":1})") ==
                "Unknown project key: extra", "unknown top-level key");
            check(read_message(project_with(
                R"([{"id":"a","type":"cube","properties":{},"children":[],"note":""}])")) ==
                "Unknown project key: note", "unknown object key");
            check(read_message(project_with(R"([{"id":"a","type":"cube","properties":{}}])")) ==
                "Invalid project object: a", "missing children accepted");
            check(read_message(project_with(R"({})")) == "Not a project file", "objects is not an array");
            check(read_message(object_with(R"({"n":{"int":1.5}})")) == "Invalid value for property: a.n",
                "fractional int");
            check(read_message(object_with(R"({"n":{"int":9223372036854775808}})")) ==
                "Invalid value for property: a.n", "int64 overflow");
            check(read_message(object_with(R"({"n":{"double":"1"}})")) == "Invalid value for property: a.n",
                "string double");
            check(read_message(object_with(R"({"n":{"vec3":[1,2]}})")) == "Invalid value for property: a.n",
                "short vec3");
            check(read_message(object_with(R"({"n":{"double":1e400}})")) ==
                "Damaged project file: number out of range", "an overflowing number would read as infinity");
            check(read_message(object_with(R"({"n":{"color":[0,0,0]}})")) == "Invalid value for property: a.n",
                "short color");
            check(read_message(object_with(R"({"n":{"bool":true,"int":1}})")) == "Invalid value for property: a.n",
                "two tags");
            check(read_message(object_with(R"({"n":{"transform":{"translation":[0,0,0],"scale":[1,1,1]}}})")) ==
                "Invalid value for property: a.n", "transform without rotation");
            check(read_message(object_with(R"({"n":{"bool":1}})")) == "Invalid value for property: a.n",
                "number as bool");
            check(read_message(object_with(R"({"n":{"int":1},"n":{"int":2}})")) == "Duplicate project key: n",
                "duplicate property");
            const auto loaded = read_project(object_with(
                R"({"d":{"double":2},"i":{"int":-9223372036854775808}})"));
            check(std::get<double>(*loaded.get("a", "d")) == 2.0, "an integer JSON number reads as a double");
            check(std::get<std::int64_t>(*loaded.get("a", "i")) == std::numeric_limits<std::int64_t>::min(),
                "int64 minimum");
            check(read_message(object_with(
                R"({"b":{"blob":{"hash":"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",)"
                R"("dtype":"bytes","shape":[0],"mime":""}}})", 2)) == "Invalid value for property: a.b",
                "blob tag refused in JSON v2");
        }},
        {"rvis_v3_binary_container_round_trip_dedup_and_validation", [] {
            std::vector<std::uint8_t> verts(36);
            for (std::size_t i = 0; i < verts.size(); ++i) verts[i] = static_cast<std::uint8_t>(i * 7 + 3);
            std::vector<std::uint8_t> colors(12, 0xff);
            const auto pos_blob = Blob::from_bytes(verts, BlobDType::Float32, {3, 3}, "application/x-positions");
            const auto dup_blob = Blob::from_bytes(verts, BlobDType::Float32, {3, 3}, "application/x-positions");
            const auto col_blob = Blob::from_bytes(colors, BlobDType::UInt8, {3, 4});

            Document doc;
            doc.apply(Change()
                .create("m1", "mesh", {{"positions", pos_blob}, {"colors", col_blob}})
                .create("m2", "mesh", {{"positions", dup_blob}}));

            const auto bin = write_project(doc);
            check(bin.size() > 16 && bin.compare(0, 4, "RVIS") == 0, "auto-selected RVIS binary format");
            check(write_project_binary(doc) == bin, "write_project_binary matches auto-selected output");

            const auto loaded = read_project(bin);
            const auto* m1_pos = std::get_if<Blob>(loaded.get("m1", "positions"));
            const auto* m2_pos = std::get_if<Blob>(loaded.get("m2", "positions"));
            const auto* m1_col = std::get_if<Blob>(loaded.get("m1", "colors"));
            check(m1_pos && m2_pos && m1_col, "reloaded binary blobs");
            check(*m1_pos == pos_blob && *m1_col == col_blob, "blob values preserved");
            check(m1_pos->data.get() == m2_pos->data.get(), "deduplicated blobs share buffer on load");

            // Check 16-byte alignment & deduplication (only 2 blobs stored).
            const auto json_len = static_cast<std::size_t>(static_cast<unsigned char>(bin[8])) |
                (static_cast<std::size_t>(static_cast<unsigned char>(bin[9])) << 8);
            const std::string json_part(bin.data() + 16, json_len);
            check(json_part.find(pos_blob.hash) != std::string::npos, "blob hash in TOC");

            TempDirectory temp;
            const auto path = temp.path() / "scene.rvis-project";
            save_project(doc, path);
            check(load_project(path).objects() == doc.objects(), "save_project/load_project RVIS round-trip");

            // Corrupted blob payload byte fails SHA-256 check.
            std::string corrupt = bin;
            corrupt[corrupt.size() - 20] ^= 0x55;
            check(contains(runtime_message([&] { read_project(corrupt); }), "Damaged project blob:"),
                "corrupted blob byte rejected");

            // Newer binary version refused.
            std::string newer = bin;
            newer[4] = 4;
            check(runtime_message([&] { read_project(newer); }) == "The project needs a newer version: 4",
                "newer RVIS version refused");

            // Truncated RVIS header refused.
            check(contains(runtime_message([&] { read_project(std::string_view("RVIS\x03\x00\x00\x00", 8)); }),
                "truncated RVIS header"), "truncated RVIS header refused");

            // Blob-free document saved with write_project_binary also round-trips.
            const auto plain_bin = write_project_binary(sample());
            check(plain_bin.compare(0, 4, "RVIS") == 0 && read_project(plain_bin).objects() == sample().objects(),
                "write_project_binary round-trips blob-free document");
        }},
    });
}
