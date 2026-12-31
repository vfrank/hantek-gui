#include "waveform_data.h"

#include <string.h>


void waveform_data_init(
    waveform_data_t *data)
{
    if (!data)
        return;

    memset(data, 0, sizeof(*data));
}


void waveform_display_init(
    waveform_display_t *display)
{
    if (!display)
        return;

    memset(display, 0, sizeof(*display));

    display->seconds_per_div = 200e-6;

    display->horizontal_position_div = 5.0;

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        display->channels[ch].visible = false;

        display->channels[ch].volts_per_div = 1.0;

        display->channels[ch].zero_position_div = 0.0;
        display->channels[ch].probe_factor = 1;
    }

    display->channels[0].visible = true;
}


bool waveform_probe_factor_valid(unsigned factor)
{
    return factor == 1 || factor == 10 || factor == 100;
}


unsigned waveform_channel_probe_factor(
    const waveform_channel_display_t *channel)
{
    return channel && waveform_probe_factor_valid(channel->probe_factor)
        ? channel->probe_factor : 1;
}


double waveform_probe_voltage(
    const waveform_channel_display_t *channel,
    double input_voltage)
{
    return input_voltage * waveform_channel_probe_factor(channel);
}
