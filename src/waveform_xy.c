#include "waveform_xy.h"

#include <math.h>
#include <stddef.h>

/* Eight divisions, half a division of headroom on each side. */
static double axis_scale(double peak, double fallback)
{
    if (peak == 0.0)
        return isfinite(fallback) && fallback > 0.0 ? fallback : 1.0;

    const double target = peak / 3.5;
    const double decade = pow(10.0, floor(log10(target)));
    const double normalized = target / decade;
    return decade * (normalized <= 1.0 ? 1.0 :
        normalized <= 2.0 ? 2.0 : normalized <= 5.0 ? 5.0 : 10.0);
}

bool waveform_xy_update(waveform_xy_model_t *model,
    const waveform_data_t *data, const waveform_display_t *display,
    uint64_t sequence, unsigned channel_x, unsigned channel_y,
    bool auto_scale)
{
    if (!model || !data || !display)
        return false;

    const bool valid_x = channel_x < WAVEFORM_MAX_CHANNELS;
    const bool valid_y = channel_y < WAVEFORM_MAX_CHANNELS;
    const waveform_channel_display_t *cx = valid_x
        ? &display->channels[channel_x] : NULL;
    const waveform_channel_display_t *cy = valid_y
        ? &display->channels[channel_y] : NULL;
    const bool enabled_x = cx && cx->visible;
    const bool enabled_y = cy && cy->visible;
    const unsigned px = waveform_channel_probe_factor(cx);
    const unsigned py = waveform_channel_probe_factor(cy);
    const double sx = cx ? cx->volts_per_div * px : 0.0;
    const double sy = cy ? cy->volts_per_div * py : 0.0;

    if (model->initialized && model->sequence == sequence &&
        model->channel_x == channel_x && model->channel_y == channel_y &&
        model->auto_scale == auto_scale && model->enabled_x == enabled_x &&
        model->enabled_y == enabled_y && model->probe_x == px &&
        model->probe_y == py && model->channel_scale_x == sx &&
        model->channel_scale_y == sy)
        return false;

    model->initialized = true;
    model->sequence = sequence;
    model->channel_x = channel_x;
    model->channel_y = channel_y;
    model->auto_scale = auto_scale;
    model->enabled_x = enabled_x;
    model->enabled_y = enabled_y;
    model->probe_x = px;
    model->probe_y = py;
    model->channel_scale_x = sx;
    model->channel_scale_y = sy;
    model->sample_count = 0;
    model->volts_per_div_x = NAN;
    model->volts_per_div_y = NAN;

    model->status = WAVEFORM_XY_INVALID_INPUT;
    if (!valid_x || !valid_y)
        return true;
    if (!enabled_x || !enabled_y) {
        model->status = WAVEFORM_XY_SOURCE_DISABLED;
        return true;
    }
    if (data->sample_count == 0) {
        model->status = WAVEFORM_XY_WAITING;
        return true;
    }
    if (data->sample_count > WAVEFORM_MAX_SAMPLES)
        return true;
    if (!data->channels[channel_x].valid || !data->channels[channel_y].valid) {
        model->status = WAVEFORM_XY_NO_DATA;
        return true;
    }

    double peak_x = 0.0, peak_y = 0.0;
    for (uint32_t i = 0; i < data->sample_count; ++i) {
        const double x = data->channels[channel_x].samples[i] * (double)px;
        const double y = data->channels[channel_y].samples[i] * (double)py;
        if (!isfinite(x) || !isfinite(y))
            return true;
        model->x[i] = x;
        model->y[i] = y;
        peak_x = fmax(peak_x, fabs(x));
        peak_y = fmax(peak_y, fabs(y));
    }

    const double ax = auto_scale ? axis_scale(peak_x, sx) : sx;
    const double ay = auto_scale ? axis_scale(peak_y, sy) : sy;
    if (!isfinite(ax) || ax <= 0.0 || !isfinite(ay) || ay <= 0.0)
        return true;

    model->volts_per_div_x = ax;
    model->volts_per_div_y = ay;
    model->sample_count = data->sample_count;
    model->status = WAVEFORM_XY_READY;
    return true;
}
