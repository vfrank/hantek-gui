#include "waveform_spectrum.h"

#include <math.h>
#include <stddef.h>

#define TWO_PI 6.283185307179586476925286766559

_Static_assert(WAVEFORM_MAX_SAMPLES >= WAVEFORM_SPECTRUM_MIN_SAMPLES &&
    (WAVEFORM_MAX_SAMPLES & (WAVEFORM_MAX_SAMPLES - 1u)) == 0,
    "Maximum FFT length must be a power of two");

static double window_weight(
    waveform_window_t window, uint32_t i, uint32_t count)
{
    if (window == WAVEFORM_WINDOW_RECTANGULAR)
        return 1.0;

    const double angle = TWO_PI * (double)i / (double)count;

    if (window == WAVEFORM_WINDOW_HANN)
        return 0.5 - 0.5 * cos(angle);

    return 0.42 - 0.5 * cos(angle) + 0.08 * cos(2.0 * angle);
}

/* In-place radix-2 decimation-in-time complex FFT. */
static void fft(
    double *real, double *imag, uint32_t size)
{
    /* Bit reversal permutation. */
    for (uint32_t i = 1, j = 0; i < size; ++i) {
        uint32_t bit = size >> 1;

        while (j & bit) {
            j ^= bit;
            bit >>= 1;
        }
        j ^= bit;

        if (i < j) {
            double tmp = real[i];
            real[i] = real[j];
            real[j] = tmp;

            tmp = imag[i];
            imag[i] = imag[j];
            imag[j] = tmp;
        }
    }

    /* Butterfly stages. Generate one twiddle per stage, then advance it
     * by complex multiplication rather than calling sin/cos per bin.
     */
    for (uint32_t length = 2; length <= size; length *= 2) {
        const uint32_t half = length / 2;
        const double angle = -TWO_PI / (double)length;
        const double step_real = cos(angle);
        const double step_imag = sin(angle);

        double wr = 1.0;
        double wi = 0.0;

        for (uint32_t j = 0; j < half; ++j) {
            for (uint32_t i = j; i < size; i += length) {
                const uint32_t k = i + half;
                const double tr = wr * real[k] - wi * imag[k];
                const double ti = wr * imag[k] + wi * real[k];

                real[k] = real[i] - tr;
                imag[k] = imag[i] - ti;
                real[i] += tr;
                imag[i] += ti;
            }

            const double next_wr = wr * step_real - wi * step_imag;
            wi = wr * step_imag + wi * step_real;
            wr = next_wr;
        }
    }
}

bool waveform_spectrum_compute(
    const float *samples,
    uint32_t sample_count,
    double sample_interval_s,
    waveform_window_t window,
    bool remove_dc,
    waveform_spectrum_workspace_t *workspace,
    waveform_spectrum_t *result)
{
    if (!samples || !workspace || !result ||
        sample_count < WAVEFORM_SPECTRUM_MIN_SAMPLES ||
        sample_count > WAVEFORM_MAX_SAMPLES ||
        (unsigned)window >= WAVEFORM_WINDOW_COUNT ||
        !isfinite(sample_interval_s) || sample_interval_s <= 0.0)
        return false;

    uint32_t size = 1;
    while (size < sample_count)
        size *= 2;

    const double rate = 1.0 / sample_interval_s;
    const double bin_width = rate / (double)size;
    const double duration = (double)sample_count * sample_interval_s;

    if (!isfinite(rate) || !isfinite(bin_width) || bin_width <= 0.0 ||
        !isfinite(duration) || duration <= 0.0)
        return false;

    /* Store weights temporarily in the imaginary array so that DC
     * removal and amplitude normalization use exactly the same window.
     */
    double weight_sum = 0.0;
    double weighted_sum = 0.0;

    for (uint32_t i = 0; i < sample_count; ++i) {
        if (!isfinite(samples[i]))
            return false;

        const double weight = window_weight(window, i, sample_count);
        workspace->imag[i] = weight;
        weight_sum += weight;
        weighted_sum += weight * samples[i];
    }

    if (!isfinite(weight_sum) || weight_sum <= 0.0)
        return false;

    const double mean = remove_dc ? weighted_sum / weight_sum : 0.0;
    for (uint32_t i = 0; i < sample_count; ++i) {
        workspace->real[i] = (samples[i] - mean) * workspace->imag[i];
        workspace->imag[i] = 0.0;
    }

    for (uint32_t i = sample_count; i < size; ++i) {
        workspace->real[i] = 0.0;
        workspace->imag[i] = 0.0;
    }

    fft(workspace->real, workspace->imag, size);

    /* A real signal has a conjugate-symmetric spectrum. Fold the
     * negative-frequency amplitude into the positive-frequency bins,
     * except DC and Nyquist, which have no distinct conjugate partner.
     */
    const uint32_t bins = size / 2 + 1;

    *result = (waveform_spectrum_t){0};
    result->sample_count = sample_count;
    result->fft_size = size;
    result->bin_count = bins;
    result->bin_width_hz = bin_width;
    result->record_duration_s = duration;

    for (uint32_t k = 0; k < bins; ++k) {
        const double factor = (k == 0 || k == size / 2) ? 1.0 : 2.0;
        result->amplitude_v[k] =
            factor * hypot(workspace->real[k], workspace->imag[k]) / weight_sum;
    }

    return true;
}

bool waveform_spectrum_compute_channel(
    const waveform_data_t *data,
    unsigned channel,
    waveform_window_t window,
    bool remove_dc,
    waveform_spectrum_workspace_t *workspace,
    waveform_spectrum_t *result)
{
    if (!data || channel >= WAVEFORM_MAX_CHANNELS ||
        !data->channels[channel].valid)
        return false;

    return waveform_spectrum_compute(
        data->channels[channel].samples, data->sample_count,
        data->sample_interval_s, window, remove_dc, workspace, result);
}
