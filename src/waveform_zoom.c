#include "waveform_zoom.h"

#include <math.h>

#define GRID_WIDTH ((double)WAVEFORM_CURSOR_HORIZONTAL_DIVISIONS)
#define MAX_MAGNIFICATION 1024.0
#define MIN_VISIBLE_INTERVALS 4.0

static double clamp(double value, double lower, double upper)
{
    return fmax(lower, fmin(value, upper));
}

void waveform_zoom_reset(waveform_zoom_t *zoom)
{
    if (!zoom)
        return;
    zoom->start_div = 0.0;
    zoom->span_div = GRID_WIDTH;
}

void waveform_zoom_configure(
    waveform_zoom_t *zoom,
    const waveform_data_t *data,
    const waveform_display_t *display)
{
    if (!zoom)
        return;

    *zoom = (waveform_zoom_t){
        .lower_div = 0.0, .upper_div = GRID_WIDTH,
        .minimum_span_div = GRID_WIDTH, .span_div = GRID_WIDTH
    };

    if (!data || !display || data->sample_count < 2 ||
        data->sample_count > WAVEFORM_MAX_SAMPLES ||
        !isfinite(data->sample_interval_s) || data->sample_interval_s <= 0.0 ||
        !isfinite(display->seconds_per_div) || display->seconds_per_div <= 0.0 ||
        (data->triggered && (data->trigger_sample >= data->sample_count ||
            !isfinite(display->horizontal_position_div) ||
            display->horizontal_position_div < 0.0 ||
            display->horizontal_position_div > GRID_WIDTH)))
        return;

    const double step = data->sample_interval_s / display->seconds_per_div;
    const double first = data->triggered
        ? display->horizontal_position_div - data->trigger_sample * step : 0.0;
    const double last = first + (data->sample_count - 1.0) * step;

    if (!isfinite(step) || step <= 0.0 ||
        !isfinite(first) || !isfinite(last) || last <= first)
        return;

    /* Keep the original view valid, and also allow navigation through
     * all captured samples before and after that view.
     */
    zoom->lower_div = fmin(0.0, first);
    zoom->upper_div = fmax(GRID_WIDTH, last);
    zoom->minimum_span_div = fmin(GRID_WIDTH,
        fmax(GRID_WIDTH / MAX_MAGNIFICATION, MIN_VISIBLE_INTERVALS * step));
    zoom->available = true;
}

bool waveform_zoom_active(const waveform_zoom_t *zoom)
{
    return zoom &&
        (zoom->start_div != 0.0 || zoom->span_div != GRID_WIDTH);
}

bool waveform_zoom_at(
    waveform_zoom_t *zoom, double anchor, double magnification)
{
    if (!zoom || !zoom->available ||
        !isfinite(anchor) || anchor < 0.0 || anchor > 1.0 ||
        !isfinite(magnification) || magnification <= 0.0)
        return false;

    const double span = clamp(zoom->span_div / magnification,
        zoom->minimum_span_div, GRID_WIDTH);

    if (span == zoom->span_div)
        return false;

    /* This form preserves the anchor without subtracting two large
     * absolute sample positions.
     */
    const double start = clamp(
        zoom->start_div + anchor * (zoom->span_div - span),
        zoom->lower_div, zoom->upper_div - span);

    if (!isfinite(start))
        return false;

    zoom->start_div = start;
    zoom->span_div = span;
    return true;
}

bool waveform_zoom_pan(
    waveform_zoom_t *zoom, double start_div, double fraction)
{
    if (!zoom || !zoom->available ||
        !isfinite(start_div) || !isfinite(fraction))
        return false;

    const double start = clamp(start_div - fraction * zoom->span_div,
        zoom->lower_div, zoom->upper_div - zoom->span_div);

    if (start == zoom->start_div || !isfinite(start))
        return false;

    zoom->start_div = start;
    return true;
}

double waveform_zoom_to_view(
    const waveform_zoom_t *zoom, double original_div)
{
    if (!zoom || zoom->span_div <= 0.0)
        return NAN;
    return (original_div - zoom->start_div) / zoom->span_div * GRID_WIDTH;
}

double waveform_zoom_seconds_per_div(
    const waveform_zoom_t *zoom, double original_seconds_per_div)
{
    if (!zoom || zoom->span_div <= 0.0)
        return NAN;
    return original_seconds_per_div * (zoom->span_div / GRID_WIDTH);
}
