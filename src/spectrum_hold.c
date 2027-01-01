#include "spectrum_hold.h"

#include <math.h>

void spectrum_hold_clear(spectrum_hold_t *hold)
{
    if (hold)
        hold->valid = false;
}

bool spectrum_hold_push(spectrum_hold_t *hold,
    const waveform_spectrum_t *spectrum)
{
    if (!hold || !spectrum ||
        spectrum->sample_count < WAVEFORM_SPECTRUM_MIN_SAMPLES ||
        spectrum->sample_count > spectrum->fft_size ||
        spectrum->fft_size > WAVEFORM_MAX_SAMPLES ||
        (spectrum->fft_size & (spectrum->fft_size - 1u)) != 0 ||
        spectrum->bin_count != spectrum->fft_size / 2u + 1u ||
        !isfinite(spectrum->bin_width_hz) || spectrum->bin_width_hz <= 0 ||
        !isfinite(spectrum->record_duration_s) || spectrum->record_duration_s <= 0)
        return false;

    for (uint32_t k = 0; k < spectrum->bin_count; ++k)
        if (!isfinite(spectrum->amplitude_v[k]) || spectrum->amplitude_v[k] < 0)
            return false;

    waveform_spectrum_t *stored = &hold->spectrum;
    if (!hold->valid || stored->sample_count != spectrum->sample_count ||
        stored->fft_size != spectrum->fft_size ||
        stored->bin_count != spectrum->bin_count ||
        stored->bin_width_hz != spectrum->bin_width_hz ||
        stored->record_duration_s != spectrum->record_duration_s) {
        *stored = *spectrum;
        hold->valid = true;
        return true;
    }

    for (uint32_t k = 0; k < spectrum->bin_count; ++k)
        stored->amplitude_v[k] = fmax(stored->amplitude_v[k],
            spectrum->amplitude_v[k]);

    return true;
}
