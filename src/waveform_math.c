#include "waveform_math.h"

#include <math.h>

void waveform_math_config_init(waveform_math_config_t *config)
{
    if (config)
        *config = (waveform_math_config_t){
            .source_a = 0,
            .source_b = 1,
            .operation = WAVEFORM_MATH_SUBTRACT,
            .auto_scale = true,
            .units_per_div = 1.0
        };
}

bool waveform_math_config_valid(const waveform_math_config_t *config)
{
    return config &&
        config->source_a < WAVEFORM_MAX_CHANNELS &&
        config->source_b < WAVEFORM_MAX_CHANNELS &&
        (unsigned)config->operation < WAVEFORM_MATH_OPERATION_COUNT &&
        isfinite(config->units_per_div) && config->units_per_div > 0.0;
}

/* Fit the largest absolute value within 3.5 of the four divisions
 * above or below zero. Round scale upward to a 1-2-5 value.
 * Zero has a well-defined, nonzero scale. */
static double autoscale(double peak)
{
    if (peak == 0.0)
        return 1.0;

    const double target = peak / 3.5;
    const double decade = pow(10.0, floor(log10(target)));
    const double normalized = target / decade;
    return decade * (normalized <= 1.0 ? 1.0 :
        normalized <= 2.0 ? 2.0 : normalized <= 5.0 ? 5.0 : 10.0);
}

waveform_math_status_t waveform_math_compute(
    const waveform_math_config_t *config,
    const waveform_data_t *data,
    const waveform_display_t *display,
    waveform_math_result_t *result)
{
    if (!result)
        return WAVEFORM_MATH_INVALID_INPUT;

    result->sample_count = 0;
    result->units_per_div = NAN;
    result->status = WAVEFORM_MATH_INVALID_INPUT;

    if (!waveform_math_config_valid(config) || !data || !display)
        return result->status;
    if (!config->enabled)
        return result->status = WAVEFORM_MATH_DISABLED;

    const unsigned a = config->source_a, b = config->source_b;
    if (!display->channels[a].visible || !display->channels[b].visible)
        return result->status = WAVEFORM_MATH_SOURCE_DISABLED;

    if (data->sample_count == 0 || !data->channels[a].valid ||
        !data->channels[b].valid)
        return result->status = WAVEFORM_MATH_NO_DATA;

    if (data->sample_count > WAVEFORM_MAX_SAMPLES ||
        !isfinite(data->sample_interval_s) || data->sample_interval_s <= 0.0)
        return result->status;

    const double pa = waveform_channel_probe_factor(&display->channels[a]);
    const double pb = waveform_channel_probe_factor(&display->channels[b]);
    double peak = 0.0;

    for (uint32_t i = 0; i < data->sample_count; ++i) {
        const double va = data->channels[a].samples[i] * pa;
        const double vb = data->channels[b].samples[i] * pb;

        if (!isfinite(va) || !isfinite(vb))
            return result->status;

        double value;
        switch (config->operation) {
        case WAVEFORM_MATH_SUBTRACT: value = va - vb; break;
        case WAVEFORM_MATH_ADD: value = va + vb; break;
        case WAVEFORM_MATH_MULTIPLY: value = va * vb; break;
        default: return result->status;
        }

        if (!isfinite(value))
            return result->status;

        result->samples[i] = value;
        peak = fmax(peak, fabs(value));
    }

    result->units_per_div = config->auto_scale
        ? autoscale(peak) : config->units_per_div;
    if (!isfinite(result->units_per_div) || result->units_per_div <= 0.0)
        return result->status;

    result->sample_count = data->sample_count;
    return result->status = WAVEFORM_MATH_READY;
}
