#include "backend_registry.h"

#include <stdlib.h>
#include <string.h>

#if SCOPE_BACKEND_SIMULATOR
#include "source_simulator.h"
#endif
#if SCOPE_BACKEND_HANTEK
#include "source_hantek.h"
#endif

#if !SCOPE_BACKEND_SIMULATOR && !SCOPE_BACKEND_HANTEK
#error "At least one acquisition backend must be enabled"
#endif

struct backend_descriptor {
    const char *id;
    const char *label;
    backend_preferences_t preferences;
    acquisition_source_t (*create)(void);
    void (*destroy_context)(void *);
};

struct backend_instance {
    const backend_descriptor_t *backend;
    acquisition_source_t source;
};

#if SCOPE_BACKEND_SIMULATOR
static acquisition_source_t create_simulator(void)
{
    source_simulator_t *context = calloc(1, sizeof(*context));
    if (!context)
        return (acquisition_source_t){0};

    source_simulator_init(context);
    return source_simulator_get_source(context);
}
#endif

#if SCOPE_BACKEND_HANTEK
static acquisition_source_t create_hantek(void)
{
    source_hantek_t *context = calloc(1, sizeof(*context));
    if (!context)
        return (acquisition_source_t){0};

    source_hantek_init(context);
    return source_hantek_get_source(context);
}
#endif

/* Ordering also defines the default backend. */
static const backend_descriptor_t backends[] = {
#if SCOPE_BACKEND_SIMULATOR
    { "simulator", "Simulator", { "Simulator", .5, 0x03 }, create_simulator, free },
#endif
#if SCOPE_BACKEND_HANTEK
    { "hantek", "Hantek USB", { "Hantek", .1, 0x01 }, create_hantek, free },
#endif
};

size_t backend_count(void)
{
    return sizeof(backends) / sizeof(backends[0]);
}

const backend_descriptor_t *backend_at(size_t index)
{
    return index < backend_count() ? &backends[index] : NULL;
}

const backend_descriptor_t *backend_find(const char *id)
{
    if (!id)
        return NULL;

    for (size_t i = 0; i < backend_count(); ++i)
        if (strcmp(id, backends[i].id) == 0)
            return &backends[i];

    return NULL;
}

const char *backend_id(const backend_descriptor_t *backend)
{
    return backend ? backend->id : NULL;
}

const char *backend_label(const backend_descriptor_t *backend)
{
    return backend ? backend->label : NULL;
}

const backend_preferences_t *backend_preferences(
    const backend_descriptor_t *backend)
{
    return backend ? &backend->preferences : NULL;
}

backend_selection_result_t backend_select(
    const char *requested_id, bool legacy_hantek,
    const backend_descriptor_t **selected)
{
    if (!selected)
        return BACKEND_SELECTION_UNAVAILABLE;

    *selected = NULL;

    if (legacy_hantek) {
        if (requested_id && strcmp(requested_id, "hantek") != 0)
            return BACKEND_SELECTION_CONFLICT;
        requested_id = "hantek";
    }

    *selected = requested_id ? backend_find(requested_id) : backend_at(0);
    return *selected ? BACKEND_SELECTION_OK : BACKEND_SELECTION_UNAVAILABLE;
}

backend_instance_t *backend_instance_create(
    const backend_descriptor_t *backend)
{
    if (!backend)
        return NULL;

    backend_instance_t *instance = calloc(1, sizeof(*instance));
    if (!instance)
        return NULL;

    instance->backend = backend;
    instance->source = backend->create();

    if (!acquisition_source_validate(&instance->source) ||
        !acquisition_capabilities_validate(
            acquisition_source_get_capabilities(&instance->source))) {
        backend->destroy_context(instance->source.context);
        free(instance);
        return NULL;
    }

    return instance;
}

const acquisition_source_t *backend_instance_source(
    const backend_instance_t *instance)
{
    return instance ? &instance->source : NULL;
}

void backend_instance_destroy(backend_instance_t *instance)
{
    if (!instance)
        return;

    instance->backend->destroy_context(instance->source.context);
    free(instance);
}
