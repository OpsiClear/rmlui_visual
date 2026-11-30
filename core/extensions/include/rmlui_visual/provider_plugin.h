#ifndef RMLUI_VISUAL_PROVIDER_PLUGIN_H
#define RMLUI_VISUAL_PROVIDER_PLUGIN_H

#include <stddef.h>
#include <stdint.h>

#if defined(RVIS_PROVIDER_MODULE)
#if defined(_WIN32)
#define RVIS_PROVIDER_EXPORT __declspec(dllexport)
#elif defined(__GNUC__)
#define RVIS_PROVIDER_EXPORT __attribute__((visibility("default")))
#else
#define RVIS_PROVIDER_EXPORT
#endif
#else
#define RVIS_PROVIDER_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* All calls run on the workbench thread. No exceptions or ownership cross
 * this interface. Strings are UTF-8 and only valid for the call, except for
 * static descriptor fields and status reasons (valid until the next call). */
#define RVIS_PROVIDER_ABI_V1 1u

typedef struct rvis_provider_text_v1 {
    const char* data;
    size_t size;
} rvis_provider_text_v1;

typedef struct rvis_provider_row_v1 {
    rvis_provider_text_v1 id, title, detail;
} rvis_provider_row_v1;

typedef struct rvis_provider_input_v1 {
    const rvis_provider_row_v1* rows;
    size_t count;
    rvis_provider_text_v1 scope, active_item;
} rvis_provider_input_v1;

typedef struct rvis_provider_sink_v1 {
    void* user;
    /* Each source index can be emitted once, in display order. Sink calls
     * return 1 on success. Project returns 1 for a complete snapshot. */
    int (*row)(void*, size_t source_index, rvis_provider_text_v1 title, rvis_provider_text_v1 detail);
    int (*boolean)(void*, rvis_provider_text_v1 key, int value);
    int (*choice)(void*, rvis_provider_text_v1 key, rvis_provider_text_v1 value);
} rvis_provider_sink_v1;

typedef struct rvis_provider_action_v1 {
    rvis_provider_text_v1 id, title;
    uint32_t is_row_action;
} rvis_provider_action_v1;

#define RVIS_PROVIDER_HIDDEN_V1 0u
#define RVIS_PROVIDER_DISABLED_V1 1u
#define RVIS_PROVIDER_ENABLED_V1 2u

typedef struct rvis_provider_status_v1 {
    uint32_t state;
    rvis_provider_text_v1 reason;
} rvis_provider_status_v1;

#define RVIS_PROVIDER_HANDLED_V1 0u
#define RVIS_PROVIDER_OPEN_ITEM_V1 1u

typedef struct rvis_provider_api_v1 {
    uint32_t abi_version, struct_size;
    rvis_provider_text_v1 package_id, source_id;
    const rvis_provider_action_v1* actions;
    size_t action_count;
    /* Optional paired hooks for an instance. Start returns 1 on success and
     * owns cleanup on failure. The host calls stop once after successful start. */
    int (*start)(void** instance);
    void (*stop)(void* instance);
    int (*project)(void* instance, const rvis_provider_input_v1*, const rvis_provider_sink_v1*);
    rvis_provider_status_v1 (*status)(void* instance, size_t action,
        const rvis_provider_input_v1*, rvis_provider_text_v1 item);
    /* OPEN_ITEM asks the authorized host source to open the exact target. */
    uint32_t (*invoke)(void* instance, size_t action,
        const rvis_provider_input_v1*, rvis_provider_text_v1 item);
} rvis_provider_api_v1;

typedef const rvis_provider_api_v1* (*rvis_provider_entry_v1)(void);
RVIS_PROVIDER_EXPORT const rvis_provider_api_v1* rvis_provider_get_api_v1(void);

#ifdef __cplusplus
}
#endif

#endif
