#ifndef SOURCE_SIMULATOR_H
#define SOURCE_SIMULATOR_H

#include <stdbool.h>

#include "acquisition_source.h"


typedef struct {

    bool opened;
    bool configured;

    acquisition_config_t config;

    double phase_rad;

} source_simulator_t;


void source_simulator_init(
    source_simulator_t *simulator);

acquisition_source_t source_simulator_get_source(
    source_simulator_t *simulator);

#endif
