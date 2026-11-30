/* SPDX-License-Identifier: AGPL-3.0-only */
#include <rmlui_visual/provider_plugin.h>
#include <string.h>

#define TEXT(literal) {literal, sizeof(literal) - 1}
#define TEXT_VALUE(literal) (rvis_provider_text_v1)TEXT(literal)

enum { OPEN_DRAFT, SHOW_OUTLINE };

static int same_item(rvis_provider_text_v1 left, rvis_provider_text_v1 right) {
    return left.size && left.size == right.size && memcmp(left.data, right.data, left.size) == 0;
}

static int project(void* instance, const rvis_provider_input_v1* source, const rvis_provider_sink_v1* sink) {
    (void)instance;
    int has_current = 0;
    for (size_t i = 0; i < source->count; ++i) {
        const rvis_provider_row_v1* row = &source->rows[i];
        if (same_item(row->id, source->active_item)) has_current = 1;
        if (!sink->row(sink->user, i, row->title, row->detail)) return 0;
    }
    const rvis_provider_text_v1 kind = has_current ? TEXT_VALUE("draft") : TEXT_VALUE("none");
    return sink->boolean(sink->user, TEXT_VALUE("has-drafts"), source->count != 0) &&
        sink->choice(sink->user, TEXT_VALUE("current-kind"), kind);
}

static rvis_provider_status_v1 status(void* instance, size_t action, const rvis_provider_input_v1* source,
        rvis_provider_text_v1 item) {
    (void)instance;
    if (action == OPEN_DRAFT && same_item(item, source->active_item)) {
        const rvis_provider_status_v1 disabled = {RVIS_PROVIDER_DISABLED_V1, TEXT("This draft is already open.")};
        return disabled;
    }
    const rvis_provider_status_v1 enabled = {RVIS_PROVIDER_ENABLED_V1, {0, 0}};
    return enabled;
}

static uint32_t invoke(void* instance, size_t action, const rvis_provider_input_v1* source,
        rvis_provider_text_v1 item) {
    return status(instance, action, source, item).state == RVIS_PROVIDER_ENABLED_V1 ?
        RVIS_PROVIDER_OPEN_ITEM_V1 : RVIS_PROVIDER_HANDLED_V1;
}

RVIS_PROVIDER_EXPORT const rvis_provider_api_v1* rvis_provider_get_api_v1(void) {
    static const rvis_provider_action_v1 actions[] = {
        {TEXT("open"), TEXT("Open draft"), 1},
        {TEXT("outline"), TEXT("Show current draft outline"), 0},
    };
    static const rvis_provider_api_v1 api = {
        RVIS_PROVIDER_ABI_V1, sizeof(rvis_provider_api_v1),
        TEXT("org.rmlui-visual.draft-index"), TEXT("notes.drafts"),
        actions, sizeof(actions) / sizeof(actions[0]), 0, 0, project, status, invoke,
    };
    return &api;
}
