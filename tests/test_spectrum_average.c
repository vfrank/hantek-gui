#include "spectrum_average.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)
#define CLOSE(x,y,tol) CHECK(fabs((x)-(y)) <= (tol))

static spectrum_average_t avg;
static waveform_spectrum_t spectrum;

static void init_spectrum(void)
{
    spectrum = (waveform_spectrum_t){
        .sample_count = 4096, .fft_size = 4096,
        .bin_count = 2049, .bin_width_hz = 1.0, .record_duration_s = 1.0
    };
}

static void push(double a, double b)
{
    spectrum.amplitude_v[100] = a;
    spectrum.amplitude_v[200] = b;
    spectrum.amplitude_v[0] = a;
    spectrum.amplitude_v[2048] = b;
    CHECK(spectrum_average_push(&avg, &spectrum));
}

static void test_off_and_rolling(void)
{
    init_spectrum();
    CHECK(spectrum_average_set_length(&avg, 0));
    push(1, 7);
    CLOSE(spectrum.amplitude_v[100], 1, 1e-14);
    CHECK(avg.count == 0);
    CHECK(spectrum_average_set_length(&avg, 4));
    push(1, 1);
    CHECK(avg.count == 1);
    push(3, 1);
    CLOSE(spectrum.amplitude_v[100], sqrt(5), 1e-14);
    CHECK(fabs(spectrum.amplitude_v[100] - 2) > 0.1);
    push(5, 1);
    push(7, 1);
    CLOSE(spectrum.amplitude_v[100], sqrt(21), 1e-14);
    CHECK(avg.count == 4);
    push(9, 1);
    CLOSE(spectrum.amplitude_v[100], sqrt(41), 1e-14);
    CLOSE(spectrum.amplitude_v[200], 1, 1e-14);
    CLOSE(spectrum.amplitude_v[0], sqrt(41), 1e-14);
    CLOSE(spectrum.amplitude_v[2048], 1, 1e-14);
    CHECK(avg.count == 4);
    CHECK(spectrum_average_set_length(&avg, 4) && avg.count == 4);
    puts("PASS: off, power average, warm-up and rolling eviction");
}

static void test_reset_and_grid(void)
{
    spectrum_average_clear(&avg);
    CHECK(avg.count == 0);
    push(10, 2);
    CLOSE(spectrum.amplitude_v[100], 10, 1e-14);
    push(0, 4);
    CHECK(avg.count == 2);
    spectrum.bin_width_hz = 2;
    spectrum.record_duration_s = .5;
    push(5, 3);
    CHECK(avg.count == 1);
    CLOSE(spectrum.amplitude_v[100], 5, 1e-14);
    spectrum.sample_count = 4080;
    spectrum.record_duration_s = 4080.0 / 8192;
    push(6, 4);
    CHECK(avg.count == 1);
    CLOSE(spectrum.amplitude_v[100], 6, 1e-14);
    CHECK(spectrum_average_set_length(&avg, 16) && avg.count == 0);
    push(8, 3);
    CLOSE(spectrum.amplitude_v[100], 8, 1e-14);
    CHECK(spectrum_average_set_length(&avg, 0) && avg.count == 0);
    push(9, 1);
    CLOSE(spectrum.amplitude_v[100], 9, 1e-14);
    puts("PASS: manual reset, sampling grid, actual sample count and mode change");
}

static void test_full_length_and_stability(void)
{
    init_spectrum();
    CHECK(spectrum_average_set_length(&avg, 64));
    for (unsigned i = 0; i < 192; ++i) {
        push(2, 4);
        CHECK(avg.count == (i < 64 ? i + 1 : 64));
        CLOSE(spectrum.amplitude_v[100], 2, 1e-14);
    }
    spectrum_average_clear(&avg);
    push(1e8, 0);
    for (unsigned i = 0; i < 64; ++i)
        push(1e-8, 0);
    CLOSE(spectrum.amplitude_v[100], 1e-8, 1e-22);
    puts("PASS: full 64-record window and large amplitude eviction");
}

static void test_invalid(void)
{
    const unsigned count = avg.count;
    const unsigned next = avg.next;
    spectrum.amplitude_v[100] = 2;
    spectrum.amplitude_v[200] = NAN;
    CHECK(!spectrum_average_push(&avg, &spectrum));
    CHECK(avg.count == count && avg.next == next);
    CHECK(spectrum.amplitude_v[100] == 2 && isnan(spectrum.amplitude_v[200]));
    spectrum.amplitude_v[200] = 1;
    spectrum.bin_count = 2050;
    CHECK(!spectrum_average_push(&avg, &spectrum));
    CHECK(avg.count == count && avg.next == next);
    CHECK(!spectrum_average_set_length(&avg, 65));
    CHECK(avg.length == 64);
    CHECK(!spectrum_average_push(NULL, &spectrum));
    CHECK(!spectrum_average_push(&avg, NULL));
    puts("PASS: invalid input preserves state");
}

int main(void)
{
    test_off_and_rolling();
    test_reset_and_grid();
    test_full_length_and_stability();
    test_invalid();
    puts("All spectrum averaging tests passed.");
    return 0;
}
