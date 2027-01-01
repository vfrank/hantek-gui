#include "spectrum_axes.h"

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

static spectrum_axis_t axis;
static waveform_spectrum_t spectrum;

static void init(void)
{
    axis = (spectrum_axis_t){0};
    spectrum = (waveform_spectrum_t){0};
    spectrum.fft_size = 4096;
    spectrum.bin_count = 2049;
    spectrum.bin_width_hz = 1000.0;
    CHECK(spectrum_axis_configure(&axis, &spectrum));
}

static void test_zoom_anchor(void)
{
    init();
    CHECK(axis.max_bin == 2048 && axis.first_bin == 0.0);
    CLOSE(axis.span_bins, 2048, 0.0);
    CHECK(!spectrum_axis_zoomed(&axis));

    CHECK(spectrum_axis_zoom(&axis, 0.25, 2.0));
    CHECK(spectrum_axis_zoomed(&axis));
    CLOSE(axis.first_bin, 256, 1e-12);
    CLOSE(axis.span_bins, 1024, 1e-12);
    CLOSE(axis.first_bin + axis.span_bins * 0.25, 512, 1e-12);

    CHECK(spectrum_axis_zoom(&axis, 0.25, 0.5));
    CLOSE(axis.first_bin, 0, 1e-12);
    CLOSE(axis.span_bins, 2048, 1e-12);
    CHECK(!spectrum_axis_zoomed(&axis));
    CHECK(!spectrum_axis_zoom(&axis, 0.5, 0.5));
    puts("test_zoom_anchor: PASS");
}

static void test_zoom_limits_and_pan(void)
{
    init();
    CHECK(spectrum_axis_zoom(&axis, 0.5, 1e10));
    CLOSE(axis.span_bins, 8.0, 1e-12);
    CLOSE(axis.first_bin, 1020, 1e-12);
    CHECK(!spectrum_axis_zoom(&axis, 0.5, 2.0));
    CHECK(spectrum_axis_pan(&axis, 1020, 0.5));
    CLOSE(axis.first_bin, 1016, 1e-12);
    CHECK(!spectrum_axis_pan(&axis, 1020, 0.5));
    CHECK(spectrum_axis_pan(&axis, 1020, 10000.0));
    CLOSE(axis.first_bin, 0, 1e-12);
    CHECK(spectrum_axis_pan(&axis, 1020, -10000.0));
    CLOSE(axis.first_bin, 2040, 1e-12);
    CHECK(spectrum_axis_reset(&axis));
    CHECK(!spectrum_axis_reset(&axis));
    CHECK(!spectrum_axis_pan(&axis, 0.0, -1.0));

    spectrum.bin_count = 3;
    CHECK(spectrum_axis_configure(&axis, &spectrum));
    CHECK(!spectrum_axis_zoom(&axis, 0.5, 10.0));
    CLOSE(axis.span_bins, 2.0, 1e-12);
    puts("test_zoom_limits_and_pan: PASS");
}

static void test_grid_changes(void)
{
    init();
    CHECK(spectrum_axis_zoom(&axis, 0.5, 4.0));
    spectrum.sample_count = 4080; /* same FFT grid */
    CHECK(!spectrum_axis_configure(&axis, &spectrum));
    CLOSE(axis.span_bins, 512, 1e-12);
    spectrum.bin_width_hz = 2000.0;
    CHECK(spectrum_axis_configure(&axis, &spectrum));
    CHECK(!spectrum_axis_zoomed(&axis));
    CHECK(spectrum_axis_zoom(&axis, 0.5, 4.0));
    spectrum.bin_count = 1025;
    CHECK(spectrum_axis_configure(&axis, &spectrum));
    CLOSE(axis.span_bins, 1024, 1e-12);
    CHECK(axis.max_bin == 1024);
    puts("test_grid_changes: PASS");
}

static void test_bin_range(void)
{
    init();
    uint32_t first, last;
    CHECK(spectrum_axis_bins(&axis, &first, &last));
    CHECK(first == 0 && last == 2048);

    CHECK(spectrum_axis_zoom(&axis, 0.3, 7.0));
    CHECK(spectrum_axis_bins(&axis, &first, &last));
    CHECK(first <= axis.first_bin && first + 1 > axis.first_bin);
    CHECK(last >= axis.first_bin + axis.span_bins);
    CHECK((double)last - axis.first_bin - axis.span_bins < 1.0);
    puts("test_bin_range: PASS");
}

static void test_dbv(void)
{
    init();
    spectrum.amplitude_v[100] = sqrt(2.0);
    spectrum.amplitude_v[200] = 1.0;
    spectrum.amplitude_v[0] = 1.0;
    spectrum.amplitude_v[2048] = 1.0;

    CLOSE(spectrum_bin_value(&spectrum, 100, 1, false), sqrt(2.0), 1e-12);
    CLOSE(spectrum_bin_value(&spectrum, 100, 1, true), 0.0, 1e-12);
    CLOSE(spectrum_bin_value(&spectrum, 200, 1, true), -3.01029995664, 1e-12);
    CLOSE(spectrum_bin_value(&spectrum, 100, 10, true), 20.0, 1e-12);
    CLOSE(spectrum_bin_value(&spectrum, 100, 100, true), 40.0, 1e-12);
    CLOSE(spectrum_bin_value(&spectrum, 0, 1, true), 0.0, 1e-12);
    CLOSE(spectrum_bin_value(&spectrum, 2048, 1, true), 0.0, 1e-12);
    CHECK(spectrum_bin_value(&spectrum, 1, 1, true) == -INFINITY);
    CHECK(isnan(spectrum_bin_value(&spectrum, 2049, 1, true)));
    puts("test_dbv: PASS");
}

static void test_amplitude_bounds(void)
{
    init();
    spectrum.amplitude_v[100] = 10.0;
    spectrum.amplitude_v[1000] = 0.001 * sqrt(2.0);
    double lower, upper;

    CHECK(spectrum_amplitude_bounds(&axis, &spectrum, 1, false, &lower, &upper));
    CLOSE(lower, 0.0, 0.0);
    CLOSE(upper, 20.0, 1e-12);
    CHECK(spectrum_amplitude_bounds(&axis, &spectrum, 1, true, &lower, &upper));
    CLOSE(upper, 20.0, 1e-12);
    CLOSE(lower, -80.0, 1e-12);

    CHECK(spectrum_axis_zoom(&axis, 1000.0 / 2048.0, 16.0));
    CHECK(spectrum_amplitude_bounds(&axis, &spectrum, 1, false, &lower, &upper));
    CLOSE(upper, 0.002, 1e-12);

    CHECK(spectrum_amplitude_bounds(&axis, &spectrum, 1, true, &lower, &upper));
    CLOSE(upper, -50, 1e-12);
    CLOSE(lower, -150, 1e-12);
    CHECK(spectrum_amplitude_bounds(&axis, &spectrum, 10, true, &lower, &upper));
    CLOSE(upper, -30, 1e-12);
    CLOSE(lower, -130, 1e-12);

    spectrum.amplitude_v[1000] = 0.0;
    CHECK(spectrum_amplitude_bounds(&axis, &spectrum, 1, true, &lower, &upper));
    CLOSE(upper, -100, 1e-12);
    CLOSE(lower, -200, 1e-12);
    CHECK(spectrum_amplitude_bounds(&axis, &spectrum, 1, false, &lower, &upper));
    CLOSE(upper, 0.001, 1e-12);
    puts("test_amplitude_bounds: PASS");
}

static void test_invalid_parameters(void)
{
    init();
    CHECK(!spectrum_axis_configure(NULL, &spectrum));
    CHECK(!spectrum_axis_configure(&axis, NULL));
    CHECK(!spectrum_axis_zoom(&axis, NAN, 2.0));
    CHECK(!spectrum_axis_zoom(&axis, -1.0, 2.0));
    CHECK(!spectrum_axis_zoom(&axis, 1.1, 2.0));
    CHECK(!spectrum_axis_zoom(&axis, 0.5, 0.0));
    CHECK(!spectrum_axis_zoom(&axis, 0.5, INFINITY));
    CHECK(!spectrum_axis_pan(&axis, 0.0, NAN));
    CHECK(!spectrum_axis_pan(&axis, INFINITY, 1.0));
    CHECK(!spectrum_axis_bins(&axis, NULL, NULL));
    double lower = 12, upper = 34;
    CHECK(!spectrum_amplitude_bounds(&axis, &spectrum, 0, false, &lower, &upper));
    CHECK(!spectrum_amplitude_bounds(&axis, &spectrum, 1, false, NULL, &upper));
    spectrum.amplitude_v[0] = NAN;
    CHECK(!spectrum_amplitude_bounds(&axis, &spectrum, 1, false, &lower, &upper));
    CLOSE(lower, 12, 0.0);
    CLOSE(upper, 34, 0.0);
    spectrum.bin_width_hz = NAN;
    CHECK(!spectrum_axis_configure(&axis, &spectrum));
    CHECK(!spectrum_amplitude_bounds(&axis, &spectrum, 1, false, &lower, &upper));
    CLOSE(axis.bin_width_hz, 1000, 0.0);
    puts("test_invalid_parameters: PASS");
}

int main(void)
{
    test_zoom_anchor();
    test_zoom_limits_and_pan();
    test_grid_changes();
    test_bin_range();
    test_dbv();
    test_amplitude_bounds();
    test_invalid_parameters();
    puts("\nAll spectrum axis tests passed.");
    return EXIT_SUCCESS;
}
