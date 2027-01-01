#include "waveform_spectrum.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TWO_PI 6.283185307179586476925286766559
#define CHECK(expr) do {                              \
    if (!(expr)) {                                    \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", \
                __FILE__, __LINE__, #expr);            \
        exit(EXIT_FAILURE);                           \
    }                                                 \
} while (0)
#define CLOSE(a,b,tol) CHECK(fabs((a)-(b)) <= (tol))

static waveform_spectrum_workspace_t workspace;
static waveform_spectrum_t spectrum;
static waveform_spectrum_t previous;
static waveform_data_t frame;
static float samples[WAVEFORM_MAX_SAMPLES];

static void compute(uint32_t count, waveform_window_t window, bool remove_dc)
{
    CHECK(waveform_spectrum_compute(samples, count, 1.0 / 4096,
        window, remove_dc, &workspace, &spectrum));
}

static void sine(uint32_t count, double cycles, double amplitude, double dc)
{
    for (uint32_t i = 0; i < count; ++i)
        samples[i] = (float)(dc + amplitude *
            sin(TWO_PI * cycles * i / count + 0.31));
}

static void test_dc(void)
{
    for (uint32_t i = 0; i < 4096; ++i)
        samples[i] = -1.25f;

    for (unsigned w = 0; w < WAVEFORM_WINDOW_COUNT; ++w) {
        compute(4096, (waveform_window_t)w, false);
        CLOSE(spectrum.amplitude_v[0], 1.25, 1e-12);

        compute(4096, (waveform_window_t)w, true);
        for (uint32_t k = 0; k < spectrum.bin_count; ++k)
            CLOSE(spectrum.amplitude_v[k], 0.0, 1e-12);
    }
    puts("test_dc: PASS");
}

static void test_coherent_tone(void)
{
    sine(4096, 137, 0.75, 0.125);

    for (unsigned w = 0; w < WAVEFORM_WINDOW_COUNT; ++w) {
        compute(4096, (waveform_window_t)w, false);
        CHECK(spectrum.sample_count == 4096);
        CHECK(spectrum.fft_size == 4096);
        CHECK(spectrum.bin_count == 2049);
        CLOSE(spectrum.bin_width_hz, 1.0, 1e-12);
        CLOSE(spectrum.record_duration_s, 1.0, 1e-12);
        CLOSE(spectrum.amplitude_v[0], 0.125, 1e-7);
        CLOSE(spectrum.amplitude_v[137], 0.75, 1e-7);
        CLOSE(spectrum.amplitude_v[138] /
            spectrum.amplitude_v[137],
            w == WAVEFORM_WINDOW_RECTANGULAR ? 0.0 :
            w == WAVEFORM_WINDOW_HANN ? 0.5 : 0.5 / (2 * 0.42), 1e-7);

        compute(4096, (waveform_window_t)w, true);
        CLOSE(spectrum.amplitude_v[0], 0.0, 1e-12);
        CLOSE(spectrum.amplitude_v[137], 0.75, 1e-7);
    }
    puts("test_coherent_tone: PASS");
}

static void test_nyquist(void)
{
    for (uint32_t i = 0; i < 4096; ++i)
        samples[i] = i & 1u ? -0.25f : 0.25f;

    for (unsigned w = 0; w < WAVEFORM_WINDOW_COUNT; ++w) {
        compute(4096, (waveform_window_t)w, true);
        CLOSE(spectrum.amplitude_v[2048], 0.25, 1e-12);
        CLOSE(spectrum.amplitude_v[0], 0.0, 1e-12);
    }
    puts("test_nyquist: PASS");
}

static void test_two_tones(void)
{
    for (uint32_t i = 0; i < 4096; ++i)
        samples[i] = (float)(0.1 * cos(TWO_PI * 37 * i / 4096) +
                             0.7 * sin(TWO_PI * 101 * i / 4096));

    for (unsigned w = 0; w < WAVEFORM_WINDOW_COUNT; ++w) {
        compute(4096, (waveform_window_t)w, true);
        CLOSE(spectrum.amplitude_v[37], 0.1, 1e-7);
        CLOSE(spectrum.amplitude_v[101], 0.7, 1e-7);
        CLOSE(spectrum.amplitude_v[300], 0.0, 1e-7);
    }
    puts("test_two_tones: PASS");
}

static void test_leakage(void)
{
    sine(4096, 101.5, 1.0, 0.0);
    compute(4096, WAVEFORM_WINDOW_RECTANGULAR, false);
    const double rectangular = spectrum.amplitude_v[130];
    compute(4096, WAVEFORM_WINDOW_HANN, false);
    const double hann = spectrum.amplitude_v[130];
    compute(4096, WAVEFORM_WINDOW_BLACKMAN, false);
    const double blackman = spectrum.amplitude_v[130];
    CHECK(rectangular > 1e-3);
    CHECK(hann < rectangular / 100.0);
    CHECK(blackman < hann);
    puts("test_leakage: PASS");
}

/* Independently evaluate a DFT bin, including the original-length window. */
static double reference_bin(uint32_t count, uint32_t size, uint32_t k,
    waveform_window_t window, bool remove_dc)
{
    double weight_sum = 0.0, weighted_sum = 0.0;
    double r = 0.0, q = 0.0, wr = 0.0, wq = 0.0;
    for (uint32_t i = 0; i < count; ++i) {
        const double x = TWO_PI * i / count;
        const double b = TWO_PI * k * (double)i / size;
        double w = 1;
        if (window == WAVEFORM_WINDOW_HANN)
            w = pow(sin(x / 2), 2);
        else if (window == WAVEFORM_WINDOW_BLACKMAN)
            w = 0.42 - 0.5 * cos(x) + 0.08 * cos(2 * x);

        weight_sum += w;
        weighted_sum += w * samples[i];
        r += w * samples[i] * cos(b);
        q -= w * samples[i] * sin(b);
        wr += w * cos(b);
        wq -= w * sin(b);
    }
    if (remove_dc) {
        r -= (weighted_sum / weight_sum) * wr;
        q -= (weighted_sum / weight_sum) * wq;
    }
    return hypot(r, q) / weight_sum *
        ((k == 0 || k == size / 2) ? 1.0 : 2.0);
}

static void test_zero_padding(void)
{
    const uint32_t lengths[] = {4, 5, 17, 1000, 4080};
    for (unsigned n = 0; n < sizeof lengths / sizeof lengths[0]; ++n) {
        const uint32_t count = lengths[n];
        for (uint32_t i = 0; i < count; ++i)
            samples[i] = (float)(0.2 * sin(0.11 * i) + (i % 9) * 0.01);

        /* Exercise the tail of the acquired record, not just its prefix. */
        samples[count - 1] += 1.0f;
        for (unsigned w = 0; w < WAVEFORM_WINDOW_COUNT; ++w) {
            for (unsigned dc = 0; dc < 2; ++dc) {
                compute(count, (waveform_window_t)w, dc != 0);
                CHECK(spectrum.sample_count == count);
                CHECK(spectrum.fft_size >= count && spectrum.fft_size < count * 2);
                CHECK((spectrum.fft_size & (spectrum.fft_size - 1)) == 0);
                CHECK(spectrum.bin_count == spectrum.fft_size / 2 + 1);
                CLOSE(spectrum.bin_width_hz, 4096.0 / spectrum.fft_size, 1e-12);
                CLOSE(spectrum.record_duration_s, count / 4096.0, 1e-12);
                for (uint32_t k = 0; k < spectrum.bin_count;
                     k += spectrum.bin_count > 65 ? 31 : 1)
                    CLOSE(spectrum.amplitude_v[k],
                        reference_bin(count, spectrum.fft_size, k,
                                      (waveform_window_t)w, dc != 0), 1e-10);
                CLOSE(spectrum.amplitude_v[spectrum.bin_count - 1],
                    reference_bin(count, spectrum.fft_size, spectrum.bin_count - 1,
                                  (waveform_window_t)w, dc != 0), 1e-10);
            }
        }
    }
    CHECK(spectrum.fft_size == 4096);
    puts("test_zero_padding: PASS (including 4080 samples, reference DFT)");
}

static void test_channel_selection(void)
{
    frame.sample_count = 4096;
    frame.sample_interval_s = 800e-9;
    frame.channels[1].valid = true;
    frame.channels[2].valid = true;
    frame.triggered = true;
    frame.trigger_sample = 2048;

    sine(4096, 32, 0.5, 0.0);
    memcpy(frame.channels[1].samples, samples, sizeof samples);
    sine(4096, 100, 0.75, 0.0);
    memcpy(frame.channels[2].samples, samples, sizeof samples);

    CHECK(waveform_spectrum_compute_channel(&frame, 1,
        WAVEFORM_WINDOW_HANN, true, &workspace, &spectrum));
    CLOSE(spectrum.amplitude_v[32], 0.5, 1e-7);
    CLOSE(32 * spectrum.bin_width_hz, 9765.625, 1e-8);

    CHECK(waveform_spectrum_compute_channel(&frame, 2,
        WAVEFORM_WINDOW_HANN, true, &workspace, &spectrum));
    CLOSE(spectrum.amplitude_v[100], 0.75, 1e-7);
    CLOSE(spectrum.amplitude_v[32], 0.0, 1e-7);
    puts("test_channel_selection: PASS");
}

static void unchanged(void)
{
    CHECK(spectrum.sample_count == previous.sample_count);
    CHECK(spectrum.fft_size == previous.fft_size);
    CHECK(spectrum.bin_count == previous.bin_count);
    CHECK(spectrum.bin_width_hz == previous.bin_width_hz);
    CHECK(spectrum.record_duration_s == previous.record_duration_s);
    CHECK(memcmp(spectrum.amplitude_v, previous.amplitude_v,
                 sizeof spectrum.amplitude_v) == 0);
}

static void test_invalid_parameters(void)
{
    previous = spectrum;

    #define INVALID(p,n,dt,w,ws,r) do { \
        CHECK(!waveform_spectrum_compute(p,n,dt,w,false,ws,r)); \
        unchanged(); \
    } while (0)

    INVALID(NULL, 4096, 1.0, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    INVALID(samples, 3, 1.0, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    INVALID(samples, 4097, 1.0, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    INVALID(samples, 4096, 0.0, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    INVALID(samples, 4096, -1.0, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    INVALID(samples, 4096, NAN, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    INVALID(samples, 4096, INFINITY, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    INVALID(samples, 4096, DBL_MAX, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    INVALID(samples, 4096, DBL_TRUE_MIN, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    INVALID(samples, 4096, 1.0, WAVEFORM_WINDOW_COUNT, &workspace, &spectrum);
    INVALID(samples, 4096, 1.0, (waveform_window_t)-1, &workspace, &spectrum);
    INVALID(samples, 4096, 1.0, WAVEFORM_WINDOW_HANN, NULL, &spectrum);
    INVALID(samples, 4096, 1.0, WAVEFORM_WINDOW_HANN, &workspace, NULL);

    samples[4095] = NAN;
    INVALID(samples, 4096, 1.0, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    samples[4095] = INFINITY;
    INVALID(samples, 4096, 1.0, WAVEFORM_WINDOW_HANN, &workspace, &spectrum);
    #undef INVALID

    CHECK(!waveform_spectrum_compute_channel(&frame, 0,
        WAVEFORM_WINDOW_HANN, false, &workspace, &spectrum));
    CHECK(!waveform_spectrum_compute_channel(&frame, 4,
        WAVEFORM_WINDOW_HANN, false, &workspace, &spectrum));
    CHECK(!waveform_spectrum_compute_channel(NULL, 0,
        WAVEFORM_WINDOW_HANN, false, &workspace, &spectrum));
    unchanged();
    puts("test_invalid_parameters: PASS");
}

int main(void)
{
    test_dc();
    test_coherent_tone();
    test_nyquist();
    test_two_tones();
    test_leakage();
    test_zero_padding();
    test_channel_selection();
    test_invalid_parameters();
    puts("\nAll waveform spectrum tests passed.");
    return EXIT_SUCCESS;
}
