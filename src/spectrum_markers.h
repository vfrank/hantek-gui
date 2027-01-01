#ifndef SPECTRUM_MARKERS_H
#define SPECTRUM_MARKERS_H

#include "spectrum_axes.h"

#define SPECTRUM_CURSOR_COUNT 2u

/* Absolute frequencies, independent of the current zoom and pan. */
typedef struct {
    bool initialized;
    double frequency_hz[SPECTRUM_CURSOR_COUNT];
} spectrum_cursors_t;

typedef struct {
    uint32_t bin;
    double frequency_hz;
    double connector_peak_v;
    bool interpolated;
} spectrum_peak_t;

/* Convert between visible plot coordinates and absolute frequency.
 * Fraction is in [0,1]. An off-screen frequency returns false.
 */
bool spectrum_frequency_fraction(
    const spectrum_axis_t *axis, double frequency_hz, double *fraction);

/* Place at 25% and 75% of the visible span if
 * uninitialized or currently off screen.
 */
bool spectrum_cursors_ensure_visible(
    spectrum_cursors_t *cursors, const spectrum_axis_t *axis);

/* Preserve cursor frequencies on grid changes, clamped to Nyquist. */
bool spectrum_cursors_limit(
    spectrum_cursors_t *cursors, const spectrum_axis_t *axis);

/* Move a cursor to a visible fraction; clamp dragging at either edge. */
bool spectrum_cursor_move(
    spectrum_cursors_t *cursors, const spectrum_axis_t *axis,
    unsigned index, double fraction);

double spectrum_cursor_delta_hz(const spectrum_cursors_t *cursors);

/* Strongest non-DC local maximum with its bin center in the visible range.
 * If suitable neighbors exist, use a 3-point log-magnitude parabola to
 * estimate frequency and peak voltage. This is an estimate, not a
 * change in FFT resolution. On failure, leave the result unchanged.
 */
bool spectrum_find_peak(
    const waveform_spectrum_t *spectrum, const spectrum_axis_t *axis,
    spectrum_peak_t *peak);

/* Convert the peak estimate into the currently displayed amplitude units. */
double spectrum_peak_value(
    const waveform_spectrum_t *spectrum, const spectrum_peak_t *peak,
    unsigned probe_factor, bool dbv);

#endif
