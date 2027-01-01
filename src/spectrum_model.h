#ifndef SPECTRUM_MODEL_H
#define SPECTRUM_MODEL_H

#include "waveform_spectrum.h"
#include "spectrum_average.h"
#include "spectrum_hold.h"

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
    waveform_spectrum_t spectrum; /* current or averaged display */
    waveform_spectrum_t raw_spectrum; /* most recent FFT before averaging */
    bool average_reseed;
    bool max_hold_enabled;
    spectrum_hold_t hold;
    spectrum_average_t average;
    double average_vdiv;
    unsigned average_mask;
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

/* Changing length or resetting reseeds from the cached raw FFT, even
 * while stopped. It does not recalculate the FFT or clear Max Hold.
 * Probe-only changes never count as new captures. */
bool spectrum_model_set_average(spectrum_model_t *model, unsigned length);
void spectrum_model_reset_average(spectrum_model_t *model);

/* Enabling or clearing Max Hold starts with the most recent raw FFT
 * if one is available. Disabling discards its history. Neither action
 * affects the rolling average. */
void spectrum_model_set_max_hold(spectrum_model_t *model, bool enabled);
void spectrum_model_reset_hold(spectrum_model_t *model);

/* Full-scale normal-trace voltage at the probe tip, rounded upwards for the grid.
 * Positive even for a zero signal.
 */
double spectrum_model_voltage_max(const spectrum_model_t *model);

#endif
