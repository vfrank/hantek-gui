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

    /* Connector volts per division, independent of probe attenuation. */
    double volts_per_div;
    double zero_position_div;

    /* Display-only multiplier: 1, 10 or 100. */
    unsigned probe_factor;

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

bool waveform_probe_factor_valid(unsigned factor);

/* Invalid or unspecified factors are interpreted as x1. */
unsigned waveform_channel_probe_factor(
    const waveform_channel_display_t *channel);

/* Convert a connector voltage to the voltage at the probe tip. */
double waveform_probe_voltage(
    const waveform_channel_display_t *channel,
    double input_voltage);

#endif
