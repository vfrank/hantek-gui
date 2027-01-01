#include "spectrum_axes.h"

#include <math.h>
#include <float.h>

#define MIN_SPAN_BINS 8.0
#define DBV_SPAN 100.0
#define DBV_MIN_TOP (-100.0)

static bool valid_axis(const spectrum_axis_t *axis)
{
    return axis && axis->max_bin >= 2 &&
        axis->max_bin < WAVEFORM_SPECTRUM_MAX_BINS &&
        isfinite(axis->bin_width_hz) && axis->bin_width_hz > 0.0 &&
        isfinite(axis->span_bins) && axis->span_bins > 0.0 &&
        axis->span_bins <= axis->max_bin &&
        isfinite(axis->first_bin) && axis->first_bin >= 0.0 &&
        axis->first_bin <= axis->max_bin - axis->span_bins;
}

bool spectrum_axis_configure(
    spectrum_axis_t *axis, const waveform_spectrum_t *spectrum)
{
    if (!axis || !spectrum || spectrum->bin_count < 3 ||
        spectrum->bin_count > WAVEFORM_SPECTRUM_MAX_BINS ||
        !isfinite(spectrum->bin_width_hz) ||
        spectrum->bin_width_hz <= 0.0 ||
        !isfinite((spectrum->bin_count - 1) * spectrum->bin_width_hz))
        return false;

    const uint32_t max_bin = spectrum->bin_count - 1;

    if (valid_axis(axis) && axis->max_bin == max_bin &&
        axis->bin_width_hz == spectrum->bin_width_hz)
        return false;

    *axis = (spectrum_axis_t){
        .max_bin = max_bin,
        .bin_width_hz = spectrum->bin_width_hz,
        .span_bins = max_bin
    };
    return true;
}

bool spectrum_axis_reset(spectrum_axis_t *axis)
{
    if (!valid_axis(axis) || !spectrum_axis_zoomed(axis))
        return false;

    axis->first_bin = 0.0;
    axis->span_bins = axis->max_bin;
    return true;
}

bool spectrum_axis_zoomed(const spectrum_axis_t *axis)
{
    return valid_axis(axis) && axis->span_bins < axis->max_bin;
}

bool spectrum_axis_zoom(
    spectrum_axis_t *axis, double anchor, double magnification)
{
    if (!valid_axis(axis) || !isfinite(anchor) || anchor < 0.0 ||
        anchor > 1.0 || !isfinite(magnification) || magnification <= 0.0)
        return false;

    const double min_span = fmin(MIN_SPAN_BINS, axis->max_bin);
    const double span = fmin(axis->max_bin,
        fmax(min_span, axis->span_bins / magnification));

    if (span == axis->span_bins)
        return false;

    const double fixed_bin = axis->first_bin + anchor * axis->span_bins;
    axis->first_bin = fmin(axis->max_bin - span,
        fmax(0.0, fixed_bin - anchor * span));
    axis->span_bins = span;
    return true;
}

bool spectrum_axis_pan(
    spectrum_axis_t *axis, double drag_start_bin, double drag_fraction)
{
    if (!valid_axis(axis) || !isfinite(drag_start_bin) ||
        !isfinite(drag_fraction))
        return false;

    const double first = fmin(axis->max_bin - axis->span_bins,
        fmax(0.0, drag_start_bin - drag_fraction * axis->span_bins));

    if (first == axis->first_bin)
        return false;

    axis->first_bin = first;
    return true;
}

bool spectrum_axis_bins(
    const spectrum_axis_t *axis, uint32_t *first, uint32_t *last)
{
    if (!valid_axis(axis) || !first || !last)
        return false;

    *first = (uint32_t)floor(axis->first_bin);
    *last = (uint32_t)fmin(axis->max_bin,
        ceil(axis->first_bin + axis->span_bins));
    return true;
}

double spectrum_voltage_max(double peak_v)
{
    if (!isfinite(peak_v) || peak_v <= 0.0)
        return 1e-3;

    const double target = fmax(1e-6,
        peak_v > DBL_MAX / 1.05 ? DBL_MAX : peak_v * 1.05);
    const double decade = pow(10.0, floor(log10(target)));
    const double normalized = target / decade;

    if (normalized <= 1.0)
        return decade;
    if (normalized <= 2.0)
        return fmin(DBL_MAX, 2.0 * decade);
    if (normalized <= 5.0)
        return fmin(DBL_MAX, 5.0 * decade);
    return fmin(DBL_MAX, 10.0 * decade);
}

double spectrum_bin_value(
    const waveform_spectrum_t *spectrum, uint32_t bin,
    unsigned probe_factor, bool dbv)
{
    if (!spectrum || spectrum->bin_count > WAVEFORM_SPECTRUM_MAX_BINS ||
        bin >= spectrum->bin_count || probe_factor == 0)
        return NAN;

    const double peak = spectrum->amplitude_v[bin] * probe_factor;
    if (!isfinite(peak) || peak < 0.0)
        return NAN;
    if (!dbv)
        return peak;
    if (peak == 0.0)
        return -INFINITY;

    /* Use log(peak) directly to avoid underflow for very small values. */
    const double rms_correction = bin == 0 || bin == spectrum->bin_count - 1
        ? 0.0 : 3.010299956639812;
    return 20.0 * log10(peak) - rms_correction;
}

bool spectrum_amplitude_bounds(
    const spectrum_axis_t *axis, const waveform_spectrum_t *spectrum,
    unsigned probe_factor, bool dbv, double *lower, double *upper)
{
    uint32_t first, last;

    if (!spectrum || !lower || !upper || probe_factor == 0 ||
        !spectrum_axis_bins(axis, &first, &last) ||
        spectrum->bin_count != axis->max_bin + 1 ||
        spectrum->bin_width_hz != axis->bin_width_hz)
        return false;

    /* Include neighboring bins that form the clipped trace ends. */
    double maximum = dbv ? -INFINITY : 0.0;
    for (uint32_t bin = first; bin <= last; ++bin) {
        const double value = spectrum_bin_value(spectrum, bin, probe_factor, dbv);
        if (isnan(value))
            return false;
        maximum = fmax(maximum, value);
    }

    if (dbv) {
        *upper = isfinite(maximum)
            ? fmax(DBV_MIN_TOP, 10.0 * ceil((maximum + 1.0) / 10.0))
            : DBV_MIN_TOP;
        *lower = *upper - DBV_SPAN;
    } else {
        *upper = spectrum_voltage_max(maximum);
        *lower = 0.0;
    }

    return true;
}
