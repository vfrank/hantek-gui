#ifndef ACQUISITION_CONFIG_H
#define ACQUISITION_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

#include "waveform_data.h"


typedef enum {
    ACQUISITION_COUPLING_DC = 0,
    ACQUISITION_COUPLING_AC

} acquisition_coupling_t;


typedef enum {
    ACQUISITION_TRIGGER_RISING = 0,
    ACQUISITION_TRIGGER_FALLING

} acquisition_trigger_slope_t;


typedef enum {
    ACQUISITION_TRIGGER_AUTO = 0,
    ACQUISITION_TRIGGER_NORMAL

} acquisition_trigger_sweep_t;


typedef struct {
    bool enabled;

    double volts_per_div;
    double position_div;

    acquisition_coupling_t coupling;

    bool bandwidth_limit;

} acquisition_channel_config_t;


typedef struct {
    unsigned source;

    double level_volts;

    double horizontal_position_div;

    uint8_t level_raw;

    acquisition_trigger_slope_t slope;

    acquisition_trigger_sweep_t sweep;

} acquisition_trigger_config_t;


typedef struct {
    acquisition_channel_config_t
        channels[WAVEFORM_MAX_CHANNELS];

    double seconds_per_div;

    acquisition_trigger_config_t trigger;

} acquisition_config_t;


void acquisition_config_init(
    acquisition_config_t *config);

bool acquisition_config_validate(
    const acquisition_config_t *config);

#endif
