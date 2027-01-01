#include "waveform_cursors.h"

#include <math.h>

static bool in_range(double value, double minimum, double maximum)
{
    return isfinite(value) && value >= minimum && value <= maximum;
}

static double clamp(double value, double minimum, double maximum)
{
    if (value < minimum)
        return minimum;
    if (value > maximum)
        return maximum;
    return value;
}

void waveform_cursors_init(waveform_cursors_t *cursors)
{
    if (!cursors)
        return;

    *cursors = (waveform_cursors_t){
        .time_div = {2.5, 7.5},
        .voltage_div = {-2.0, 2.0}
    };
}

bool waveform_cursors_set_time(
    waveform_cursors_t *cursors, unsigned index, double position_div)
{
    if (!cursors || index >= WAVEFORM_CURSOR_COUNT ||
        !isfinite(position_div))
        return false;

    cursors->time_div[index] = clamp(
        position_div, 0.0, WAVEFORM_CURSOR_HORIZONTAL_DIVISIONS);
    return true;
}

bool waveform_cursors_set_voltage(
    waveform_cursors_t *cursors, unsigned index, double position_div)
{
    if (!cursors || index >= WAVEFORM_CURSOR_COUNT ||
        !isfinite(position_div))
        return false;

    const double half = WAVEFORM_CURSOR_VERTICAL_DIVISIONS / 2.0;
    cursors->voltage_div[index] = clamp(position_div, -half, half);
    return true;
}

bool waveform_cursors_set_channel(
    waveform_cursors_t *cursors, unsigned channel)
{
    if (!cursors || channel >= WAVEFORM_MAX_CHANNELS)
        return false;

    cursors->voltage_channel = channel;
    return true;
}

static void measure_time(
    const waveform_cursors_t *cursors,
    const waveform_display_t *display,
    double origin,
    waveform_cursor_measurements_t *result)
{
    if (!cursors->time_enabled)
        return;

    const double scale = display->seconds_per_div;
    const double a = cursors->time_div[0];
    const double b = cursors->time_div[1];
    const double limit = WAVEFORM_CURSOR_HORIZONTAL_DIVISIONS;

    if (!isfinite(scale) || scale <= 0.0 ||
        !isfinite(origin) ||
        !in_range(a, 0.0, limit) || !in_range(b, 0.0, limit))
        return;

    const double t1 = (a - origin) * scale;
    const double t2 = (b - origin) * scale;
    const double delta = (b - a) * scale;

    if (!isfinite(t1) || !isfinite(t2) || !isfinite(delta))
        return;

    result->time_valid = true;
    result->time_s[0] = t1;
    result->time_s[1] = t2;
    result->delta_time_s = delta;

    if (delta != 0.0) {
        const double frequency = 1.0 / fabs(delta);
        if (isfinite(frequency) && frequency > 0.0) {
            result->frequency_valid = true;
            result->frequency_hz = frequency;
        }
    }
}

static void measure_voltage(
    const waveform_cursors_t *cursors,
    const waveform_display_t *display,
    waveform_cursor_measurements_t *result)
{
    if (!cursors->voltage_enabled ||
        cursors->voltage_channel >= WAVEFORM_MAX_CHANNELS)
        return;

    const waveform_channel_display_t *channel =
        &display->channels[cursors->voltage_channel];

    if (!channel->visible ||
        !isfinite(channel->volts_per_div) ||
        channel->volts_per_div <= 0.0 ||
        !isfinite(channel->zero_position_div))
        return;

    const double half = WAVEFORM_CURSOR_VERTICAL_DIVISIONS / 2.0;
    const double a = cursors->voltage_div[0];
    const double b = cursors->voltage_div[1];

    if (!in_range(a, -half, half) || !in_range(b, -half, half))
        return;

    const double scale = waveform_probe_voltage(
        channel, channel->volts_per_div);

    if (!isfinite(scale) || scale <= 0.0)
        return;

    const double v1 = (a - channel->zero_position_div) * scale;
    const double v2 = (b - channel->zero_position_div) * scale;
    const double delta = (b - a) * scale;

    if (!isfinite(v1) || !isfinite(v2) || !isfinite(delta))
        return;

    result->voltage_valid = true;
    result->voltage_v[0] = v1;
    result->voltage_v[1] = v2;
    result->delta_voltage_v = delta;
}

bool waveform_cursors_measure_at_origin(
    const waveform_cursors_t *cursors,
    const waveform_display_t *display,
    double time_origin_div,
    waveform_cursor_measurements_t *result)
{
    if (!cursors || !display || !result)
        return false;

    waveform_cursor_measurements_t measurements = {0};
    measure_time(cursors, display, time_origin_div, &measurements);
    measure_voltage(cursors, display, &measurements);
    *result = measurements;
    return true;
}


bool waveform_cursors_measure(
    const waveform_cursors_t *cursors,
    const waveform_display_t *display,
    bool triggered,
    waveform_cursor_measurements_t *result)
{
    if (!display)
        return false;

    double origin = triggered ? display->horizontal_position_div : 0.0;

    if (!in_range(origin, 0.0, WAVEFORM_CURSOR_HORIZONTAL_DIVISIONS))
        origin = NAN;

    return waveform_cursors_measure_at_origin(cursors, display, origin, result);
}
