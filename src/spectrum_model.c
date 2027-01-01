#include "spectrum_model.h"
#include "spectrum_axes.h"

#include <math.h>

bool spectrum_model_set_average(spectrum_model_t *model, unsigned length)
{
    if (!model)
        return false;
    const unsigned old = model->average.length;
    if (!spectrum_average_set_length(&model->average, length))
        return false;
    if (old != length)
        model->average_reseed = true;
    return true;
}

void spectrum_model_reset_average(spectrum_model_t *model)
{
    if (model && model->average.length) {
        spectrum_average_clear(&model->average);
        model->average_reseed = true;
    }
}

void spectrum_model_reset_hold(spectrum_model_t *model)
{
    if (!model)
        return;
    spectrum_hold_clear(&model->hold);
    if (model->max_hold_enabled && model->status == SPECTRUM_READY)
        spectrum_hold_push(&model->hold, &model->raw_spectrum);
}

void spectrum_model_set_max_hold(spectrum_model_t *model, bool enabled)
{
    if (model && model->max_hold_enabled != enabled) {
        model->max_hold_enabled = enabled;
        spectrum_model_reset_hold(model);
    }
}

/* Compose only the display trace from the cached raw FFT. */
static bool refresh_average(spectrum_model_t *model)
{
    model->average_reseed = false;
    model->spectrum = model->raw_spectrum;
    if (!spectrum_average_push(&model->average, &model->spectrum))
        return false;

    model->peak_connector_v = 0.0;
    for (uint32_t k = 0; k < model->spectrum.bin_count; ++k)
        if (model->spectrum.amplitude_v[k] > model->peak_connector_v)
            model->peak_connector_v = model->spectrum.amplitude_v[k];
    return true;
}

static void clear_history(spectrum_model_t *model)
{
    spectrum_average_clear(&model->average);
    spectrum_hold_clear(&model->hold);
}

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

    const bool settings_changed = !model->initialized ||
        model->channel != channel ||
        model->window != window || model->remove_dc != remove_dc ||
        model->enabled != enabled;
    const bool recalculate = settings_changed || model->sequence != sequence;
    const bool changed = recalculate || model->probe_factor != probe;
    model->probe_factor = probe;

    if (!recalculate) {
        if (!model->average_reseed)
            return changed;
        model->average_reseed = false;
        if (model->status == SPECTRUM_READY && !refresh_average(model)) {
            model->status = SPECTRUM_INVALID_DATA;
            clear_history(model);
        }
        return true;
    }

    if (settings_changed || (model->initialized && sequence < model->sequence))
        clear_history(model);

    /* Reset for a changed physical range or captured channel mask
     * (which can change the ADC interleave mode). The probe multiplier
     * is display-only. Range is observed when consuming a frame,
     * rather than filling the history from the old stopped frame. */
    unsigned mask = 0;
    for (unsigned i = 0; i < WAVEFORM_MAX_CHANNELS; ++i)
        if (data->channels[i].valid)
            mask |= 1u << i;
    const double vdiv = valid_channel ? display->channels[channel].volts_per_div : 0;
    if (mask != model->average_mask || vdiv != model->average_vdiv)
        clear_history(model);
    model->average_mask = mask;
    model->average_vdiv = vdiv;

    model->initialized = true;
    model->average_reseed = false;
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
               remove_dc, &model->workspace, &model->raw_spectrum)) {
        model->status = SPECTRUM_INVALID_DATA;
    } else if (model->max_hold_enabled &&
               !spectrum_hold_push(&model->hold, &model->raw_spectrum)) {
        model->status = SPECTRUM_INVALID_DATA;
    } else if (!refresh_average(model)) {
        model->status = SPECTRUM_INVALID_DATA;
    } else {
        model->status = SPECTRUM_READY;
    }

    if (model->status != SPECTRUM_READY)
        clear_history(model);

    return true;
}

double spectrum_model_voltage_max(const spectrum_model_t *model)
{
    if (!model || model->status != SPECTRUM_READY ||
        !isfinite(model->peak_connector_v) || model->peak_connector_v <= 0.0)
        return 1e-3;

    return spectrum_voltage_max(model->peak_connector_v * model->probe_factor);
}
