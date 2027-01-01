#include "waveform_math.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)
#define CLOSE(x,y,tol) CHECK(fabs((x)-(y)) <= (tol))

static waveform_data_t data, original;
static waveform_display_t display;
static waveform_math_config_t config;
static waveform_math_result_t result;

static void setup(void)
{
    waveform_data_init(&data);
    waveform_display_init(&display);
    waveform_math_config_init(&config);
    config.enabled = true;
    display.channels[1].visible = true;
    data.sample_count = 4;
    data.sample_interval_s = 1e-6;
    data.channels[0].valid = true;
    data.channels[1].valid = true;
    for (unsigned i = 0; i < 4; ++i) {
        data.channels[0].samples[i] = (float)i - 1;
        data.channels[1].samples[i] = (float)i / 4;
    }
}

static waveform_math_status_t compute(void)
{
    return waveform_math_compute(&config, &data, &display, &result);
}

static void test_operations(void)
{
    setup();
    original = data;
    CHECK(compute() == WAVEFORM_MATH_READY);
    CHECK(result.sample_count == 4);
    CLOSE(result.samples[0], -1, 0);
    CLOSE(result.samples[3], 1.25, 0);
    config.operation = WAVEFORM_MATH_ADD;
    CHECK(compute() == WAVEFORM_MATH_READY);
    CLOSE(result.samples[3], 2.75, 0);
    config.operation = WAVEFORM_MATH_MULTIPLY;
    CHECK(compute() == WAVEFORM_MATH_READY);
    CLOSE(result.samples[3], 1.5, 0);
    CHECK(memcmp(&data, &original, sizeof(data)) == 0);
    puts("PASS: addition, subtraction, multiplication, immutable source");
}

static void test_probe_and_positions(void)
{
    setup();
    display.channels[0].probe_factor = 10;
    display.channels[1].probe_factor = 100;
    display.channels[0].zero_position_div = 3;
    display.channels[1].zero_position_div = -2;
    display.channels[0].volts_per_div = .01;
    display.channels[1].volts_per_div = 5;
    CHECK(compute() == WAVEFORM_MATH_READY);
    CLOSE(result.samples[3], 20 - 75, 0);
    config.operation = WAVEFORM_MATH_MULTIPLY;
    CHECK(compute() == WAVEFORM_MATH_READY);
    CLOSE(result.samples[3], 20 * 75, 0);
    config.operation = WAVEFORM_MATH_SUBTRACT;
    config.source_a = 1;
    config.source_b = 0;
    CHECK(compute() == WAVEFORM_MATH_READY);
    CLOSE(result.samples[3], 55, 0);
    config.source_b = 1;
    CHECK(compute() == WAVEFORM_MATH_READY);
    for (unsigned i = 0; i < 4; ++i)
        CLOSE(result.samples[i], 0, 0);
    CHECK(result.units_per_div > 0);
    puts("PASS: independent probes, operand order, screen-position independence");
}

static void test_scaling(void)
{
    setup();
    CHECK(compute() == WAVEFORM_MATH_READY);
    CLOSE(result.units_per_div, .5, 1e-14);
    config.auto_scale = false;
    config.units_per_div = .02;
    CHECK(compute() == WAVEFORM_MATH_READY);
    CLOSE(result.units_per_div, .02, 0);
    config.auto_scale = true;
    config.operation = WAVEFORM_MATH_MULTIPLY;
    CHECK(compute() == WAVEFORM_MATH_READY);
    CLOSE(result.units_per_div, .5, 1e-14);
    puts("PASS: symmetric 1-2-5 auto scale and manual scale");
}

static void test_invalid_and_recovery(void)
{
    setup();
    CHECK(compute() == WAVEFORM_MATH_READY);
    config.enabled = false;
    CHECK(compute() == WAVEFORM_MATH_DISABLED && !result.sample_count);
    config.enabled = true;
    display.channels[1].visible = false;
    CHECK(compute() == WAVEFORM_MATH_SOURCE_DISABLED && !result.sample_count);
    display.channels[1].visible = true;
    data.channels[1].valid = false;
    CHECK(compute() == WAVEFORM_MATH_NO_DATA && !result.sample_count);
    data.channels[1].valid = true;
    data.sample_count = 4097;
    CHECK(compute() == WAVEFORM_MATH_INVALID_INPUT && !result.sample_count);
    data.sample_count = 0;
    CHECK(compute() == WAVEFORM_MATH_NO_DATA && !result.sample_count);
    data.sample_count = 4;
    data.channels[0].samples[0] = NAN;
    CHECK(compute() == WAVEFORM_MATH_INVALID_INPUT && !result.sample_count);
    data.channels[0].samples[0] = 1;
    config.source_a = 4;
    CHECK(compute() == WAVEFORM_MATH_INVALID_INPUT);
    config.source_a = 0;
    config.operation = WAVEFORM_MATH_OPERATION_COUNT;
    CHECK(compute() == WAVEFORM_MATH_INVALID_INPUT);
    config.operation = WAVEFORM_MATH_SUBTRACT;
    config.units_per_div = 0;
    CHECK(compute() == WAVEFORM_MATH_INVALID_INPUT);
    config.units_per_div = 1;
    CHECK(compute() == WAVEFORM_MATH_READY && result.sample_count == 4);
    CHECK(waveform_math_compute(NULL,&data,&display,&result) == WAVEFORM_MATH_INVALID_INPUT);
    CHECK(waveform_math_compute(&config,&data,&display,NULL) == WAVEFORM_MATH_INVALID_INPUT);
    puts("PASS: disabled/missing inputs, invalid data and recovery");
}

static void test_full_record(void)
{
    setup();
    data.sample_count = 4096;
    for (unsigned i = 0; i < data.sample_count; ++i) {
        data.channels[0].samples[i] = (float)sin(i * .01);
        data.channels[1].samples[i] = data.channels[0].samples[i];
    }
    CHECK(compute() == WAVEFORM_MATH_READY);
    CHECK(result.sample_count == 4096);
    for (unsigned i=0; i<result.sample_count; ++i)
        CLOSE(result.samples[i], 0, 0);
    config.operation = WAVEFORM_MATH_MULTIPLY;
    CHECK(compute() == WAVEFORM_MATH_READY);
    for (unsigned i=0; i<result.sample_count; ++i)
        CLOSE(result.samples[i], (double)data.channels[0].samples[i] *
              data.channels[1].samples[i], 0);
    puts("PASS: full 4096-sample simultaneous record");
}

int main(void)
{
    test_operations();
    test_probe_and_positions();
    test_scaling();
    test_invalid_and_recovery();
    test_full_record();
    puts("All waveform math tests passed.");
    return 0;
}
