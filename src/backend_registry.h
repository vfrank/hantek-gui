#ifndef BACKEND_REGISTRY_H
#define BACKEND_REGISTRY_H

#include <stddef.h>
#include "acquisition_source.h"

/* Static descriptor of a compiled-in backend. */
typedef struct backend_descriptor backend_descriptor_t;
typedef struct backend_instance backend_instance_t;

size_t backend_count(void);
const backend_descriptor_t *backend_at(size_t index);
const backend_descriptor_t *backend_find(const char *id);
const char *backend_id(const backend_descriptor_t *backend);
const char *backend_label(const backend_descriptor_t *backend);

typedef enum {
    BACKEND_SELECTION_OK = 0,
    BACKEND_SELECTION_UNAVAILABLE,
    BACKEND_SELECTION_CONFLICT
} backend_selection_result_t;

/* NULL requested_id chooses the default (simulator when available).
 * legacy_hantek implements the old --hantek command line option.
 */
backend_selection_result_t backend_select(
    const char *requested_id, bool legacy_hantek,
    const backend_descriptor_t **selected);

/* Instantiation allocates and initializes a context; it never opens hardware.
 * The acquisition worker owns open/close operations.
 * Destroy the instance only after the worker has stopped and joined.
 */
backend_instance_t *backend_instance_create(
    const backend_descriptor_t *backend);
const acquisition_source_t *backend_instance_source(
    const backend_instance_t *instance);
void backend_instance_destroy(backend_instance_t *instance);

#endif
