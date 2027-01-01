#include "waveform_harmonics.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846
#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)
#define CLOSE(x,y,tol) CHECK(fabs((x)-(y)) <= (tol))

static waveform_harmonics_workspace_t workspace;
static float samples[WAVEFORM_MAX_SAMPLES];
static float original[WAVEFORM_MAX_SAMPLES];
static waveform_data_t frame;
static waveform_harmonics_t result;

static void generate(uint32_t n, double fs, double f, double dc,
                     const double amplitudes[WAVEFORM_HARMONIC_COUNT])
{
    for (uint32_t i = 0; i < n; ++i) {
        double x = dc;
        for (unsigned h = 1; h <= WAVEFORM_HARMONIC_COUNT; ++h)
            x += amplitudes[h-1] * cos(2*PI*h*f*i/fs + 0.31*h);
        samples[i] = (float)x;
    }
}

static void test_manual_sine(void)
{
    const double a[10] = {0.8};
    generate(4096, 4096, 137, 0.23, a);
    memcpy(original, samples, sizeof(samples));
    CHECK(waveform_harmonics_analyze(samples, 4096, 1.0/4096,
              137, &workspace, &result) == WAVEFORM_HARMONICS_OK);
    CHECK(!result.automatic && result.measured_harmonics == 10);
    CLOSE(result.fundamental_hz, 137, 1e-12);
    CLOSE(result.harmonics[0].rms_v, 0.8/sqrt(2), 1e-8);
    CLOSE(result.harmonics[0].dbc, 0, 1e-12);
    CHECK(result.thd_valid && result.thd_ratio < 1e-7);
    CHECK(memcmp(original, samples, sizeof(samples)) == 0);
    puts("PASS: manual sine, DC rejection, immutable input");
}

static void test_noncoherent(void)
{
    const double a[10] = {0.8, 0.1, 0.04};
    const double f = 137.31;
    generate(4080, 4096, f, 0.23, a);
    for (unsigned automatic = 0; automatic <= 1; ++automatic) {
        CHECK(waveform_harmonics_analyze(samples, 4080, 1.0/4096,
            automatic ? 0 : f, &workspace, &result) == WAVEFORM_HARMONICS_OK);
        CHECK(result.automatic == (bool)automatic);
        CLOSE(result.fundamental_hz, f, 0.0003);
        for (unsigned h = 0; h < 10; ++h) {
            CHECK(result.harmonics[h].measured);
            CLOSE(result.harmonics[h].rms_v, a[h]/sqrt(2), 1e-6);
        }
        CLOSE(result.harmonics[1].dbc, 20*log10(.1/.8), 1e-4);
        CLOSE(result.thd_ratio, hypot(.1,.04)/.8, 1e-6);
    }
    puts("PASS: noncoherent 4080-sample record, manual and automatic");
}

static void test_triangle(void)
{
    const double a[10] = {1,0,-1.0/9,0,1.0/25,0,-1.0/49,0,1.0/81};
    generate(4096, 4096, 101.23, 0, a);
    CHECK(waveform_harmonics_analyze(samples, 4096, 1.0/4096,
         0, &workspace, &result) == WAVEFORM_HARMONICS_OK);
    double expected = 0;
    for (unsigned h = 1; h < 10; ++h)
        expected = hypot(expected, a[h]);
    CLOSE(result.thd_ratio, expected, 1e-6);
    CLOSE(result.harmonics[2].dbc, -40*log10(3), 1e-4);
    printf("PASS: band-limited triangle, THD %.5f %%\n", 100*result.thd_ratio);
}

static void test_strongest_not_fundamental(void)
{
    const double a[10] = {.1,1};
    generate(4096, 4096, 73, 0, a);
    CHECK(waveform_harmonics_analyze(samples, 4096, 1.0/4096,
         0, &workspace, &result) == WAVEFORM_HARMONICS_OK);
    CLOSE(result.fundamental_hz, 146, .001);
    CHECK(waveform_harmonics_analyze(samples, 4096, 1.0/4096,
         73, &workspace, &result) == WAVEFORM_HARMONICS_OK);
    CLOSE(result.harmonics[1].dbc, 20, 1e-5);
    CLOSE(result.thd_ratio, 10, 1e-6);
    puts("PASS: manual fundamental when H2 is strongest");
}

static void test_band_limits(void)
{
    const double a[10] = {1,.2,.1,.04};
    generate(4096, 4096, 500, 0, a);
    CHECK(waveform_harmonics_analyze(samples, 4096, 1.0/4096,
         500, &workspace, &result) == WAVEFORM_HARMONICS_OK);
    CHECK(result.measured_harmonics == 4 && result.thd_valid);
    CLOSE(result.thd_ratio, hypot(hypot(.2,.1),.04), 1e-7);
    for (unsigned h = 4; h < 10; ++h) {
        CHECK(!result.harmonics[h].measured);
        CHECK(isnan(result.harmonics[h].rms_v));
        CHECK(isnan(result.harmonics[h].dbc));
    }
    const double single[10] = {1};
    generate(4096, 4096, 1200, 0, single);
    CHECK(waveform_harmonics_analyze(samples, 4096, 1.0/4096,
         1200, &workspace, &result) == WAVEFORM_HARMONICS_OK);
    CHECK(result.measured_harmonics == 1 && !result.thd_valid);
    CHECK(isnan(result.thd_ratio));
    CHECK(waveform_harmonics_analyze(samples, 4096, 1.0/4096,
         2048, &workspace, &result) == WAVEFORM_HARMONICS_INSUFFICIENT_RESOLUTION);
    CHECK(waveform_harmonics_analyze(samples, 4080, 1.0/4096,
         3.99*4096/4080, &workspace, &result) == WAVEFORM_HARMONICS_INSUFFICIENT_RESOLUTION);
    puts("PASS: partial THD and frequency limits");
}

static void test_invalid(void)
{
    result.fundamental_hz = 12345;
    for (unsigned i=0; i<4096; ++i) samples[i] = 1.5f;
    CHECK(waveform_harmonics_analyze(samples,4096,1.0/4096,0,&workspace,&result)
          == WAVEFORM_HARMONICS_NO_FUNDAMENTAL);
    CHECK(waveform_harmonics_analyze(samples,4096,1.0/4096,100,&workspace,&result)
          == WAVEFORM_HARMONICS_NO_FUNDAMENTAL);
    CHECK(waveform_harmonics_analyze(samples,4096,0,0,&workspace,&result)
          == WAVEFORM_HARMONICS_INVALID_INPUT);
    CHECK(waveform_harmonics_analyze(samples,4096,1.0/4096,-1,&workspace,&result)
          == WAVEFORM_HARMONICS_INVALID_INPUT);
    CHECK(waveform_harmonics_analyze(samples,4096,1.0/4096,NAN,&workspace,&result)
          == WAVEFORM_HARMONICS_INVALID_INPUT);
    CHECK(waveform_harmonics_analyze(samples,4097,1.0/4096,0,&workspace,&result)
          == WAVEFORM_HARMONICS_INVALID_INPUT);
    CHECK(waveform_harmonics_analyze(samples,15,1.0/4096,0,&workspace,&result)
          == WAVEFORM_HARMONICS_INVALID_INPUT);
    samples[9] = NAN;
    CHECK(waveform_harmonics_analyze(samples,4096,1.0/4096,0,&workspace,&result)
          == WAVEFORM_HARMONICS_INVALID_INPUT);
    const double a[10] = {0,1};
    generate(4096,4096,101,0,a);
    CHECK(waveform_harmonics_analyze(samples,4096,1.0/4096,101,&workspace,&result)
          == WAVEFORM_HARMONICS_NO_FUNDAMENTAL);
    CHECK(result.fundamental_hz == 12345);
    puts("PASS: invalid input and missing fundamental, transactional result");
}

static void test_channel(void)
{
    const double a[10] = {.4,.01};
    generate(4080, 1250000, 17891, 0, a);
    frame.sample_count = 4080;
    frame.sample_interval_s = 1.0/1250000;
    frame.channels[1].valid = true;
    memcpy(frame.channels[1].samples, samples, sizeof(samples));
    CHECK(waveform_harmonics_analyze_channel(&frame,1,0,&workspace,&result)
          == WAVEFORM_HARMONICS_OK);
    CLOSE(result.fundamental_hz,17891,.1);
    CLOSE(result.harmonics[0].rms_v,.4/sqrt(2),1e-6);
    CHECK(waveform_harmonics_analyze_channel(&frame,0,0,&workspace,&result)
          == WAVEFORM_HARMONICS_INVALID_INPUT);
    CHECK(waveform_harmonics_analyze_channel(&frame,4,0,&workspace,&result)
          == WAVEFORM_HARMONICS_INVALID_INPUT);
    puts("PASS: waveform channel selection");
}

int main(void)
{
    test_manual_sine();
    test_noncoherent();
    test_triangle();
    test_strongest_not_fundamental();
    test_band_limits();
    test_invalid();
    test_channel();
    puts("All harmonic analysis tests passed.");
    return 0;
}
