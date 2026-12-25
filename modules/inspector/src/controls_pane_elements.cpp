#include "controls_pane_elements.hpp"

#include <rmlui_visual/media_widgets.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/PropertyDictionary.h>
#include <RmlUi/Core/RenderManager.h>
#include <RmlUi/Core/StyleSheetSpecification.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace rmlui_visual::inspector_detail {
namespace {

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

} // namespace

GuiPlotElement::GuiPlotElement(const Rml::String& tag) : Element(tag) {
    SetClass("gui-plot-canvas", true);
}

Rml::ColourbPremultiplied GuiPlotElement::color_var(std::size_t slot, const Rml::String& variable) {
    const Rml::ColourbPremultiplied transparent(0, 0);
    if (std::find(missing_.begin(), missing_.end(), variable) != missing_.end()) return transparent;
    const auto read = variable_color(*this, variable, &color_cache_[slot]);
    if (!read) missing_.push_back(variable);
    return read.value_or(transparent);
}

std::vector<Rml::ColourbPremultiplied> GuiPlotElement::palette_colors() {
    std::vector<Rml::ColourbPremultiplied> out;
    out.reserve(1 + chart_color_vars.size());
    out.push_back(color_var(0, "--vscode-panel-border"));
    for (std::size_t i = 0; i < chart_color_vars.size(); ++i)
        out.push_back(color_var(1 + i, chart_color_vars[i]));
    return out;
}

float GuiPlotElement::scale() const {
    const auto* context = GetContext();
    return context ? context->GetDensityIndependentPixelRatio() : 1.f;
}

void GuiPlotElement::update_plot(const std::optional<Blob>& x_blob, const std::optional<Blob>& y_blob,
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

void GuiPlotElement::OnPropertyChange(const Rml::PropertyIdSet& changed) {
    Element::OnPropertyChange(changed);
    missing_.clear();
    dirty_ = true;
}

void GuiPlotElement::OnStyleSheetChange() {
    Element::OnStyleSheetChange();
    missing_.clear();
    dirty_ = true;
}

void GuiPlotElement::OnRender() {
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

GuiDataSurface::GuiDataSurface(const Rml::String& tag) : Element(tag) {
    for (const auto* name : selection_events) AddEventListener(name, this);
}

GuiDataSurface::~GuiDataSurface() {
    for (const auto* name : selection_events) RemoveEventListener(name, this);
}

double GuiDataSurface::normalize(double value, double low, double high) {
    if (low == high) return 0.5;
    if (std::isfinite(high - low)) return (value - low) / (high - low);
    return (value / 2.0 - low / 2.0) / (high / 2.0 - low / 2.0);
}

float GuiDataSurface::density() const {
    const auto* ctx = GetContext();
    return ctx ? ctx->GetDensityIndependentPixelRatio() : 1.f;
}

Rml::Vector2f GuiDataSurface::position(std::size_t index) {
    const auto size = GetBox().GetSize(Rml::BoxArea::Content);
    const float inset = std::min(8.f * density(), std::min(size.x, size.y) / 2.f);
    const auto p = normalized_[index];
    return {inset + (size.x - 2.f * inset) * p.x, inset + (size.y - 2.f * inset) * p.y};
}

Rml::Vector2f GuiDataSurface::pointer(Rml::Event& event) {
    return Rml::Vector2f(event.GetParameter<float>("mouse_x", 0.f),
        event.GetParameter<float>("mouse_y", 0.f)) - GetAbsoluteOffset(Rml::BoxArea::Content);
}

void GuiDataSurface::select_at(Rml::Vector2f pointer_position, bool additive) {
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

void GuiDataSurface::select_point(const std::string& id, bool additive) {
    if (!additive) selected_.clear();
    if (!additive || !selected_.erase(id)) selected_.insert(id);
    publish();
}

void GuiDataSurface::apply_deferred() {
    if (auto next = std::exchange(deferred_, std::nullopt)) update(*next);
}

void GuiDataSurface::cancel_marquee() {
    start_.reset();
    end_.reset();
    dirty_ = true;
    apply_deferred();
}

void GuiDataSurface::publish() {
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

void GuiDataSurface::ProcessEvent(Rml::Event& event) {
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

void GuiDataSurface::set_selection_handler(std::function<void(std::string)> callback) {
    select_ = std::move(callback);
}

void GuiDataSurface::update(const GuiControlNode& node) {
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

void GuiDataSurface::OnRender() {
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

GuiImageElement::GuiImageElement(const Rml::String& tag) : Element(tag) {
    SetClass("gui-image-canvas", true);
}

void GuiImageElement::update_image(const std::optional<Blob>& blob, double max_height) {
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

void GuiImageElement::OnRender() {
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

} // namespace rmlui_visual::inspector_detail
