#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "waveform_measurements.h"

#define CHECK(expr) do {                              \
    if (!(expr)) {                                    \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n",   \
                __FILE__, __LINE__, #expr);             \
        exit(EXIT_FAILURE);                             \
    }                                                  \
} while (0)

#define CLOSE(a, b, tolerance) \
    CHECK(fabs((a) - (b)) <= (tolerance))


static void test_dc(void)
{
    waveform_data_t data;
    waveform_data_init(&data);
    data.channels[0].valid = true;
    data.sample_count = 16;

    static const float levels[] = {0.0f, 2.5f, -3.25f};

    for (unsigned k = 0; k < sizeof(levels) / sizeof(levels[0]); k++) {

        double level = levels[k];

        for (uint32_t i = 0; i < data.sample_count; i++)
            data.channels[0].samples[i] = levels[k];

        waveform_voltage_measurements_t result;

        CHECK(waveform_measure_voltage(&data, 0, &result));
        CHECK(result.sample_count == 16);
        CHECK(result.minimum == level);
        CHECK(result.maximum == level);
        CHECK(result.mean == level);
        CHECK(result.peak_to_peak == 0.0);
        CHECK(result.rms == fabs(level));
        CHECK(result.ac_rms == 0.0);
    }

    puts("test_dc: PASS");
}


static void test_one_sample(void)
{
    waveform_data_t data;
    waveform_data_init(&data);

    data.channels[3].valid = true;
    data.channels[3].samples[0] = -2.0f;
    data.sample_count = 1;

    waveform_voltage_measurements_t result;

    CHECK(waveform_measure_voltage(&data, 3, &result));
    CHECK(result.sample_count == 1);
    CHECK(result.minimum == -2.0);
    CHECK(result.maximum == -2.0);
    CHECK(result.mean == -2.0);
    CHECK(result.peak_to_peak == 0.0);
    CHECK(result.rms == 2.0);
    CHECK(result.ac_rms == 0.0);

    puts("test_one_sample: PASS");
}


static void test_square_wave(void)
{
    waveform_data_t data;
    waveform_data_init(&data);

    data.channels[0].valid = true;
    data.sample_count = 4;

    /* 0 V for 25%, 4 V for 75%. */
    data.channels[0].samples[0] = 0.0f;

    for (unsigned i = 1; i < 4; i++)
        data.channels[0].samples[i] = 4.0f;

    waveform_voltage_measurements_t result;

    CHECK(waveform_measure_voltage(&data, 0, &result));
    CHECK(result.minimum == 0.0);
    CHECK(result.maximum == 4.0);
    CLOSE(result.mean, 3.0, 1e-12);
    CHECK(result.peak_to_peak == 4.0);
    CLOSE(result.rms, sqrt(12.0), 1e-12);
    CLOSE(result.ac_rms, sqrt(3.0), 1e-12);

    puts("test_square_wave: PASS");
}


static void test_sine_wave(void)
{
    waveform_data_t data;
    waveform_data_init(&data);
    data.channels[1].valid = true;
    data.sample_count = WAVEFORM_MAX_SAMPLES;

    const double pi = acos(-1.0);

    /* Coherent sampling: exactly one complete cycle, amplitude 2 V,
     * DC offset 1 V, and both extrema fall on samples.
     */
    for (uint32_t i = 0; i < data.sample_count; i++)
        data.channels[1].samples[i] =
            (float)(1.0 + 2.0 * sin(2.0 * pi * i / data.sample_count));

    waveform_voltage_measurements_t result;

    CHECK(waveform_measure_voltage(&data, 1, &result));
    CHECK(result.sample_count == WAVEFORM_MAX_SAMPLES);
    CHECK(result.minimum == -1.0);
    CHECK(result.maximum == 3.0);
    CHECK(result.peak_to_peak == 4.0);
    CLOSE(result.mean, 1.0, 1e-7);
    CLOSE(result.rms, sqrt(3.0), 1e-7);
    CLOSE(result.ac_rms, sqrt(2.0), 1e-7);

    puts("test_sine_wave: PASS");
}


static void test_large_dc_offset(void)
{
    waveform_data_t data;
    waveform_data_init(&data);
    data.channels[0].valid = true;
    data.sample_count = WAVEFORM_MAX_SAMPLES;

    for (uint32_t i = 0; i < data.sample_count; i++)
        data.channels[0].samples[i] =
            (i % 2 == 0) ? 999999.0f : 1000001.0f;

    waveform_voltage_measurements_t result;

    CHECK(waveform_measure_voltage(&data, 0, &result));
    CLOSE(result.mean, 1000000.0, 1e-8);
    CHECK(result.peak_to_peak == 2.0);
    CLOSE(result.ac_rms, 1.0, 1e-8);

    puts("test_large_dc_offset: PASS");
}


static void test_float_range(void)
{
    waveform_data_t data;
    waveform_data_init(&data);
    data.channels[0].valid = true;
    data.sample_count = 2;
    data.channels[0].samples[0] = FLT_MAX;
    data.channels[0].samples[1] = -FLT_MAX;

    waveform_voltage_measurements_t result;

    CHECK(waveform_measure_voltage(&data, 0, &result));
    CHECK(result.minimum == -(double)FLT_MAX);
    CHECK(result.maximum == (double)FLT_MAX);
    CHECK(result.peak_to_peak == 2.0 * (double)FLT_MAX);
    CHECK(result.mean == 0.0);
    CLOSE(result.rms / FLT_MAX, 1.0, 1e-12);
    CLOSE(result.ac_rms / FLT_MAX, 1.0, 1e-12);

    puts("test_float_range: PASS");
}


static void test_channels_and_sample_count(void)
{
    waveform_data_t data;
    waveform_data_init(&data);

    data.sample_count = 3;
    data.sample_interval_s = NAN; /* Not needed for voltage statistics. */

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ch++) {

        data.channels[ch].valid = true;

        for (uint32_t i = 0; i < data.sample_count; i++)
            data.channels[ch].samples[i] = (float)(ch * 10 + i);

        /* Data beyond sample_count must never be read. */
        data.channels[ch].samples[3] = NAN;
    }

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ch++) {

        waveform_voltage_measurements_t result;

        CHECK(waveform_measure_voltage(&data, ch, &result));
        CHECK(result.sample_count == 3);
        CHECK(result.minimum == ch * 10);
        CHECK(result.maximum == ch * 10 + 2);
        CHECK(result.mean == ch * 10 + 1);
        CHECK(result.peak_to_peak == 2.0);
        CLOSE(result.ac_rms, sqrt(2.0 / 3.0), 1e-12);
    }

    puts("test_channels_and_sample_count: PASS");
}


static void test_invalid_parameters(void)
{
    waveform_data_t data;
    waveform_data_init(&data);

    waveform_voltage_measurements_t result;
    unsigned char original[sizeof(result)];

    memset(&result, 0xA5, sizeof(result));
    memcpy(original, &result, sizeof(result));

    CHECK(!waveform_measure_voltage(NULL, 0, &result));
    CHECK(!waveform_measure_voltage(&data, 0, NULL));
    CHECK(!waveform_measure_voltage(&data, WAVEFORM_MAX_CHANNELS, &result));

    data.channels[0].valid = true;

    CHECK(!waveform_measure_voltage(&data, 0, &result)); /* Empty */

    data.sample_count = WAVEFORM_MAX_SAMPLES + 1u;
    CHECK(!waveform_measure_voltage(&data, 0, &result));

    data.sample_count = 2;
    CHECK(!waveform_measure_voltage(&data, 1, &result)); /* Invalid channel */

    data.channels[0].samples[0] = NAN;
    CHECK(!waveform_measure_voltage(&data, 0, &result));
    data.channels[0].samples[0] = 0.0f;
    data.channels[0].samples[1] = INFINITY;
    CHECK(!waveform_measure_voltage(&data, 0, &result));
    data.channels[0].samples[1] = -INFINITY;
    CHECK(!waveform_measure_voltage(&data, 0, &result));

    CHECK(memcmp(&result, original, sizeof(result)) == 0);

    puts("test_invalid_parameters: PASS");
}


static void repeat_pattern(
    waveform_data_t *data,
    unsigned channel,
    const float *pattern,
    unsigned length,
    unsigned repeats)
{
    waveform_data_init(data);
    CHECK(length * repeats <= WAVEFORM_MAX_SAMPLES);
    data->channels[channel].valid = true;
    data->sample_count = length * repeats;
    data->sample_interval_s = 1e-6;

    for (uint32_t i = 0; i < data->sample_count; i++)
        data->channels[channel].samples[i] = pattern[i % length];
}


static void test_timing_pwm(void)
{
    waveform_data_t data;
    static const float pwm[] = {0, 0, 0, 0, 0, 0, 4, 4};

    repeat_pattern(&data, 0, pwm, 8, 10);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.cycle_count == 9);
    CHECK(result.positive_pulse_count == 9);
    CHECK(result.negative_pulse_count == 9);
    CLOSE(result.period_s, 8e-6, 1e-15);
    CLOSE(result.frequency_hz, 125000.0, 1e-8);
    CLOSE(result.positive_width_s, 2e-6, 1e-15);
    CLOSE(result.negative_width_s, 6e-6, 1e-15);
    CLOSE(result.duty_cycle_percent, 25.0, 1e-10);
    CLOSE(result.threshold, 2.0, 1e-12);

    /* Invert the signal: the first complete period is falling-to-falling. */
    for (uint32_t i = 0; i < data.sample_count; i++)
        data.channels[0].samples[i] = 4.0f - data.channels[0].samples[i];

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.cycle_count == 9);
    CLOSE(result.period_s, 8e-6, 1e-15);
    CLOSE(result.positive_width_s, 6e-6, 1e-15);
    CLOSE(result.negative_width_s, 2e-6, 1e-15);
    CLOSE(result.duty_cycle_percent, 75.0, 1e-10);

    puts("test_timing_pwm: PASS");
}


static void test_timing_interpolation(void)
{
    waveform_data_t data;
    static const float pulse[] = {0, 0, 1, 4, 4, 3, 0, 0};

    repeat_pattern(&data, 2, pulse, 8, 8);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 2, 0.0, &result));
    CLOSE(result.period_s, 8e-6, 1e-15);
    CLOSE(result.positive_width_s, 3e-6, 1e-15);
    CLOSE(result.negative_width_s, 5e-6, 1e-15);
    CLOSE(result.duty_cycle_percent, 37.5, 1e-10);

    /* Move falling crossing from index 5 + 1/3 to index 5 + 1/2.
     * Rising crossing remains at index 2 + 1/3. */
    for (uint32_t i = 5; i < data.sample_count; i += 8)
        data.channels[2].samples[i] = 4.0f;

    CHECK(waveform_measure_timing(&data, 2, 0.0, &result));
    CLOSE(result.positive_width_s, (3.0 + 1.0 / 6.0) * 1e-6, 1e-15);
    CLOSE(result.negative_width_s, (5.0 - 1.0 / 6.0) * 1e-6, 1e-15);

    puts("test_timing_interpolation: PASS");
}


static void test_timing_sine(void)
{
    waveform_data_t data;
    waveform_data_init(&data);
    data.channels[1].valid = true;
    data.sample_count = WAVEFORM_MAX_SAMPLES;
    data.sample_interval_s = 2e-6;

    const double pi = acos(-1.0);
    const double period = 37.25;

    for (uint32_t i = 0; i < data.sample_count; i++)
        data.channels[1].samples[i] =
            (float)(3.0 + 2.0 * sin(2.0 * pi * (i + 0.37) / period));

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 1, 0.0, &result));
    CHECK(result.cycle_count > 100);
    CLOSE(result.period_s / data.sample_interval_s, period, 1e-4);
    CLOSE(result.frequency_hz, 1.0 / (period * 2e-6), 0.1);
    CLOSE(result.duty_cycle_percent, 50.0, 0.01);
    CLOSE(result.positive_width_s / 2e-6, period / 2, 1e-3);
    CLOSE(result.negative_width_s / 2e-6, period / 2, 1e-3);

    puts("test_timing_sine: PASS");
}


static void test_timing_hysteresis(void)
{
    waveform_data_t data;
    static const float noisy[] = {
        0, 0, 4, 5.2f, 4.8f, 5.2f, 6, 10,
        4.8f, 5.2f, 10, 5, 0, 0
    };

    repeat_pattern(&data, 0, noisy, 14, 10);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.cycle_count == 9);
    CHECK(result.positive_pulse_count == 10);
    CHECK(result.negative_pulse_count == 9);
    CLOSE(result.hysteresis_low, 3.0, 1e-12);
    CLOSE(result.hysteresis_high, 7.0, 1e-12);
    CLOSE(result.period_s, 14e-6, 1e-15);
    CLOSE(result.positive_width_s, 6.5e-6, 1e-12);
    CLOSE(result.negative_width_s, 7.5e-6, 1e-12);
    CLOSE(result.duty_cycle_percent, 100.0 * 6.5 / 14.0, 1e-6);

    puts("test_timing_hysteresis: PASS");
}


static void test_timing_front_ringing(void)
{
    waveform_data_t data;

    /* Ringing creates multiple crossings of the original 45%-55%
     * hysteresis band on both fronts. The wider band accepts one
     * genuine rising and falling edge per complete cycle.
     */
    static const float noisy[] = {
        0, 0, 4, 6, 4, 6, 8, 10, 6,
        4, 6, 10, 6, 4, 6, 4, 2, 0
    };

    repeat_pattern(&data, 0, noisy, 18, 10);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.cycle_count == 9);
    CHECK(result.positive_pulse_count == 10);
    CHECK(result.negative_pulse_count == 9);
    CLOSE(result.period_s, 18e-6, 1e-15);
    CLOSE(result.frequency_hz, 1.0 / 18e-6, 1e-8);
    CLOSE(result.positive_width_s, 10e-6, 1e-15);
    CLOSE(result.negative_width_s, 8e-6, 1e-15);
    CLOSE(result.duty_cycle_percent, 100.0 * 10.0 / 18.0, 1e-10);

    puts("test_timing_front_ringing: PASS");
}


static void test_timing_partial_pulse(void)
{
    waveform_data_t data;
    static const float pulse[] = {0, 0, 4, 4, 0, 0};

    repeat_pattern(&data, 0, pulse, 6, 1);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 0, 0, &result));
    CHECK(result.cycle_count == 0);
    CHECK(result.period_s == 0.0);
    CHECK(result.frequency_hz == 0.0);
    CHECK(result.duty_cycle_percent == 0.0);
    CHECK(result.positive_pulse_count == 1);
    CHECK(result.negative_pulse_count == 0);
    CLOSE(result.positive_width_s, 2e-6, 1e-15);
    CHECK(result.negative_width_s == 0.0);

    /* An incomplete pulse ending at the frame boundary. */
    data.sample_count = 4;
    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.cycle_count == 0);
    CHECK(result.positive_pulse_count == 0);
    CHECK(result.negative_pulse_count == 0);

    /* First observed sample is at midpoint, not a stable low/high. */
    static const float starts_mid[] = {2, 4, 4, 0, 0, 4, 4};
    repeat_pattern(&data, 0, starts_mid, 7, 1);
    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.cycle_count == 0);
    CHECK(result.positive_pulse_count == 0);
    CHECK(result.negative_pulse_count == 1);
    CLOSE(result.negative_width_s, 2e-6, 1e-15);

    puts("test_timing_partial_pulse: PASS");
}


static void test_timing_noise_floor(void)
{
    waveform_data_t data;
    static const float noise[] = {0.0f, 0.001f};
    repeat_pattern(&data, 0, noise, 2, 32);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 0, 0.002, &result));
    CHECK(result.cycle_count == 0);
    CHECK(result.positive_pulse_count == 0);
    CHECK(result.negative_pulse_count == 0);

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.cycle_count > 0);

    for (uint32_t i = 0; i < data.sample_count; i++)
        data.channels[0].samples[i] = -2.0f;

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.cycle_count == 0);
    CHECK(result.positive_pulse_count == 0);
    CHECK(result.negative_pulse_count == 0);
    CHECK(result.threshold == -2.0);

    puts("test_timing_noise_floor: PASS");
}


static void test_timing_invalid_input(void)
{
    waveform_data_t data;
    static const float pwm[] = {0, 0, 4, 4};

    repeat_pattern(&data, 0, pwm, 4, 8);

    waveform_timing_measurements_t result;
    unsigned char original[sizeof(result)];

    memset(&result, 0xA5, sizeof(result));
    memcpy(original, &result, sizeof(result));

    CHECK(!waveform_measure_timing(NULL, 0, 0, &result));
    CHECK(!waveform_measure_timing(&data, 0, 0, NULL));
    CHECK(!waveform_measure_timing(&data, WAVEFORM_MAX_CHANNELS, 0, &result));
    CHECK(!waveform_measure_timing(&data, 1, 0, &result));
    CHECK(!waveform_measure_timing(&data, 0, -1.0, &result));
    CHECK(!waveform_measure_timing(&data, 0, NAN, &result));
    CHECK(!waveform_measure_timing(&data, 0, INFINITY, &result));

    static const double invalid_dt[] = {0.0, -1.0, NAN, INFINITY,
                                          DBL_MAX, DBL_TRUE_MIN};

    for (unsigned i = 0; i < sizeof(invalid_dt) / sizeof(invalid_dt[0]); i++) {

        data.sample_interval_s = invalid_dt[i];
        CHECK(!waveform_measure_timing(&data, 0, 0, &result));
    }

    data.sample_interval_s = 1e-6;
    data.channels[0].samples[3] = NAN;
    CHECK(!waveform_measure_timing(&data, 0, 0, &result));
    data.channels[0].samples[3] = 0;
    data.sample_count = WAVEFORM_MAX_SAMPLES + 1u;
    CHECK(!waveform_measure_timing(&data, 0, 0, &result));
    data.sample_count = 0;
    CHECK(!waveform_measure_timing(&data, 0, 0, &result));

    CHECK(memcmp(&result, original, sizeof(result)) == 0);

    puts("test_timing_invalid_input: PASS");
}


static void test_transition_trapezoid(void)
{
    waveform_data_t data;
    static const float trapezoid[] = {
        0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10,
        10, 10, 8, 6, 4, 2, 0, 0
    };

    repeat_pattern(&data, 0, trapezoid, 20, 10);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.rise_count == 10);
    CHECK(result.fall_count == 10);
    CLOSE(result.rise_time_s, 8e-6, 1e-15);
    CLOSE(result.fall_time_s, 4e-6, 1e-15);
    CLOSE(result.transition_low, 1.0, 1e-12);
    CLOSE(result.transition_high, 9.0, 1e-12);

    /* Inversion swaps rise and fall times, with a negative offset. */
    for (uint32_t i = 0; i < data.sample_count; i++)
        data.channels[0].samples[i] = -5.0f - data.channels[0].samples[i];

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.rise_count == 10);
    CHECK(result.fall_count == 10);
    CLOSE(result.rise_time_s, 4e-6, 1e-15);
    CLOSE(result.fall_time_s, 8e-6, 1e-15);
    CLOSE(result.transition_low, -14.0, 1e-12);
    CLOSE(result.transition_high, -6.0, 1e-12);

    puts("test_transition_trapezoid: PASS");
}


static void test_transition_single_sample_step(void)
{
    waveform_data_t data;
    static const float pulse[] = {0, 0, 10, 10, 0, 0};
    repeat_pattern(&data, 1, pulse, 6, 4);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 1, 0.0, &result));
    CHECK(result.rise_count == 4 && result.fall_count == 4);
    CLOSE(result.rise_time_s, 0.8e-6, 1e-15);
    CLOSE(result.fall_time_s, 0.8e-6, 1e-15);

    puts("test_transition_single_sample_step: PASS");
}


static void test_transition_partial(void)
{
    waveform_data_t data;

    /* Starts and ends inside the span. The only full transition is
     * falling, from 90% to 10%. */
    static const float partial[] = {5, 10, 10, 0, 0, 5};
    repeat_pattern(&data, 0, partial, 6, 1);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.rise_count == 0);
    CHECK(result.rise_time_s == 0.0);
    CHECK(result.fall_count == 1);
    CLOSE(result.fall_time_s, 0.8e-6, 1e-15);
    CHECK(result.cycle_count == 0);

    /* A single full ramp is enough for rise time; no full cycle. */
    static const float ramp[] = {0, 2, 4, 6, 8, 10};
    repeat_pattern(&data, 0, ramp, 6, 1);

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.rise_count == 1);
    CLOSE(result.rise_time_s, 4e-6, 1e-15);
    CHECK(result.fall_count == 0 && result.fall_time_s == 0.0);
    CHECK(result.cycle_count == 0);

    puts("test_transition_partial: PASS");
}


static void test_transition_aborted(void)
{
    waveform_data_t data;
    static const float noisy[] = {
        0, 0, 2, 0, 0, 2, 6, 10,
        10, 8, 10, 10, 8, 4, 0, 0
    };

    repeat_pattern(&data, 0, noisy, 16, 8);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.rise_count == 8);
    CHECK(result.fall_count == 8);
    CLOSE(result.rise_time_s, 2.25e-6, 1e-15);
    CLOSE(result.fall_time_s, 2.25e-6, 1e-15);

    /* A low amplitude pulse crosses the midpoint, but does not
     * reach the 70% confirmation level or complete a 10%-90%
     * transition. It must not create a false timing pulse. */
    static const float mixed[] = {0, 0, 6, 6, 0, 0, 10, 10, 0, 0};
    repeat_pattern(&data, 0, mixed, 10, 5);
    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.rise_count == 5);
    CHECK(result.fall_count == 5);
    CLOSE(result.rise_time_s, 0.8e-6, 1e-15);
    CLOSE(result.fall_time_s, 0.8e-6, 1e-15);
    CHECK(result.positive_pulse_count == 5);

    puts("test_transition_aborted: PASS");
}


static void test_transition_threshold_plateau(void)
{
    waveform_data_t data;
    static const float plateau[] = {
        0, 1, 1, 5, 9, 9, 10, 9, 9, 5, 1, 1, 0
    };

    repeat_pattern(&data, 0, plateau, 13, 5);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.rise_count == 5);
    CHECK(result.fall_count == 5);
    CLOSE(result.rise_time_s, 3e-6, 1e-15);
    CLOSE(result.fall_time_s, 3e-6, 1e-15);

    puts("test_transition_threshold_plateau: PASS");
}


static void test_transition_unavailable(void)
{
    waveform_data_t data;
    static const float noise[] = {0.0f, 0.001f};
    repeat_pattern(&data, 0, noise, 2, 10);

    waveform_timing_measurements_t result;

    CHECK(waveform_measure_timing(&data, 0, 0.002, &result));
    CHECK(result.rise_count == 0 && result.fall_count == 0);
    CHECK(result.rise_time_s == 0.0 && result.fall_time_s == 0.0);

    for (uint32_t i = 0; i < data.sample_count; i++)
        data.channels[0].samples[i] = 1.0f;

    CHECK(waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(result.rise_count == 0 && result.fall_count == 0);
    CHECK(result.rise_time_s == 0.0 && result.fall_time_s == 0.0);

    /* Invalid conversion to seconds, even when only a ramp is present. */
    static const float ramp[] = {0, 2, 4, 6, 8, 10};
    repeat_pattern(&data, 0, ramp, 6, 1);
    data.sample_interval_s = DBL_MAX;
    unsigned char original[sizeof(result)];
    memcpy(original, &result, sizeof(result));

    CHECK(!waveform_measure_timing(&data, 0, 0.0, &result));
    CHECK(memcmp(original, &result, sizeof(result)) == 0);

    puts("test_transition_unavailable: PASS");
}


static void test_probe_attenuation(void)
{
    waveform_display_t display;
    waveform_display_init(&display);

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ch++)
        CHECK(waveform_channel_probe_factor(&display.channels[ch]) == 1);

    CHECK(waveform_probe_factor_valid(1));
    CHECK(waveform_probe_factor_valid(10));
    CHECK(waveform_probe_factor_valid(100));
    CHECK(!waveform_probe_factor_valid(0));
    CHECK(!waveform_probe_factor_valid(5));
    CHECK(!waveform_probe_factor_valid(1000));
    CHECK(waveform_channel_probe_factor(NULL) == 1);

    waveform_channel_display_t *channel = &display.channels[0];
    channel->volts_per_div = 0.1;

    waveform_data_t data;
    static const float square[] = {0, 0, 0.25f, 0.25f};
    repeat_pattern(&data, 0, square, 4, 8);

    waveform_voltage_measurements_t voltage;
    waveform_timing_measurements_t before, after;
    CHECK(waveform_measure_voltage(&data, 0, &voltage));
    CHECK(waveform_measure_timing(&data, 0, 0.01, &before));

    const unsigned factors[] = {1, 10, 100};

    for (unsigned i = 0; i < sizeof(factors) / sizeof(factors[0]); i++) {

        unsigned factor = factors[i];
        channel->probe_factor = factor;

        CHECK(waveform_channel_probe_factor(channel) == factor);
        CLOSE(waveform_probe_voltage(channel, channel->volts_per_div),
              0.1 * factor, 1e-12);
        CLOSE(waveform_probe_voltage(channel, voltage.mean),
              0.125 * factor, 1e-12);
        CLOSE(waveform_probe_voltage(channel, voltage.peak_to_peak),
              0.25 * factor, 1e-12);
        CLOSE(waveform_probe_voltage(channel, -0.125),
              -0.125 * factor, 1e-12);

        /* A physical position is unchanged if both axis scale and
         * voltage are expressed in probe-tip units. */
        CLOSE(waveform_probe_voltage(channel, 0.25) /
              waveform_probe_voltage(channel, channel->volts_per_div),
              0.25 / 0.1, 1e-12);

        CHECK(waveform_measure_timing(&data, 0, 0.01, &after));
        CHECK(after.period_s == before.period_s);
        CHECK(after.frequency_hz == before.frequency_hz);
        CHECK(after.duty_cycle_percent == before.duty_cycle_percent);

        CHECK(channel->volts_per_div == 0.1);
        CHECK(data.channels[0].samples[2] == 0.25f);
        CHECK(waveform_channel_probe_factor(&display.channels[1]) == 1);
    }

    channel->probe_factor = 0;
    CHECK(waveform_channel_probe_factor(channel) == 1);
    CHECK(waveform_probe_voltage(channel, 0.25) == 0.25);
    channel->probe_factor = 5;
    CHECK(waveform_channel_probe_factor(channel) == 1);

    puts("test_probe_attenuation: PASS");
}


int main(void)
{
    test_dc();
    test_one_sample();
    test_square_wave();
    test_sine_wave();
    test_large_dc_offset();
    test_float_range();
    test_channels_and_sample_count();
    test_invalid_parameters();

    test_timing_pwm();
    test_timing_interpolation();
    test_timing_sine();
    test_timing_hysteresis();
    test_timing_front_ringing();
    test_timing_partial_pulse();
    test_timing_noise_floor();
    test_timing_invalid_input();

    test_transition_trapezoid();
    test_transition_single_sample_step();
    test_transition_partial();
    test_transition_aborted();
    test_transition_threshold_plateau();
    test_transition_unavailable();

    test_probe_attenuation();

    puts("All waveform measurement tests passed");
    return EXIT_SUCCESS;
}
