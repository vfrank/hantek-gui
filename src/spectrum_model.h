#ifndef SPECTRUM_MODEL_H
#define SPECTRUM_MODEL_H

#include "waveform_spectrum.h"

typedef enum {
    SPECTRUM_WAITING,
    SPECTRUM_CHANNEL_DISABLED,
    SPECTRUM_NO_CHANNEL_DATA,
    SPECTRUM_INVALID_DATA,
    SPECTRUM_READY
} spectrum_status_t;

/* One model per view; zero-initialize before its first update.
 * No allocation, GTK calls, or mutable global state in the model.
 */
typedef struct {
    bool initialized;
    uint64_t sequence;
    unsigned channel;
    waveform_window_t window;
    bool remove_dc;
    bool enabled;
    unsigned probe_factor;

    spectrum_status_t status;
    double peak_connector_v;

    waveform_spectrum_workspace_t workspace;
    waveform_spectrum_t spectrum;
} spectrum_model_t;

/* Called with a stable mailbox snapshot on the GTK thread.
 * Returns true if visible output changed. A new sequence, channel,
 * window or DC-removal option invalidates the FFT cache. Probe-only
 * changes update voltage scaling without recomputing the FFT.
 */
bool spectrum_model_update(
    spectrum_model_t *model,
    const waveform_data_t *data,
    const waveform_display_t *display,
    uint64_t sequence,
    unsigned channel,
    waveform_window_t window,
    bool remove_dc);

/* Full-scale voltage at the probe tip, rounded upwards for the grid.
 * Positive even for a zero signal.
 */
double spectrum_model_voltage_max(const spectrum_model_t *model);

#endif
