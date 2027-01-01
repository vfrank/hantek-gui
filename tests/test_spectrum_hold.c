#include "spectrum_hold.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)

static spectrum_hold_t hold;
static waveform_spectrum_t raw = {
    .sample_count = 4096, .fft_size = 4096, .bin_count = 2049,
    .bin_width_hz = 1.0, .record_duration_s = 1.0
};

static void test_maxima(void)
{
    CHECK(!hold.valid);
    raw.amplitude_v[0] = 2;
    raw.amplitude_v[100] = 1;
    raw.amplitude_v[2048] = 3;
    CHECK(spectrum_hold_push(&hold, &raw));
    CHECK(hold.valid);
    raw.amplitude_v[0] = 1;
    raw.amplitude_v[100] = 4;
    raw.amplitude_v[200] = 5;
    raw.amplitude_v[2048] = 2;
    CHECK(spectrum_hold_push(&hold, &raw));
    CHECK(hold.spectrum.amplitude_v[0] == 2);
    CHECK(hold.spectrum.amplitude_v[100] == 4);
    CHECK(hold.spectrum.amplitude_v[200] == 5);
    CHECK(hold.spectrum.amplitude_v[2048] == 3);
    CHECK(raw.amplitude_v[0] == 1);
    raw.amplitude_v[200] = 0;
    CHECK(spectrum_hold_push(&hold, &raw));
    CHECK(hold.spectrum.amplitude_v[200] == 5);
    puts("PASS: independent per-bin maxima, including DC and Nyquist");
}

static void test_reset_grid(void)
{
    spectrum_hold_clear(&hold);
    CHECK(!hold.valid);
    CHECK(spectrum_hold_push(&hold, &raw));
    CHECK(hold.spectrum.amplitude_v[200] == 0);
    raw.amplitude_v[200] = 7;
    CHECK(spectrum_hold_push(&hold, &raw));
    raw.amplitude_v[200] = 1;
    raw.bin_width_hz = 2;
    raw.record_duration_s = .5;
    CHECK(spectrum_hold_push(&hold, &raw));
    CHECK(hold.spectrum.amplitude_v[200] == 1);
    CHECK(hold.spectrum.bin_width_hz == 2);
    raw.amplitude_v[200] = 8;
    CHECK(spectrum_hold_push(&hold, &raw));
    raw.sample_count = 4080;
    raw.record_duration_s = 4080.0/8192;
    raw.amplitude_v[200] = 2;
    CHECK(spectrum_hold_push(&hold, &raw));
    CHECK(hold.spectrum.amplitude_v[200] == 2);
    CHECK(hold.spectrum.sample_count == 4080);
    puts("PASS: explicit clear and frequency/record grid changes");
}

static void test_invalid(void)
{
    raw.amplitude_v[100] = 99;
    raw.amplitude_v[200] = NAN;
    CHECK(!spectrum_hold_push(&hold, &raw));
    CHECK(hold.valid && hold.spectrum.amplitude_v[100] == 4);
    raw.amplitude_v[200] = -1;
    CHECK(!spectrum_hold_push(&hold, &raw));
    raw.amplitude_v[200] = 1;
    raw.bin_count = 2050;
    CHECK(!spectrum_hold_push(&hold, &raw));
    CHECK(!spectrum_hold_push(NULL, &raw));
    CHECK(!spectrum_hold_push(&hold, NULL));
    CHECK(hold.valid && hold.spectrum.amplitude_v[200] == 2);
    puts("PASS: invalid input preserves held trace");
}

int main(void)
{
    test_maxima();
    test_reset_grid();
    test_invalid();
    puts("All spectrum Max Hold tests passed.");
    return 0;
}
