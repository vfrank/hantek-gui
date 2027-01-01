#include "harmonics_model.h"

#include <math.h>

bool harmonics_model_update(harmonics_model_t *model,
    const waveform_data_t *data, const spectrum_model_t *source,
    double requested_hz, uint64_t now_us)
{
    if (!model || !data || !source)
        return false;

    const bool frequency_valid = isfinite(requested_hz) && requested_hz >= 0;
    if (!frequency_valid)
        requested_hz = -1.0;

    const spectrum_status_t source_status = source->initialized
        ? source->status : SPECTRUM_WAITING;

    const bool configuration_changed = !model->initialized ||
        model->source_status != source_status ||
        model->channel != source->channel ||
        model->requested_hz != requested_hz ||
        model->sample_count != data->sample_count ||
        model->sample_interval_s != data->sample_interval_s;

    const bool probe_changed = model->probe_factor != source->probe_factor;
    model->probe_factor = source->probe_factor;

    if (source_status != SPECTRUM_READY || !frequency_valid) {
        model->initialized = true;
        model->source_status = source_status;
        model->channel = source->channel;
        model->requested_hz = requested_hz;
        model->frequency_valid = frequency_valid;
        model->sample_count = data->sample_count;
        model->sample_interval_s = data->sample_interval_s;
        model->status = WAVEFORM_HARMONICS_INVALID_INPUT;
        return configuration_changed || probe_changed;
    }

    if (!configuration_changed) {
        if (model->sequence == source->sequence)
            return probe_changed;
        if (now_us >= model->last_fit_us &&
            now_us - model->last_fit_us < HARMONICS_REFRESH_US)
            return probe_changed;
    }

    model->initialized = true;
    model->source_status = source_status;
    model->channel = source->channel;
    model->requested_hz = requested_hz;
    model->frequency_valid = frequency_valid;
    model->sample_count = data->sample_count;
    model->sample_interval_s = data->sample_interval_s;
    model->sequence = source->sequence;
    model->last_fit_us = now_us;
    model->status = waveform_harmonics_analyze_channel(data, source->channel,
        requested_hz, &model->workspace, &model->result);
    return true;
}
