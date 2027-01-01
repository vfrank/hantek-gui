#ifndef WAVEFORM_HARMONICS_H
#define WAVEFORM_HARMONICS_H

#include "waveform_spectrum.h"

#define WAVEFORM_HARMONIC_COUNT 10u

typedef enum {
    WAVEFORM_HARMONICS_OK = 0,
    WAVEFORM_HARMONICS_INVALID_INPUT,
    WAVEFORM_HARMONICS_NO_FUNDAMENTAL,
    WAVEFORM_HARMONICS_INSUFFICIENT_RESOLUTION,
    WAVEFORM_HARMONICS_FIT_FAILED
} waveform_harmonics_status_t;

typedef struct {
    bool measured;       /* false if too close to or above Nyquist */
    double frequency_hz; /* nominal multiple of fundamental */
    double rms_v;        /* connector V RMS, not probe-tip voltage */
    double dbc;          /* relative to H1; -INFINITY for zero */
} waveform_harmonic_t;

typedef struct {
    bool automatic;
    double fundamental_hz;
    unsigned measured_harmonics; /* contiguous H1..Hn */
    bool thd_valid;              /* needs at least H1 and H2 */
    double thd_ratio;            /* H2..Hn RMS / H1 RMS; multiply by 100 for % */
    waveform_harmonic_t harmonics[WAVEFORM_HARMONIC_COUNT];
} waveform_harmonics_t;

/* Caller-owned scratch storage for automatic FFT peak estimation.
 * No allocation or mutable globals inside the analysis.
 */
typedef struct {
    waveform_spectrum_workspace_t fft_workspace;
    waveform_spectrum_t spectrum;
} waveform_harmonics_workspace_t;

/* Analyze a real-valued record by fitting DC plus simultaneous sinusoidal
 * components at H1..H10. This avoids FFT bin scalloping in amplitudes.
 *
 * fundamental_hz == 0: seed from the strongest non-DC FFT peak and
 * refine using the fit residual. This peak is not necessarily H1 for
 * arbitrary signals; use manual frequency in that case.
 * fundamental_hz > 0: exact manual frequency, with no refinement.
 *
 * Require at least four fundamental cycles in the actual record, and
 * one record-resolution interval of separation from Nyquist for each
 * measured harmonic. THD excludes noise and harmonics outside this
 * usable band, and is not THD+N. On failure, result is unchanged.
 */
waveform_harmonics_status_t waveform_harmonics_analyze(
    const float *samples,
    uint32_t sample_count,
    double sample_interval_s,
    double fundamental_hz,
    waveform_harmonics_workspace_t *workspace,
    waveform_harmonics_t *result);

waveform_harmonics_status_t waveform_harmonics_analyze_channel(
    const waveform_data_t *data,
    unsigned channel,
    double fundamental_hz,
    waveform_harmonics_workspace_t *workspace,
    waveform_harmonics_t *result);

#endif
