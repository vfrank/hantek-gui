#include "waveform_zoom.h"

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

#define CLOSE(a,b,tol) CHECK(fabs((a)-(b)) <= (tol))

static waveform_data_t data;
static waveform_display_t display;
static waveform_zoom_t zoom;

static void reset(bool triggered)
{
    waveform_data_init(&data);
    waveform_display_init(&display);
    data.sample_count = 4096;
    data.sample_interval_s = 800e-9;
    data.triggered = triggered;
    data.trigger_sample = 2048;
    waveform_zoom_configure(&zoom, &data, &display);
}

static void test_reset(void)
{
    reset(true);
    CHECK(zoom.available && !waveform_zoom_active(&zoom));
    CHECK(zoom.start_div == 0 && zoom.span_div == 10);
    CLOSE(zoom.lower_div, -3.192, 1e-12);
    CLOSE(zoom.upper_div, 13.188, 1e-12);
    CLOSE(waveform_zoom_to_view(&zoom, 5), 5, 1e-12);
    CHECK(waveform_zoom_seconds_per_div(&zoom, 0.0002) == 0.0002);
    CHECK(waveform_zoom_at(&zoom, 0.5, 2));
    waveform_zoom_reset(&zoom);
    CHECK(!waveform_zoom_active(&zoom) && zoom.available);
    puts("test_reset: PASS");
}

static void test_anchor(void)
{
    reset(true);
    CHECK(waveform_zoom_at(&zoom, 0.25, 2));
    CHECK(zoom.start_div == 1.25 && zoom.span_div == 5);
    CLOSE(waveform_zoom_to_view(&zoom, 2.5), 2.5, 1e-12);
    CHECK(waveform_zoom_at(&zoom, 0.25, 0.5));
    CHECK(!waveform_zoom_active(&zoom));
    CHECK(waveform_zoom_at(&zoom, 0.8, 2));
    CLOSE(waveform_zoom_to_view(&zoom, 8), 8, 1e-12);
    CLOSE(waveform_zoom_seconds_per_div(&zoom, 0.0002), 0.0001, 1e-15);
    puts("test_anchor: PASS");
}

static void test_pan(void)
{
    reset(true);
    CHECK(waveform_zoom_at(&zoom, 0.5, 2));
    const double start = zoom.start_div;
    CHECK(waveform_zoom_pan(&zoom, start, 0.25));
    CLOSE(zoom.start_div, 1.25, 1e-12);
    CHECK(!waveform_zoom_pan(&zoom, start, 0.25));
    CHECK(waveform_zoom_pan(&zoom, start, 1000));
    CLOSE(zoom.start_div, zoom.lower_div, 1e-12);
    CHECK(waveform_zoom_pan(&zoom, start, -1000));
    CLOSE(zoom.start_div + zoom.span_div, zoom.upper_div, 1e-12);
    CHECK(waveform_zoom_to_view(&zoom, 5) < 0);
    puts("test_pan: PASS");
}

static void test_limits(void)
{
    reset(true);
    for (unsigned i = 0; i < 100; ++i)
        waveform_zoom_at(&zoom, 0.5, 2);
    CLOSE(zoom.span_div, 0.016, 1e-12); /* four sample intervals */
    CHECK(!waveform_zoom_at(&zoom, 0.5, 2));
    for (unsigned i = 0; i < 100; ++i)
        waveform_zoom_at(&zoom, 0.5, 0.5);
    CHECK(zoom.span_div == 10);
    CHECK(!waveform_zoom_at(&zoom, 0.5, 0.5));
    data.sample_interval_s = 1e-12;
    waveform_zoom_configure(&zoom, &data, &display);
    CHECK(waveform_zoom_at(&zoom, 0.5, 1e20));
    CLOSE(zoom.span_div, 10.0 / 1024.0, 1e-15);
    puts("test_limits: PASS");
}

static void test_untriggered(void)
{
    reset(false);
    CHECK(zoom.lower_div == 0);
    CLOSE(zoom.upper_div, 16.38, 1e-12);
    CHECK(waveform_zoom_pan(&zoom, 0, -5));
    CLOSE(zoom.start_div, 6.38, 1e-12);
    waveform_zoom_reset(&zoom);
    CHECK(!waveform_zoom_active(&zoom));
    puts("test_untriggered: PASS");
}

static void test_cursor_mapping(void)
{
    reset(true);
    waveform_cursors_t cursors;
    waveform_cursor_measurements_t result;
    waveform_cursors_init(&cursors);
    cursors.time_enabled = cursors.voltage_enabled = true;
    CHECK(waveform_zoom_at(&zoom, 0.5, 2));
    waveform_display_t effective = display;
    effective.seconds_per_div =
        waveform_zoom_seconds_per_div(&zoom, display.seconds_per_div);
    double origin = waveform_zoom_to_view(&zoom, display.horizontal_position_div);
    CHECK(waveform_cursors_measure_at_origin(&cursors, &effective, origin, &result));
    CHECK(result.time_valid && result.voltage_valid && result.frequency_valid);
    CLOSE(result.delta_time_s, 0.0005, 1e-15);
    CLOSE(result.frequency_hz, 2000, 1e-9);
    CHECK(result.delta_voltage_v == 4);
    CHECK(waveform_zoom_pan(&zoom, zoom.start_div, -100));
    origin = waveform_zoom_to_view(&zoom, display.horizontal_position_div);
    CHECK(origin < 0); /* trigger off screen */
    CHECK(waveform_cursors_measure_at_origin(&cursors, &effective, origin, &result));
    CHECK(result.time_valid && result.time_s[0] > 0);
    CLOSE(result.delta_time_s, 0.0005, 1e-15);
    /* Original non-triggered reference remains at original div zero. */
    origin = waveform_zoom_to_view(&zoom, 0);
    CHECK(waveform_cursors_measure_at_origin(&cursors, &effective, origin, &result));
    CLOSE(result.time_s[0], (zoom.start_div + 1.25) * display.seconds_per_div, 1e-15);
    puts("test_cursor_mapping: PASS");
}

static void test_invalid(void)
{
    reset(true);
    CHECK(!waveform_zoom_at(&zoom, -1, 2));
    CHECK(!waveform_zoom_at(&zoom, 0.5, NAN));
    CHECK(!waveform_zoom_at(&zoom, 0.5, 0));
    CHECK(!waveform_zoom_pan(&zoom, 0, INFINITY));
    CHECK(!waveform_zoom_active(&zoom));
    data.sample_count = 0;
    waveform_zoom_configure(&zoom, &data, &display);
    CHECK(!zoom.available && !waveform_zoom_active(&zoom));
    CHECK(!waveform_zoom_at(&zoom, 0.5, 2));
    CHECK(!waveform_zoom_pan(&zoom, 0, 0.5));
    reset(true);
    data.trigger_sample = data.sample_count;
    waveform_zoom_configure(&zoom, &data, &display);
    CHECK(!zoom.available);
    reset(false);
    display.seconds_per_div = NAN;
    waveform_zoom_configure(&zoom, &data, &display);
    CHECK(!zoom.available);
    waveform_zoom_configure(NULL, NULL, NULL);
    waveform_zoom_reset(NULL);
    CHECK(!waveform_zoom_active(NULL));
    CHECK(!waveform_zoom_at(NULL, 0, 1));
    CHECK(!waveform_zoom_pan(NULL, 0, 1));
    puts("test_invalid: PASS");
}

int main(void)
{
    test_reset();
    test_anchor();
    test_pan();
    test_limits();
    test_untriggered();
    test_cursor_mapping();
    test_invalid();
    puts("\nAll waveform zoom tests passed.");
    return EXIT_SUCCESS;
}
