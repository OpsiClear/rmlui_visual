#pragma once

#include "controls_pane_helpers.hpp"

#include <rmlui_visual/document_gui_model.hpp>
#include <rmlui_visual/image_decode.hpp>

#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/Types.h>

#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

namespace rmlui_visual::inspector_detail {

struct CachedCssColor {
    Rml::String raw;
    Rml::ColourbPremultiplied color{0, 0};
    bool has_raw = false;
    bool present = false;
};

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

    Rml::ColourbPremultiplied color_var(std::size_t slot, const Rml::String& variable);
    std::vector<Rml::ColourbPremultiplied> palette_colors();
    float scale() const;

public:
    explicit GuiPlotElement(const Rml::String& tag);

    void update_plot(const std::optional<Blob>& x_blob, const std::optional<Blob>& y_blob,
        const std::string& labels, double height);
    void OnPropertyChange(const Rml::PropertyIdSet& changed) override;
    void OnStyleSheetChange() override;
    void OnRender() override;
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

    static double normalize(double value, double low, double high);
    float density() const;
    Rml::Vector2f position(std::size_t index);
    Rml::Vector2f pointer(Rml::Event& event);
    void select_at(Rml::Vector2f pointer_position, bool additive);
    void select_point(const std::string& id, bool additive);
    void apply_deferred();
    void cancel_marquee();
    void publish();
    void ProcessEvent(Rml::Event& event) override;

public:
    explicit GuiDataSurface(const Rml::String& tag);
    ~GuiDataSurface() override;

    void set_selection_handler(std::function<void(std::string)> callback);
    void update(const GuiControlNode& node);
    void OnRender() override;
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
    explicit GuiImageElement(const Rml::String& tag);

    void update_image(const std::optional<Blob>& blob, double max_height);
    void OnRender() override;
};

} // namespace rmlui_visual::inspector_detail
