#ifndef WAVEFORM_SIMULATOR_H
#define WAVEFORM_SIMULATOR_H

#include "waveform_data.h"
#include "acquisition_config.h"

void waveform_simulator_generate(
    waveform_data_t *data);

void waveform_simulator_generate_phase(
    waveform_data_t *data,
    double phase_rad);

void waveform_simulator_generate_configured(
    waveform_data_t *data,
    const acquisition_config_t *config,
    double phase_rad);
#endif
