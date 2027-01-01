#ifndef SPECTRUM_AXES_H
#define SPECTRUM_AXES_H

#include "waveform_spectrum.h"

/* Horizontal navigation uses fractional FFT-bin coordinates to avoid
 * dependence on absolute frequency magnitude. Zero-initialize at start.
 */
typedef struct {
    uint32_t max_bin; /* Last bin (Nyquist); zero means unavailable. */
    double bin_width_hz;
    double first_bin;
    double span_bins;
} spectrum_axis_t;

/* Reset to full span only if the frequency grid changes. */
bool spectrum_axis_configure(
    spectrum_axis_t *axis, const waveform_spectrum_t *spectrum);
bool spectrum_axis_reset(spectrum_axis_t *axis);
bool spectrum_axis_zoom(
    spectrum_axis_t *axis, double anchor, double magnification);
bool spectrum_axis_pan(
    spectrum_axis_t *axis, double drag_start_bin, double drag_fraction);
bool spectrum_axis_zoomed(const spectrum_axis_t *axis);

/* Inclusive bin indices covering the plot, including neighboring endpoints
 * for clipping the line at fractional bin positions.
 */
bool spectrum_axis_bins(
    const spectrum_axis_t *axis, uint32_t *first, uint32_t *last);

/* Linear peak voltage full scale, rounded upwards, with headroom. */
double spectrum_voltage_max(double peak_v);

/* Linear values are V peak. dBV is 20 log10(V_rms / 1 V).
 * Interior bins represent sinusoidal RMS = peak / sqrt(2);
 * DC and Nyquist are not divided by sqrt(2).
 * A zero magnitude is -INFINITY in dBV.
 */
double spectrum_bin_value(
    const waveform_spectrum_t *spectrum, uint32_t bin,
    unsigned probe_factor, bool dbv);

/* Automatic vertical limits based on the visible frequency range.
 * dBV uses a 100 dB span with an upper limit rounded to 10 dB.
 */
bool spectrum_amplitude_bounds(
    const spectrum_axis_t *axis, const waveform_spectrum_t *spectrum,
    unsigned probe_factor, bool dbv, double *lower, double *upper);

#endif
