#include "controls_pane.hpp"

#include <rmlui_visual/image_decode.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/media_widgets.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/property_field.hpp>
#include <rmlui_visual/scene_types.hpp>

#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/PropertyDictionary.h>
#include <RmlUi/Core/RenderManager.h>
#include <RmlUi/Core/StringUtilities.h>
#include <RmlUi/Core/StyleSheetSpecification.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

constexpr auto pane_id = controls_view;
constexpr std::array<const char*, 5> chart_color_vars = {
    "--vscode-charts-blue",
    "--vscode-charts-orange",
    "--vscode-charts-green",
    "--vscode-charts-purple",
    "--vscode-charts-red",
};

std::uint64_t types_revision(const ModuleContext& context) { return context.types ? context.types->revision() : 0; }

std::string format_real_draft(double value) {
    if (!std::isfinite(value)) return "0";
    if (value == 0.0) value = 0.0;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(10) << value;
    return out.str();
}

void add_quad(Rml::Mesh& mesh, float left, float top, float right, float bottom,
        Rml::ColourbPremultiplied color, float u0 = 0.f, float v0 = 0.f, float u1 = 1.f, float v1 = 1.f) {
    if (right <= left || bottom <= top) return;
    const int base = static_cast<int>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), {
        {{left, top}, color, {u0, v0}},
        {{right, top}, color, {u1, v0}},
        {{right, bottom}, color, {u1, v1}},
        {{left, bottom}, color, {u0, v1}},
    });
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

void add_segment(Rml::Mesh& mesh, float x0, float y0, float x1, float y1, float half_width,
        Rml::ColourbPremultiplied color) {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 1e-4f)) return;
    const float nx = (-dy / len) * half_width;
    const float ny = (dx / len) * half_width;
    const int base = static_cast<int>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), {
        {{x0 + nx, y0 + ny}, color, {0.f, 0.f}},
        {{x1 + nx, y1 + ny}, color, {1.f, 0.f}},
        {{x1 - nx, y1 - ny}, color, {1.f, 1.f}},
        {{x0 - nx, y0 - ny}, color, {0.f, 1.f}},
    });
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

struct CachedCssColor {
    Rml::String raw;
    Rml::ColourbPremultiplied color{0, 0};
    bool has_raw = false;
    bool present = false;
};

std::optional<Rml::ColourbPremultiplied> variable_color(Rml::Element& element, const Rml::String& variable,
        CachedCssColor* cache = nullptr) {
    const Rml::ColourbPremultiplied transparent(0, 0);
    const auto* property = element.GetProperty(variable);
    if (!property) {
        if (cache) *cache = {};
        return {};
    }
    const auto next = property->ToString();
    if (cache && cache->has_raw && cache->raw == next) {
        return cache->present ? std::optional<Rml::ColourbPremultiplied>(cache->color) : std::nullopt;
    }
    Rml::ColourbPremultiplied parsed = transparent;
    Rml::PropertyDictionary dictionary;
    if (Rml::StyleSheetSpecification::ParsePropertyDeclaration(dictionary, "color", next)) {
        if (const auto* color = dictionary.GetProperty(Rml::PropertyId::Color); color && color->unit == Rml::Unit::COLOUR)
            parsed = color->Get<Rml::Colourb>().ToPremultiplied();
    }
    if (cache) {
        cache->raw = next;
        cache->color = parsed;
        cache->has_raw = true;
        cache->present = true;
    }
    return parsed;
}

// Custom vector plot canvas drawn in OnRender using current --vscode-charts-* theme variables.
class GuiPlotElement final : public Rml::Element {
    DecodedPlotSeries series_;
    Rml::Geometry geometry_;
    Rml::Vector2f previous_size_{};
    float previous_scale_ = 0.f;
    double previous_height_ = -1.0;
    std::vector<Rml::String> missing_;
    std::array<CachedCssColor, 1 + chart_color_vars.size()> color_cache_{};
    std::vector<Rml::ColourbPremultiplied> previous_colors_;
    std::string blob_key_;
    bool dirty_ = true;

    Rml::ColourbPremultiplied color_var(std::size_t slot, const Rml::String& variable) {
        const Rml::ColourbPremultiplied transparent(0, 0);
        if (std::find(missing_.begin(), missing_.end(), variable) != missing_.end()) return transparent;
        const auto read = variable_color(*this, variable, &color_cache_[slot]);
        if (!read) missing_.push_back(variable);
        return read.value_or(transparent);
    }

    std::vector<Rml::ColourbPremultiplied> palette_colors() {
        std::vector<Rml::ColourbPremultiplied> out;
        out.reserve(1 + chart_color_vars.size());
        out.push_back(color_var(0, "--vscode-panel-border"));
        for (std::size_t i = 0; i < chart_color_vars.size(); ++i)
            out.push_back(color_var(1 + i, chart_color_vars[i]));
        return out;
    }

    float scale() const {
        const auto* context = GetContext();
        return context ? context->GetDensityIndependentPixelRatio() : 1.f;
    }

public:
    explicit GuiPlotElement(const Rml::String& tag) : Element(tag) {
        SetClass("gui-plot-canvas", true);
    }

    void update_plot(const std::optional<Blob>& x_blob, const std::optional<Blob>& y_blob,
            const std::string& labels, double height) {
        if (previous_height_ != height) {
            previous_height_ = height;
            SetProperty(Rml::PropertyId::Height, Rml::Property(static_cast<float>(height), Rml::Unit::DP));
        }
        const auto blob_sig = [](const std::optional<Blob>& blob) {
            if (!blob) return std::string();
            std::string sig = blob->hash + ":" + std::to_string(blob->byte_size()) + ":" +
                std::to_string(static_cast<int>(blob->dtype));
            for (const auto dim : blob->shape) sig += ":" + std::to_string(dim);
            return sig;
        };
        const std::string key = blob_sig(x_blob) + "|" + blob_sig(y_blob) + "|" + labels;
        if (key == blob_key_) return;
        blob_key_ = key;
        if (x_blob && y_blob) series_ = decode_plot_series(*x_blob, *y_blob, labels);
        else series_ = {};
        dirty_ = true;
    }

    void OnPropertyChange(const Rml::PropertyIdSet& changed) override {
        Element::OnPropertyChange(changed);
        missing_.clear();
        dirty_ = true;
    }

    void OnStyleSheetChange() override {
        Element::OnStyleSheetChange();
        missing_.clear();
        dirty_ = true;
    }

    void OnRender() override {
        const auto size = GetBox().GetSize(Rml::BoxArea::Content);
        if (size.x <= 2.f || size.y <= 2.f) return;
        const float density = scale();
        const auto colors = palette_colors();
        if (dirty_ || size != previous_size_ || density != previous_scale_ || colors != previous_colors_) {
            Rml::Mesh mesh;
            const float pad = 8.f * density;
            const float left = pad;
            const float top = pad;
            const float right = std::max(left + 1.f, size.x - pad);
            const float bottom = std::max(top + 1.f, size.y - pad);
            const float width = right - left;
            const float height = bottom - top;
            const auto grid_col = colors[0];
            if (grid_col.alpha > 0) {
                for (int g = 0; g <= 4; ++g) {
                    const float y = top + (height * static_cast<float>(g)) / 4.f;
                    add_quad(mesh, left, y, right, y + std::max(1.f, density), grid_col);
                }
            }
            if (!series_.x.empty() && !series_.series.empty()) {
                const auto normalize_plot_axis = [](double value, double low, double high) {
                    if (low == high) return 0.5;
                    if (std::isfinite(high - low)) return (value - low) / (high - low);
                    return (value / 2.0 - low / 2.0) / (high / 2.0 - low / 2.0);
                };
                double x_min = std::numeric_limits<double>::infinity();
                double x_max = -std::numeric_limits<double>::infinity();
                for (double xv : series_.x) {
                    if (!std::isfinite(xv)) continue;
                    x_min = std::min(x_min, xv);
                    x_max = std::max(x_max, xv);
                }

                double y_min = std::numeric_limits<double>::infinity();
                double y_max = -std::numeric_limits<double>::infinity();
                for (const auto& item : series_.series) {
                    for (double v : item.values) {
                        if (!std::isfinite(v)) continue;
                        y_min = std::min(y_min, v);
                        y_max = std::max(y_max, v);
                    }
                }
                if (std::isfinite(x_min) && std::isfinite(x_max) && std::isfinite(y_min) && std::isfinite(y_max)) {
                    const float half_stroke = std::max(1.f, 1.25f * density);
                    for (std::size_t s = 0; s < series_.series.size(); ++s) {
                        const auto col = colors[1 + (s % chart_color_vars.size())];
                        const auto& vals = series_.series[s].values;
                        const std::size_t n = std::min(series_.x.size(), vals.size());
                        if (n < 2) continue;
                        for (std::size_t i = 1; i < n; ++i) {
                            const double x0 = series_.x[i - 1], x1 = series_.x[i];
                            const double v0 = vals[i - 1], v1 = vals[i];
                            if (!std::isfinite(x0) || !std::isfinite(x1) || !std::isfinite(v0) || !std::isfinite(v1))
                                continue;
                            const float px0 = left + static_cast<float>(normalize_plot_axis(x0, x_min, x_max)) * width;
                            const float px1 = left + static_cast<float>(normalize_plot_axis(x1, x_min, x_max)) * width;
                            const float py0 = bottom - static_cast<float>(normalize_plot_axis(v0, y_min, y_max)) * height;
                            const float py1 = bottom - static_cast<float>(normalize_plot_axis(v1, y_min, y_max)) * height;
                            add_segment(mesh, px0, py0, px1, py1, half_stroke, col);
                        }
                    }
                }
            }
            if (auto* rm = GetRenderManager()) geometry_ = rm->MakeGeometry(std::move(mesh));
            previous_size_ = size;
            previous_scale_ = density;
            previous_colors_ = colors;
            dirty_ = false;
        }
        if (geometry_) geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content).Round());
    }
};

class GuiDataSurface final : public Rml::Element, private Rml::EventListener {
    static constexpr std::array selection_events{"mousedown", "mouseup", "drag", "dragend", "click", "keydown", "focus", "blur"};
    std::vector<double> bins_;
    std::vector<GuiScatterPoint> points_;
    std::vector<Rml::Vector2f> normalized_;
    std::unordered_set<std::string> selected_;
    Rml::Geometry geometry_;
    Rml::Vector2f size_{};
    float previous_density_ = 0.f;
    std::array<Rml::ColourbPremultiplied, 4> colors_{};
    std::array<CachedCssColor, 4> color_cache_{};
    double previous_plot_height_ = -1.0;
    std::optional<Rml::Vector2f> start_, end_;
    std::optional<GuiControlNode> deferred_;
    std::string focused_point_;
    bool scatter_ = false, disabled_ = false, dirty_ = true;
    std::function<void(std::string)> select_;

    static double normalize(double value, double low, double high) {
        if (low == high) return 0.5;
        if (std::isfinite(high - low)) return (value - low) / (high - low);
        return (value / 2.0 - low / 2.0) / (high / 2.0 - low / 2.0);
    }

    float density() const {
        const auto* ctx = GetContext();
        return ctx ? ctx->GetDensityIndependentPixelRatio() : 1.f;
    }

    Rml::Vector2f position(std::size_t index) {
        const auto size = GetBox().GetSize(Rml::BoxArea::Content);
        const float inset = std::min(8.f * density(), std::min(size.x, size.y) / 2.f);
        const auto p = normalized_[index];
        return {inset + (size.x - 2.f * inset) * p.x, inset + (size.y - 2.f * inset) * p.y};
    }

    Rml::Vector2f pointer(Rml::Event& event) {
        return Rml::Vector2f(event.GetParameter<float>("mouse_x", 0.f),
            event.GetParameter<float>("mouse_y", 0.f)) - GetAbsoluteOffset(Rml::BoxArea::Content);
    }

    void select_at(Rml::Vector2f pointer_position, bool additive) {
        float distance = 8.f * density();
        const GuiScatterPoint* nearest = nullptr;
        for (std::size_t i = 0; i < points_.size(); ++i) {
            const auto current = (position(i) - pointer_position).Magnitude();
            if (current >= distance) continue;
            distance = current;
            nearest = &points_[i];
        }
        if (nearest) {
            focused_point_ = nearest->id;
            select_point(nearest->id, additive);
        } else if (!additive) {
            selected_.clear();
            publish();
        } else {
            apply_deferred();
        }
    }

    void select_point(const std::string& id, bool additive) {
        if (!additive) selected_.clear();
        if (!additive || !selected_.erase(id)) selected_.insert(id);
        publish();
    }

    void apply_deferred() {
        if (auto next = std::exchange(deferred_, std::nullopt)) update(*next);
    }

    void cancel_marquee() {
        start_.reset();
        end_.reset();
        dirty_ = true;
        apply_deferred();
    }

    void publish() {
        std::string ids;
        auto remaining = selected_;
        for (const auto& point : points_) {
            if (!remaining.erase(point.id)) continue;
            if (!ids.empty()) ids += ',';
            ids += point.id;
        }
        dirty_ = true;
        auto callback = select_;
        apply_deferred();
        if (callback) callback(std::move(ids));
    }

    void ProcessEvent(Rml::Event& event) override {
        if (!scatter_ || disabled_) return;
        const auto& type = event.GetType();
        const bool shift = event.GetParameter<bool>("shift_key", false);
        if (type == "focus") {
            if (focused_point_.empty() && !points_.empty()) focused_point_ = points_.front().id;
            dirty_ = true;
        } else if (type == "blur") {
            cancel_marquee();
        } else if (type == "keydown") {
            const auto key = event.GetParameter<int>("key_identifier", 0);
            if (key == Rml::Input::KI_ESCAPE && start_) {
                event.StopPropagation();
                cancel_marquee();
                return;
            }
            if (points_.empty() || start_ || (key != Rml::Input::KI_LEFT && key != Rml::Input::KI_RIGHT &&
                    key != Rml::Input::KI_SPACE && key != Rml::Input::KI_RETURN)) return;
            event.StopPropagation();
            const auto current = std::find_if(points_.begin(), points_.end(),
                [&](const GuiScatterPoint& point) { return point.id == focused_point_; });
            auto index = current == points_.end() ? std::size_t{0} :
                static_cast<std::size_t>(current - points_.begin());
            if (key == Rml::Input::KI_LEFT) index = (index + points_.size() - 1) % points_.size();
            else if (key == Rml::Input::KI_RIGHT) index = (index + 1) % points_.size();
            focused_point_ = points_[index].id;
            dirty_ = true;
            if (key == Rml::Input::KI_SPACE || key == Rml::Input::KI_RETURN)
                select_point(focused_point_, shift || event.GetParameter<bool>("ctrl_key", false) ||
                    event.GetParameter<bool>("meta_key", false));
        } else if (type == "mousedown" && event.GetParameter<int>("button", -1) == 0) {
            start_ = shift ? std::optional(pointer(event)) : std::nullopt;
            end_.reset();
        } else if (type == "mouseup" && start_ && !end_) {
            cancel_marquee();
        } else if (type == "drag" && start_) {
            end_ = pointer(event);
            dirty_ = true;
        } else if (type == "dragend" && start_) {
            if (!end_) {
                cancel_marquee();
                return;
            }
            const auto finish = pointer(event);
            const auto start = *std::exchange(start_, std::nullopt);
            end_.reset();
            dirty_ = true;
            if ((finish - start).Magnitude() <= 2.f * density()) {
                select_at(finish, true);
                return;
            }
            bool changed = false;
            for (std::size_t i = 0; i < points_.size(); ++i) {
                const auto p = position(i);
                if (p.x >= std::min(start.x, finish.x) && p.x <= std::max(start.x, finish.x) &&
                        p.y >= std::min(start.y, finish.y) && p.y <= std::max(start.y, finish.y))
                    changed |= selected_.insert(points_[i].id).second;
            }
            if (changed) publish();
            else apply_deferred();
        } else if (type == "click" && !end_) {
            start_.reset();
            select_at(pointer(event), shift || event.GetParameter<bool>("ctrl_key", false) ||
                event.GetParameter<bool>("meta_key", false));
        }
    }

public:
    explicit GuiDataSurface(const Rml::String& tag) : Element(tag) {
        for (const auto* name : selection_events) AddEventListener(name, this);
    }

    ~GuiDataSurface() override {
        for (const auto* name : selection_events) RemoveEventListener(name, this);
    }

    void set_selection_handler(std::function<void(std::string)> callback) { select_ = std::move(callback); }

    void update(const GuiControlNode& node) {
        scatter_ = node.type == gui_scatter_type;
        disabled_ = node.disabled;
        if (!scatter_) {
            if (bins_ != node.histogram) {
                bins_ = node.histogram;
                dirty_ = true;
            }
            return;
        }
        if (previous_plot_height_ != node.plot_height) {
            previous_plot_height_ = node.plot_height;
            SetProperty(Rml::PropertyId::Height, Rml::Property(static_cast<float>(node.plot_height), Rml::Unit::DP));
        }
        if (start_ && !disabled_) {
            deferred_ = node;
            return;
        }
        deferred_.reset();
        SetProperty("tab-index", disabled_ ? "none" : "auto");
        if (disabled_) {
            start_.reset();
            end_.reset();
        }
        points_ = node.points;
        selected_ = {node.selected_ids.begin(), node.selected_ids.end()};
        normalized_.clear();
        if (!points_.empty()) {
            const auto [left, right] = std::minmax_element(points_.begin(), points_.end(),
                [](const auto& a, const auto& b) { return a.x < b.x; });
            const auto [bottom, top] = std::minmax_element(points_.begin(), points_.end(),
                [](const auto& a, const auto& b) { return a.y < b.y; });
            for (const auto& p : points_) normalized_.push_back({
                static_cast<float>(normalize(p.x, left->x, right->x)),
                static_cast<float>(1.0 - normalize(p.y, bottom->y, top->y))});
        }
        dirty_ = true;
    }

    void OnRender() override {
        const auto size = GetBox().GetSize(Rml::BoxArea::Content);
        if (size.x <= 0.f || size.y <= 0.f) return;
        const Rml::ColourbPremultiplied transparent(0, 0);
        const std::array colors{
            variable_color(*this, "--vscode-charts-blue", &color_cache_[0]).value_or(transparent),
            variable_color(*this, "--vscode-charts-purple", &color_cache_[1]).value_or(transparent),
            variable_color(*this, "--vscode-focusBorder", &color_cache_[2]).value_or(transparent),
            variable_color(*this, "--vscode-editor-selectionBackground", &color_cache_[3]).value_or(transparent),
        };
        const float ratio = density();
        if (dirty_ || size_ != size || previous_density_ != ratio || colors_ != colors) {
            Rml::Mesh mesh;
            if (scatter_) {
                double low = std::numeric_limits<double>::infinity(), high = -low;
                for (const auto& point : points_) if (point.color) {
                    low = std::min(low, *point.color);
                    high = std::max(high, *point.color);
                }
                const float halo = std::max(1.f, std::round(ratio));
                for (std::size_t i = 0; i < points_.size(); ++i) {
                    const auto& point = points_[i];
                    const auto p = position(i);
                    const bool selected = selected_.count(point.id) != 0;
                    const float radius = (selected ? 4.f : 2.5f) * ratio;
                    const float tint = point.color ? static_cast<float>(normalize(*point.color, low, high)) : 0.f;
                    const auto blend = [tint](auto a, auto b) { return static_cast<Rml::byte>(a + (b - a) * tint); };
                    const Rml::ColourbPremultiplied fill(blend(colors[0].red, colors[1].red),
                        blend(colors[0].green, colors[1].green), blend(colors[0].blue, colors[1].blue),
                        blend(colors[0].alpha, colors[1].alpha));
                    if (selected || (IsPseudoClassSet("focus") && point.id == focused_point_))
                        add_quad(mesh, p.x - radius - halo, p.y - radius - halo,
                            p.x + radius + halo, p.y + radius + halo, colors[2]);
                    add_quad(mesh, p.x - radius, p.y - radius, p.x + radius, p.y + radius, fill);
                }
                if (start_ && end_) add_quad(mesh, std::clamp(std::min(start_->x, end_->x), 0.f, size.x),
                    std::clamp(std::min(start_->y, end_->y), 0.f, size.y),
                    std::clamp(std::max(start_->x, end_->x), 0.f, size.x),
                    std::clamp(std::max(start_->y, end_->y), 0.f, size.y), colors[3]);
            } else if (!bins_.empty()) {
                const float width = size.x / static_cast<float>(bins_.size());
                for (std::size_t i = 0; i < bins_.size(); ++i) {
                    if (bins_[i] <= 0.0) continue;
                    add_quad(mesh, float(i) * width, size.y * (1.f - float(bins_[i])),
                        float(i + 1) * width, size.y, colors[0]);
                }
            }
            if (auto* renderer = GetRenderManager()) geometry_ = renderer->MakeGeometry(std::move(mesh));
            dirty_ = false;
            size_ = size;
            previous_density_ = ratio;
            colors_ = colors;
        }
        if (geometry_) geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content).Round());
    }
};

// Custom image element decoding RGBA8 blobs, premultiplying alpha for RmlUi backends, and drawing aspect-fitted.
class GuiImageElement final : public Rml::Element {
    std::string blob_key_;
    int img_width_ = 0;
    int img_height_ = 0;
    std::shared_ptr<const std::vector<Rml::byte>> premultiplied_rgba_;
    Rml::CallbackTexture callback_texture_;
    Rml::Geometry geometry_;
    Rml::Vector2f previous_size_{};
    bool dirty_ = true;

public:
    explicit GuiImageElement(const Rml::String& tag) : Element(tag) {
        SetClass("gui-image-canvas", true);
    }

    void update_image(const std::optional<Blob>& blob, double max_height) {
        std::string next_key;
        if (blob && !blob->empty()) {
            next_key = blob->hash + ":" + std::to_string(blob->byte_size()) + ":" +
                std::to_string(static_cast<int>(blob->dtype));
            for (const auto dim : blob->shape) next_key += "x" + std::to_string(dim);
        }
        if (next_key != blob_key_) {
            blob_key_ = next_key;
            premultiplied_rgba_.reset();
            callback_texture_ = {};
            img_width_ = img_height_ = 0;
            if (blob && !blob->empty()) {
                const DecodedImage decoded = decode_image_rgba8(*blob);
                if (decoded.width > 0 && decoded.height > 0 &&
                        decoded.rgba.size() >= static_cast<std::size_t>(decoded.width) * decoded.height * 4) {
                    const std::size_t pixels = static_cast<std::size_t>(decoded.width) * decoded.height;
                    auto premult = std::make_shared<std::vector<Rml::byte>>(pixels * 4);
                    for (std::size_t i = 0; i < pixels; ++i) {
                        const auto r = decoded.rgba[i * 4 + 0];
                        const auto g = decoded.rgba[i * 4 + 1];
                        const auto b = decoded.rgba[i * 4 + 2];
                        const auto a = decoded.rgba[i * 4 + 3];
                        (*premult)[i * 4 + 0] = static_cast<Rml::byte>((static_cast<unsigned>(r) * a + 127u) / 255u);
                        (*premult)[i * 4 + 1] = static_cast<Rml::byte>((static_cast<unsigned>(g) * a + 127u) / 255u);
                        (*premult)[i * 4 + 2] = static_cast<Rml::byte>((static_cast<unsigned>(b) * a + 127u) / 255u);
                        (*premult)[i * 4 + 3] = a;
                    }
                    img_width_ = static_cast<int>(decoded.width);
                    img_height_ = static_cast<int>(decoded.height);
                    premultiplied_rgba_ = std::move(premult);
                }
            }
            dirty_ = true;
        }
        const double target_h = img_height_ > 0
            ? std::max(40.0, std::min(max_height, static_cast<double>(img_height_)))
            : std::min(max_height, 80.0);
        SetProperty(Rml::PropertyId::Height, Rml::Property(static_cast<float>(target_h), Rml::Unit::DP));
    }

    void OnRender() override {
        const auto size = GetBox().GetSize(Rml::BoxArea::Content);
        if (size.x <= 1.f || size.y <= 1.f || !premultiplied_rgba_ || img_width_ <= 0 || img_height_ <= 0) return;
        auto* rm = GetRenderManager();
        if (!rm) return;
        if (!callback_texture_) {
            auto pixels = premultiplied_rgba_;
            const int w = img_width_, h = img_height_;
            callback_texture_ = rm->MakeCallbackTexture([pixels, w, h](const Rml::CallbackTextureInterface& iface) {
                return iface.GenerateTexture({pixels->data(), pixels->size()}, {w, h});
            });
        }
        if (dirty_ || size != previous_size_) {
            const Rect slot{0.f, 0.f, size.x, size.y};
            const Rect fitted = aspect_fit(slot, img_width_, img_height_);
            Rml::Mesh mesh;
            add_quad(mesh, fitted.x, fitted.y, fitted.x + fitted.width, fitted.y + fitted.height,
                {255, 255, 255, 255}, 0.f, 0.f, 1.f, 1.f);
            geometry_ = rm->MakeGeometry(std::move(mesh));
            previous_size_ = size;
            dirty_ = false;
        }
        if (geometry_ && callback_texture_)
            geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content).Round(), callback_texture_);
    }
};

std::string control_id_for(std::string_view id) { return "gui-ctrl-" + std::string(id); }

std::string control_id_for_axis(std::string_view id, std::size_t axis) {
    const char suffix = axis == 0 ? 'x' : axis == 1 ? 'y' : 'z';
    return "gui-ctrl-" + std::string(id) + "-" + suffix;
}

void keep_selection(Rml::ElementFormControlInput& input, const Rml::String& before, int start, int end) {
    const auto after = input.GetValue();
    const auto length = static_cast<int>(Rml::StringUtilities::LengthUTF8(before));
    const auto now = static_cast<int>(Rml::StringUtilities::LengthUTF8(after));
    if (after != before && length > 0 && start == 0 && end == length) input.SetSelectionRange(0, now);
    else input.SetSelectionRange(std::min(start, now), std::min(end, now));
}

std::vector<std::string> dropdown_choices_for(const GuiControlNode& node) {
    auto choices = node.options;
    if (!node.text_value.empty() &&
            std::find(choices.begin(), choices.end(), node.text_value) == choices.end()) {
        choices.insert(choices.begin(), node.text_value);
    }
    return choices;
}

void append_structure_signature(const std::vector<GuiControlNode>& nodes,
        const std::unordered_map<std::string, bool>& expanded, std::string& out) {
    for (const auto& node : nodes) {
        out += node.id + ":" + node.type + ":" + node.label + ":" + node.hint + ":" +
            (node.disabled ? "1" : "0");
        if (node.type == gui_folder_type) {
            const auto it = expanded.find(node.id);
            const bool open = it != expanded.end() ? it->second : node.expand_by_default;
            out += open ? ":open" : ":closed";
        } else if (node.type == gui_dropdown_type) {
            for (const auto& opt : dropdown_choices_for(node)) out += "," + opt;
        } else if (node.type == gui_markdown_type) {
            out += ":" + std::to_string(node.markdown_content.size()) + ":" + node.markdown_content;
        } else if (node.type == gui_plot_type || node.type == gui_scatter_type) {
            out += ":" + node.series_labels + ":" + node.x_label + ":" + node.y_label;
        } else if (node.type == gui_channel_list_type) {
            for (const auto& channel : node.channels)
                out += ":" + std::to_string(channel.id.size()) + ":" + channel.id +
                    ":" + std::to_string(channel.name.size()) + ":" + channel.name;
        } else if (node.type == gui_image_type) {
            out += ":" + node.caption + ":" + node.format;
        }
        out += ";";
        if (!node.children.empty()) {
            out += "{";
            append_structure_signature(node.children, expanded, out);
            out += "}";
        }
    }
}

std::string build_structure_signature(const std::vector<GuiControlNode>& tree,
        const std::unordered_map<std::string, bool>& expanded) {
    if (tree.empty()) return "<empty>";
    std::string sig;
    append_structure_signature(tree, expanded, sig);
    return sig;
}

Rml::Element& append_text_child(Rml::ElementDocument& doc, Rml::Element& parent, std::string_view tag,
        std::string_view cls, std::string_view text) {
    auto el = doc.CreateElement(Rml::String(tag));
    if (!cls.empty()) el->SetClass(Rml::String(cls), true);
    if (!text.empty()) el->AppendChild(doc.CreateTextNode(Rml::String(text)));
    return *parent.AppendChild(std::move(el));
}

void append_labeled_row(Rml::ElementDocument& doc, const GuiControlNode& node, Rml::ElementPtr& row_out,
        bool include_label = true) {
    row_out = doc.CreateElement("div");
    row_out->SetClass("gui-row", true);
    if (include_label) append_text_child(doc, *row_out, "div", "gui-label", node.label);
}

constexpr std::array range_fields{message("Minimum"), message("Maximum"), message("Gamma")};
constexpr std::array channel_fields{message("Min"), message("Max"), message("Gamma"), message("Opacity")};
constexpr std::array channel_values{&GuiChannelEntry::min_val, &GuiChannelEntry::max_val,
    &GuiChannelEntry::gamma, &GuiChannelEntry::opacity};

std::string channel_key(std::string_view id, std::size_t index) {
    return control_id_for(id) + "-channel-" + std::to_string(index);
}

void set_checked(Rml::Element& element, bool checked) {
    if (checked) element.SetAttribute("checked", "");
    else element.RemoveAttribute("checked");
}

Rml::ElementFormControl& append_data_input(Rml::Element& parent, const GuiControlNode& node,
        const std::string& key, const char* kind, const char* type, const char* css, const std::string& label) {
    auto input = parent.GetOwnerDocument()->CreateElement("input");
    input->SetId(key);
    input->SetClass(css, true);
    input->SetAttribute("type", type);
    input->SetAttribute("data-gui-id", node.id);
    input->SetAttribute("data-gui-kind", kind);
    input->SetAttribute("aria-label", label);
    if (node.disabled) input->SetAttribute("disabled", "");
    return static_cast<Rml::ElementFormControl&>(*parent.AppendChild(std::move(input)));
}

Rml::ElementFormControl& append_checkbox(Rml::Element& parent, const GuiControlNode& node,
        const std::string& key, const char* kind, const std::string& label) {
    auto& input = append_data_input(parent, node, key, kind, "checkbox", "gui-checkbox", label);
    input.SetInnerRML("<rv-symbol class=\"gui-checkmark\" aria-hidden=\"true\" name=\"check\" />"
        "<span class=\"gui-check-focus\" aria-hidden=\"true\" />");
    return input;
}

double finite_draft(const std::string& draft) {
    std::istringstream input(draft);
    input.imbue(std::locale::classic());
    double value;
    if (input >> value && (input >> std::ws).eof() && std::isfinite(value)) return value;
    return std::numeric_limits<double>::quiet_NaN();
}

} // namespace

InspectorModule::ControlsPane::ControlsPane(ModuleContext& context, std::unique_ptr<EvaluatedView>& fallback,
        const FilePickerHandler& picker)
    : context_(context), fallback_(fallback), file_picker_handler_(picker) {
    element_ = panes_.create(pane_id, *context.content, {}, PaneOverflow::Auto);
    if (!element_) return;
    element_->SetClass("controls-pane", true);
    panes_.set_visible(pane_id, false);
    element_->AddEventListener("click", this);
    element_->AddEventListener("change", this, true);
    element_->AddEventListener("blur", this, true);
    element_->AddEventListener("mousedown", this, true);
    element_->AddEventListener("dragend", this, true);
    if (auto* root = element_->GetContext()->GetRootElement()) {
        event_root_ = root->GetObserverPtr();
        root->AddEventListener("mouseup", this, true);
    }
}

InspectorModule::ControlsPane::~ControlsPane() { clear(); }

void InspectorModule::ControlsPane::clear() {
    if (event_root_) event_root_->RemoveEventListener("mouseup", this, true);
    event_root_ = {};
    active_range_ = {};
    layout_.clear();
    panes_.clear();
    element_ = nullptr;
    shown_.clear();
    color_swatches_.clear();
    plot_elements_.clear();
    image_elements_.clear();
    folder_toggles_.clear();
    folder_bodies_.clear();
    data_surfaces_.clear();
    editable_data_.clear();
    structure_signature_.clear();
    folder_expanded_.clear();
    built_ = placed_ = false;
    shown_view_ = asked_view_ = nullptr;
}

void InspectorModule::ControlsPane::hide() {
    if (active_range_) dirty_ = true;
    active_range_.reset();
    panes_.set_visible(pane_id, false);
    placed_ = false;
}

void InspectorModule::ControlsPane::set_stream_overrides(const GuiStreamOverrides* overrides,
        std::uint64_t revision) {
    if (stream_overrides_ == overrides && stream_revision_ == revision) return;
    stream_overrides_ = overrides;
    stream_revision_ = revision;
    dirty_ = true;
}

const EvaluatedView& InspectorModule::ControlsPane::view() const { return evaluated_view(context_, fallback_); }

bool InspectorModule::ControlsPane::shows_view() const {
    const auto& current = view();
    return &current == shown_view_ && current.revision() == shown_revision_ &&
        types_revision(context_) == shown_types_ && stream_revision_ == shown_stream_revision_ &&
        language_revision() == shown_language_;
}

void InspectorModule::ControlsPane::remember_view() {
    const auto& current = view();
    shown_view_ = &current;
    shown_revision_ = current.revision();
    shown_types_ = types_revision(context_);
    shown_stream_revision_ = stream_revision_;
    shown_language_ = language_revision();
}

void InspectorModule::ControlsPane::follow_view() {
    if (!element_ || !placed_ || !built_ || shows_view()) return;
    refresh_values();
}

bool InspectorModule::ControlsPane::take_view_moved() {
    if (!placed_ || !built_ || shows_view()) return false;
    const auto& current = view();
    const auto revision = current.revision();
    const auto types = types_revision(context_);
    if (&current == asked_view_ && revision == asked_revision_ && types == asked_types_ &&
            stream_revision_ == asked_stream_revision_ && language_revision() == asked_language_)
        return false;
    asked_view_ = &current;
    asked_revision_ = revision;
    asked_types_ = types;
    asked_stream_revision_ = stream_revision_;
    asked_language_ = language_revision();
    return true;
}

void InspectorModule::ControlsPane::place(const Rect& box) {
    if (!element_) return;
    const float framebuffer = context_.frame ? context_.frame->framebuffer_scale : 1.f;
    panes_.place(pane_id, box, framebuffer);
    panes_.set_visible(pane_id, true);
    layout_.place(*element_, box.width * framebuffer, context_.frame ? context_.frame->scale * framebuffer : 1.f, false);
    placed_ = true;
    if (!built_) {
        rebuild(project_gui_tree(view(), stream_overrides_));
    } else if (dirty_ || !shows_view()) {
        refresh_values();
    }
    dirty_ = false;
}

void InspectorModule::ControlsPane::drop_drafts() {
    active_range_.reset();
    dirty_ = true;
    folder_expanded_.clear();
    if (element_ && built_) rebuild(project_gui_tree(view(), stream_overrides_));
}

void InspectorModule::ControlsPane::rebuild(const std::vector<GuiControlNode>& tree) {
    if (!element_) return;
    auto* doc = element_->GetOwnerDocument();
    if (!doc) return;

    static Rml::ElementInstancerGeneric<GuiPlotElement> plot_instancer;
    static Rml::ElementInstancerGeneric<GuiImageElement> image_instancer;
    static Rml::ElementInstancerGeneric<GuiDataSurface> data_instancer;

    active_range_.reset();

    updating_ = true;
    layout_.clear();
    while (auto* child = element_->GetFirstChild()) element_->RemoveChild(child);
    shown_.clear();
    color_swatches_.clear();
    plot_elements_.clear();
    image_elements_.clear();
    folder_toggles_.clear();
    folder_bodies_.clear();
    data_surfaces_.clear();
    editable_data_.clear();

    element_->SetClass("has-controls", !tree.empty());
    if (tree.empty()) {
        append_text_child(*doc, *element_, "div", "controls-empty", localize("No controls in this document.")).SetAttribute("role", "status");
        updating_ = false;
        structure_signature_ = build_structure_signature(tree, folder_expanded_);
        built_ = true;
        remember_view();
        return;
    }

    auto build_control = [&](auto& self, const GuiControlNode& node, Rml::Element& parent, int depth) -> void {
        if (node.type == gui_folder_type) {
            auto folder = doc->CreateElement("div");
            folder->SetId("gui-folder-" + node.id);
            folder->SetClass("gui-folder", true);

            const auto exp_it = folder_expanded_.find(node.id);
            const bool expanded = exp_it != folder_expanded_.end() ? exp_it->second : node.expand_by_default;

            auto header = doc->CreateElement("button");
            header->SetId("gui-folder-toggle-" + node.id);
            header->SetClass("gui-folder-header", true);
            header->SetAttribute("data-gui-id", node.id);
            header->SetAttribute("data-gui-kind", "folder-toggle");
            header->SetAttribute("title", node.hint.empty() ? node.label : node.hint);

            auto arrow = doc->CreateElement("span");
            arrow->SetClass("gui-folder-arrow", true);
            arrow->AppendChild(doc->CreateTextNode(expanded ? "v" : ">"));
            header->AppendChild(std::move(arrow));
            header->AppendChild(doc->CreateTextNode(node.label));
            folder_toggles_[node.id] = header.get();
            folder->AppendChild(std::move(header));

            auto body = doc->CreateElement("div");
            body->SetId("gui-folder-body-" + node.id);
            body->SetClass("gui-folder-body", true);
            if (!expanded) body->SetClass("collapsed", true);
            auto* body_ptr = body.get();
            folder_bodies_[node.id] = body_ptr;
            // The stylesheet stops indenting after the second folder.
            for (const auto& child : node.children) self(self, child, *body_ptr, std::min(2, depth + 1));
            folder->AppendChild(std::move(body));
            parent.AppendChild(std::move(folder));
            return;
        }

        Rml::ElementPtr row;
        const bool show_top_label = node.type != gui_button_type && node.type != gui_checkbox_type &&
            node.type != gui_markdown_type;
        append_labeled_row(*doc, node, row, show_top_label);
        auto* row_ptr = row.get();

        if (node.type == gui_button_type) {
            auto btn = doc->CreateElement("button");
            btn->SetId(control_id_for(node.id));
            btn->SetClass("gui-button", true);
            btn->SetAttribute("data-gui-id", node.id);
            btn->SetAttribute("data-gui-kind", "button");
            if (node.disabled) btn->SetAttribute("disabled", "disabled");
            btn->AppendChild(doc->CreateTextNode(node.label));
            row_ptr->AppendChild(std::move(btn));
        } else if (node.type == gui_checkbox_type) {
            auto check_row = doc->CreateElement("label");
            check_row->SetClass("gui-checkbox-row", true);
            const auto key = control_id_for(node.id);
            auto& input = append_checkbox(*check_row, node, key, "checkbox", node.label);
            set_checked(input, node.bool_value);
            append_text_child(*doc, *check_row, "span", "gui-label", node.label);
            shown_[key] = node.bool_value ? "1" : "0";
            row_ptr->AppendChild(std::move(check_row));
        } else if (node.type == gui_number_type) {
            const std::string draft = format_real_draft(node.real_value);
            auto input = doc->CreateElement("input");
            input->SetId(control_id_for(node.id));
            input->SetClass("gui-number", true);
            input->SetAttribute("type", "text");
            input->SetAttribute("data-gui-id", node.id);
            input->SetAttribute("data-gui-kind", "number");
            if (!node.label.empty()) input->SetAttribute("aria-label", node.label);
            if (node.disabled) input->SetAttribute("disabled", "disabled");
            if (auto* form = dynamic_cast<Rml::ElementFormControl*>(input.get())) form->SetValue(draft);
            shown_[control_id_for(node.id)] = draft;
            row_ptr->AppendChild(std::move(input));
        } else if (node.type == gui_slider_type) {
            const double min_v = node.min_real.value_or(0.0);
            const double max_v = node.max_real.value_or(1.0);
            const std::string val_str = format_real_draft(node.real_value);
            auto srow = doc->CreateElement("div");
            srow->SetClass("gui-slider-row", true);
            const auto cid = control_id_for(node.id);
            auto& slider = append_data_input(*srow, node, cid, "slider", "range", "gui-slider", node.label);
            slider.SetAttribute("orientation", "horizontal");
            slider.SetAttribute("min", format_real_draft(min_v));
            slider.SetAttribute("max", format_real_draft(max_v));
            slider.SetAttribute("step", format_real_draft(node.step));
            slider.SetValue(val_str);
            shown_[cid] = val_str;
            const auto key = "gui-slider-val-" + node.id;
            const auto label = translated(context_.translate, message("{label} value"), {{"label", node.label}});
            auto& number = append_data_input(*srow, node, key, "slider-value", "text", "gui-number", label);
            set_text_control(number, key, val_str, nullptr);
            row_ptr->AppendChild(std::move(srow));
        } else if (node.type == gui_vector3_type) {
            auto vrow = doc->CreateElement("div");
            vrow->SetClass("gui-vec3", true);
            const std::array<double, 3> comps{node.vec3_value.x, node.vec3_value.y, node.vec3_value.z};
            constexpr std::array<const char*, 3> axis_names{"X", "Y", "Z"};
            for (std::size_t axis = 0; axis < 3; ++axis) {
                const std::string cid = control_id_for_axis(node.id, axis);
                const std::string draft = format_real_draft(comps[axis]);
                auto input = doc->CreateElement("input");
                input->SetId(cid);
                input->SetClass("gui-text", true);
                input->SetAttribute("type", "text");
                input->SetAttribute("data-gui-id", node.id);
                input->SetAttribute("data-gui-kind", "vec3");
                input->SetAttribute("data-gui-axis", std::to_string(axis));
                input->SetAttribute("aria-label",
                    node.label.empty() ? std::string(axis_names[axis]) : node.label + " " + axis_names[axis]);
                if (node.disabled) input->SetAttribute("disabled", "disabled");
                if (auto* form = dynamic_cast<Rml::ElementFormControl*>(input.get())) form->SetValue(draft);
                shown_[cid] = draft;
                vrow->AppendChild(std::move(input));
            }
            layout_.add(*vrow, false, depth);
            row_ptr->AppendChild(std::move(vrow));
        } else if (node.type == gui_text_type) {
            auto input = doc->CreateElement("input");
            input->SetId(control_id_for(node.id));
            input->SetClass("gui-text", true);
            input->SetAttribute("type", "text");
            input->SetAttribute("data-gui-id", node.id);
            input->SetAttribute("data-gui-kind", "text");
            if (!node.label.empty()) input->SetAttribute("aria-label", node.label);
            if (node.disabled) input->SetAttribute("disabled", "disabled");
            if (auto* form = dynamic_cast<Rml::ElementFormControl*>(input.get())) form->SetValue(node.text_value);
            shown_[control_id_for(node.id)] = node.text_value;
            row_ptr->AppendChild(std::move(input));
        } else if (node.type == gui_dropdown_type) {
            auto select_el = doc->CreateElement("select");
            select_el->SetId(control_id_for(node.id));
            select_el->SetClass("gui-dropdown", true);
            select_el->SetAttribute("data-gui-id", node.id);
            select_el->SetAttribute("data-gui-kind", "dropdown");
            if (!node.label.empty()) select_el->SetAttribute("aria-label", node.label);
            if (node.disabled) select_el->SetAttribute("disabled", "disabled");
            std::string shown_value = node.text_value;
            if (auto* sel = dynamic_cast<Rml::ElementFormControlSelect*>(select_el.get())) {
                for (const auto& opt : dropdown_choices_for(node)) {
                    auto opt_el = doc->CreateElement("option");
                    opt_el->SetAttribute("value", opt);
                    opt_el->AppendChild(doc->CreateTextNode(opt));
                    sel->Add(std::move(opt_el));
                }
                sel->SetValue(node.text_value);
                shown_value = sel->GetValue();
            }
            shown_[control_id_for(node.id)] = std::move(shown_value);
            row_ptr->AppendChild(std::move(select_el));
        } else if (node.type == gui_color_type) {
            const std::string hex = format_color(node.color_value);
            auto crow = doc->CreateElement("div");
            crow->SetClass("gui-color-row", true);
            auto swatch = doc->CreateElement("div");
            swatch->SetId("gui-swatch-" + node.id);
            swatch->SetClass("gui-color-swatch", true);
            swatch->SetProperty("background-color", hex);
            color_swatches_[node.id] = hex;
            crow->AppendChild(std::move(swatch));

            auto input = doc->CreateElement("input");
            input->SetId(control_id_for(node.id));
            input->SetClass("gui-text", true);
            input->SetAttribute("type", "text");
            input->SetAttribute("data-gui-id", node.id);
            input->SetAttribute("data-gui-kind", "color");
            if (!node.label.empty()) input->SetAttribute("aria-label", node.label);
            if (node.disabled) input->SetAttribute("disabled", "disabled");
            if (auto* form = dynamic_cast<Rml::ElementFormControl*>(input.get())) form->SetValue(hex);
            shown_[control_id_for(node.id)] = hex;
            crow->AppendChild(std::move(input));
            row_ptr->AppendChild(std::move(crow));
        } else if (node.type == gui_markdown_type) {
            auto md = doc->CreateElement("div");
            md->SetId(control_id_for(node.id));
            md->SetClass("gui-markdown", true);
            for (const auto& line : parse_markdown_lines(node.markdown_content)) {
                if (line.kind == MarkdownLine::Kind::Blank) {
                    append_text_child(*doc, *md, "div", "gui-md-blank", "");
                } else if (line.kind == MarkdownLine::Kind::Heading12) {
                    append_text_child(*doc, *md, "div", "gui-md-h12", line.text);
                } else if (line.kind == MarkdownLine::Kind::Heading3) {
                    append_text_child(*doc, *md, "div", "gui-md-h3", line.text);
                } else if (line.kind == MarkdownLine::Kind::Bullet) {
                    append_text_child(*doc, *md, "div", "gui-md-bullet", "* " + line.text);
                } else {
                    append_text_child(*doc, *md, "div", "gui-md-p", line.text);
                }
            }
            row_ptr->AppendChild(std::move(md));
        } else if (node.type == gui_plot_type) {
            auto wrap = doc->CreateElement("div");
            wrap->SetId(control_id_for(node.id));
            wrap->SetClass("gui-plot-wrap", true);
            Rml::ElementPtr plot = plot_instancer.InstanceElement(wrap.get(), "gui-plot-canvas", {});
            plot->SetInstancer(&plot_instancer);
            plot->SetId("gui-plot-canvas-" + node.id);
            static_cast<GuiPlotElement&>(*plot).update_plot(node.blob_x, node.blob_y, node.series_labels,
                node.plot_height);
            plot_elements_[node.id] = plot.get();
            wrap->AppendChild(std::move(plot));
            std::string legend = node.series_labels;
            if (!node.x_label.empty() || !node.y_label.empty()) {
                if (!legend.empty()) legend += " | ";
                legend += node.x_label + (node.y_label.empty() ? "" : (" vs " + node.y_label));
            }
            if (!legend.empty()) append_text_child(*doc, *wrap, "div", "gui-plot-legend", legend);
            row_ptr->AppendChild(std::move(wrap));
        } else if (node.type == gui_range_slider_type || node.type == gui_scatter_type) {
            const bool scatter = node.type == gui_scatter_type;
            auto surface = data_instancer.InstanceElement(row_ptr, scatter ? "gui-scatter" : "gui-histogram", {});
            surface->SetInstancer(&data_instancer);
            surface->SetClass(scatter ? "gui-scatter" : "gui-histogram", true);
            surface->SetId(scatter ? control_id_for(node.id) : "gui-histogram-" + node.id);
            auto& data = static_cast<GuiDataSurface&>(*surface);
            data_surfaces_[node.id] = &data;
            if (scatter) {
                data.set_selection_handler([this, id = node.id](std::string ids) {
                    record_result("", "", commit_gui_scatter_selection(context_.operators, context_.document,
                        id, ids, context_.translate));
                });
            }
            row_ptr->AppendChild(std::move(surface));
            if (scatter) {
                const auto legend = node.x_label + (!node.x_label.empty() && !node.y_label.empty() ? " / " : "") +
                    node.y_label;
                if (!legend.empty()) append_text_child(*doc, *row_ptr, "div", "gui-plot-legend", legend);
            } else {
                const std::array<double, 3> values{node.vec3_value.x, node.vec3_value.y, node.vec3_value.z};
                for (std::size_t axis = 0; axis < range_fields.size(); ++axis) {
                    auto wrapper = doc->CreateElement("div");
                    wrapper->SetClass("gui-data-field", true);
                    append_text_child(*doc, *wrapper, "span", "gui-data-label", localize(range_fields[axis]));
                    auto& input = append_data_input(*wrapper, node, control_id_for_axis(node.id, axis),
                        axis < 2 ? "range-endpoint" : "range-gamma", axis < 2 ? "range" : "text",
                        axis < 2 ? "gui-slider" : "gui-text", std::string(localize(range_fields[axis])));
                    input.SetAttribute("data-gui-axis", std::to_string(axis));
                    if (axis < 2) {
                        input.SetAttribute("orientation", "horizontal");
                        auto& readout = append_text_child(*doc, *wrapper, "span", "gui-hint",
                            format_real_draft(values[axis]));
                        readout.SetId(control_id_for_axis(node.id, axis) + "-readout");
                    }
                    row_ptr->AppendChild(std::move(wrapper));
                }
            }
        } else if (node.type == gui_channel_list_type) {
            for (std::size_t i = 0; i < node.channels.size(); ++i) {
                auto channel = doc->CreateElement("div");
                channel->SetClass("gui-channel", true);
                auto heading = doc->CreateElement("label");
                heading->SetClass("gui-checkbox-row", true);
                const auto key = channel_key(node.id, i);
                auto& check = append_checkbox(*heading, node, key + "-visible", "channel-visible", node.channels[i].name);
                check.SetAttribute("data-channel", std::to_string(i));
                auto swatch = doc->CreateElement("div");
                swatch->SetId(key + "-swatch");
                swatch->SetClass("gui-color-swatch", true);
                heading->AppendChild(std::move(swatch));
                append_text_child(*doc, *heading, "span", "gui-label", node.channels[i].name);
                channel->AppendChild(std::move(heading));
                auto fields = doc->CreateElement("div");
                fields->SetClass("gui-channel-fields", true);
                for (std::size_t j = 0; j < channel_fields.size(); ++j) {
                    auto field = doc->CreateElement("div");
                    append_text_child(*doc, *field, "span", "", localize(channel_fields[j]));
                    auto& input = append_data_input(*field, node, key + "-" + std::to_string(j),
                        "channel-value", "text", "gui-text", std::string(localize(channel_fields[j])));
                    input.SetAttribute("data-channel", std::to_string(i));
                    input.SetAttribute("data-channel-id", node.channels[i].id);
                    input.SetAttribute("data-gui-axis", std::to_string(j));
                    fields->AppendChild(std::move(field));
                }
                channel->AppendChild(std::move(fields));
                row_ptr->AppendChild(std::move(channel));
            }
        } else if (node.type == gui_file_picker_type) {
            auto field = doc->CreateElement("div");
            field->SetClass("gui-file-row", true);
            append_data_input(*field, node, control_id_for(node.id), "file-path", "text", "gui-text", node.label);
            auto button = doc->CreateElement("button");
            button->SetId(control_id_for(node.id) + "-browse");
            button->SetClass("gui-button", true);
            button->SetAttribute("data-gui-id", node.id);
            button->SetAttribute("data-gui-kind", "file-browse");
            button->AppendChild(doc->CreateTextNode(std::string(localize("Browse"))));
            field->AppendChild(std::move(button));
            row_ptr->AppendChild(std::move(field));
            if (!node.file_filters.empty())
                append_text_child(*doc, *row_ptr, "div", "gui-hint", node.file_filters);
        } else if (node.type == gui_image_type) {
            auto wrap = doc->CreateElement("div");
            wrap->SetId(control_id_for(node.id));
            wrap->SetClass("gui-image-wrap", true);
            Rml::ElementPtr img = image_instancer.InstanceElement(wrap.get(), "gui-image-canvas", {});
            img->SetInstancer(&image_instancer);
            img->SetId("gui-image-canvas-" + node.id);
            static_cast<GuiImageElement&>(*img).update_image(node.blob_data, node.image_max_height);
            image_elements_[node.id] = img.get();
            wrap->AppendChild(std::move(img));
            if (!node.caption.empty()) append_text_child(*doc, *wrap, "div", "gui-image-caption", node.caption);
            row_ptr->AppendChild(std::move(wrap));
        }

        if (!node.hint.empty()) append_text_child(*doc, *row_ptr, "div", "gui-hint", node.hint);
        parent.AppendChild(std::move(row));
    };

    for (const auto& root : tree) build_control(build_control, root, *element_, 0);
    for (const auto& root : tree) apply_node_values(root, nullptr);

    updating_ = false;
    structure_signature_ = build_structure_signature(tree, folder_expanded_);
    built_ = true;
    remember_view();
}

void InspectorModule::ControlsPane::rebuild_keeping_focus(const std::vector<GuiControlNode>& tree) {
    auto* context = element_ ? element_->GetContext() : nullptr;
    auto* focused = context ? context->GetFocusElement() : nullptr;
    auto inside = [this](Rml::Element* el) {
        for (; el; el = el->GetParentNode())
            if (el == element_) return true;
        return false;
    };
    if (!focused || focused == element_ || focused->GetId().empty() || !inside(focused)) return rebuild(tree);
    const std::string id = focused->GetId();
    const std::string kind = focused->GetAttribute<Rml::String>("data-gui-kind", "");
    const auto owner = focused->GetAttribute<Rml::String>("data-gui-id", "");
    const auto channel = focused->GetAttribute<Rml::String>("data-channel-id", "");
    const auto axis = focused->GetAttribute<Rml::String>("data-gui-axis", "");
    const bool text_kind = kind == "number" || kind == "vec3" || kind == "text" || kind == "color" ||
        kind == "slider-value" || kind == "range-gamma" || kind == "channel-value" || kind == "file-path";
    auto* control = text_kind ? dynamic_cast<Rml::ElementFormControl*>(focused) : nullptr;
    const auto value = control ? control->GetValue() : Rml::String();
    const auto shown = shown_.find(id);
    const bool edited = control && shown != shown_.end() && shown->second != value;
    int start = 0, end = 0;
    if (auto* input = dynamic_cast<Rml::ElementFormControlInput*>(control)) input->GetSelection(&start, &end, nullptr);
    rebuild(tree);
    auto* replacement = element_->GetElementById(id);
    if (kind == "channel-value") {
        replacement = nullptr;
        Rml::ElementList inputs;
        element_->GetElementsByTagName(inputs, "input");
        for (auto* input : inputs) {
            if (input->GetAttribute<Rml::String>("data-gui-id", "") == owner &&
                    input->GetAttribute<Rml::String>("data-channel-id", "") == channel &&
                    input->GetAttribute<Rml::String>("data-gui-axis", "") == axis) {
                replacement = input;
                break;
            }
        }
    }
    if (!replacement || replacement->HasAttribute("disabled") ||
            replacement->GetAttribute<Rml::String>("data-gui-kind", "") != kind) return;
    updating_ = true;
    auto* replaced = text_kind ? dynamic_cast<Rml::ElementFormControl*>(replacement) : nullptr;
    if (edited && replaced) replaced->SetValue(value);
    replacement->Focus();
    if (auto* input = dynamic_cast<Rml::ElementFormControlInput*>(replaced)) keep_selection(*input, value, start, end);
    updating_ = false;
}

void InspectorModule::ControlsPane::set_text_control(Rml::ElementFormControl& control, const std::string& key,
        const std::string& draft, Rml::Element* focused) {
    if (&control == focused && control.GetValue() != shown_[key]) return;
    auto* input = (&control == focused) ? dynamic_cast<Rml::ElementFormControlInput*>(&control) : nullptr;
    int start = 0, end = 0;
    Rml::String before;
    if (input) {
        input->GetSelection(&start, &end, nullptr);
        before = input->GetValue();
    }
    if (control.GetValue() != draft) control.SetValue(draft);
    shown_[key] = control.GetValue();
    if (input && input->GetValue() != before) keep_selection(*input, before, start, end);
}

void InspectorModule::ControlsPane::apply_node_values(const GuiControlNode& node, Rml::Element* focused) {
    if (node.type == gui_folder_type) {
        for (const auto& child : node.children) apply_node_values(child, focused);
        return;
    }
    if (node.type == gui_checkbox_type) {
        const std::string cid = control_id_for(node.id);
        if (auto* el = element_->GetElementById(cid)) {
            if (node.bool_value) el->SetAttribute("checked", "checked");
            else el->RemoveAttribute("checked");
            shown_[cid] = node.bool_value ? "1" : "0";
        }
    } else if (node.type == gui_number_type) {
        const std::string cid = control_id_for(node.id);
        if (auto* control = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(cid)))
            set_text_control(*control, cid, format_real_draft(node.real_value), focused);
    } else if (node.type == gui_slider_type) {
        const std::string cid = control_id_for(node.id);
        const std::string val_str = format_real_draft(node.real_value);
        if (auto* el = element_->GetElementById(cid)) {
            el->SetAttribute("min", format_real_draft(node.min_real.value_or(0.0)));
            el->SetAttribute("max", format_real_draft(node.max_real.value_or(1.0)));
            el->SetAttribute("step", format_real_draft(node.step));
            if (auto* control = dynamic_cast<Rml::ElementFormControl*>(el)) {
                if (control->GetValue() != val_str) control->SetValue(val_str);
            }
            shown_[cid] = val_str;
        }
        const auto key = "gui-slider-val-" + node.id;
        if (auto* number = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(key)))
            set_text_control(*number, key, val_str, focused);
    } else if (node.type == gui_vector3_type) {
        const std::array<double, 3> comps{node.vec3_value.x, node.vec3_value.y, node.vec3_value.z};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const std::string cid = control_id_for_axis(node.id, axis);
            if (auto* control = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(cid)))
                set_text_control(*control, cid, format_real_draft(comps[axis]), focused);
        }
    } else if (node.type == gui_text_type) {
        const std::string cid = control_id_for(node.id);
        if (auto* control = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(cid)))
            set_text_control(*control, cid, node.text_value, focused);
    } else if (node.type == gui_dropdown_type) {
        const std::string cid = control_id_for(node.id);
        if (auto* sel = dynamic_cast<Rml::ElementFormControlSelect*>(element_->GetElementById(cid))) {
            if (sel->GetValue() != node.text_value) sel->SetValue(node.text_value);
            shown_[cid] = sel->GetValue();
        }
    } else if (node.type == gui_color_type) {
        const std::string cid = control_id_for(node.id);
        const std::string hex = format_color(node.color_value);
        if (auto* control = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(cid)))
            set_text_control(*control, cid, hex, focused);
        if (color_swatches_[node.id] != hex) {
            if (auto* swatch = element_->GetElementById("gui-swatch-" + node.id))
                swatch->SetProperty("background-color", hex);
            color_swatches_[node.id] = hex;
        }
    } else if (node.type == gui_plot_type) {
        if (const auto it = plot_elements_.find(node.id); it != plot_elements_.end() && it->second)
            static_cast<GuiPlotElement&>(*it->second).update_plot(
                node.blob_x, node.blob_y, node.series_labels, node.plot_height);
    } else if (node.type == gui_range_slider_type || node.type == gui_scatter_type) {
        if (const auto it = data_surfaces_.find(node.id); it != data_surfaces_.end())
            static_cast<GuiDataSurface&>(*it->second).update(node);
        if (node.type == gui_range_slider_type) {
            editable_data_.insert_or_assign(node.id, node);
            const std::array values{node.vec3_value.x, node.vec3_value.y, node.vec3_value.z};
            for (std::size_t axis = 0; axis < values.size(); ++axis) {
                const auto key = control_id_for_axis(node.id, axis);
                auto* input = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(key));
                if (!input || active_range_.get() == input) continue;
                if (axis < 2) {
                    input->SetAttribute("min", format_real_draft(node.min_real.value_or(0.0)));
                    input->SetAttribute("max", format_real_draft(node.max_real.value_or(1.0)));
                    input->SetAttribute("step", format_real_draft(node.step));
                }
                set_text_control(*input, key, format_real_draft(values[axis]), axis == 2 ? focused : nullptr);
                if (axis < 2) {
                    if (auto* readout = element_->GetElementById(key + "-readout")) {
                        while (auto* c = readout->GetFirstChild()) readout->RemoveChild(c);
                        if (auto* doc = readout->GetOwnerDocument())
                            readout->AppendChild(doc->CreateTextNode(format_real_draft(values[axis])));
                    }
                }
            }
        }
    } else if (node.type == gui_channel_list_type) {
        editable_data_.insert_or_assign(node.id, node);
        for (std::size_t i = 0; i < node.channels.size(); ++i) {
            const auto& channel = node.channels[i];
            const auto key = channel_key(node.id, i);
            if (auto* check = element_->GetElementById(key + "-visible")) {
                set_checked(*check, channel.visible);
                shown_[key + "-visible"] = channel.visible ? "1" : "0";
            }
            if (auto* swatch = element_->GetElementById(key + "-swatch")) {
                if (auto color = parse_color(channel.color)) swatch->SetProperty("background-color", format_color(*color));
                else swatch->RemoveProperty("background-color");
            }
            for (std::size_t j = 0; j < channel_values.size(); ++j) {
                const auto field = key + "-" + std::to_string(j);
                if (auto* input = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(field)))
                    set_text_control(*input, field, format_real_draft(channel.*channel_values[j]), focused);
            }
        }
    } else if (node.type == gui_file_picker_type) {
        editable_data_.insert_or_assign(node.id, node);
        const auto key = control_id_for(node.id);
        if (auto* input = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(key))) {
            input->SetAttribute("placeholder", node.placeholder);
            set_text_control(*input, key, node.text_value, focused);
        }
        if (auto* button = element_->GetElementById(key + "-browse")) {
            if (node.disabled) button->SetAttribute("disabled", "");
            else button->RemoveAttribute("disabled");
        }
    } else if (node.type == gui_image_type) {
        if (const auto it = image_elements_.find(node.id); it != image_elements_.end() && it->second)
            static_cast<GuiImageElement&>(*it->second).update_image(node.blob_data, node.image_max_height);
    }
}

void InspectorModule::ControlsPane::refresh_values() {
    if (!element_) return;
    const auto tree = project_gui_tree(view(), stream_overrides_);
    const std::string next_sig = build_structure_signature(tree, folder_expanded_);
    if (next_sig != structure_signature_ || shown_language_ != language_revision()) {
        if (active_range_) return;
        rebuild_keeping_focus(tree);
        return;
    }
    auto* focused = element_->GetContext() ? element_->GetContext()->GetFocusElement() : nullptr;
    updating_ = true;
    for (const auto& root : tree) apply_node_values(root, focused);
    updating_ = false;
    remember_view();
}

void InspectorModule::ControlsPane::record_result(const std::string& control_key, const std::string& committed_draft,
        OperatorResult result) {
    dirty_ = true;
    if (placed_) placed_commit_ = true;
    if (result) {
        if (!control_key.empty()) shown_[control_key] = committed_draft;
        refusals_.applied();
    } else {
        refusals_.push(std::move(result));
    }
}

void InspectorModule::ControlsPane::commit_control(Rml::Element& target, std::optional<std::string> explicit_draft) {
    const std::string id = target.GetAttribute<Rml::String>("data-gui-id", "");
    const std::string kind = target.GetAttribute<Rml::String>("data-gui-kind", "");
    if (id.empty() || kind.empty()) return;

    const std::string elem_id = target.GetId();
    auto* form = dynamic_cast<Rml::ElementFormControl*>(&target);
    const std::string draft = explicit_draft.has_value() ? *explicit_draft : (form ? form->GetValue() : Rml::String());

    if (auto entry = editable_data_.find(id); entry != editable_data_.end()) {
        const auto node_copy = entry->second;
        if (node_copy.disabled) return;
        if (kind == "range-endpoint" || kind == "range-gamma") {
            if (shown_[elem_id] == draft) return;
            auto next = node_copy.vec3_value;
            const double value = finite_draft(draft);
            const int axis = target.GetAttribute<int>("data-gui-axis", 0);
            if (axis == 0) next.x = std::isfinite(value) ? std::min(value, next.y) : value;
            else if (axis == 1) next.y = std::isfinite(value) ? std::max(value, next.x) : value;
            else next.z = value;
            auto result = commit_gui_range_slider(context_.operators, context_.document, id, next.x, next.y,
                next.z, context_.translate);
            if (result) {
                if (const auto refreshed = editable_data_.find(id); refreshed != editable_data_.end())
                    if (const auto* stored = context_.document.get(id, "range"))
                        if (const auto* v = std::get_if<Vec3>(stored)) refreshed->second.vec3_value = *v;
            }
            record_result(elem_id, draft, std::move(result));
        } else if (kind == "channel-visible" || kind == "channel-value") {
            auto channels = node_copy.channels;
            const auto index = static_cast<std::size_t>(target.GetAttribute<int>("data-channel", -1));
            if (index >= channels.size()) return;
            const bool visible = target.HasAttribute("checked");
            const auto committed = kind == "channel-visible" ? (visible ? "1" : "0") : draft;
            if (shown_[elem_id] == committed) return;
            if (kind == "channel-visible") channels[index].visible = visible;
            else {
                const auto axis = static_cast<std::size_t>(target.GetAttribute<int>("data-gui-axis", -1));
                if (axis >= channel_values.size()) return;
                channels[index].*channel_values[axis] = finite_draft(draft);
            }
            const auto raw = serialize_gui_channels(channels);
            auto result = commit_gui_channel_list(context_.operators, context_.document, id, raw, context_.translate);
            if (result) {
                if (const auto refreshed = editable_data_.find(id); refreshed != editable_data_.end())
                    refreshed->second.channels = parse_gui_channels(raw).value_or(std::move(channels));
            }
            record_result(elem_id, committed, std::move(result));
        } else if (kind == "file-path") {
            if (shown_[elem_id] == draft) return;
            auto result = commit_gui_file_picker(context_.operators, context_.document, id, draft, context_.translate);
            if (result) {
                if (const auto refreshed = editable_data_.find(id); refreshed != editable_data_.end())
                    refreshed->second.text_value = draft;
            }
            record_result(elem_id, draft, std::move(result));
        } else if (kind == "file-browse") {
            const auto handler = file_picker_handler_;
            const auto key = control_id_for(id);
            auto* path_input = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(key));
            if (!handler) {
                if (auto* input = dynamic_cast<Rml::ElementFormControlInput*>(path_input)) {
                    input->Focus();
                    input->Select();
                }
                return;
            }
            const FilePickerRequest request{id, path_input ? path_input->GetValue() : node_copy.text_value,
                node_copy.file_mode, node_copy.file_filters};
            try {
                if (auto path = handler(request)) {
                    auto result = commit_gui_file_picker(context_.operators, context_.document, id, *path,
                        context_.translate);
                    if (result) {
                        if (const auto refreshed = editable_data_.find(id); refreshed != editable_data_.end())
                            refreshed->second.text_value = *path;
                    }
                    record_result("", "", std::move(result));
                }
            } catch (const std::exception& error) {
                OperatorResult result;
                result.reason = localize("The file picker could not open.");
                result.error = error.what();
                record_result("", "", std::move(result));
            }
        }
        return;
    }

    if (kind == "button") {
        auto res = click_gui_button(context_.operators, view(), id, context_.translate);
        record_result("", "", std::move(res));
        return;
    }
    if (kind == "checkbox") {
        const bool checked = target.HasAttribute("checked");
        const std::string flag = checked ? "1" : "0";
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == flag) return;
        auto res = commit_gui_checkbox(context_.operators, context_.document, id, checked, context_.translate);
        record_result(elem_id, flag, std::move(res));
        return;
    }
    if (kind == "slider" || kind == "slider-value") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        const auto target_ref = target.GetObserverPtr();
        auto result = commit_gui_slider(context_.operators, context_.document, id, finite_draft(draft), context_.translate);
        std::string committed = draft;
        if (result) {
            if (const auto* stored = context_.document.get(id, "value")) {
                if (const auto* d = std::get_if<double>(stored)) committed = format_real_draft(*d);
                else if (const auto* i = std::get_if<std::int64_t>(stored))
                    committed = format_real_draft(static_cast<double>(*i));
            }
            if (kind == "slider-value" && committed != draft) {
                updating_ = true;
                if (auto* live_form = dynamic_cast<Rml::ElementFormControl*>(target_ref.get()))
                    live_form->SetValue(committed);
                updating_ = false;
            }
        }
        record_result(elem_id, committed, std::move(result));
        return;
    }
    if (kind == "dropdown") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        auto res = commit_gui_dropdown(context_.operators, context_.document, id, draft, context_.translate);
        record_result(elem_id, draft, std::move(res));
        return;
    }
    if (kind == "number") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        auto res = commit_gui_number(context_.operators, view(), id, draft, context_.translate);
        record_result(elem_id, draft, std::move(res));
        return;
    }
    if (kind == "vec3") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        const std::size_t axis = static_cast<std::size_t>(std::max(0, target.GetAttribute<int>("data-gui-axis", 0)));
        auto res = commit_gui_vector3_component(context_.operators, view(), id, axis, draft, context_.translate);
        record_result(elem_id, draft, std::move(res));
        return;
    }
    if (kind == "text") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        auto res = commit_gui_text(context_.operators, context_.document, id, draft, context_.translate);
        record_result(elem_id, draft, std::move(res));
        return;
    }
    if (kind == "color") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        auto res = commit_gui_color(context_.operators, context_.document, id, draft, context_.translate);
        record_result(elem_id, draft, std::move(res));
        return;
    }
}

void InspectorModule::ControlsPane::ProcessEvent(Rml::Event& event) {
    if (updating_) return;
    const auto& type = event.GetType();
    auto* target = event.GetTargetElement();
    if (!target) return;

    if (type == "mousedown" && event.GetParameter<int>("button", -1) == 0) {
        for (auto* el = target; el && el != element_; el = el->GetParentNode()) {
            if (el->GetAttribute<Rml::String>("data-gui-kind", "") != "range-endpoint") continue;
            if (!el->HasAttribute("disabled")) active_range_ = el->GetObserverPtr();
            break;
        }
        return;
    }
    if ((type == "mouseup" && event.GetParameter<int>("button", -1) == 0) || type == "dragend") {
        auto range = std::exchange(active_range_, {});
        if (range) {
            commit_control(*range.get());
            dirty_ = true;
        }
        return;
    }

    if (type == "click") {
        for (auto* el = target; el && el != element_; el = el->GetParentNode()) {
            const std::string kind = el->GetAttribute<Rml::String>("data-gui-kind", "");
            if (kind.empty()) continue;
            if (el->HasAttribute("disabled")) return;
            if (kind == "folder-toggle") {
                const std::string id = el->GetAttribute<Rml::String>("data-gui-id", "");
                if (id.empty()) return;
                const bool currently_collapsed =
                    folder_bodies_.count(id) && folder_bodies_[id] && folder_bodies_[id]->IsClassSet("collapsed");
                const bool next_expanded = currently_collapsed;
                folder_expanded_[id] = next_expanded;
                if (auto* body = folder_bodies_[id]) body->SetClass("collapsed", !next_expanded);
                if (auto* arrow = el->GetFirstChild(); arrow && arrow->GetFirstChild()) {
                    if (auto* doc = el->GetOwnerDocument()) {
                        while (auto* c = arrow->GetFirstChild()) arrow->RemoveChild(c);
                        arrow->AppendChild(doc->CreateTextNode(next_expanded ? "v" : ">"));
                    }
                }
                structure_signature_ = build_structure_signature(project_gui_tree(view(), stream_overrides_),
                    folder_expanded_);
                dirty_ = true;
                return;
            }
            if (kind == "button" || kind == "file-browse") {
                commit_control(*el);
                return;
            }
            return;
        }
        return;
    }

    if (type == "blur" && active_range_.get() == target) {
        auto range = std::exchange(active_range_, {});
        if (range) {
            commit_control(*range.get());
            dirty_ = true;
        }
        return;
    }

    const std::string kind = target->GetAttribute<Rml::String>("data-gui-kind", "");
    if (kind.empty() || target->HasAttribute("disabled")) return;
    if (kind == "range-endpoint" || kind == "channel-visible") {
        if (type == "change") {
            const auto val_str = event.GetParameter<Rml::String>("value", "");
            if (kind == "range-endpoint" && active_range_.get() == target) {
                const std::string id = target->GetAttribute<Rml::String>("data-gui-id", "");
                const int axis = target->GetAttribute<int>("data-gui-axis", 0);
                if (auto it = editable_data_.find(id); it != editable_data_.end() && axis < 2) {
                    double v = finite_draft(val_str);
                    if (std::isfinite(v)) {
                        if (axis == 0) v = std::min(v, it->second.vec3_value.y);
                        else v = std::max(v, it->second.vec3_value.x);
                        const auto clamped = format_real_draft(v);
                        if (auto* form = dynamic_cast<Rml::ElementFormControl*>(target)) {
                            if (form->GetValue() != clamped) {
                                updating_ = true;
                                form->SetValue(clamped);
                                updating_ = false;
                            }
                        }
                        if (auto* readout = element_->GetElementById(target->GetId() + "-readout")) {
                            while (auto* c = readout->GetFirstChild()) readout->RemoveChild(c);
                            if (auto* doc = readout->GetOwnerDocument())
                                readout->AppendChild(doc->CreateTextNode(clamped));
                        }
                    }
                }
                return;
            }
            commit_control(*target, kind == "range-endpoint" ? std::optional(val_str) : std::nullopt);
        }
        return;
    }
    if (kind == "checkbox" || kind == "slider" || kind == "dropdown") {
        if (type == "change") {
            const auto explicit_val = (kind == "slider" || kind == "dropdown")
                ? std::optional<std::string>(event.GetParameter<Rml::String>("value", ""))
                : std::nullopt;
            commit_control(*target, explicit_val);
        }
        return;
    }
    const bool enter = type == "change" && event.GetParameter<bool>("linebreak", false);
    if (type != "blur" && !enter) return;
    auto* form = dynamic_cast<Rml::ElementFormControl*>(target);
    if (!form) return;
    commit_control(*target, enter ? event.GetParameter<Rml::String>("value", "") : form->GetValue());
}

} // namespace rmlui_visual
