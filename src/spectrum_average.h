#ifndef SPECTRUM_AVERAGE_H
#define SPECTRUM_AVERAGE_H

#include "waveform_spectrum.h"

#define SPECTRUM_AVERAGE_MAX 64u

/* Finite, rolling average of squared FFT bin amplitudes. One per view,
 * zero-initialize once. No allocation and no global mutable state.
 * History resides here, not on the stack of individual updates. */
typedef struct {
    unsigned length; /* 0: off */
    unsigned count;
    unsigned next;
    uint32_t sample_count;
    uint32_t fft_size;
    uint32_t bin_count;
    double bin_width_hz;
    double record_duration_s;
    double power[SPECTRUM_AVERAGE_MAX][WAVEFORM_SPECTRUM_MAX_BINS];
} spectrum_average_t;

/* Accept 0 (off) through SPECTRUM_AVERAGE_MAX. Changing length clears
 * history, setting an unchanged length preserves it. */
bool spectrum_average_set_length(spectrum_average_t *average, unsigned length);
void spectrum_average_clear(spectrum_average_t *average);

/* Accept exactly one new spectrum. Replace bin amplitudes in-place
 * with sqrt(mean(A^2)), leaving units and frequency grid unchanged.
 * Grid changes clear previous history automatically. Invalid input
 * leaves history and spectrum unchanged. When disabled, pass through. */
bool spectrum_average_push(spectrum_average_t *average,
    waveform_spectrum_t *spectrum);

#endif
