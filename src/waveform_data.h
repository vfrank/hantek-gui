#ifndef WAVEFORM_DATA_H
#define WAVEFORM_DATA_H

#include <stdbool.h>
#include <stdint.h>

#define WAVEFORM_MAX_CHANNELS 4
#define WAVEFORM_MAX_SAMPLES  4096

typedef struct {
    bool valid;

    float samples[WAVEFORM_MAX_SAMPLES];

} waveform_channel_t;


typedef struct {
    waveform_channel_t channels[
        WAVEFORM_MAX_CHANNELS];

    uint32_t sample_count;

    double sample_interval_s;

    bool triggered;
    uint32_t trigger_sample;

} waveform_data_t;


typedef struct {
    bool visible;

    double volts_per_div;
    double zero_position_div;

} waveform_channel_display_t;


typedef struct {
    waveform_channel_display_t channels[
        WAVEFORM_MAX_CHANNELS];

    double seconds_per_div;

    double horizontal_position_div;

} waveform_display_t;


void waveform_data_init(
    waveform_data_t *data);

void waveform_display_init(
    waveform_display_t *display);

#endif
