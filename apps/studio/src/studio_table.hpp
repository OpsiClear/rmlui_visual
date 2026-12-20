#pragma once

#include <rmlui_visual/rml_panes.hpp>
#include <rmlui_visual/table_view.hpp>

#include "studio_host.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>

namespace rmlui_visual {

class StudioObjectTable {
    StudioHost& studio_;
    StudioObjectTable* primary_ = nullptr;
    RmlPanes panes_;
    std::string id_;
    TableModel model_;
    std::map<std::string, std::unique_ptr<StudioObjectTable>, std::less<>> copies_;
    std::unique_ptr<TableView> table_;
    std::optional<TableSnapshot> pending_;
    std::optional<std::uint64_t> revision_;
    std::uint64_t selection_ = 0, types_ = 0;
    std::uint64_t next_copy_ = 2;
    bool visible_ = false, focus_ = false;

    void refresh_rows();

public:
    explicit StudioObjectTable(StudioHost& studio, std::string id = objects_view, StudioObjectTable* primary = nullptr);
    ~StudioObjectTable();
    StudioObjectTable* find(std::string_view id);
    Rml::Element* pane() const { return panes_.element(id_); }
    void place(const Rect& bounds, float ratio, bool focus = false);
    void hide();
    void update();
    void update_main(bool present);
    void describe_accessibility(AccessibilityFrame& frame, float scale);
    bool accessibility_request(const AccessibilityRequest& request);
};

void register_objects_table(StudioHost& studio);

}
