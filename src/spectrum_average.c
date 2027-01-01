#include "spectrum_average.h"

#include <float.h>
#include <math.h>

bool spectrum_average_set_length(spectrum_average_t *average, unsigned length)
{
    if (!average || length > SPECTRUM_AVERAGE_MAX)
        return false;

    if (average->length != length) {
        average->length = length;
        spectrum_average_clear(average);
    }
    return true;
}

void spectrum_average_clear(spectrum_average_t *average)
{
    if (average) {
        /* Old entries cannot be read again until overwritten. */
        average->count = 0;
        average->next = 0;
    }
}

static bool same_grid(const spectrum_average_t *average,
    const waveform_spectrum_t *spectrum)
{
    return average->sample_count == spectrum->sample_count &&
        average->fft_size == spectrum->fft_size &&
        average->bin_count == spectrum->bin_count &&
        average->bin_width_hz == spectrum->bin_width_hz &&
        average->record_duration_s == spectrum->record_duration_s;
}

bool spectrum_average_push(spectrum_average_t *average,
    waveform_spectrum_t *spectrum)
{
    if (!average || !spectrum || average->length > SPECTRUM_AVERAGE_MAX ||
        average->count > average->length ||
        spectrum->sample_count < WAVEFORM_SPECTRUM_MIN_SAMPLES ||
        spectrum->sample_count > spectrum->fft_size ||
        spectrum->fft_size > WAVEFORM_MAX_SAMPLES ||
        (spectrum->fft_size & (spectrum->fft_size - 1u)) != 0 ||
        spectrum->bin_count != spectrum->fft_size / 2u + 1u ||
        !isfinite(spectrum->bin_width_hz) || spectrum->bin_width_hz <= 0.0 ||
        !isfinite(spectrum->record_duration_s) || spectrum->record_duration_s <= 0.0)
        return false;

    if (!average->length)
        return true;
    if (average->next >= average->length)
        return false;

    /* Bound powers so even 64 frames cannot overflow the sum. In
     * practice spectra originate from float samples, well below this. */
    const double limit = sqrt(DBL_MAX / SPECTRUM_AVERAGE_MAX);
    for (uint32_t k = 0; k < spectrum->bin_count; ++k) {
        const double a = spectrum->amplitude_v[k];
        if (!isfinite(a) || a < 0.0 || a >= limit)
            return false;
    }

    if (!same_grid(average, spectrum)) {
        spectrum_average_clear(average);
        average->sample_count = spectrum->sample_count;
        average->fft_size = spectrum->fft_size;
        average->bin_count = spectrum->bin_count;
        average->bin_width_hz = spectrum->bin_width_hz;
        average->record_duration_s = spectrum->record_duration_s;
    }

    double *slot = average->power[average->next];
    for (uint32_t k = 0; k < spectrum->bin_count; ++k) {
        const double a = spectrum->amplitude_v[k];
        slot[k] = a * a;
        spectrum->amplitude_v[k] = 0.0;
    }
    average->next = (average->next + 1u) % average->length;
    if (average->count < average->length)
        ++average->count;

    /* Re-sum the small, fixed history each update. This avoids
     * cancellation from subtracting a formerly large bin, and limits
     * accumulated roundoff over long-running sessions. */
    for (unsigned i = 0; i < average->count; ++i)
        for (uint32_t k = 0; k < spectrum->bin_count; ++k)
            spectrum->amplitude_v[k] += average->power[i][k];

    for (uint32_t k = 0; k < spectrum->bin_count; ++k)
        spectrum->amplitude_v[k] =
            sqrt(spectrum->amplitude_v[k] / average->count);

    return true;
}
