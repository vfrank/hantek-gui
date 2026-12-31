#include "waveform_cursors.h"
#include "measurement_format.h"
#include <string.h>

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do {                              \
    if (!(expr)) {                                    \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", \
                __FILE__, __LINE__, #expr);            \
        exit(EXIT_FAILURE);                           \
    }                                                 \
} while (0)

#define CLOSE(a, b, tolerance) \
    CHECK(fabs((a) - (b)) <= (tolerance))

static waveform_cursors_t cursors;
static waveform_display_t display;
static waveform_cursor_measurements_t result;

static void reset(void)
{
    waveform_cursors_init(&cursors);
    waveform_display_init(&display);
    result = (waveform_cursor_measurements_t){0};
}

static void measure(bool triggered)
{
    CHECK(waveform_cursors_measure(&cursors, &display, triggered, &result));
}

static void test_defaults(void)
{
    reset();
    CHECK(!cursors.time_enabled && !cursors.voltage_enabled);
    CHECK(cursors.voltage_channel == 0);
    CHECK(cursors.time_div[0] == 2.5 && cursors.time_div[1] == 7.5);
    CHECK(cursors.voltage_div[0] == -2 && cursors.voltage_div[1] == 2);
    measure(true);
    CHECK(!result.time_valid && !result.voltage_valid &&
          !result.frequency_valid);
    puts("test_defaults: PASS");
}

static void test_time_triggered(void)
{
    reset();
    cursors.time_enabled = true;
    measure(true);
    CHECK(result.time_valid && result.frequency_valid);
    CLOSE(result.time_s[0], -0.0005, 1e-15);
    CLOSE(result.time_s[1], 0.0005, 1e-15);
    CLOSE(result.delta_time_s, 0.001, 1e-15);
    CLOSE(result.frequency_hz, 1000, 1e-9);
    display.horizontal_position_div = 8;
    measure(true);
    CLOSE(result.time_s[0], -0.0011, 1e-15);
    CLOSE(result.time_s[1], -0.0001, 1e-15);
    CLOSE(result.delta_time_s, 0.001, 1e-15);
    puts("test_time_triggered: PASS");
}

static void test_time_untriggered(void)
{
    reset();
    cursors.time_enabled = true;
    display.horizontal_position_div = NAN; /* irrelevant without trigger */
    measure(false);
    CHECK(result.time_valid);
    CLOSE(result.time_s[0], 0.0005, 1e-15);
    CLOSE(result.time_s[1], 0.0015, 1e-15);
    CLOSE(result.delta_time_s, 0.001, 1e-15);
    puts("test_time_untriggered: PASS");
}

static void test_timebase_change(void)
{
    reset();
    cursors.time_enabled = true;
    display.seconds_per_div = 0.5;
    measure(true);
    CHECK(result.time_valid && result.frequency_valid);
    CHECK(result.delta_time_s == 2.5);
    CLOSE(result.frequency_hz, 0.4, 1e-15);
    CHECK(cursors.time_div[0] == 2.5 && cursors.time_div[1] == 7.5);
    puts("test_timebase_change: PASS");
}

static void test_crossed_and_coincident(void)
{
    reset();
    cursors.time_enabled = cursors.voltage_enabled = true;
    CHECK(waveform_cursors_set_time(&cursors, 0, 8));
    CHECK(waveform_cursors_set_time(&cursors, 1, 3));
    CHECK(waveform_cursors_set_voltage(&cursors, 0, 2));
    CHECK(waveform_cursors_set_voltage(&cursors, 1, -2));
    measure(true);
    CHECK(result.time_valid && result.voltage_valid && result.frequency_valid);
    CLOSE(result.delta_time_s, -0.001, 1e-15);
    CLOSE(result.frequency_hz, 1000, 1e-9);
    CHECK(result.delta_voltage_v == -4);
    CHECK(waveform_cursors_set_time(&cursors, 1, 8));
    CHECK(waveform_cursors_set_voltage(&cursors, 1, 2));
    measure(true);
    CHECK(result.time_valid && result.voltage_valid && !result.frequency_valid);
    CHECK(result.delta_time_s == 0 && result.frequency_hz == 0);
    CHECK(result.delta_voltage_v == 0);
    puts("test_crossed_and_coincident: PASS");
}

static void test_voltage_origin_scale_probe(void)
{
    reset();
    cursors.voltage_enabled = true;
    display.channels[0].zero_position_div = 1;
    display.channels[0].volts_per_div = 0.1;
    const unsigned factors[] = {1, 10, 100};
    for (unsigned i = 0; i < 3; ++i) {
        unsigned factor = factors[i];
        display.channels[0].probe_factor = factor;
        measure(false);
        CHECK(result.voltage_valid && !result.time_valid);
        CLOSE(result.voltage_v[0], -0.3 * factor, 1e-12);
        CLOSE(result.voltage_v[1], 0.1 * factor, 1e-12);
        CLOSE(result.delta_voltage_v, 0.4 * factor, 1e-12);
    }
    display.channels[0].zero_position_div = -1;
    measure(false);
    CLOSE(result.voltage_v[0], -10, 1e-12);
    CLOSE(result.voltage_v[1], 30, 1e-12);
    CLOSE(result.delta_voltage_v, 40, 1e-12);
    display.channels[0].volts_per_div = 0.2;
    measure(false);
    CLOSE(result.delta_voltage_v, 80, 1e-12);
    CHECK(cursors.voltage_div[0] == -2 && cursors.voltage_div[1] == 2);
    puts("test_voltage_origin_scale_probe: PASS");
}

static void test_channel_selection(void)
{
    reset();
    cursors.time_enabled = cursors.voltage_enabled = true;
    CHECK(waveform_cursors_set_channel(&cursors, 3));
    measure(false);
    CHECK(!result.voltage_valid && result.time_valid);
    display.channels[3].visible = true;
    display.channels[3].probe_factor = 10;
    display.channels[3].volts_per_div = 0.5;
    display.channels[3].zero_position_div = -2;
    measure(false);
    CHECK(result.voltage_valid && result.time_valid);
    CHECK(result.voltage_v[0] == 0 && result.voltage_v[1] == 20);
    CHECK(result.delta_voltage_v == 20);
    CHECK(!waveform_cursors_set_channel(&cursors, WAVEFORM_MAX_CHANNELS));
    CHECK(cursors.voltage_channel == 3);
    display.channels[3].visible = false;
    measure(false);
    CHECK(!result.voltage_valid && result.delta_voltage_v == 0);
    CHECK(result.time_valid);
    puts("test_channel_selection: PASS");
}

static void test_clamp(void)
{
    reset();
    CHECK(waveform_cursors_set_time(&cursors, 0, -100));
    CHECK(waveform_cursors_set_time(&cursors, 1, 100));
    CHECK(cursors.time_div[0] == 0 && cursors.time_div[1] == 10);
    CHECK(waveform_cursors_set_voltage(&cursors, 0, -100));
    CHECK(waveform_cursors_set_voltage(&cursors, 1, 100));
    CHECK(cursors.voltage_div[0] == -4 && cursors.voltage_div[1] == 4);
    puts("test_clamp: PASS");
}

static void test_invalid_setters(void)
{
    reset();
    CHECK(!waveform_cursors_set_time(&cursors, 2, 3));
    CHECK(!waveform_cursors_set_voltage(&cursors, 2, 3));
    CHECK(!waveform_cursors_set_time(&cursors, 0, NAN));
    CHECK(!waveform_cursors_set_voltage(&cursors, 1, INFINITY));
    CHECK(!waveform_cursors_set_time(NULL, 0, 3));
    CHECK(!waveform_cursors_set_voltage(NULL, 0, 3));
    CHECK(!waveform_cursors_set_channel(NULL, 0));
    waveform_cursors_init(NULL);
    CHECK(cursors.time_div[0] == 2.5 && cursors.voltage_div[1] == 2);
    puts("test_invalid_setters: PASS");
}

static void test_invalid_scales(void)
{
    reset();
    cursors.time_enabled = cursors.voltage_enabled = true;
    const double bad[] = {0, -1, NAN, INFINITY};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        display.seconds_per_div = bad[i];
        measure(true);
        CHECK(!result.time_valid && !result.frequency_valid && result.voltage_valid);
    }
    display.seconds_per_div = 0.001;
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        display.channels[0].volts_per_div = bad[i];
        measure(true);
        CHECK(!result.voltage_valid && result.time_valid && result.frequency_valid);
    }
    display.channels[0].volts_per_div = 1;
    display.channels[0].zero_position_div = NAN;
    display.horizontal_position_div = 11;
    measure(true);
    CHECK(!result.voltage_valid && !result.time_valid);
    puts("test_invalid_scales: PASS");
}

static void test_invalid_state_and_overflow(void)
{
    reset();
    cursors.time_enabled = cursors.voltage_enabled = true;
    cursors.time_div[0] = NAN;
    cursors.voltage_div[0] = 5;
    measure(true);
    CHECK(!result.time_valid && !result.voltage_valid);
    cursors.time_div[0] = 0;
    cursors.voltage_div[0] = -4;
    display.seconds_per_div = DBL_MAX;
    display.channels[0].volts_per_div = DBL_MAX;
    display.channels[0].probe_factor = 100;
    measure(true);
    CHECK(!result.time_valid && !result.voltage_valid);
    display.seconds_per_div = DBL_MIN;
    cursors.time_div[0] = 0;
    cursors.time_div[1] = 0.125;
    measure(false);
    CHECK(result.time_valid && !result.frequency_valid);
    CHECK(result.frequency_hz == 0);
    puts("test_invalid_state_and_overflow: PASS");
}

static void test_result_and_nulls(void)
{
    reset();
    cursors.time_enabled = cursors.voltage_enabled = true;
    measure(true);
    CHECK(result.time_valid && result.voltage_valid);
    CHECK(!waveform_cursors_measure(NULL, &display, true, &result));
    CHECK(!waveform_cursors_measure(&cursors, NULL, true, &result));
    CHECK(!waveform_cursors_measure(&cursors, &display, true, NULL));
    CHECK(result.time_valid && result.voltage_valid);
    cursors.time_enabled = cursors.voltage_enabled = false;
    measure(true);
    CHECK(!result.time_valid && !result.frequency_valid && !result.voltage_valid);
    CHECK(result.time_s[0] == 0 && result.time_s[1] == 0 &&
          result.delta_time_s == 0 && result.frequency_hz == 0 &&
          result.voltage_v[0] == 0 && result.voltage_v[1] == 0 &&
          result.delta_voltage_v == 0);
    puts("test_result_and_nulls: PASS");
}

static void test_measurement_format(void)
{
    struct {
        double value;
        measurement_unit_t unit;
        const char *expected;
    } cases[] = {
        {-0.0005, UNIT_SECONDS, "-500 µs"},
        {0.001, UNIT_SECONDS, "1 ms"},
        {2e-9, UNIT_SECONDS, "2 ns"},
        {0.0, UNIT_SECONDS, "0 s"},
        {-0.0, UNIT_VOLTS, "0 V"},
        {0.0000025, UNIT_VOLTS, "2.5 µV"},
        {-0.125, UNIT_VOLTS, "-125 mV"},
        {2.5, UNIT_VOLTS, "2.5 V"},
        {1000, UNIT_VOLTS, "1 kV"},
        {1000, UNIT_HERTZ, "1 kHz"},
        {2500000, UNIT_HERTZ, "2.5 MHz"},
        {2e9, UNIT_HERTZ, "2 GHz"},
        {50, UNIT_PERCENT, "50 %"},
        {NAN, UNIT_HERTZ, "—"},
        {INFINITY, UNIT_SECONDS, "—"},
        {1, (measurement_unit_t)99, "—"}
    };
    char text[64];

    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        format_measurement(text, sizeof(text), cases[i].value, cases[i].unit);
        CHECK(strcmp(text, cases[i].expected) == 0);
    }

    format_measurement(NULL, 0, 1, UNIT_VOLTS);
    char bounded[2] = {'x', 'y'};
    format_measurement(bounded, 0, 1, UNIT_VOLTS);
    CHECK(bounded[0] == 'x' && bounded[1] == 'y');
    format_measurement(bounded, sizeof(bounded), 1000, UNIT_HERTZ);
    CHECK(bounded[1] == '\0');

    puts("test_measurement_format: PASS");
}

int main(void)
{
    test_defaults();
    test_time_triggered();
    test_time_untriggered();
    test_timebase_change();
    test_crossed_and_coincident();
    test_voltage_origin_scale_probe();
    test_channel_selection();
    test_clamp();
    test_invalid_setters();
    test_invalid_scales();
    test_invalid_state_and_overflow();
    test_result_and_nulls();
    test_measurement_format();

    puts("\nAll cursor tests passed.");
    return EXIT_SUCCESS;
}
