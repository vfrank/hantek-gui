#ifndef SPECTRUM_HOLD_H
#define SPECTRUM_HOLD_H

#include "waveform_spectrum.h"

/* Per-bin maximum of the unaveraged FFT amplitudes. Zero-initialize. */
typedef struct {
    bool valid;
    waveform_spectrum_t spectrum;
} spectrum_hold_t;

void spectrum_hold_clear(spectrum_hold_t *hold);

/* Include one raw spectrum. A changed sampling grid starts a new
 * history. Invalid input leaves the stored trace unchanged. */
bool spectrum_hold_push(spectrum_hold_t *hold,
    const waveform_spectrum_t *spectrum);

#endif
