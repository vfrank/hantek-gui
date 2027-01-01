#include "acquisition_capabilities.h"

#include <math.h>

static bool range_list_valid(const acquisition_range_list_t *ranges)
{
    if (!ranges || !ranges->values || ranges->count == 0)
        return false;

    for (size_t i = 0; i < ranges->count; ++i) {
        double value = ranges->values[i];
        if (!isfinite(value) || value <= 0.0 ||
            (i != 0 && value <= ranges->values[i - 1]))
            return false;
    }
    return true;
}

bool acquisition_capabilities_validate(const acquisition_capabilities_t *c)
{
    if (!c || c->channel_count == 0 ||
        c->channel_count > WAVEFORM_MAX_CHANNELS)
        return false;

    const unsigned coupling = ACQUISITION_CAP_COUPLING_DC |
                              ACQUISITION_CAP_COUPLING_AC;
    const unsigned slopes = ACQUISITION_CAP_SLOPE_RISING |
                            ACQUISITION_CAP_SLOPE_FALLING;
    const unsigned sweeps = ACQUISITION_CAP_SWEEP_AUTO |
                            ACQUISITION_CAP_SWEEP_NORMAL;

    return range_list_valid(&c->volts_per_div) &&
           range_list_valid(&c->seconds_per_div) &&
           !(c->coupling_mask & ~coupling) &&
           !(c->trigger_slope_mask & ~slopes) &&
           !(c->trigger_sweep_mask & ~sweeps);
}

bool acquisition_range_nearest(
    const acquisition_range_list_t *ranges, double value, size_t *index)
{
    if (!index || !isfinite(value) || value <= 0.0 ||
        !range_list_valid(ranges))
        return false;

    size_t best = 0;
    const double log_value = log(value);
    double best_error = fabs(log_value - log(ranges->values[0]));
    for (size_t i = 1; i < ranges->count; ++i) {
        double error = fabs(log_value - log(ranges->values[i]));
        if (error < best_error) {
            best = i;
            best_error = error;
        }
    }
    *index = best;
    return true;
}

bool acquisition_capabilities_constrain_config(
    const acquisition_capabilities_t *caps, acquisition_config_t *config)
{
    if (!config || !acquisition_capabilities_validate(caps))
        return false;

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch) {
        acquisition_channel_config_t *channel = &config->channels[ch];

        if (ch >= caps->channel_count) {
            channel->enabled = false;
            channel->bandwidth_limit = false;
            channel->coupling = ACQUISITION_COUPLING_DC;
            continue;
        }

        if (!caps->bandwidth_limit)
            channel->bandwidth_limit = false;

        const bool dc = (caps->coupling_mask & ACQUISITION_CAP_COUPLING_DC) != 0;
        const bool ac = (caps->coupling_mask & ACQUISITION_CAP_COUPLING_AC) != 0;
        if (!((channel->coupling == ACQUISITION_COUPLING_DC && dc) ||
              (channel->coupling == ACQUISITION_COUPLING_AC && ac)))
            channel->coupling = dc || !ac ? ACQUISITION_COUPLING_DC
                                         : ACQUISITION_COUPLING_AC;
    }

    acquisition_trigger_config_t *trigger = &config->trigger;
    if (!caps->trigger_source_selectable || trigger->source >= caps->channel_count)
        trigger->source = 0;

    if (!caps->trigger_level_adjustable) {
        trigger->level_volts = 0.0;
        trigger->level_raw = 128;
    }

    const bool rising = (caps->trigger_slope_mask & ACQUISITION_CAP_SLOPE_RISING) != 0;
    const bool falling = (caps->trigger_slope_mask & ACQUISITION_CAP_SLOPE_FALLING) != 0;
    if (!((trigger->slope == ACQUISITION_TRIGGER_RISING && rising) ||
          (trigger->slope == ACQUISITION_TRIGGER_FALLING && falling)))
        trigger->slope = rising || !falling ? ACQUISITION_TRIGGER_RISING
                                          : ACQUISITION_TRIGGER_FALLING;

    const bool auto_sweep = (caps->trigger_sweep_mask & ACQUISITION_CAP_SWEEP_AUTO) != 0;
    const bool normal = (caps->trigger_sweep_mask & ACQUISITION_CAP_SWEEP_NORMAL) != 0;
    if (!((trigger->sweep == ACQUISITION_TRIGGER_AUTO && auto_sweep) ||
          (trigger->sweep == ACQUISITION_TRIGGER_NORMAL && normal)))
        trigger->sweep = auto_sweep || !normal ? ACQUISITION_TRIGGER_AUTO
                                            : ACQUISITION_TRIGGER_NORMAL;

    return true;
}
