#ifndef ACQUISITION_CAPABILITIES_H
#define ACQUISITION_CAPABILITIES_H

#include <stddef.h>
#include "acquisition_config.h"

/* Positive, finite, strictly increasing selectable settings in SI units.
 * These are the values to present in the GUI, not necessarily the complete
 * set of values a backend accepts in configure().
 */
typedef struct {
    const double *values;
    size_t count;
} acquisition_range_list_t;

/* Masks correspond to the enum values in acquisition_config.h. */
enum {
    ACQUISITION_CAP_COUPLING_DC = 1u << ACQUISITION_COUPLING_DC,
    ACQUISITION_CAP_COUPLING_AC = 1u << ACQUISITION_COUPLING_AC,
    ACQUISITION_CAP_SLOPE_RISING = 1u << ACQUISITION_TRIGGER_RISING,
    ACQUISITION_CAP_SLOPE_FALLING = 1u << ACQUISITION_TRIGGER_FALLING,
    ACQUISITION_CAP_SWEEP_AUTO = 1u << ACQUISITION_TRIGGER_AUTO,
    ACQUISITION_CAP_SWEEP_NORMAL = 1u << ACQUISITION_TRIGGER_NORMAL
};

/* Immutable metadata available without opening hardware.
 * Ranges are common to all channels for the current interface.
 * A zero mode mask means no configurable modes for that feature.
 * ADC bits = 0 means unknown or not applicable (e.g. simulation).
 * Calibration is deliberately not included: acquisition source callbacks
 * advertise whether that optional service exists.
 */
typedef struct {
    unsigned channel_count;
    acquisition_range_list_t volts_per_div;
    acquisition_range_list_t seconds_per_div;
    unsigned coupling_mask;
    unsigned trigger_slope_mask;
    unsigned trigger_sweep_mask;
    bool bandwidth_limit;
    bool trigger_source_selectable;
    bool trigger_level_adjustable;
    unsigned adc_bits;
} acquisition_capabilities_t;

bool acquisition_capabilities_validate(
    const acquisition_capabilities_t *capabilities);

/* Return the index nearest in logarithmic distance. On invalid input,
 * return false without changing *index. Ties favor the lower index.
 */
bool acquisition_range_nearest(
    const acquisition_range_list_t *ranges, double value, size_t *index);

/* Canonicalize unsupported configuration features. Nonexistent
 * channels use neutral coupling and bandwidth settings. Zero mode masks
 * use the default enum value as a placeholder, not a capability claim.
 * Range selection is handled separately by acquisition_range_nearest().
 * Returns false without changing config for invalid metadata or NULL.
 */
bool acquisition_capabilities_constrain_config(
    const acquisition_capabilities_t *capabilities,
    acquisition_config_t *config);

#endif
