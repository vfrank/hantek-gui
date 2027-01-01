#ifndef WAVEFORM_CURSORS_H
#define WAVEFORM_CURSORS_H

#include "waveform_data.h"

/* Match the 10 x 8 division waveform graticule. */
#define WAVEFORM_CURSOR_HORIZONTAL_DIVISIONS 10
#define WAVEFORM_CURSOR_VERTICAL_DIVISIONS    8
#define WAVEFORM_CURSOR_COUNT                 2

/* Screen-relative positions, independent of pixels and acquisition.
 * Time: divisions from left (0 .. 10).
 * Voltage: divisions above center (-4 .. +4).
 * Cursor positions stay fixed when the display scale changes.
 */
typedef struct {
    bool time_enabled;
    bool voltage_enabled;
    unsigned voltage_channel;

    double time_div[WAVEFORM_CURSOR_COUNT];
    double voltage_div[WAVEFORM_CURSOR_COUNT];
} waveform_cursors_t;

typedef struct {
    bool time_valid;
    bool voltage_valid;
    bool frequency_valid;

    double time_s[WAVEFORM_CURSOR_COUNT];
    double delta_time_s;
    double frequency_hz;

    double voltage_v[WAVEFORM_CURSOR_COUNT];
    double delta_voltage_v;
} waveform_cursor_measurements_t;

/* Initially disabled, CH1, with separated cursor positions. */
void waveform_cursors_init(waveform_cursors_t *cursors);

/* Invalid arguments are rejected without changing state.
 * Finite positions outside the graticule are clamped.
 */
bool waveform_cursors_set_time(
    waveform_cursors_t *cursors, unsigned index, double position_div);

bool waveform_cursors_set_voltage(
    waveform_cursors_t *cursors, unsigned index, double position_div);

bool waveform_cursors_set_channel(
    waveform_cursors_t *cursors, unsigned channel);

/* Manual graticule measurements, not automatic waveform statistics.
 * Time origin: trigger marker if triggered, otherwise left edge.
 * Voltage origin: selected channel's zero marker; values are probe-tip volts.
 * Deltas are signed (cursor 2 minus cursor 1), frequency is 1/abs(delta T).
 * Coincident time cursors have valid delta T but unavailable frequency.
 * A hidden channel or invalid scale makes voltage measurements unavailable.
 * Disabled/unavailable quantities have false validity flags and zero values.
 * Returns false only for null arguments; on failure result is unchanged.
 * No waveform samples are required, so this also works while stopped.
 */
bool waveform_cursors_measure(
    const waveform_cursors_t *cursors,
    const waveform_display_t *display,
    bool triggered,
    waveform_cursor_measurements_t *result);

/* For a software-zoomed view the original reference may be off-screen.
 * The caller supplies its position in visible divisions, and display
 * seconds_per_div must describe the zoomed view.
 */
bool waveform_cursors_measure_at_origin(
    const waveform_cursors_t *cursors,
    const waveform_display_t *display,
    double time_origin_div,
    waveform_cursor_measurements_t *result);

#endif
