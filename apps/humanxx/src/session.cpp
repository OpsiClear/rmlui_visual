#include "intents.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace hx {
namespace {

using Clock = std::chrono::steady_clock;
using Point = std::array<double, 3>;  // World metres

constexpr auto retry_interval = std::chrono::seconds(3);
// A turning 3D view shows drafts until it has been still for this long.
constexpr auto settle_time = std::chrono::milliseconds(150);
constexpr double closest_zoom = 40, focus_width = .18;

struct Mode {
    std::string_view id, title;
    std::string_view contrast;  // What Compare shows beside it
    double tr = 0, te = 0;      // ms, for sequences with an echo
};
constexpr Mode modes[] = {
    {"mri_t1w", "T1w MRI", "mri_t2w", 550, 14},
    {"mri_t2w", "T2w MRI", "mri_t1w", 3000, 95},
    {"mri_flair", "FLAIR MRI", "mri_t2w", 9000, 100},
    {"mri_dwi", "DWI", "mri_adc", 3000, 55},
    {"mri_adc", "ADC map", "mri_dwi", 3000, 55},
    {"ct_vmi", "CT", "mri_t1w"},
    {"ct_zeff", "Z-eff map", "ct_vmi"},
    {"ultrasound", "Ultrasound", "mri_t1w"},
    {"dce_mri", "DCE MRI", "mri_t1w"},
    {"cta", "CTA", "ct_vmi"},
    {"cryosection", "Cryosection", "mri_t1w"},
    {"micro", "Histology", "cryosection"},
    {"thermal", "Temperature map", "mri_t1w"},
    {"elastography", "Elastography", "mri_t2w"},
    {"oct", "OCT", "cryosection"},
    {"dot", "DOT", "mri_t1w"},
};

struct Region {
    std::string_view id, title;
};
constexpr Region regions[] = {{"WholeBody", "Whole body"}, {"HeadBrainEye", "Head"}, {"ThoraxBreast", "Chest"},
    {"AbdomenLiver", "Abdomen"}, {"Forearm", "Forearm"}};

// The world axes of an image. Rows run against the second one: anterior or superior is up.
struct Plane {
    std::string_view id;
    std::size_t across, down, through;
};
constexpr Plane planes[] = {{"axial", 0, 1, 2}, {"coronal", 0, 2, 1}, {"sagittal", 1, 2, 0}};
constexpr const Plane& axial = planes[0];

struct HuWindow {
    std::string_view id;
    int width, centre;
};
constexpr HuWindow windows[] = {{"Soft tissue", 400, 40}, {"Bone", 1800, 400}, {"Lung", 1500, -600}, {"Brain", 80, 40}};

// Studio leaves out the skin below an opacity of .15, and a region's muscle wall below .05. No layer has translucent
// skin: a pick returns the nearest surface, so every click would land on it.
struct Layer {
    std::string_view id;
    double shell;
    bool muscles = false, organs = false;
    const char* dissection = nullptr;  // Isolates one network among translucent bones
};
constexpr Layer layers[] = {
    {"Anatomy", 0, false, true},
    {"Skeleton", 0},
    {"Muscle", .1, true},
    {"Vessels", 0, false, false, "vascularDissection"},
    {"Nerves", 0, false, false, "nervousDissection"},
    {"Skin", 1},
};

template <class Row, std::size_t N>
const Row* find(const Row (&rows)[N], std::string_view id) {
    const auto* end = rows + N;
    const auto* row = std::find_if(rows, end, [&](const Row& candidate) { return candidate.id == id; });
    return row == end ? nullptr : row;
}

std::string title(const Controls& c) { return std::string(find(modes, c.mode)->title); }

bool mri(const Controls& c) { return c.mode.compare(0, 4, "mri_") == 0; }
bool ct(const Controls& c) { return c.mode.compare(0, 3, "ct_") == 0; }
bool ultrasound(const Controls& c) { return c.mode == "ultrasound"; }
bool scanner(const Controls& c) { return mri(c) || ct(c) || ultrasound(c); }
bool flair(const Controls& c) { return c.mode == "mri_flair"; }
bool diffusion(const Controls& c) { return c.mode == "mri_dwi" || c.mode == "mri_adc"; }
// Without realism the ADC map is the tissue's own diffusivity, which has no echo.
bool echo(const Controls& c) { return mri(c) && (c.realism || c.mode != "mri_adc"); }
bool attenuation(const Controls& c) { return c.mode == "ct_vmi" || c.mode == "cta"; }
bool contrast(const Controls& c) { return c.mode == "dce_mri" || c.mode == "cta"; }
// Shows blood flow or contrast, which advance without changing the anatomy.
bool perfused(const Controls& c) { return ultrasound(c) || contrast(c); }
// OCT scans one site on the skin, and histology is always shown at its own scale.
bool movable(const Controls& c) { return c.mode != "oct"; }
bool scalable(const Controls& c) { return movable(c) && c.mode != "micro"; }
bool axial_only(const Controls& c) { return c.mode == "oct" || c.mode == "dot"; }
// Cuts the plane that was asked for. An axial ultrasound probe is steered out of it.
bool planar(const Controls& c) { return scalable(c) && !(ultrasound(c) && c.plane == axial.id); }

// A number in Controls. It is sent, and can be changed, only while it applies to the scan.
struct Setting {
    std::string_view id;
    const char* key;  // Studio's name for it
    double Controls::*value;
    double low, high;
    bool (*applies)(const Controls&);
};
constexpr Setting settings[] = {
    {"slice", "sliceFrac", &Controls::slice, 0, 1, [](const Controls&) { return true; }},
    {"zoom", "zoom", &Controls::zoom, 1, closest_zoom, scalable},
    {"panX", "panX", &Controls::panX, -.5, .5, movable},
    {"panY", "panY", &Controls::panY, -.5, .5, movable},
    {"thickness", "sliceThicknessMm", &Controls::thickness, 0, 10,
        [](const Controls& c) { return c.realism && (mri(c) || ct(c)); }},
    {"tr", "mriTrMs", &Controls::tr, 50, 6000, echo},
    {"te", "mriTeMs", &Controls::te, 1, 250, echo},
    {"ti", "mriTiMs", &Controls::ti, 100, 4000, flair},
    {"bValue", "bValue", &Controls::bValue, 0, 2500, [](const Controls& c) { return diffusion(c) && echo(c); }},
    {"noise", "mriNoiseSigma", &Controls::noise, 0, .1, [](const Controls& c) { return c.realism && mri(c); }},
    {"energy", "vmiKeV", &Controls::energy, 40, 140, attenuation},
    {"photons", "ctPhotons", &Controls::photons, 1e4, 1e6, [](const Controls& c) { return c.realism && ct(c); }},
    {"frequency", "usFrequencyMHz", &Controls::frequency, 2, 12, ultrasound},
    {"range", "usRangeDb", &Controls::range, 30, 90, ultrasound},
    {"time", "timeSec", &Controls::time, 0, 180, contrast},
};

struct Limits {
    double low, high;
};

Limits limits(const Setting& setting, const Controls& c) {
    if (setting.value == &Controls::tr && flair(c)) return {3000, 12000};
    if (setting.value == &Controls::bValue && c.mode == "mri_adc") return {50, setting.high};
    return {setting.low, setting.high};
}

// The echo, and in FLAIR the inversion, must end before TR. The setting being changed gives way, not the others.
Limits timing(const Setting& setting, const Controls& c) {
    auto within = limits(setting, c);
    const double ti = flair(c) ? c.ti : 0;
    if (setting.value == &Controls::tr) within.low = std::max(within.low, c.te + ti + 1);
    if (setting.value == &Controls::te) within.high = std::min(within.high, c.tr - ti - 1);
    if (setting.value == &Controls::ti) within.high = std::min(within.high, c.tr - c.te - 1);
    return within;
}

// Loads what defines the sequence. Position, window and receiver settings carry over.
void reset_mode_defaults(Controls& c, const Mode& mode) {
    const bool was_ct = ct(c);
    c.mode = mode.id;
    if (mode.tr > 0) {
        c.tr = mode.tr;
        c.te = mode.te;
        c.ti = 2500;
        c.bValue = 850;
    }
    if (ct(c) != was_ct) c.thickness = ct(c) ? 1 : 3;
}

Json section_request(const Controls& c) {
    Json body{{"mode", c.mode}, {"plane", c.plane}, {"size", c.size}};
    for (const auto& setting : settings)
        if (setting.applies(c)) body[setting.key] = c.*setting.value;
    if (scanner(c)) body["scannerRealism"] = c.realism;
    if (diffusion(c)) body["mriDirection"] = c.direction;
    if (attenuation(c)) {
        const auto& window = *find(windows, c.window);
        body["windowWidthHu"] = window.width;
        body["windowCenterHu"] = window.centre;
    }
    return body;
}

Json volume_request(const Layer& layer, const Json& orbit, bool draft, bool subsurface) {
    Json body{
        // Standard shows only the nearest surface, so translucent bones need Path.
        {"mode", layer.dissection ? "path" : "standard"}, {"samples", draft ? 4 : 16},
        {"width", draft ? 480 : 960}, {"height", draft ? 360 : 720},
        {"shellOpacity", layer.shell}, {"showSkeleton", true}, {"showMuscles", layer.muscles},
        {"showOrgans", layer.organs}, {"showLymphatics", layer.organs},
        {"includeNetworks", layer.dissection != nullptr}, {"showNerves", layer.id == "Nerves"},
        // Studio stores this with the head, so any other value would change the subject.
        {"includeSubsurface", subsurface},
    };
    if (layer.dissection) body[layer.dissection] = true;
    if (!orbit.is_null()) body.update(orbit);
    return body;
}

// Where an image looks. A point marks the same anatomy in every image with an equal view.
Json section_view(const Controls& c) {
    Json view{{"plane", c.plane}, {"slice", c.slice}, {"zoom", c.zoom}, {"panX", c.panX}, {"panY", c.panY}};
    if (!planar(c)) view["mode"] = c.mode;
    return view;
}

// Also the part of a request that repeats this camera.
Json camera(const Json& capture) {
    Json view;
    for (const char* key : {"yaw", "pitch", "distance", "vfovDeg"}) view[key] = capture.at(key).get<double>();
    view["target"] = capture.at("target").get<Point>();
    return view;
}

// What requests need from a state snapshot. Display keeps all of it.
struct Subject {
    std::string region;
    Point low{}, high{};
    std::uint64_t scene = 0;
    bool subsurface = false;

    double extent(std::size_t axis) const { return high[axis] - low[axis]; }
    double middle(std::size_t axis) const { return (low[axis] + high[axis]) / 2; }
    // Sections are square, as wide as the longer of their axes.
    double width(const Plane& plane) const { return std::max(extent(plane.across), extent(plane.down)); }
};

Subject read_subject(const Json& state) {
    Subject subject;
    state.at("region").get_to(subject.region);
    state.at("restBoundsMin").get_to(subject.low);
    state.at("restBoundsMax").get_to(subject.high);
    state.at("stats").at("sceneRevision").get_to(subject.scene);
    state.at("gnmHeadParams").at("includeSubsurface").get_to(subject.subsurface);
    return subject;
}

// A world point in the units of a section request: along the normal, then from the middle in field widths.
struct Position {
    double slice, x, y;
};

Position locate(const Subject& subject, const Plane& plane, const Point& at) {
    const double width = subject.width(plane);
    return {(at[plane.through] - subject.low[plane.through]) / subject.extent(plane.through),
        (at[plane.across] - subject.middle(plane.across)) / width,
        (subject.middle(plane.down) - at[plane.down]) / width};
}

Point view_centre(const Subject& subject, const Controls& c) {
    const auto& plane = *find(planes, c.plane);
    Point at{};
    at[plane.through] = subject.low[plane.through] + c.slice * subject.extent(plane.through);
    at[plane.across] = subject.middle(plane.across) + c.panX * subject.width(plane);
    at[plane.down] = subject.middle(plane.down) - c.panY * subject.width(plane);
    return at;
}

// The point that the user asks about.
struct Mark {
    double u = 0, v = 0;
    Json view;
    bool read = false;  // Or it continues one that was
};

bool same_point(const Mark& a, const Mark& b) { return a.u == b.u && a.v == b.v && a.view == b.view; }

struct Reading {
    Json probe;
    bool tissue = false;
    std::optional<Point> position;  // Of the tissue
};

Reading read_probe(Json probe) {
    Reading reading;
    reading.tissue = probe.value("inside", probe.value("hit", false)) && !probe.value("auxiliary", false);
    const auto position = probe.find("worldPos");
    if (reading.tissue && position != probe.end()) reading.position = position->get<Point>();
    reading.probe = std::move(probe);
    return reading;
}

enum class Task { Sync, Rebuild, Acquire, Read };

// One exchange with Studio. The UI thread asks, and the worker answers in place.
struct Job {
    Task task = Task::Sync;
    Json body;
    Image image;                          // Acquire: its settings, then the reply
    std::shared_ptr<const Image> source;  // Read: the image that was clicked
    std::optional<Mark> mark;
    bool draft = false;
    std::uint64_t scene = 0;              // The revision last seen, then the one found

    bool answered = false, offline = false;
    std::string error;
    std::optional<Subject> subject;
    Json state, view;
    std::optional<Reading> reading;
};

void require_numbers(const Json& reply, std::initializer_list<const char*> keys) {
    for (const char* key : keys)
        if (!reply.at(key).is_number()) throw std::runtime_error(std::string("HumanXX Studio sent no ") + key);
}

std::uint64_t scene_revision(const Image& image) {
    const auto& reply = image.data.metadata;
    return (image.volume ? reply : reply.at("stats")).at("sceneRevision").get<std::uint64_t>();
}

// Runs on the worker. It also checks what the UI thread takes from a reply, so a malformed one fails as a whole.
void answer_job(Job& job, unsigned short port, const std::atomic_bool& cancelled) {
    const auto send = [&](const char* path, const Json& body) { return request(port, path, body, cancelled); };
    const auto snapshot = [&](Reply reply) {
        job.subject = read_subject(reply.metadata);
        job.state = std::move(reply.metadata);
    };
    const auto read = [&](const Image& image) {
        const char* token = image.volume ? "captureId" : "frameId";
        const auto& shown = image.data.metadata;
        auto probe = send(image.volume ? "/api/pick3d" : "/api/inspect",
            {{"u", job.mark->u}, {"v", job.mark->v}, {token, shown.at(token)}}).metadata;
        // Studio refuses an outdated 3D capture itself, but resamples an outdated section from the new subject. Blood
        // flow advances the field too, and leaves the section valid.
        if (!image.volume && probe.at("fieldRevision") != shown.at("fieldRevision") &&
            read_subject(send("/api/state", nullptr).metadata).scene != scene_revision(image))
            throw std::runtime_error("The subject changed after this section was acquired");
        job.reading = read_probe(std::move(probe));
    };
    try {
        switch (job.task) {
        case Task::Sync: snapshot(send("/api/state", nullptr)); break;
        case Task::Rebuild: snapshot(send("/api/rebuild", job.body)); break;
        case Task::Read: read(*job.source); break;
        case Task::Acquire: {
            auto& image = job.image;
            image.data = send(image.volume ? "/api/render3d" : "/api/slice", job.body);
            const auto& reply = image.data.metadata;
            if (image.data.pixels.empty()) throw std::runtime_error("HumanXX Studio sent no image");
            require_numbers(reply, {"fieldRevision", "elapsedMs", image.volume ? "captureId" : "frameId"});
            if (!image.volume) require_numbers(reply, {"zoom"});
            job.view = image.volume ? camera(reply) : section_view(image.controls);
            if (const auto scene = scene_revision(image); scene != job.scene) {
                // Another Studio window changed the subject, perhaps to another region.
                snapshot(send("/api/state", nullptr));
                job.scene = scene;
            } else if (job.mark && job.mark->view == job.view) {
                try {
                    read(image);
                } catch (const std::exception&) {}  // The image stands without the reading.
            }
            break;
        }
        }
        job.answered = true;
    } catch (const std::system_error& failure) {
        job.offline = true;
        job.error = failure.what();
    } catch (const Json::exception& failure) {
        job.error = std::string("Unexpected reply from HumanXX Studio: ") + failure.what();
    } catch (const std::exception& failure) {
        job.error = failure.what();
    }
}

}

// Commands change what is wanted. When the worker is free, tick() sends the one request that is due, so any number of
// changes made meanwhile become a single acquisition.
struct Session::Impl {
    Display display;
    IntentMap intents;

    explicit Impl(unsigned short port) : port_(port) {
        dispatch();
        report();
        worker_ = std::thread([this] { work(); });
    }

    ~Impl() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            cancelled_ = true;  // Also ends a request that Studio has not answered
        }
        wake_.notify_one();
        worker_.join();
    }

    void tick() {
        bool progressed = false;
        if (waiting_) {
            std::optional<Job> answer;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                answer.swap(answer_);
            }
            if (answer) {
                waiting_ = false;
                apply(*answer);
                progressed = true;
            }
        }
        if (!waiting_ && dispatch()) progressed = true;
        if (progressed) report();
    }

    void command(const std::string& action, double a, double b) {
        if (!std::isfinite(a) || !std::isfinite(b)) return;
        const auto colon = action.find(':');
        const auto name = std::string_view(action).substr(0, colon);
        const auto value = colon == std::string::npos ? std::string_view{} : std::string_view(action).substr(colon + 1);
        notice_.clear();
        if (!perform(name, value, a, b)) display.error = "Unknown command " + action;
        report();
    }

private:
    // The newest image of one kind. Studio, too, keeps one section and one 3D capture to read points from.
    struct Scene {
        std::shared_ptr<const Image> image;
        Json view;
        Json request;  // What produced the image, or null once it has to be acquired again
    };

    const unsigned short port_;

    Scene section_, capture_;
    bool volume_ = false;  // Which of them is on screen
    Json orbit_;           // The 3D camera, or null to let Studio frame the subject
    Clock::time_point still_{};
    bool draft_ = false;

    Subject subject_;
    std::optional<Mark> mark_;
    std::optional<Point> position_;  // Of the tissue in display.probe

    // Work that is due
    bool sync_ = true, changed_ = false, pinning_ = false;
    Json proposal_, rebuild_;  // A replacement before and after the user confirms it
    Clock::time_point retry_{};

    bool waiting_ = false;
    Task task_ = Task::Sync;
    std::string activity_;  // Empty during a quiet attempt to reconnect
    std::string notice_;    // About the last command, shown when idle

    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<Job> request_, answer_;  // Guarded by mutex_
    std::atomic_bool cancelled_{false};
    std::thread worker_;

    Scene& scene() { return volume_ ? capture_ : section_; }
    const Scene& scene() const { return volume_ ? capture_ : section_; }

    // Commands. False for a command or a choice that does not exist.

    bool perform(std::string_view name, std::string_view value, double a, double b) {
        if (name == "explore") enter(Intent::Explore);
        else if (name == "scan") enter(Intent::Scan);
        else if (name == "compare") enter(Intent::Compare);
        else if (name == "inspect") enter(Intent::Inspect);
        else if (name == "pin") pin();
        else if (name == "focus") focus();

        else if (name == "mode") return choose_mode(value);
        else if (name == "plane") return choose_plane(value);
        else if (name == "direction") return choose_direction(value);
        else if (name == "window") return choose_window(value);
        else if (name == "layer") return choose_layer(value);
        else if (name == "realism") toggle_realism();
        else if (name == "adjust") return adjust(value, a, true);
        else if (name == "set") return adjust(value, a, false);

        else if (name == "drag") drag(a, b);
        else if (name == "wheel") magnify(a);
        else if (name == "point") point(a, b);
        else if (name == "clear") clear_point();
        else if (name == "fit") fit();

        else if (name == "region") return ask_region(value);
        else if (name == "case") return ask_case(value);
        else if (name == "confirm") confirm();
        else if (name == "cancel") cancel();
        else if (name == "refresh") refresh();
        else return false;
        return true;
    }

    void enter(Intent intent) {
        display.intent = intent;
        // Inspect details whatever is on screen, and keeps the reference for returning to Compare.
        if (intent != Intent::Inspect) show(intent == Intent::Explore);
        if (intent == Intent::Explore || intent == Intent::Scan) display.reference.reset();
        pinning_ = intent == Intent::Compare && !display.reference;
    }

    void show(bool volume) {
        if (volume == volume_) return;
        volume_ = volume;
        display.live = scene().image;
        clear_point();
        if (display.connected) display.error.clear();
        changed_ = true;
    }

    // Changing how a section is acquired means looking at it.
    void show_section() {
        if (display.intent == Intent::Explore) enter(Intent::Scan);
        else show(false);
    }

    void pin() {
        if (display.intent != Intent::Compare) return enter(Intent::Compare);
        if (!section_.image) return;
        display.reference = section_.image;
        pinning_ = false;
    }

    // Freezes the section and shows the same position in a contrast that complements it.
    void begin_comparison() {
        pinning_ = false;
        display.reference = section_.image;
        switch_mode(*find(modes, find(modes, display.controls.mode)->contrast));
    }

    // Scans the axial plane through the tissue that was read.
    void focus() {
        if (!position_ || replacing()) {
            notice_ = "Click tissue first to scan there";
            return;
        }
        const auto at = locate(subject_, axial, *position_);
        if (at.slice < 0 || at.slice > 1 || std::abs(at.x) > .5 || std::abs(at.y) > .5) {
            notice_ = "This point is outside the range of a section";
            return;
        }
        auto& c = display.controls;
        const double zoom = std::max(subject_.width(axial) / focus_width, c.plane == axial.id ? c.zoom : 1.);
        const bool sectional = mri(c) || ct(c) || contrast(c) || c.mode == "cryosection";
        if (volume_ || !sectional) switch_mode(*find(modes, "mri_t1w"));
        enter(Intent::Scan);
        c.plane = axial.id;
        c.slice = at.slice;
        c.zoom = std::clamp(zoom, 1., closest_zoom);
        c.panX = at.x;
        c.panY = at.y;
        mark_position(at);
        changed_ = true;
    }

    bool choose_mode(std::string_view id) {
        const auto* mode = find(modes, id);
        if (!mode) return false;
        show_section();
        switch_mode(*mode);
        return true;
    }

    void switch_mode(const Mode& mode) {
        auto& c = display.controls;
        if (c.mode == mode.id) return;
        reset_mode_defaults(c, mode);
        if (axial_only(c) && c.plane != axial.id) reslice(axial);
        changed_ = true;
    }

    bool choose_plane(std::string_view id) {
        const auto* plane = find(planes, id);
        if (!plane) return false;
        show_section();
        const auto& c = display.controls;
        if (axial_only(c) && plane != &axial) notice_ = title(c) + " uses the axial plane only";
        else if (c.plane != plane->id) reslice(*plane);
        return true;
    }

    // Turns the section about the crosshair, or without one about the middle of the view.
    void reslice(const Plane& plane) {
        auto& c = display.controls;
        changed_ = true;
        if (subject_.region.empty()) {
            c.plane = plane.id;
            return;
        }
        const double width = subject_.width(*find(planes, c.plane)) / c.zoom;
        const auto at = locate(subject_, plane, position_ ? *position_ : view_centre(subject_, c));
        c.plane = plane.id;
        c.slice = std::clamp(at.slice, 0., 1.);
        if (c.zoom > 1) c.zoom = std::clamp(subject_.width(plane) / width, 1., closest_zoom);
        const double margin = (1 - 1 / c.zoom) / 2;  // Keeps the view inside the field, so a fitted one is centred
        c.panX = std::clamp(at.x, -margin, margin);
        c.panY = std::clamp(at.y, -margin, margin);
        if (position_) mark_position(at);
    }

    // Marks a position in the section that is wanted, so that its reading arrives with the image.
    void mark_position(const Position& at) {
        const auto& c = display.controls;
        const double u = .5 + (at.x - c.panX) * c.zoom, v = .5 + (at.y - c.panY) * c.zoom;
        if (planar(c) && u >= 0 && u <= 1 && v >= 0 && v <= 1) mark_ = Mark{u, v, section_view(c), true};
    }

    // Settings that the scan ignores stay as they are, so the controls always describe the image.
    bool usable(bool (*applies)(const Controls&), const char* otherwise = " does not use this setting") {
        if (applies(display.controls)) return true;
        notice_ = title(display.controls) + otherwise;
        return false;
    }

    bool choose_direction(std::string_view axis) {
        if (axis != "x" && axis != "y" && axis != "z") return false;
        show_section();
        if (usable(diffusion)) display.controls.direction = axis;
        changed_ = true;
        return true;
    }

    bool choose_window(std::string_view id) {
        if (!find(windows, id)) return false;
        show_section();
        if (usable(attenuation)) display.controls.window = id;
        changed_ = true;
        return true;
    }

    bool choose_layer(std::string_view id) {
        if (!find(layers, id)) return false;
        if (display.intent == Intent::Inspect) show(true);
        else enter(Intent::Explore);
        display.controls.layer = id;
        changed_ = true;
        return true;
    }

    void toggle_realism() {
        show_section();
        if (usable(scanner)) display.controls.realism = !display.controls.realism;
        changed_ = true;
    }

    bool adjust(std::string_view id, double amount, bool relative) {
        auto& c = display.controls;
        if (id == "size") {
            show_section();
            c.size = static_cast<int>(std::lround(std::clamp(relative ? c.size + amount : amount, 64., 512.)));
            changed_ = true;
            return true;
        }
        const auto* setting = find(settings, id);
        if (!setting) return false;
        show_section();
        if (!usable(setting->applies)) return true;
        auto& value = c.*setting->value;
        const auto allowed = limits(*setting, c), timed = timing(*setting, c);
        const double wanted = std::clamp(relative ? value + amount : amount, allowed.low, allowed.high);
        value = std::clamp(wanted, timed.low, timed.high);
        if (value != wanted) notice_ = flair(c) ? "TR must be longer than TI + TE" : "TR must be longer than TE";
        changed_ = true;
        return true;
    }

    // du and dv are fractions of the image. The anatomy follows the pointer.
    void drag(double du, double dv) {
        if (!display.live) return;
        const auto& shown = display.live->data;
        if (targets_volume(display)) {
            if (orbit_.is_null()) return;
            constexpr double turn = 6.283185307179586;  // Per image height, on both axes
            orbit_["yaw"] = orbit_["yaw"].get<double>() + turn * du * shown.width / shown.height;
            orbit_["pitch"] = std::clamp(orbit_["pitch"].get<double>() + turn * dv, -1.56, 1.56);
            still_ = Clock::now() + settle_time;
        } else {
            if (!usable(movable, " scans a fixed site")) return;
            auto& c = display.controls;
            const double zoom = shown.metadata.at("zoom").get<double>();
            c.panX = std::clamp(c.panX - du / zoom, -.5, .5);
            c.panY = std::clamp(c.panY - dv / zoom, -.5, .5);
        }
        changed_ = true;
    }

    void magnify(double steps) {
        if (!display.live) return;
        const double factor = std::exp(.2 * steps);
        if (targets_volume(display)) {
            if (orbit_.is_null()) return;
            if (subject_.region == "HeadBrainEye") {
                // Preserve facial perspective when magnifying a landmark.
                constexpr double half_angle = 3.141592653589793 / 360;
                const double span = std::tan(orbit_["vfovDeg"].get<double>() * half_angle);
                orbit_["vfovDeg"] = std::clamp(std::atan(span / factor) / half_angle, .5, 120.);
            } else {
                const double size = std::hypot(subject_.extent(0), subject_.extent(1), subject_.extent(2));
                const double distance = orbit_["distance"].get<double>() / factor;
                orbit_["distance"] = std::clamp(distance, std::min(.04 * size, .012), 10 * size);
            }
            still_ = Clock::now() + settle_time;
        } else {
            if (!usable(scalable, " has a fixed field of view")) return;
            auto& c = display.controls;
            c.zoom = std::clamp(c.zoom * factor, 1., closest_zoom);
        }
        changed_ = true;
    }

    void fit() {
        if (volume_) {
            orbit_ = nullptr;
            still_ = {};
        } else {
            if (!usable(movable, " scans a fixed site")) return;
            auto& c = display.controls;
            if (scalable(c)) c.zoom = 1;
            c.panX = c.panY = 0;
        }
        changed_ = true;
    }

    void point(double u, double v) {
        if (display.live && u >= 0 && u <= 1 && v >= 0 && v <= 1) mark_ = Mark{u, v, scene().view};
    }

    void clear_point() {
        mark_.reset();
        clear_reading();
    }

    void clear_reading() {
        display.probe = nullptr;
        position_.reset();
    }

    bool ask_region(std::string_view id) {
        const auto* region = find(regions, id);
        if (!region) return false;
        const auto* current = find(regions, subject_.region);
        if (region == current) cancel();
        else if (current) ask({{"region", std::string(id)}},
            "Switch from " + std::string(current->title) + " to " + std::string(region->title) + "?");
        return true;
    }

    bool ask_case(std::string_view id) {
        if (id != "Female" && id != "Male") return false;
        ask({{"canonical", std::string(id)}}, "Load the whole-body " + std::string(id) + " reference case?");
        return true;
    }

    // Studio cannot undo a replacement, so nothing is sent before "confirm".
    void ask(Json body, const std::string& question) {
        if (!display.connected || replacing()) return;
        proposal_ = std::move(body);
        display.confirmation = question + " This rebuilds the subject for every open Studio window. Its cuts, "
            "lesions and simulation progress are discarded, and the images, reference and reading here are cleared.";
    }

    void confirm() {
        if (proposal_.is_null()) return;
        rebuild_ = std::move(proposal_);
        cancel();
    }

    void cancel() {
        proposal_ = nullptr;
        display.confirmation.clear();
    }

    bool replacing() const { return !rebuild_.is_null() || (waiting_ && task_ == Task::Rebuild); }

    void refresh() {
        sync_ = true;
        display.error.clear();
    }

    // Requests

    // Sends the most consequential request that is due. False if there was nothing to do.
    bool dispatch() {
        if (!rebuild_.is_null()) {
            Job job;
            job.body = std::exchange(rebuild_, nullptr);
            return send(Task::Rebuild, "Rebuilding the subject", std::move(job));
        }
        if (std::exchange(sync_, false))
            return send(Task::Sync, display.connected ? "Reading the subject" : "Connecting to HumanXX Studio");
        if (!display.connected && Clock::now() >= retry_) return send(Task::Sync, {});
        if (!display.connected) return false;

        if (comparable() && !changed_) begin_comparison();
        const bool evaluated = std::exchange(changed_, false);
        if (evaluated || (volume_ && draft_)) {
            const auto& c = display.controls;
            const bool draft = volume_ && Clock::now() < still_;
            auto body = volume_ ? volume_request(*find(layers, c.layer), orbit_, draft, subject_.subsurface)
                                : section_request(c);
            if (body != scene().request) {
                Job job;
                job.body = std::move(body);
                job.image.controls = c;
                job.image.region = subject_.region;
                job.image.volume = volume_;
                job.mark = mark_;
                job.draft = draft;
                display.error.clear();
                return send(Task::Acquire, volume_ ? "Rendering the 3D view" : "Acquiring " + title(c), std::move(job));
            }
        }
        if (unread()) {
            Job job;
            job.source = scene().image;
            job.mark = mark_;
            return send(Task::Read, "Reading the point", std::move(job));
        }
        return evaluated;
    }

    // A comparison starts from a section that shows its request.
    bool comparable() const { return pinning_ && !volume_ && !section_.request.is_null(); }

    // The user has asked about the image on screen.
    bool unread() const { return mark_ && !mark_->read && mark_->view == scene().view; }

    bool send(Task task, std::string activity, Job job = {}) {
        job.task = task_ = task;
        job.scene = subject_.scene;
        activity_ = std::move(activity);
        waiting_ = true;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            request_ = std::move(job);
        }
        wake_.notify_one();
        return true;
    }

    void work() {
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            wake_.wait(lock, [this] { return cancelled_ || request_; });
            if (cancelled_) return;
            Job job = std::move(*request_);
            request_.reset();
            lock.unlock();
            answer_job(job, port_, cancelled_);
            lock.lock();
            answer_ = std::move(job);
        }
    }

    // Answers

    void apply(Job& job) {
        if (job.offline) return disconnect(job.error);
        if (!job.answered) return refuse(job);
        if (job.subject) adopt(job);
        if (job.task == Task::Acquire) publish(job);
        if (job.task == Task::Read && mark_ && same_point(*mark_, *job.mark)) present(*job.reading);
    }

    void discard_images() {
        section_ = {};
        capture_ = {};
        display.live.reset();
        display.reference.reset();
        clear_point();
    }

    // Takes a new snapshot. No image, reference or reading of an earlier subject stays beside it.
    void adopt(Job& job) {
        const bool moved = job.task == Task::Rebuild || job.subject->region != subject_.region;
        if (moved || job.subject->scene != subject_.scene) discard_images();
        if (job.task == Task::Sync) section_.request = capture_.request = nullptr;
        if (job.task == Task::Acquire) notice_ = "The subject changed in another Studio window";
        subject_ = std::move(*job.subject);
        display.state = std::move(job.state);
        display.region = subject_.region;
        if (!display.connected) display.error.clear();
        display.connected = true;
        if (moved) {
            cancel();
            auto& c = display.controls;
            c.plane = subject_.region == "WholeBody" && !axial_only(c) ? "coronal" : "axial";
            c.slice = .5;
            c.zoom = 1;
            c.panX = c.panY = 0;
            orbit_ = nullptr;
        }
        changed_ = true;
    }

    void publish(Job& job) {
        const bool volume = job.image.volume;
        if (job.image.region != subject_.region) return;  // The new region is acquired next.
        // The snapshot may already be newer than the image. The next image then shows the difference.
        subject_.scene = job.scene;
        display.state["stats"]["sceneRevision"] = job.scene;
        expire_perfusion(job.image.data.metadata.at("fieldRevision"));

        auto& target = volume ? capture_ : section_;
        target.image = std::make_shared<Image>(std::move(job.image));
        target.view = std::move(job.view);
        target.request = std::move(job.body);
        if (volume) {
            draft_ = job.draft;
            // Studio framed this one. Keep its camera, so that changing the layer does not move the subject.
            if (orbit_.is_null() && !target.request.contains("yaw")) {
                orbit_ = target.view;
                target.request.update(orbit_);
            }
        }
        if (volume != volume_) return;

        display.live = target.image;
        clear_reading();
        if (!mark_) return;
        const bool carried = job.mark && same_point(*mark_, *job.mark);
        if (mark_->view == target.view) {
            if (!carried) return;  // Clicked while the image was on its way
            if (job.reading && (job.reading->tissue || !mark_->read)) return present(*job.reading);
            if (!mark_->read) notice_ = "This point could not be read";
            mark_.reset();
        } else if (mark_->view != (volume ? orbit_ : section_view(display.controls))) {
            mark_.reset();
        }
    }

    // Flow and contrast advance without a new scene. Kept scans of them then no longer match new ones.
    void expire_perfusion(const Json& field) {
        const auto expired = [&](const std::shared_ptr<const Image>& image) {
            return image && perfused(image->controls) && image->data.metadata.at("fieldRevision") != field;
        };
        if (expired(section_.image)) section_.request = nullptr;
        if (expired(display.reference)) {
            display.reference.reset();
            notice_ = "Blood flow has changed since the reference was acquired";
        }
    }

    void present(Reading& reading) {
        mark_->read = true;
        position_ = reading.position;
        display.probe = std::move(reading.probe);
        display.u = mark_->u;
        display.v = mark_->v;
    }

    void refuse(const Job& job) {
        const bool asked = mark_ && job.mark && same_point(*mark_, *job.mark);
        switch (job.task) {
        case Task::Sync: return disconnect(job.error);
        case Task::Rebuild: display.error = job.error; break;
        case Task::Acquire:
            // Without a request on record, the user's next action tries again.
            (job.image.volume ? capture_ : section_).request = nullptr;
            draft_ = false;
            display.error = job.error;
            if (asked && !mark_->read) mark_.reset();
            break;
        case Task::Read:
            // Another window has replaced our frame in Studio. Acquire it again, and the point with it.
            if (!asked) break;
            scene().request = nullptr;
            changed_ = true;
            break;
        }
    }

    // A restarted Studio reuses frame IDs, so nothing acquired before can be kept.
    void disconnect(const std::string& reason) {
        discard_images();
        cancel();
        notice_.clear();
        rebuild_ = nullptr;
        display.state = nullptr;
        display.region.clear();
        display.connected = draft_ = false;
        retry_ = Clock::now() + retry_interval;
        // A refresh that is still due decides whether there is an error.
        if (!sync_) display.error = reason + ". Make sure that humanxx_studio --port " + std::to_string(port_) +
            " is running. This window keeps trying to connect.";
    }

    void report() {
        const bool active = waiting_ && !activity_.empty();
        const bool due = sync_ || !rebuild_.is_null() ||
            (display.connected && (changed_ || (volume_ && draft_) || comparable() || unread()));
        display.busy = active || due;
        if (active) display.status = activity_;
        else if (!due) display.status = idle_status();
    }

    std::string idle_status() const {
        if (!notice_.empty()) return notice_;
        if (!display.connected) return "Disconnected";
        if (!scene().image) return "No image";
        if (scene().request.is_null()) return "Showing the previous image";
        const auto& image = *scene().image;
        const auto elapsed = std::to_string(std::lround(image.data.metadata.at("elapsedMs").get<double>())) + " ms";
        return image.volume ? "3D view rendered in " + elapsed : title(image.controls) + " acquired in " + elapsed;
    }
};

Session::Session(unsigned short port) : impl_(std::make_unique<Impl>(port)) {}

Session::~Session() = default;

const Display& Session::display() const { return impl_->display; }

void Session::tick() {
    impl_->tick();
    impl_->intents.refresh(impl_->display);
}

void Session::command(const std::string& action, double a, double b) {
    impl_->intents.perform(action, impl_->display, [&] { impl_->command(action, a, b); });
}

}
