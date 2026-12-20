#include "waveform_simulator.h"

#include <math.h>

#define TWO_PI 6.28318530717958647692


void waveform_simulator_generate(
    waveform_data_t *data)
{
    if (!data)
        return;

    waveform_data_init(data);

    data->sample_count = WAVEFORM_MAX_SAMPLES;

    data->sample_interval_s = 800e-9;

    data->triggered = true;

    data->trigger_sample =
        data->sample_count / 2;

    data->channels[0].valid = true;
    data->channels[1].valid = true;

    for (uint32_t i = 0;
         i < data->sample_count;
         i++) {

        double t =
            ((double)i - data->trigger_sample) *
            data->sample_interval_s;

        double phase = TWO_PI * 1000.0 * t;

        /* CH1: 1 kHz sine, 2.2 Vpp. */

        data->channels[0].samples[i] =
            (float)(1.1 * sin(phase));

        /* CH2: 1 kHz square, 1 Vpp. */

        data->channels[1].samples[i] =
            sin(phase) >= 0.0 ? 0.5f : -0.5f;
    }
}
