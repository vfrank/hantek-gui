#include "spectrum_markers.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define TWO_PI 6.283185307179586476925286766559
#define CHECK(expr) do {                              \
    if (!(expr)) {                                    \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", \
                __FILE__, __LINE__, #expr);            \
        exit(EXIT_FAILURE);                           \
    }                                                 \
} while (0)
#define CLOSE(a,b,tol) CHECK(fabs((a)-(b)) <= (tol))

static spectrum_axis_t axis;
static spectrum_cursors_t cursors;
static waveform_spectrum_t spectrum;
static waveform_spectrum_workspace_t workspace;
static float samples[WAVEFORM_MAX_SAMPLES];

static void reset(void)
{
    axis = (spectrum_axis_t){0};
    cursors = (spectrum_cursors_t){0};
    spectrum = (waveform_spectrum_t){0};
    spectrum.fft_size = 4096;
    spectrum.bin_count = 2049;
    spectrum.bin_width_hz = 1.0;
    CHECK(spectrum_axis_configure(&axis, &spectrum));
}

static void test_cursor_coordinates(void)
{
    reset();
    CHECK(isnan(spectrum_cursor_delta_hz(&cursors)));
    CHECK(spectrum_cursors_ensure_visible(&cursors, &axis));
    CLOSE(cursors.frequency_hz[0], 512, 1e-12);
    CLOSE(cursors.frequency_hz[1], 1536, 1e-12);
    CLOSE(spectrum_cursor_delta_hz(&cursors), 1024, 1e-12);

    CHECK(spectrum_cursor_move(&cursors, &axis, 0, 0.5));
    CLOSE(cursors.frequency_hz[0], 1024, 1e-12);
    CHECK(spectrum_cursor_move(&cursors, &axis, 1, 0.25));
    CLOSE(spectrum_cursor_delta_hz(&cursors), 512, 1e-12);

    double fraction;
    CHECK(spectrum_frequency_fraction(&axis, cursors.frequency_hz[1], &fraction));
    CLOSE(fraction, 0.25, 1e-12);

    CHECK(spectrum_cursor_move(&cursors, &axis, 1, -1.0));
    CLOSE(cursors.frequency_hz[1], 0, 1e-12);
    CHECK(spectrum_cursor_move(&cursors, &axis, 1, 2.0));
    CLOSE(cursors.frequency_hz[1], 2048, 1e-12);
    puts("test_cursor_coordinates: PASS");
}

static void test_zoom_pan_and_grid(void)
{
    reset();
    CHECK(spectrum_cursors_ensure_visible(&cursors, &axis));
    CHECK(spectrum_axis_zoom(&axis, 0.25, 4.0));

    double fraction;
    CHECK(spectrum_frequency_fraction(&axis, cursors.frequency_hz[0], &fraction));
    CLOSE(fraction, 0.25, 1e-12);
    CHECK(!spectrum_frequency_fraction(&axis, cursors.frequency_hz[1], &fraction));
    CLOSE(spectrum_cursor_delta_hz(&cursors), 1024, 1e-12);

    CHECK(spectrum_axis_pan(&axis, axis.first_bin, -0.5));
    CLOSE(cursors.frequency_hz[0], 512, 1e-12);
    CLOSE(cursors.frequency_hz[1], 1536, 1e-12);

    /* Re-enabling off-screen cursors places them inside the current view. */
    CHECK(spectrum_cursors_ensure_visible(&cursors, &axis));
    CLOSE(cursors.frequency_hz[0], 768, 1e-12);
    CLOSE(cursors.frequency_hz[1], 1024, 1e-12);

    spectrum.bin_width_hz = 0.25;
    CHECK(spectrum_axis_configure(&axis, &spectrum));
    CHECK(spectrum_cursors_limit(&cursors, &axis));
    CLOSE(cursors.frequency_hz[0], 512, 1e-12);
    CLOSE(cursors.frequency_hz[1], 512, 1e-12);
    CHECK(spectrum_frequency_fraction(&axis, 512, &fraction));
    CLOSE(fraction, 1.0, 1e-12);
    puts("test_zoom_pan_and_grid: PASS");
}

static void test_peak_selection(void)
{
    reset();
    spectrum.amplitude_v[0] = 50.0;
    spectrum.amplitude_v[100] = 2.0;
    spectrum.amplitude_v[300] = 1.0;
    spectrum_peak_t peak;

    CHECK(spectrum_find_peak(&spectrum, &axis, &peak));
    CHECK(peak.bin == 100 && !peak.interpolated);
    CLOSE(peak.frequency_hz, 100, 1e-12);
    CLOSE(peak.connector_peak_v, 2.0, 1e-12);

    CHECK(spectrum_axis_zoom(&axis, 300.0 / 2048, 32.0));
    CHECK(spectrum_find_peak(&spectrum, &axis, &peak));
    CHECK(peak.bin == 300);

    /* A rising edge at the last visible bin is not a local maximum
     * if the next bin, outside the span, is even higher.
     */
    CHECK(spectrum_axis_reset(&axis));
    CHECK(spectrum_axis_zoom(&axis, 0.0, 256.0)); /* 0..8 */
    spectrum.amplitude_v[8] = 0.5;
    spectrum.amplitude_v[9] = 0.8;
    CHECK(!spectrum_find_peak(&spectrum, &axis, &peak));
    CHECK(peak.bin == 300);

    CHECK(spectrum_axis_reset(&axis));
    spectrum.amplitude_v[2048] = 3.0;
    CHECK(spectrum_find_peak(&spectrum, &axis, &peak));
    CHECK(peak.bin == 2048 && !peak.interpolated);
    CLOSE(spectrum_peak_value(&spectrum, &peak, 1, true), 20 * log10(3.0), 1e-12);
    puts("test_peak_selection: PASS");
}

static void test_interpolated_peak(void)
{
    reset();
    const double frequency = 173.31;
    for (uint32_t i = 0; i < 4096; ++i)
        samples[i] = (float)(0.4 * sin(TWO_PI * frequency * i / 4096 + 0.6));

    CHECK(waveform_spectrum_compute(samples, 4096, 1.0 / 4096,
        WAVEFORM_WINDOW_HANN, true, &workspace, &spectrum));

    spectrum_peak_t peak;
    CHECK(spectrum_find_peak(&spectrum, &axis, &peak));
    CHECK(peak.bin == 173 && peak.interpolated);
    CLOSE(peak.frequency_hz, frequency, 0.02);
    CLOSE(peak.connector_peak_v, 0.4, 0.01);
    CLOSE(spectrum_peak_value(&spectrum, &peak, 10, false),
        10.0 * peak.connector_peak_v, 1e-12);
    CLOSE(spectrum_peak_value(&spectrum, &peak, 10, true) -
        spectrum_peak_value(&spectrum, &peak, 1, true), 20.0, 1e-12);
    printf("test_interpolated_peak: PASS (%.5f Hz, %.5f V peak)\n",
        peak.frequency_hz, peak.connector_peak_v);
}

static void test_edge_and_plateau(void)
{
    reset();
    spectrum.amplitude_v[10] = 1.0;
    spectrum.amplitude_v[11] = 1.0;
    spectrum.amplitude_v[12] = 0.5;
    spectrum_peak_t peak;

    CHECK(spectrum_find_peak(&spectrum, &axis, &peak));
    CHECK(peak.bin == 10 && !peak.interpolated);

    spectrum.amplitude_v[10] = 0.0;
    spectrum.amplitude_v[11] = 0.0;
    spectrum.amplitude_v[12] = 0.0;
    CHECK(!spectrum_find_peak(&spectrum, &axis, &peak));

    /* Simulated interpolation would place the peak outside the view. */
    spectrum.amplitude_v[7] = 0.7;
    spectrum.amplitude_v[8] = 1.0;
    spectrum.amplitude_v[9] = 0.9;
    CHECK(spectrum_axis_zoom(&axis, 0.0, 256.0));
    CHECK(spectrum_find_peak(&spectrum, &axis, &peak));
    CHECK(peak.bin == 8 && !peak.interpolated);
    CLOSE(peak.frequency_hz, 8.0, 1e-12);
    puts("test_edge_and_plateau: PASS");
}

static void test_invalid(void)
{
    reset();
    CHECK(!spectrum_cursors_ensure_visible(NULL, &axis));
    CHECK(!spectrum_cursors_limit(&cursors, &axis));
    CHECK(!spectrum_cursor_move(&cursors, &axis, 0, 0.0));
    CHECK(spectrum_cursors_ensure_visible(&cursors, &axis));
    CHECK(!spectrum_cursor_move(&cursors, &axis, 2, 0.0));
    CHECK(!spectrum_cursor_move(&cursors, &axis, 0, NAN));
    CLOSE(cursors.frequency_hz[0], 512, 1e-12);

    double fraction = 2.0;
    CHECK(!spectrum_frequency_fraction(&axis, -1.0, &fraction));
    CHECK(!spectrum_frequency_fraction(&axis, NAN, &fraction));
    CLOSE(fraction, 2.0, 1e-12);
    spectrum_peak_t peak = {.bin = 17, .frequency_hz = 17};

    CHECK(!spectrum_find_peak(&spectrum, &axis, &peak));
    CHECK(!spectrum_find_peak(NULL, &axis, &peak));
    CHECK(!spectrum_find_peak(&spectrum, &axis, NULL));
    spectrum.amplitude_v[10] = NAN;
    CHECK(!spectrum_find_peak(&spectrum, &axis, &peak));
    spectrum.amplitude_v[10] = 0.0;
    spectrum.bin_width_hz = 2.0;
    CHECK(!spectrum_find_peak(&spectrum, &axis, &peak));
    CHECK(peak.bin == 17 && peak.frequency_hz == 17);
    CHECK(isnan(spectrum_peak_value(&spectrum, &peak, 1, true)));
    puts("test_invalid: PASS");
}

int main(void)
{
    test_cursor_coordinates();
    test_zoom_pan_and_grid();
    test_peak_selection();
    test_interpolated_peak();
    test_edge_and_plateau();
    test_invalid();
    puts("\nAll spectrum marker tests passed.");
    return EXIT_SUCCESS;
}
