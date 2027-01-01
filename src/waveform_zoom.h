#ifndef WAVEFORM_ZOOM_H
#define WAVEFORM_ZOOM_H

#include "waveform_data.h"
#include "waveform_cursors.h"

/* All positions are expressed in original (unzoomed) horizontal divisions.
 * The view is [start_div, start_div + span_div].
 * At reset it is exactly [0, 10], independent of the record length.
 */
typedef struct {
    bool available;
    double lower_div;
    double upper_div;
    double minimum_span_div;
    double start_div;
    double span_div;
} waveform_zoom_t;

/* Configure navigation bounds from the captured sample positions and
 * the original graticule. A new frame or horizontal config resets zoom.
 */
void waveform_zoom_configure(
    waveform_zoom_t *zoom,
    const waveform_data_t *data,
    const waveform_display_t *display);

void waveform_zoom_reset(waveform_zoom_t *zoom);
bool waveform_zoom_active(const waveform_zoom_t *zoom);

/* Anchor is a fraction of the visible width, 0..1.
 * Magnification > 1 zooms in; < 1 zooms out, up to the original span.
 * Both operations clamp to the configured bounds.
 */
bool waveform_zoom_at(
    waveform_zoom_t *zoom, double anchor, double magnification);

/* Pan from a saved starting position. Positive fraction moves the
 * waveform right (the viewport moves left).
 */
bool waveform_zoom_pan(
    waveform_zoom_t *zoom, double start_div, double fraction);

/* Map original divisions to visible divisions. This may be outside
 * 0..10 for an off-screen sample or trigger marker.
 */
double waveform_zoom_to_view(
    const waveform_zoom_t *zoom, double original_div);

double waveform_zoom_seconds_per_div(
    const waveform_zoom_t *zoom, double original_seconds_per_div);

#endif
