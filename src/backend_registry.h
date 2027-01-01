#ifndef BACKEND_REGISTRY_H
#define BACKEND_REGISTRY_H

#include <stddef.h>
#include "acquisition_source.h"

/* Static descriptor of a compiled-in backend. */
typedef struct backend_descriptor backend_descriptor_t;
typedef struct backend_instance backend_instance_t;

/* UI startup preferences belonging to a backend, not to the settings parser.
 * Profile names are stable, unique ASCII identifiers (1..32 characters,
 * letters, digits, underscore or hyphen). "File" is reserved.
 * Existing profile names must not change when labels or IDs change.
 */
typedef struct {
    const char *profile;
    double first_channel_volts_per_div;
    unsigned enabled_channel_mask;
} backend_preferences_t;

const backend_preferences_t *backend_preferences(
    const backend_descriptor_t *backend);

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
