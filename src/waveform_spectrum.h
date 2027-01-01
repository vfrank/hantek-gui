#ifndef WAVEFORM_SPECTRUM_H
#define WAVEFORM_SPECTRUM_H

#include "waveform_data.h"

#define WAVEFORM_SPECTRUM_MIN_SAMPLES 4u
#define WAVEFORM_SPECTRUM_MAX_BINS (WAVEFORM_MAX_SAMPLES / 2u + 1u)

typedef enum {
    WAVEFORM_WINDOW_RECTANGULAR = 0,
    WAVEFORM_WINDOW_HANN,
    WAVEFORM_WINDOW_BLACKMAN,
    WAVEFORM_WINDOW_COUNT
} waveform_window_t;

/* Caller-owned scratch memory. Allocate once and reuse for each frame.
 * No heap allocation or mutable global state inside the FFT.
 */
typedef struct {
    double real[WAVEFORM_MAX_SAMPLES];
    double imag[WAVEFORM_MAX_SAMPLES];
} waveform_spectrum_workspace_t;

typedef struct {
    uint32_t sample_count; /* Actual acquired samples, before padding. */
    uint32_t fft_size;     /* Next power of two, at most 4096. */
    uint32_t bin_count;    /* Includes DC and Nyquist. */
    double bin_width_hz;   /* Frequency of bin k = k * bin_width_hz. */
    double record_duration_s; /* Actual sample count * interval. */
    double amplitude_v[WAVEFORM_SPECTRUM_MAX_BINS];
} waveform_spectrum_t;

/* Compute a one-sided, coherent-gain-corrected magnitude spectrum
 * in connector volts peak (not RMS or power spectral density).
 *
 * Periodic windows use the original sample count; zero padding happens
 * after windowing. DC and Nyquist are not doubled. If remove_dc is true,
 * subtract the window-weighted mean before applying the window.
 *
 * Probe attenuation belongs to the display layer, not this calculation.
 * Each concurrent call needs its own workspace and result.
 * On invalid input, returns false without modifying result.
 */
bool waveform_spectrum_compute(
    const float *samples,
    uint32_t sample_count,
    double sample_interval_s,
    waveform_window_t window,
    bool remove_dc,
    waveform_spectrum_workspace_t *workspace,
    waveform_spectrum_t *result);

/* Convenience entry point for a valid channel in a captured frame. */
bool waveform_spectrum_compute_channel(
    const waveform_data_t *data,
    unsigned channel,
    waveform_window_t window,
    bool remove_dc,
    waveform_spectrum_workspace_t *workspace,
    waveform_spectrum_t *result);

#endif
