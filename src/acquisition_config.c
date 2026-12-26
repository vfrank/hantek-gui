#include "acquisition_config.h"

#include <math.h>


void acquisition_config_init(
    acquisition_config_t *config)
{
    if (!config)
        return;

    *config = (acquisition_config_t){0};

    config->seconds_per_div = 200e-6;

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        config->channels[ch].enabled =
            false;

        config->channels[ch].volts_per_div =
            1.0;

        config->channels[ch].position_div =
            0.0;

        config->channels[ch].coupling =
            ACQUISITION_COUPLING_DC;

        config->channels[ch].bandwidth_limit =
            false;
    }

    config->channels[0].enabled = true;

    config->trigger.source = 0;

    config->trigger.level_volts = 0.0;
    config->trigger.level_raw = 128;

    config->trigger.horizontal_position_div = 5.0;

    config->trigger.slope =
       ACQUISITION_TRIGGER_RISING;

    config->trigger.sweep =
       ACQUISITION_TRIGGER_AUTO;
}


bool acquisition_config_validate(
    const acquisition_config_t *config)
{
    if (!config)
        return false;

    if (!isfinite(config->seconds_per_div) ||
        config->seconds_per_div <= 0.0)
        return false;

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        const acquisition_channel_config_t *c =
            &config->channels[ch];

        if (!isfinite(c->volts_per_div) ||
            c->volts_per_div <= 0.0)
            return false;

        if (!isfinite(c->position_div) ||
            c->position_div < -4.0 ||
            c->position_div > 4.0)
            return false;

        if (c->coupling != ACQUISITION_COUPLING_DC &&
            c->coupling != ACQUISITION_COUPLING_AC)
            return false;
    }

    const acquisition_trigger_config_t *t =
        &config->trigger;

    if (t->source >= WAVEFORM_MAX_CHANNELS)
        return false;

    if (!isfinite(t->level_volts))
        return false;

    if (!isfinite(t->horizontal_position_div) ||
        t->horizontal_position_div < 0.0 ||
        t->horizontal_position_div > 10.0)
        return false;

    if (t->slope != ACQUISITION_TRIGGER_RISING &&
        t->slope != ACQUISITION_TRIGGER_FALLING)
        return false;

    if (t->sweep != ACQUISITION_TRIGGER_AUTO &&
        t->sweep != ACQUISITION_TRIGGER_NORMAL)
        return false;

    return true;
}
