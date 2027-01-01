#ifndef WAVEFORM_XY_H
#define WAVEFORM_XY_H

#include "waveform_data.h"

typedef enum {
    WAVEFORM_XY_WAITING = 0,
    WAVEFORM_XY_READY,
    WAVEFORM_XY_SOURCE_DISABLED,
    WAVEFORM_XY_NO_DATA,
    WAVEFORM_XY_INVALID_INPUT
} waveform_xy_status_t;

typedef struct {
    bool initialized;
    uint64_t sequence;
    unsigned channel_x, channel_y;
    bool auto_scale;
    bool enabled_x, enabled_y;
    unsigned probe_x, probe_y;
    double channel_scale_x, channel_scale_y;

    waveform_xy_status_t status;
    uint32_t sample_count;
    double volts_per_div_x, volts_per_div_y;
    double x[WAVEFORM_MAX_SAMPLES], y[WAVEFORM_MAX_SAMPLES];
} waveform_xy_model_t;

/* Zero-initialize a model; update with the controller's stable frame.
 * One point per simultaneous pair, measured at the probe tips.
 * Auto scale uses a symmetric 1-2-5 grid about zero. Otherwise use
 * the corresponding channels' physical volts/div times probe factor.
 * Returns true only if the cache or display state changed. */
bool waveform_xy_update(waveform_xy_model_t *model,
    const waveform_data_t *data, const waveform_display_t *display,
    uint64_t sequence, unsigned channel_x, unsigned channel_y,
    bool auto_scale);

#endif
