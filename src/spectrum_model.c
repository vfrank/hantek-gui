#include "spectrum_model.h"
#include "spectrum_axes.h"

#include <math.h>

bool spectrum_model_update(
    spectrum_model_t *model,
    const waveform_data_t *data,
    const waveform_display_t *display,
    uint64_t sequence,
    unsigned channel,
    waveform_window_t window,
    bool remove_dc)
{
    if (!model || !data || !display)
        return false;

    const bool valid_channel = channel < WAVEFORM_MAX_CHANNELS;
    const bool enabled = valid_channel && display->channels[channel].visible;
    const unsigned probe = valid_channel
        ? waveform_channel_probe_factor(&display->channels[channel]) : 1u;

    const bool recalculate = !model->initialized ||
        model->sequence != sequence || model->channel != channel ||
        model->window != window || model->remove_dc != remove_dc ||
        model->enabled != enabled;
    const bool changed = recalculate || model->probe_factor != probe;
    model->probe_factor = probe;

    if (!recalculate)
        return changed;

    model->initialized = true;
    model->sequence = sequence;
    model->channel = channel;
    model->window = window;
    model->remove_dc = remove_dc;
    model->enabled = enabled;
    model->peak_connector_v = 0.0;

    if (!valid_channel || (unsigned)window >= WAVEFORM_WINDOW_COUNT) {
        model->status = SPECTRUM_INVALID_DATA;
    } else if (!enabled) {
        model->status = SPECTRUM_CHANNEL_DISABLED;
    } else if (data->sample_count == 0) {
        model->status = SPECTRUM_WAITING;
    } else if (!data->channels[channel].valid) {
        model->status = SPECTRUM_NO_CHANNEL_DATA;
    } else if (!waveform_spectrum_compute_channel(data, channel, window,
               remove_dc, &model->workspace, &model->spectrum)) {
        model->status = SPECTRUM_INVALID_DATA;
    } else {
        model->status = SPECTRUM_READY;
        for (uint32_t k = 0; k < model->spectrum.bin_count; ++k)
            if (model->spectrum.amplitude_v[k] > model->peak_connector_v)
                model->peak_connector_v = model->spectrum.amplitude_v[k];
    }

    return true;
}

double spectrum_model_voltage_max(const spectrum_model_t *model)
{
    if (!model || model->status != SPECTRUM_READY ||
        !isfinite(model->peak_connector_v) || model->peak_connector_v <= 0.0)
        return 1e-3;

    return spectrum_voltage_max(model->peak_connector_v * model->probe_factor);
}
