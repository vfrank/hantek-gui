#include "waveform_simulator.h"

#include <math.h>

#define TWO_PI 6.28318530717958647692
#define SIGNAL_FREQUENCY 1000.0


void waveform_simulator_generate_phase(
    waveform_data_t *data,
    double phase_rad)
{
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
            ((double)i -
             (double)data->trigger_sample) *
            data->sample_interval_s;

        double phase =
            TWO_PI * SIGNAL_FREQUENCY * t +
            phase_rad;

        double signal = sin(phase);

        data->channels[0].samples[i] =
            (float)(1.1 * signal);

        data->channels[1].samples[i] =
            signal >= 0.0 ? 0.5f : -0.5f;
    }
}

void waveform_simulator_generate_configured(
    waveform_data_t *data,
    const acquisition_config_t *config,
    double phase_rad)
{
    waveform_data_init(data);

    data->sample_count = WAVEFORM_MAX_SAMPLES;

    data->sample_interval_s =
        config->seconds_per_div / 250.0;

    data->triggered = true;

    data->trigger_sample =
        data->sample_count / 2;

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        data->channels[ch].valid =
            config->channels[ch].enabled;
    }

    for (uint32_t i = 0;
         i < data->sample_count;
         i++) {

        double t =
            ((double)i -
             (double)data->trigger_sample) *
            data->sample_interval_s;

        double phase =
            TWO_PI * SIGNAL_FREQUENCY * t +
            phase_rad;

        double signal = sin(phase);

        if (data->channels[0].valid) {

            data->channels[0].samples[i] =
                (float)(1.1 * signal);
        }

        if (data->channels[1].valid) {

            data->channels[1].samples[i] =
                signal >= 0.0 ? 0.5f : -0.5f;
        }

        if (data->channels[2].valid) {

            data->channels[2].samples[i] =
                (float)(0.8 * cos(phase));
        }

        if (data->channels[3].valid) {

            data->channels[3].samples[i] =
                (float)(0.6 * sin(phase * 2.0));
        }
    }
}

void waveform_simulator_generate(
    waveform_data_t *data)
{
    waveform_simulator_generate_phase(
        data, 0.0);
}
