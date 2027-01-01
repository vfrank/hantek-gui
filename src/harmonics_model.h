#ifndef HARMONICS_MODEL_H
#define HARMONICS_MODEL_H

#include "spectrum_model.h"
#include "waveform_harmonics.h"

#define HARMONICS_REFRESH_US 250000u

/* GTK-independent cache for the harmonics panel. The fit always uses
 * the original samples, independent of spectrum zoom and window.
 * Zero-initialize before use. */
typedef struct {
    bool initialized;
    spectrum_status_t source_status;
    bool frequency_valid;
    unsigned channel;
    unsigned probe_factor;
    uint32_t sample_count;
    double sample_interval_s;
    double requested_hz;
    uint64_t sequence;
    uint64_t last_fit_us;
    waveform_harmonics_status_t status;
    waveform_harmonics_t result;
    waveform_harmonics_workspace_t workspace;
} harmonics_model_t;

/* requested_hz: zero for auto, positive for manual, negative/nonfinite
 * for invalid input. now_us is the monotonic clock. Returns true when
 * readouts need updating, including probe-only changes.
 * New live frames are throttled; explicit config changes are not. */
bool harmonics_model_update(harmonics_model_t *model,
    const waveform_data_t *data, const spectrum_model_t *source,
    double requested_hz, uint64_t now_us);

#endif
