#include "studio.hpp"
#include "intents.hpp"
#include "styles.hpp"

#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/icons.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/ID.h>
#include <RmlUi/Core/Property.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace hx {
namespace {

struct Mode {
    const char *id, *group, *label, *name, *purpose;
};

constexpr auto tissue_maps = "Tissue maps";
constexpr Mode modes[] = {
    {"mri_t1w", "MRI", "T1w", "T1-weighted MRI", "Shows anatomy. Fat is bright and fluid is dark."},
    {"mri_t2w", "MRI", "T2w", "T2-weighted MRI", "Shows fluid and swelling as bright."},
    {"mri_flair", "MRI", "FLAIR", "FLAIR MRI", "T2 weighting with free fluid suppressed."},
    {"mri_dwi", "MRI", "DWI", "Diffusion-weighted MRI", "Tissue that restricts diffusion stays bright."},
    {"mri_adc", "MRI", "ADC", "Diffusion map (ADC)", "Bright where water moves freely."},
    {"dce_mri", "MRI", "DCE", "Contrast-enhanced MRI", "Gadolinium uptake at a time after injection."},
    {"ct_vmi", "CT", "CT", "Monoenergetic CT", "Attenuation in Hounsfield units at one photon energy."},
    {"ct_zeff", "CT", "Z-eff", "Effective atomic number", "Tells materials apart by composition, not density."},
    {"cta", "CT", "CTA", "CT angiography", "Iodine in the vessels at a time after injection."},
    {"ultrasound", "Ultrasound and optical", "US", "Ultrasound", "Echo texture, shadowing and blood flow."},
    {"oct", "Ultrasound and optical", "OCT", "Optical coherence (OCT)", "Layers within 1.2 mm of the surface."},
    {"dot", "Ultrasound and optical", "DOT", "Diffuse optical (DOT)", "How far 650 nm light spreads through tissue."},
    {"cryosection", tissue_maps, "Cryosection", "Cryosection", "Tissue in its own color, without a scanner."},
    {"micro", tissue_maps, "Histology", "Histology", "Tissue microstructure with a histology stain."},
    {"thermal", tissue_maps, "Temperature", "Temperature", "37 °C unless tissue was heated in HumanXX Studio."},
    {"elastography", tissue_maps, "Elastography", "Elastography", "Stiffness as Young's modulus."},
};

struct Named {
    const char *value, *label;
};

constexpr Named cases[] = {{"Female", "Female"}, {"Male", "Male"}};
constexpr Named regions[] = {{"WholeBody", "Whole body"}, {"HeadBrainEye", "Head"}, {"ThoraxBreast", "Chest"},
    {"AbdomenLiver", "Abdomen"}, {"Forearm", "Forearm"}};
constexpr Named layers[] = {{"Anatomy", "Anatomy"}, {"Skeleton", "Skeleton"}, {"Muscle", "Muscle"},
    {"Vessels", "Vessels"}, {"Nerves", "Nerves"}, {"Skin", "Skin"}};
constexpr Named planes[] = {{"axial", "Axial"}, {"coronal", "Coronal"}, {"sagittal", "Sagittal"}};
constexpr Named directions[] = {{"x", "R–L"}, {"y", "A–P"}, {"z", "S–I"}};
constexpr Named windows[] = {{"Soft tissue", "Soft tissue"}, {"Bone", "Bone"}, {"Lung", "Lung"}, {"Brain", "Brain"}};

bool slices(const Display& d) { return !targets_volume(d); }
bool is_mri(const Display& d) { return d.controls.mode.compare(0, 4, "mri_") == 0; }
bool is_flair(const Display& d) { return d.controls.mode == "mri_flair"; }
bool is_ct(const Display& d) { return d.controls.mode.compare(0, 3, "ct_") == 0; }
bool is_ultrasound(const Display& d) { return d.controls.mode == "ultrasound"; }
bool has_scanner(const Display& d) { return is_mri(d) || is_ct(d) || is_ultrasound(d); }
bool has_gradient(const Display& d) { return d.controls.mode == "mri_dwi" || d.controls.mode == "mri_adc"; }
// Without scanner realism, ADC is the tissue's own diffusivity, which no timing changes.
bool has_timing(const Display& d) { return is_mri(d) && (d.controls.realism || d.controls.mode != "mri_adc"); }
bool has_weighting(const Display& d) { return has_gradient(d) && has_timing(d); }
bool has_slab(const Display& d) { return (is_mri(d) || is_ct(d)) && d.controls.realism; }
bool has_receiver(const Display& d) { return is_mri(d) && d.controls.realism; }
bool has_hounsfield(const Display& d) { return d.controls.mode == "ct_vmi" || d.controls.mode == "cta"; }
bool has_bolus(const Display& d) { return d.controls.mode == "dce_mri" || d.controls.mode == "cta"; }

// Whole-body coronal and sagittal Z-eff is a reformat without photon noise.
bool has_photons(const Display& d) {
    const auto& c = d.controls;
    return is_ct(d) && c.realism && !(c.mode == "ct_zeff" && c.plane != "axial" && d.region == "WholeBody");
}

struct Setting {
    const char *field, *label, *unit;
    double Controls::*value;
    double min, max, step, nudge;  // On the track. The buttons move by a nudge.
    bool (*applies)(const Display&);
    double shown = 1;  // Readout units per stored unit.
    int decimals = 0;
};

constexpr Setting slice_setting{"slice", "Slice", " mm", &Controls::slice, 0, 1, .001, .01, slices};
constexpr Setting settings[] = {
    {"tr", "Repetition time (TR)", " ms", &Controls::tr, 50, 6000, 10, 50, has_timing},
    {"te", "Echo time (TE)", " ms", &Controls::te, 1, 250, 1, 5, has_timing},
    {"ti", "Inversion time (TI)", " ms", &Controls::ti, 100, 4000, 10, 50, is_flair},
    {"bValue", "Diffusion b-value", " s/mm²", &Controls::bValue, 0, 2500, 25, 50, has_weighting},
    {"energy", "Photon energy", " keV", &Controls::energy, 40, 140, 1, 5, has_hounsfield},
    {"time", "Time after injection", " s", &Controls::time, 0, 180, 1, 5, has_bolus},
    {"photons", "Photons per ray", "", &Controls::photons, 0, 6, 1, 1, has_photons},
    {"thickness", "Slice thickness", " mm", &Controls::thickness, 0, 10, .5, .5, has_slab, 1, 1},
    {"noise", "Receiver noise", " %", &Controls::noise, 0, .1, .0025, .0025, has_receiver, 100, 2},
    {"frequency", "Frequency", " MHz", &Controls::frequency, 2, 12, .5, .5, is_ultrasound, 1, 1},
    {"range", "Dynamic range", " dB", &Controls::range, 30, 90, 5, 5, is_ultrasound},
};

// Noise follows the square root of the count, so the track steps through round counts instead of a linear range.
constexpr double photon_counts[] = {1e4, 2e4, 5e4, 1e5, 2e5, 5e5, 1e6};

double to_track(const Setting& s, double value) {
    if (s.value != &Controls::photons) return value;
    const auto nearest = std::min_element(std::begin(photon_counts), std::end(photon_counts),
        [&](double a, double b) { return std::abs(a - value) < std::abs(b - value); });
    return static_cast<double>(nearest - std::begin(photon_counts));
}

double from_track(const Setting& s, double position) {
    return s.value == &Controls::photons ? photon_counts[std::lround(position)] : position;
}

struct Range {
    double low, high;
};

// Within what the session accepts for the sequence. T1 weighting uses short timings, which a shorter track keeps easy
// to set.
Range track_range(const Setting& s, const Controls& c) {
    if (s.value == &Controls::tr && c.mode == "mri_flair") return {3000, 12000};
    if (s.value == &Controls::tr && c.mode == "mri_t1w") return {s.min, 3000};
    if (s.value == &Controls::te && c.mode == "mri_t1w") return {s.min, 100};
    if (s.value == &Controls::bValue && c.mode == "mri_adc") return {50, s.max};
    return {s.min, s.max};
}

std::string fixed(double value, int decimals) {
    const double unit = std::pow(10., -decimals);
    const double rounded = std::round(value / unit) * unit;
    char digits[32];
    std::snprintf(digits, sizeof digits, "%.*f", decimals, std::abs(rounded));
    return (rounded < 0 ? "−" : "") + std::string(digits);
}

// Studio leaves out what it cannot determine, so every reader reports absence instead of a default.
std::string text(const Json& object, const char* key) {
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

std::optional<double> number(const Json& object, const char* key) {
    const auto found = object.find(key);
    if (found == object.end() || !found->is_number()) return std::nullopt;
    return found->get<double>();
}

std::optional<std::array<double, 3>> point(const Json& object, const char* key) {
    const auto found = object.find(key);
    if (found == object.end() || !found->is_array() || found->size() != 3) return std::nullopt;
    std::array<double, 3> xyz{};
    for (std::size_t i = 0; i < xyz.size(); ++i) {
        if (!(*found)[i].is_number()) return std::nullopt;
        xyz[i] = (*found)[i].get<double>();
    }
    return xyz;
}

bool flag(const Json& object, const char* key) {
    const auto found = object.find(key);
    return found != object.end() && found->is_boolean() && found->get<bool>();
}

const std::string& subject_sex(const Json& state) {
    static const std::string unknown;
    const auto found = state.find("canonical");
    const auto* name = found == state.end() ? nullptr : found->get_ptr<const std::string*>();
    return name ? *name : unknown;
}

const Mode* find_mode(const std::string& id) {
    const auto found = std::find_if(std::begin(modes), std::end(modes), [&](const Mode& mode) { return id == mode.id; });
    return found == std::end(modes) ? nullptr : found;
}

// OCT and DOT start from an axial section whatever the chosen plane.
bool always_axial(const Controls& c) { return c.mode == "oct" || c.mode == "dot"; }

const char* plane_name(const Controls& c) {
    if (c.mode == "oct") return "Surface scan";
    if (always_axial(c)) return "Axial";
    return c.plane == "coronal" ? "Coronal" : c.plane == "sagittal" ? "Sagittal" : "Axial";
}

// From the inferior, posterior or right end, or a percentage before the subject's size is known.
std::string slice_position(const Controls& c, const Json& state) {
    const std::size_t axis = always_axial(c) ? 2 : c.plane == "sagittal" ? 0 : c.plane == "coronal" ? 1 : 2;
    const auto low = point(state, "restBoundsMin"), high = point(state, "restBoundsMax");
    if (!low || !high) return fixed(100 * c.slice, 1) + " %";
    const double extent = 1000 * ((*high)[axis] - (*low)[axis]);
    return fixed(c.slice * extent, extent < 500 ? 1 : 0) + " mm";
}

// What makes two slices show the same anatomy.
auto position(const Controls& c) { return std::tie(c.plane, c.slice, c.zoom, c.panX, c.panY); }

std::string setting_text(const Setting& s, const Display& d) {
    const double value = d.controls.*s.value;
    if (s.value == &Controls::slice) return slice_position(d.controls, d.state);
    if (s.value == &Controls::thickness && value == 0) return "Thin plane";
    if (s.value == &Controls::photons)
        return value < 1e6 ? fixed(value / 1e3, 0) + "k" : fixed(value / 1e6, 0) + "M";
    return fixed(value * s.shown, s.decimals) + s.unit;
}

std::string zoom_text(const Display& d) {
    if (targets_volume(d)) {
        if (!d.live || !d.live->volume) return {};
        const auto distance = number(d.live->data.metadata, "distance");
        return distance ? fixed(*distance, 2) + " m" : std::string();
    }
    return fixed(d.controls.zoom, 1) + "×";
}

void replace_all(std::string& text, std::string_view from, std::string_view to) {
    for (auto at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
        text.replace(at, from.size(), to);
}

// How the image was made, as Studio reports it. Pending edits never appear here.
std::string acquisition(const Image& image) {
    const auto& data = image.data.metadata;
    std::string out;
    const auto add = [&](const std::string& fact) {
        if (fact.empty()) return;
        if (!out.empty()) out += " · ";
        out += fact;
    };
    if (image.volume) {
        if (const auto distance = number(data, "distance")) add("Camera at " + fixed(*distance, 2) + " m");
        if (const auto field = number(data, "vfovDeg")) add(fixed(*field, 0) + "° field of view");
        return out;
    }
    auto summary = text(data, "summary");
    // Studio also labels a raw section, so only the exception needs saying here.
    replace_all(summary, "Acquisition   ", "");
    replace_all(summary, "   ", " · ");
    replace_all(summary, "mm2", "mm²");
    add(summary);
    if (const auto width = number(data, "fovMm")) add("FOV " + fixed(*width, *width < 100 ? 1 : 0) + " mm");
    return out;
}

struct Name {
    const char *key, *fma;
};

// From the most specific to the least.
constexpr Name names[] = {{"appearance", ""}, {"lesion", ""}, {"featureName", "featureFmaId"},
    {"partName", "partFmaId"}, {"hostName", "hostFmaId"}, {"tissue", "fmaId"}};

struct Identity {
    std::string name, detail;
};

// Slices report "inside" and 3D picks report "hit", which also covers hair and clothing.
bool on_tissue(const Json& probe) {
    return (flag(probe, "inside") || flag(probe, "hit")) && !flag(probe, "auxiliary");
}

bool missed(const Json& probe) { return probe.contains("hit") && !flag(probe, "hit"); }

Identity identify(const Json& probe) {
    if (flag(probe, "cutMask")) return {"Incision gap", {}};
    if (missed(probe)) return {"Background", {}};
    const auto tissue = text(probe, "tissue");
    for (const auto& [key, fma] : names) {
        auto name = text(probe, key);
        if (name.empty()) continue;
        if (flag(probe, "auxiliary")) return {std::move(name), "Appearance only"};
        auto detail = text(probe, fma);
        if (!tissue.empty() && tissue != name) detail += (detail.empty() ? "" : " · ") + tissue;
        return {std::move(name), std::move(detail)};
    }
    return {"Unidentified", {}};
}

struct Measure {
    const char *unit, *label, *shown;
    int decimals;
};

constexpr Measure measures[] = {
    {"a.u.", "Signal", " a.u.", 3}, {"HU", "CT number", " HU", 0}, {"Z_eff", "Effective Z", "", 2},
    {"mm2/s", "Diffusivity", " mm²/s", 5}, {"dB", "Echo level", " dB", 1}, {"kPa", "Stiffness", " kPa", 1},
    {"°C", "Temperature", " °C", 1}, {"log10", "Relative light, log10", "", 2},
};

// RmlUi reads double braces as a data expression, so text from outside needs them escaped with the markup.
std::string escape(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '&': out += "&amp;"; break;
        case '{': out += "&#123;"; break;
        case '}': out += "&#125;"; break;
        default: out += c;
        }
    }
    return out;
}

std::string reading_rows(const Json& probe, bool detailed) {
    std::string out;
    const auto add = [&](const char* label, const std::string& value) {
        out += "<div class=\"row\"><div class=\"row-label\">" + escape(label) + "</div><div class=\"row-value\">" +
            escape(value) + "</div></div>";
    };
    const auto add_number = [&](const char* label, const char* key, double scale, int decimals, const char* unit) {
        if (const auto value = number(probe, key)) add(label, fixed(*value * scale, decimals) + unit);
    };

    const auto unit = text(probe, "unit");
    const auto measure = std::find_if(std::begin(measures), std::end(measures),
        [&](const Measure& known) { return unit == known.unit; });
    const bool known = measure != std::end(measures);
    const char* label = known ? measure->label : "Reading";
    const bool tissue = on_tissue(probe);
    if (const auto value = number(probe, "value"))
        add(label, known ? fixed(*value, measure->decimals) + measure->shown : fixed(*value, 3) + " " + unit);
    else if (tissue && probe.contains("valid") && !flag(probe, "valid"))
        add(label, "No reliable reading");

    if (tissue) {
        add_number("Flow velocity", "dopplerVelocity", 1, 3, " m/s");
        if (unit != "HU") add_number("Tissue CT at 120 kVp", "hu", 1, 0, " HU");
        const auto t1 = number(probe, "t1Ms"), t2 = number(probe, "t2Ms");
        if (t1 && t2) add("Tissue T1 / T2", fixed(*t1, 0) + " / " + fixed(*t2, 0) + " ms");
        if (detailed) {
            if (unit != "Z_eff") add_number("Tissue effective Z", "zEff", 1, 2, "");
            add_number("Relative density", "densityScale", 1, 2, "×");
            if (const auto ratio = number(probe, "detJ")) add("Volume change", fixed(100 * (*ratio - 1), 1) + " %");
            for (const auto& [name, key] : {std::pair("Part of", "hostName"), std::pair("System", "partSystem")})
                if (const auto value = text(probe, key); !value.empty()) add(name, value);
        }
    }
    if (const auto at = point(probe, "worldPos"); at && !missed(probe)) {
        const auto& [x, y, z] = *at;
        add("Position", fixed(1000 * x, 1) + ", " + fixed(1000 * y, 1) + ", " + fixed(1000 * z, 1) + " mm");
    }
    return out;
}

// The fields that the interface shows. The rest of the state is left out, because it lists the whole anatomy.
auto fields(const Display& d) {
    const auto& c = d.controls;
    return std::tie(d.intent, d.region, subject_sex(d.state), d.status, d.error, d.confirmation, d.connected, d.busy,
        d.probe, d.live, d.reference, c.mode, c.plane, c.direction, c.layer, c.window, c.realism, c.slice, c.zoom,
        c.panX, c.panY, c.thickness, c.tr, c.te, c.ti, c.bValue, c.noise, c.energy, c.photons, c.frequency, c.range,
        c.time);
}

template <typename... Field>
std::tuple<Field...> owned(const std::tuple<const Field&...>& fields) { return fields; }

using Shown = decltype(owned(fields(std::declval<const Display&>())));

std::string choice_id(const std::string& group, const std::string& value) {
    auto id = group + "-" + value;
    std::replace(id.begin(), id.end(), ' ', '-');
    return id;
}

void add_choice(std::string& out, const std::string& group, const std::string& value, const std::string& label) {
    out += "<button id=\"" + choice_id(group, value) + "\" data-action=\"" + group + ":" + value + "\">" + label +
        "</button>";
}

template <std::size_t Size>
void add_choices(std::string& out, const std::string& style, const std::string& group, const Named (&choices)[Size]) {
    out += "<div id=\"" + group + "-choices\" class=\"choices " + style + "\">";
    for (const auto& [value, label] : choices) add_choice(out, group, value, label);
    out += "</div>";
}

// The workbench's own button. It is a flex container, in which RmlUi lays out only text that has its own element.
void add_action(std::string& out, const std::string& id, const std::string& action, const std::string& label,
        const std::string& style = {}, std::string_view glyph = {}) {
    out += "<button id=\"" + id + "\" class=\"rv-view-button " + style + "\" data-action=\"" + action + "\">" +
        rmlui_visual::glyph_markup(glyph) + "<span id=\"" + id + "-label\" class=\"action-label\">" + label +
        "</span></button>";
}

void add_nudge(std::string& out, const std::string& action, int amount, const std::string& field = {}) {
    out += "<button class=\"nudge has-icon\" data-action=\"" + action + "\" data-field=\"" + field +
        "\" data-amount=\"" + std::to_string(amount) + "\">" +
        rmlui_visual::glyph_markup(amount < 0 ? "$(remove)" : "$(add)") + "</button>";
}

void add_track(std::string& out, const Setting& s) {
    const std::string field = s.field;
    char range[96];
    std::snprintf(range, sizeof range, "min=\"%g\" max=\"%g\" step=\"%g\"", s.min, s.max, s.step);
    out += "<div class=\"track\">";
    add_nudge(out, "nudge", -1, field);
    out += "<input type=\"range\" id=\"track-" + field + "\" data-field=\"" + field + "\" " + range + "/>";
    add_nudge(out, "nudge", 1, field);
    out += "</div>";
}

void add_subject(std::string& out) {
    out += R"(<div id="hx-subject" class="pane side"><div class="chooser scroll">)";
    add_choices(out, "", "case", cases);
    add_choices(out, "regions", "region", regions);

    out += R"(<div class="section slice-only"><div id="contrast" class="heading"/>)";
    const char* group = nullptr;
    for (const auto& mode : modes) {
        if (!group || std::string_view(group) != mode.group) {
            if (group) out += "</div>";
            group = mode.group;
            out += std::string("<div class=\"group\">") + group + "</div><div class=\"choices" +
                (std::string_view(group) == tissue_maps ? "" : " three") + "\">";
        }
        add_choice(out, "mode", mode.id, mode.label);
    }
    out += R"(</div></div><div class="section orbit-only"><div class="heading">Layers</div>)";
    add_choices(out, "", "layer", layers);

    // The question covers the controls that asked it, and leaves the images in view.
    out += R"(</div></div><div class="prompt scroll"><div class="title">Replace this subject?</div>
        <div id="question" class="question"/><div class="rv-view-actions actions">)";
    add_action(out, "cancel", "cancel", "Cancel");
    add_action(out, "confirm", "confirm", "Replace subject", "destructive", "$(warning)");
    out += R"(</div></div><div class="ring"/></div>)";
}

// The head and the tail each hold a single child, whose natural height Level reads.
void add_well(std::string& out, const std::string& id, const std::string& overlay, const std::string& controls) {
    out += "<div id=\"hx-" + id + "\" class=\"pane\"><div class=\"well\"><div id=\"" + id +
        "-head\"><div class=\"caption\"><div id=\"" + id + "-title\" class=\"title\"/><div id=\"" + id +
        "-place\" class=\"place\"/></div></div><div class=\"picture\"><div id=\"" + id +
        "\" class=\"image\"/><div id=\"" + id + "-marks\">";
    for (const std::string side : {"top", "bottom", "left", "right"})
        out += "<div class=\"mark " + side + "\"><span id=\"" + id + "-" + side + "\"/></div>";
    out += "</div>" + overlay + "</div><div id=\"" + id + "-tail\"><div><div id=\"" + id +
        "-foot\" class=\"foot\"><div id=\"" + id + "-facts\" class=\"facts\"/><div class=\"simulated\">Simulated</div></div>" +
        controls + "</div></div></div><div class=\"ring\"/></div>";
}

void add_reference(std::string& out) {
    std::string controls = R"(<div class="comparison rv-view-actions actions">)";
    add_action(controls, "pin", "pin", "Pin live image");
    controls += R"(<div id="mismatch" class="mismatch"><div class="caution">Position differs</div>)";
    add_action(controls, "match", "match", "Match reference");
    controls += "</div></div>";
    add_well(out, "reference", R"(<div id="unpinned" class="blank"><div class="title">No reference</div>
        <div class="quiet">Pin the live image to compare against it.</div></div>)", controls);
}

void add_live(std::string& out) {
    std::string overlay = R"(<div id="blank" class="blank"><div id="blank-title" class="title"/>
        <div id="blank-text" class="quiet"/>)";
    add_action(overlay, "reconnect", "refresh", "", "primary");
    overlay += R"(</div><div class="updating">Updating</div>)";

    std::string controls = R"(<div class="navigator">)";
    add_choices(controls, "planes slice-only", "plane", planes);
    controls += R"(<div class="zoom scaling">)";
    add_nudge(controls, "wheel", -1);
    controls += R"(<div id="zoom" class="zoom-value"/>)";
    add_nudge(controls, "wheel", 1);
    controls += "</div>";
    add_action(controls, "fit", "fit", "Fit", "moving");
    controls += R"(<div id="setting-slice" class="slice"><div class="setting-name">Slice</div>
        <div id="value-slice" class="setting-value"/><div class="extent"><div id="slice-low" class="end"/>)";
    add_track(controls, slice_setting);
    controls += R"(<div id="slice-high" class="end"/></div></div></div>)";
    add_well(out, "live", overlay, controls);
}

void add_details(std::string& out) {
    out += R"(<div id="hx-details" class="pane side"><div class="details"><div class="protocol scroll">
        <div id="protocol-name" class="title"/><div id="purpose" class="quiet"/>
        <button id="realism" class="toggle" data-action="realism"><span class="rv-check">)" +
        rmlui_visual::glyph_markup("$(check)") + R"(</span><span class="toggle-name">Scanner realism</span></button>
        <div id="unadjustable" class="quiet">This view has no acquisition settings.</div>)";
    for (const auto& s : settings) {
        const std::string field = s.field;
        out += "<div id=\"setting-" + field + "\" class=\"setting\"><div class=\"setting-head\"><div class=\"setting-name\">" +
            s.label + "</div><div id=\"value-" + field + "\" class=\"setting-value\"/></div>";
        add_track(out, s);
        out += "</div>";
    }
    out += R"(<div id="gradient" class="setting"><div class="setting-head"><div class="setting-name">Diffusion gradient</div></div>)";
    add_choices(out, "three", "direction", directions);
    out += R"(</div><div id="display-window" class="setting"><div class="setting-head"><div class="setting-name">Display window</div></div>)";
    add_choices(out, "", "window", windows);
    out += R"(</div></div><div class="reading scroll"><div class="heading">Reading</div>
        <div id="unread" class="quiet">No point selected.</div>
        <div id="read"><div id="tissue" class="title"/><div id="identity" class="quiet"/>
            <div class="rv-view-actions actions">)";
    add_action(out, "focus", "focus", "Scan here", "primary");
    add_action(out, "clear", "clear", "Clear");
    out += R"(</div><div id="rows" class="rows"/>
            <div class="quiet inspect-only">Values come from simulated anatomy, not from a patient.</div></div></div></div>
        <div class="ring"/></div>)";
}

// The roots are the body's own children, so their bounds count from the window's corner. Tab follows their order.
std::string markup() {
    std::string out = "<rml><head><title>HumanXX</title></head><body style=\"font-family: IBM Plex Sans\">";
    add_subject(out);
    add_reference(out);
    add_live(out);
    add_details(out);
    out += "</body></rml>";
    return out;
}

Rml::ElementDocument* load(Rml::Context& context) {
    auto* document = context.LoadDocumentFromMemory(markup(), "humanxx");
    if (!document) throw std::runtime_error("Cannot load the interface");
    return document;
}

Rml::Element* require(Rml::ElementDocument* document, const std::string& id) {
    auto* element = document->GetElementById(id);
    if (!element) throw std::logic_error("The interface has no element " + id);
    return element;
}

// Text that changes in place. Unchanged text costs neither a parse nor a layout.
class Text {
    Rml::Element* element_;
    std::string rml_;

public:
    Text(Rml::ElementDocument* document, const std::string& id) : element_(require(document, id)) {}
    void set(const std::string& text) { set_rml(escape(text)); }
    void set_rml(std::string rml) {
        if (rml == rml_) return;
        rml_ = std::move(rml);
        element_->SetInnerRML(rml_);
    }
};

// An element that shows only while it applies.
class Part {
    Rml::Element* element_;

public:
    Part(Rml::ElementDocument* document, const std::string& id) : element_(require(document, id)) {}
    void show(bool visible) { element_->SetClass("hidden", !visible); }
};

// Highlights the button of the current value in a group.
class Choice {
    Rml::ElementDocument* document_;
    const char* group_;
    std::string value_;
    Rml::Element* selected_ = nullptr;

public:
    Choice(Rml::ElementDocument* document, const char* group) : document_(document), group_(group) {}
    void select(const std::string& value) {
        if (value == value_) return;
        value_ = value;
        if (selected_) selected_->SetClass("selected", false);
        selected_ = document_->GetElementById(choice_id(group_, value));
        if (selected_) selected_->SetClass("selected", true);
    }
};

class Track {
    const Setting* setting_;
    Rml::Element *row_, *input_;
    Text value_;

    void set_number(const char* attribute, double to, double tolerance = 0) {
        const auto wanted = static_cast<float>(to);
        if (std::abs(input_->GetAttribute(attribute, 0.f) - wanted) > tolerance)
            input_->SetAttribute(attribute, wanted);
    }

public:
    Track(Rml::ElementDocument* document, const Setting& s)
        : setting_(&s), row_(require(document, std::string("setting-") + s.field)),
          input_(require(document, std::string("track-") + s.field)),
          value_(document, std::string("value-") + s.field) {}

    void show(const Display& d) {
        const auto& s = *setting_;
        const bool applies = s.applies(d);
        row_->SetClass("hidden", !applies);
        if (!applies) return;
        value_.set(setting_text(s, d));
        const auto range = track_range(s, d.controls);
        set_number("min", range.low);
        set_number("max", range.high);
        // The track rounds to its step, so a value within half of one is already in place.
        set_number("value", to_track(s, d.controls.*s.value), .51 * s.step);
    }
};

class Well {
    Text title_, place_, facts_, top_, bottom_, left_, right_;
    Part marks_, foot_;

public:
    Well(Rml::ElementDocument* document, const std::string& id)
        : title_(document, id + "-title"), place_(document, id + "-place"), facts_(document, id + "-facts"),
          top_(document, id + "-top"), bottom_(document, id + "-bottom"), left_(document, id + "-left"),
          right_(document, id + "-right"), marks_(document, id + "-marks"), foot_(document, id + "-foot") {}

    // Describes the image on screen, not the one requested.
    void show(const Image* image, const Json& state) {
        const bool slice = image && !image->volume;
        marks_.show(slice);
        foot_.show(image != nullptr);
        facts_.set(image ? acquisition(*image) : std::string());
        if (!slice) {
            title_.set(image ? "3D anatomy" : "");
            place_.set(image ? "Layers: " + image->controls.layer : std::string());
            return;
        }
        const auto& c = image->controls;
        const auto* mode = find_mode(c.mode);
        title_.set(mode ? mode->name : c.mode);
        place_.set(std::string(plane_name(c)) + " · " + slice_position(c, state));
        // Anatomical directions at the edges, as on a clinical viewer. OCT draws the body axis downward.
        const bool upright = !always_axial(c) && c.plane != "axial";
        const bool sagittal = upright && c.plane == "sagittal";
        const bool surface = c.mode == "oct";
        top_.set(surface ? "I" : upright ? "S" : "A");
        bottom_.set(surface ? "S" : upright ? "I" : "P");
        left_.set(sagittal ? "P" : "R");
        right_.set(sagittal ? "A" : "L");
    }
};

// The same part of both wells. Side by side it gets one height, that of the taller content, so the images line up.
class Level {
    std::array<Rml::Element*, 2> parts_;
    float height_ = 0;

public:
    Level(Rml::ElementDocument* document, const std::string& part)
        : parts_{require(document, "live-" + part), require(document, "reference-" + part)} {}
    void set(bool level) {
        float height = 0;
        if (level)
            for (auto* part : parts_) height = std::max(height, part->GetFirstChild()->GetOffsetHeight());
        if (std::exchange(height_, height) == height) return;
        for (auto* part : parts_)
            part->SetProperty(Rml::PropertyId::MinHeight, Rml::Property(height, Rml::Unit::PX));
    }
};

const Setting* find_setting(const Rml::Element& control) {
    const auto field = control.GetAttribute<Rml::String>("data-field", "");
    if (field == slice_setting.field) return &slice_setting;
    const auto found = std::find_if(std::begin(settings), std::end(settings),
        [&](const Setting& s) { return field == s.field; });
    return found == std::end(settings) ? nullptr : found;
}

}

struct View::Impl final : Rml::EventListener {
    Rml::Context& context;
    Session& session;
    Rml::ElementDocument* document;
    std::string theme_sheet;
    std::optional<Shown> shown;
    Rml::Element* return_focus = nullptr;
    bool syncing = false;

    Choice sex{document, "case"}, region{document, "region"}, mode{document, "mode"}, layer{document, "layer"},
        plane{document, "plane"}, direction{document, "direction"}, window{document, "window"};
    Text contrast{document, "contrast"}, question{document, "question"}, blank_title{document, "blank-title"},
        blank_text{document, "blank-text"}, reconnect{document, "reconnect-label"}, zoom{document, "zoom"},
        slice_low{document, "slice-low"}, slice_high{document, "slice-high"},
        protocol_name{document, "protocol-name"}, purpose{document, "purpose"}, tissue{document, "tissue"},
        identity{document, "identity"}, rows{document, "rows"};
    Part unpinned{document, "unpinned"}, mismatch{document, "mismatch"}, plane_choice{document, "plane-choices"},
        realism_choice{document, "realism"}, unadjustable{document, "unadjustable"}, gradient{document, "gradient"},
        display_window{document, "display-window"}, unread{document, "unread"}, read{document, "read"},
        focus{document, "focus"};
    Rml::Element *realism = require(document, "realism"), *cancel = require(document, "cancel"),
        *live_pane = require(document, "hx-live"), *reference_pane = require(document, "hx-reference"),
        *details_pane = require(document, "hx-details");
    Well live{document, "live"}, reference{document, "reference"};
    Level head{document, "head"}, tail{document, "tail"};
    std::vector<Track> tracks;

    Impl(Rml::Context& owner, Session& source) : context(owner), session(source), document(load(owner)) {
        tracks.reserve(1 + std::size(settings));
        tracks.emplace_back(document, slice_setting);
        for (const auto& s : settings) tracks.emplace_back(document, s);
        bind_image(*require(document, "live"), session, false);
        bind_image(*require(document, "reference"), session, true);
        document->AddEventListener(Rml::EventId::Click, this);
        document->AddEventListener(Rml::EventId::Change, this);
    }

    ~Impl() override {
        document->RemoveEventListener(Rml::EventId::Click, this);
        document->RemoveEventListener(Rml::EventId::Change, this);
        document->Close();
    }

    void theme(const std::string& sheet, rmlui_visual::ColorThemeType type) {
        if (sheet == theme_sheet) return;
        auto styles = Rml::Factory::InstanceStyleSheetString(
            sheet + rmlui_visual::workbench_views_stylesheet + stylesheet);
        if (!styles) throw std::runtime_error("Cannot load the interface styles");
        using rmlui_visual::ColorThemeType;
        const bool dark_contrast = type == ColorThemeType::HighContrastDark;
        const bool light_contrast = type == ColorThemeType::HighContrastLight;
        document->SetClass("vs", type == ColorThemeType::Light);
        document->SetClass("vs-dark", type == ColorThemeType::Dark);
        document->SetClass("hc-black", dark_contrast);
        document->SetClass("hc-light", light_contrast);
        document->SetClass("contrast", dark_contrast || light_contrast);
        document->SetStyleSheetContainer(std::move(styles));
        // Before its first sheet the document has no layout worth showing.
        if (std::exchange(theme_sheet, sheet).empty())
            document->Show(Rml::ModalFlag::None, Rml::FocusFlag::Document);
    }

    void update() {
        show_changes();
        details_pane->SetClass("wide", details_pane->GetOffsetWidth() > 2 * details_pane->GetOffsetHeight());
        level_wells();
    }

    // Keeps the compared images at one height and scale, however the captions and controls around them wrap.
    void level_wells() {
        bool level = session.display().intent == Intent::Compare;
        if (level) {
            // Until then the boxes are those of the last frame's bounds and texts.
            document->UpdateDocument();
            level = live_pane->IsVisible() && reference_pane->IsVisible() &&
                std::abs(live_pane->GetAbsoluteTop() - reference_pane->GetAbsoluteTop()) < 1 &&
                std::abs(live_pane->GetOffsetHeight() - reference_pane->GetOffsetHeight()) < 1;
        }
        head.set(level);
        tail.set(level);
    }

    void show_changes() {
        const auto& d = session.display();
        auto* focused = context.GetFocusElement();
        if (focused && focused->GetOwnerDocument() != document) focused = nullptr;
        // A hidden control would still take the keys.
        if (focused && !focused->IsVisible(true)) {
            focused = return_focus && return_focus->IsVisible(true) ? return_focus : document;
            focused->Focus();
            return_focus = nullptr;
        }
        const auto now = fields(d);
        if (shown && *shown == now) return;
        shown = owned(now);

        const bool asking = !d.confirmation.empty();
        if (asking && !document->IsClassSet("asking")) {
            return_focus = focused;
            cancel->Focus(true);
        }
        document->SetClass("asking", asking);
        show_situation(d);
        show_subject(d);
        show_images(d);
        show_protocol(d);
        show_reading(d);
    }

    void show_situation(const Display& d) {
        // OCT scans one site on the skin, and histology is always shown at its own scale.
        const bool site = slices(d) && d.controls.mode == "oct";
        document->SetClass("orbit", targets_volume(d));
        document->SetClass("fixed-site", site);
        document->SetClass("fixed-scale", site || (slices(d) && d.controls.mode == "micro"));
        // Explore has no protocol, and Inspect is about the point.
        document->SetClass("readout", d.intent == Intent::Explore || d.intent == Intent::Inspect);
        document->SetClass("inspect", d.intent == Intent::Inspect);
        document->SetClass("offline", !d.connected);
        document->SetClass("busy", d.busy);
        document->SetClass("empty", !d.live);
        question.set(d.confirmation);
    }

    void show_subject(const Display& d) {
        sex.select(subject_sex(d.state));
        region.select(d.region);
        mode.select(d.controls.mode);
        layer.select(d.controls.layer);
        contrast.set(d.intent == Intent::Compare ? "Live contrast" : "Contrast");
    }

    void show_images(const Display& d) {
        const auto& c = d.controls;
        live.show(d.live.get(), d.state);
        reference.show(d.reference.get(), d.state);
        unpinned.show(!d.reference);
        mismatch.show(d.reference && !d.reference->volume && position(d.reference->controls) != position(c));
        if (!d.live) {
            blank_title.set(d.connected ? d.busy ? "Preparing the image" : "No image" :
                d.busy ? "Connecting to HumanXX Studio" : "HumanXX Studio is not connected");
            blank_text.set(d.error.empty() ? d.status : d.error);
            reconnect.set(d.connected ? "Try again" : "Reconnect");
        }
        plane_choice.show(!always_axial(c));
        plane.select(c.plane);
        zoom.set(zoom_text(d));
        const bool sagittal = !always_axial(c) && c.plane == "sagittal";
        const bool coronal = !always_axial(c) && c.plane == "coronal";
        slice_low.set(sagittal ? "R" : coronal ? "P" : "I");
        slice_high.set(sagittal ? "L" : coronal ? "A" : "S");
    }

    void show_protocol(const Display& d) {
        const auto& c = d.controls;
        const auto* chosen = find_mode(c.mode);
        protocol_name.set(chosen ? chosen->name : c.mode);
        purpose.set(chosen ? chosen->purpose : "");
        realism_choice.show(has_scanner(d));
        realism->SetClass("selected", c.realism);
        unadjustable.show(!has_scanner(d) && !has_bolus(d));
        gradient.show(has_gradient(d));
        direction.select(c.direction);
        display_window.show(has_hounsfield(d));
        window.select(c.window);
        // Setting a track announces a change, as a drag does.
        syncing = true;
        for (auto& track : tracks) track.show(d);
        syncing = false;
    }

    void show_reading(const Display& d) {
        const bool ready = !d.probe.empty();
        unread.show(!ready);
        read.show(ready);
        if (!ready) return;
        const auto [name, detail] = identify(d.probe);
        tissue.set(name);
        identity.set(detail);
        rows.set_rml(reading_rows(d.probe, d.intent == Intent::Inspect));
        focus.show(on_tissue(d.probe) && point(d.probe, "worldPos"));
    }

    void ProcessEvent(Rml::Event& event) override {
        if (event == Rml::EventId::Change) {
            if (syncing) return;
            if (const auto* s = find_setting(*event.GetTargetElement())) move(*s, event.GetParameter("value", 0.f));
            return;
        }
        for (auto* element = event.GetTargetElement(); element; element = element->GetParentNode()) {
            const auto action = element->GetAttribute<Rml::String>("data-action", "");
            if (!action.empty()) return press(*element, action);
        }
    }

    void press(const Rml::Element& button, const std::string& action) {
        const double amount = button.GetAttribute("data-amount", 0.f);
        if (action == "nudge") {
            if (const auto* s = find_setting(button))
                move(*s, to_track(*s, session.display().controls.*s->value) + amount * s->nudge);
            return;
        }
        if (action == "match") return match_reference();
        session.command(action, amount);
    }

    void move(const Setting& s, double position) {
        const auto [low, high] = track_range(s, session.display().controls);
        const double steps = std::round((position - low) / s.step);
        session.command(std::string("set:") + s.field, from_track(s, std::clamp(low + steps * s.step, low, high)));
    }

    void match_reference() {
        const auto target = session.display().reference;
        if (!target) return;
        const auto& c = target->controls;
        session.command("plane:" + c.plane);
        session.command("set:slice", c.slice);
        session.command("set:zoom", c.zoom);
        session.command("set:panX", c.panX);
        session.command("set:panY", c.panY);
    }
};

View::View(Rml::Context& context, Session& session) : impl_(std::make_unique<Impl>(context, session)) {}
View::~View() = default;

void View::theme(const std::string& sheet, rmlui_visual::ColorThemeType type) { impl_->theme(sheet, type); }

// The panes' bounds and the context's density already hold what the host passes.
void View::update(int, int, float) { impl_->update(); }

}
