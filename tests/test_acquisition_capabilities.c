#include "acquisition_capabilities.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", \
                __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

/* Deliberately unrelated to the Hantek range tables. */
static const double vdiv[] = {0.025, 0.075, 0.3};
static const double timebase[] = {1e-6, 7e-6, 4e-3};

static const acquisition_capabilities_t example = {
    .channel_count = 2,
    .volts_per_div = {vdiv, sizeof(vdiv) / sizeof(vdiv[0])},
    .seconds_per_div = {timebase, sizeof(timebase) / sizeof(timebase[0])},
    .coupling_mask = ACQUISITION_CAP_COUPLING_DC,
    .trigger_slope_mask = ACQUISITION_CAP_SLOPE_RISING,
    .trigger_sweep_mask = ACQUISITION_CAP_SWEEP_NORMAL,
    .adc_bits = 12
};

static void test_validate(void)
{
    CHECK(acquisition_capabilities_validate(&example));
    CHECK(!acquisition_capabilities_validate(NULL));

    acquisition_capabilities_t c = example;
    c.channel_count = 0;
    CHECK(!acquisition_capabilities_validate(&c));
    c.channel_count = WAVEFORM_MAX_CHANNELS + 1;
    CHECK(!acquisition_capabilities_validate(&c));
    c = example;
    c.volts_per_div.values = NULL;
    CHECK(!acquisition_capabilities_validate(&c));
    c = example;
    c.seconds_per_div.count = 0;
    CHECK(!acquisition_capabilities_validate(&c));
    c = example;
    c.coupling_mask |= 1u << 20;
    CHECK(!acquisition_capabilities_validate(&c));
    c = example;
    c.trigger_slope_mask |= 1u << 20;
    CHECK(!acquisition_capabilities_validate(&c));
    c = example;
    c.trigger_sweep_mask |= 1u << 20;
    CHECK(!acquisition_capabilities_validate(&c));

    /* No selectable coupling/trigger modes and unknown ADC resolution
     * are valid for a simple acquisition backend. */
    c = example;
    c.coupling_mask = 0;
    c.trigger_slope_mask = 0;
    c.trigger_sweep_mask = 0;
    c.adc_bits = 0;
    CHECK(acquisition_capabilities_validate(&c));
    puts("test_validate: PASS");
}

static void test_invalid_ranges(void)
{
    const double invalid[][3] = {
        {0, 1, 2}, {-1, 1, 2}, {1, 1, 2}, {2, 1, 3},
        {1, NAN, 2}, {1, 2, INFINITY}
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        acquisition_capabilities_t c = example;
        c.volts_per_div = (acquisition_range_list_t){invalid[i], 3};
        CHECK(!acquisition_capabilities_validate(&c));
        size_t index = 77;
        CHECK(!acquisition_range_nearest(&c.volts_per_div, 1, &index));
        CHECK(index == 77);
        c = example;
        c.seconds_per_div = (acquisition_range_list_t){invalid[i], 3};
        CHECK(!acquisition_capabilities_validate(&c));
    }
    puts("test_invalid_ranges: PASS");
}

static void test_nearest(void)
{
    const double values[] = {1, 4, 16};
    const acquisition_range_list_t ranges = {values, 3};
    size_t index = 77;
    CHECK(acquisition_range_nearest(&ranges, 0.1, &index) && index == 0);
    CHECK(acquisition_range_nearest(&ranges, 1.9, &index) && index == 0);
    CHECK(acquisition_range_nearest(&ranges, 2.1, &index) && index == 1);
    CHECK(acquisition_range_nearest(&ranges, 4, &index) && index == 1);
    CHECK(acquisition_range_nearest(&ranges, 7.9, &index) && index == 1);
    CHECK(acquisition_range_nearest(&ranges, 8.1, &index) && index == 2);
    CHECK(acquisition_range_nearest(&ranges, DBL_MAX, &index) && index == 2);
    CHECK(acquisition_range_nearest(&ranges, DBL_MIN, &index) && index == 0);

    const acquisition_range_list_t single = {values, 1};
    CHECK(acquisition_range_nearest(&single, 16, &index) && index == 0);

    index = 77;
    CHECK(!acquisition_range_nearest(NULL, 1, &index));
    CHECK(!acquisition_range_nearest(&ranges, 1, NULL));
    CHECK(!acquisition_range_nearest(&ranges, 0, &index));
    CHECK(!acquisition_range_nearest(&ranges, -1, &index));
    CHECK(!acquisition_range_nearest(&ranges, NAN, &index));
    CHECK(!acquisition_range_nearest(&ranges, INFINITY, &index));
    CHECK(index == 77);
    puts("test_nearest: PASS");
}

static void test_constrain_config(void)
{
    acquisition_capabilities_t caps = example;
    acquisition_config_t config = {0};
    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch) {
        config.channels[ch].enabled = true;
        config.channels[ch].volts_per_div = .075;
        config.channels[ch].coupling = ACQUISITION_COUPLING_AC;
        config.channels[ch].bandwidth_limit = true;
    }
    config.seconds_per_div = 7e-6;
    config.trigger.source = 3;
    config.trigger.level_volts = .123;
    config.trigger.level_raw = 17;
    config.trigger.slope = ACQUISITION_TRIGGER_FALLING;
    config.trigger.sweep = ACQUISITION_TRIGGER_AUTO;
    config.trigger.horizontal_position_div = 7.5;

    CHECK(acquisition_capabilities_constrain_config(&caps, &config));
    CHECK(config.channels[0].enabled && config.channels[1].enabled);
    CHECK(!config.channels[2].enabled && !config.channels[3].enabled);
    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch) {
        CHECK(!config.channels[ch].bandwidth_limit);
        CHECK(config.channels[ch].coupling == ACQUISITION_COUPLING_DC);
        CHECK(config.channels[ch].volts_per_div == .075);
    }
    CHECK(config.trigger.source == 0);
    CHECK(config.trigger.level_volts == 0.0 && config.trigger.level_raw == 128);
    CHECK(config.trigger.slope == ACQUISITION_TRIGGER_RISING);
    CHECK(config.trigger.sweep == ACQUISITION_TRIGGER_NORMAL);
    CHECK(config.seconds_per_div == 7e-6);
    CHECK(config.trigger.horizontal_position_div == 7.5);

    /* Fixed/unsupported modes use neutral placeholders. */
    caps.coupling_mask = caps.trigger_slope_mask = caps.trigger_sweep_mask = 0;
    CHECK(acquisition_capabilities_constrain_config(&caps, &config));
    CHECK(config.trigger.slope == ACQUISITION_TRIGGER_RISING);
    CHECK(config.trigger.sweep == ACQUISITION_TRIGGER_AUTO);

    /* Supported settings are preserved; non-default-only modes are allowed. */
    caps.bandwidth_limit = true;
    caps.trigger_level_adjustable = caps.trigger_source_selectable = true;
    caps.coupling_mask = ACQUISITION_CAP_COUPLING_AC;
    caps.trigger_slope_mask = ACQUISITION_CAP_SLOPE_FALLING;
    caps.trigger_sweep_mask = ACQUISITION_CAP_SWEEP_NORMAL;
    config.channels[1].bandwidth_limit = true;
    config.trigger.source = 1;
    config.trigger.level_volts = .3;
    CHECK(acquisition_capabilities_constrain_config(&caps, &config));
    CHECK(config.channels[1].bandwidth_limit);
    CHECK(config.channels[1].coupling == ACQUISITION_COUPLING_AC);
    CHECK(config.channels[2].coupling == ACQUISITION_COUPLING_DC);
    CHECK(config.trigger.source == 1 && config.trigger.level_volts == .3);
    CHECK(config.trigger.slope == ACQUISITION_TRIGGER_FALLING);
    CHECK(config.trigger.sweep == ACQUISITION_TRIGGER_NORMAL);

    caps.channel_count = 0;
    CHECK(!acquisition_capabilities_constrain_config(&caps, &config));
    CHECK(config.trigger.source == 1 && config.trigger.level_volts == .3);
    CHECK(!acquisition_capabilities_constrain_config(NULL, &config));
    CHECK(!acquisition_capabilities_constrain_config(&example, NULL));
    puts("test_constrain_config: PASS");
}

int main(void)
{
    test_validate();
    test_invalid_ranges();
    test_nearest();
    test_constrain_config();
    return EXIT_SUCCESS;
}
