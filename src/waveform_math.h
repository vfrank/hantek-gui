#ifndef WAVEFORM_MATH_H
#define WAVEFORM_MATH_H

#include "waveform_data.h"

typedef enum {
    WAVEFORM_MATH_SUBTRACT = 0,
    WAVEFORM_MATH_ADD,
    WAVEFORM_MATH_MULTIPLY,
    WAVEFORM_MATH_OPERATION_COUNT
} waveform_math_operation_t;

typedef struct {
    bool enabled;
    unsigned source_a;
    unsigned source_b;
    waveform_math_operation_t operation;
    bool auto_scale;
    double units_per_div; /* V/div or V^2/div for manual mode */
} waveform_math_config_t;

typedef enum {
    WAVEFORM_MATH_DISABLED = 0,
    WAVEFORM_MATH_READY,
    WAVEFORM_MATH_SOURCE_DISABLED,
    WAVEFORM_MATH_NO_DATA,
    WAVEFORM_MATH_INVALID_INPUT
} waveform_math_status_t;

typedef struct {
    waveform_math_status_t status;
    uint32_t sample_count;
    double units_per_div;
    double samples[WAVEFORM_MAX_SAMPLES];
} waveform_math_result_t;

void waveform_math_config_init(waveform_math_config_t *config);
bool waveform_math_config_valid(const waveform_math_config_t *config);

/* Simultaneous samples from the same frame, converted to probe-tip
 * volts first. No dependence on vertical screen position or source
 * volts/div. Product samples are in V^2, other operations in V.
 * Updates status every call; failure leaves sample_count zero so
 * stale output cannot be displayed. No allocation or mutable globals. */
waveform_math_status_t waveform_math_compute(
    const waveform_math_config_t *config,
    const waveform_data_t *data,
    const waveform_display_t *display,
    waveform_math_result_t *result);

#endif
