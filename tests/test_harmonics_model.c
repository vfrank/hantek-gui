#include "harmonics_model.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)
#define CLOSE(a,b,tol) CHECK(fabs((a)-(b)) <= (tol))

static harmonics_model_t model;
static spectrum_model_t source;
static waveform_data_t data;
static waveform_display_t display;

static void change_source(unsigned channel, uint64_t sequence)
{
    spectrum_model_update(&source, &data, &display, sequence, channel,
        WAVEFORM_WINDOW_HANN, true);
}

static void generate(unsigned channel, double frequency, double amplitude,
    double second)
{
    for (unsigned i = 0; i < data.sample_count; ++i) {
        const double phase = 6.283185307179586 * frequency *
            i * data.sample_interval_s;
        data.channels[channel].samples[i] = amplitude *
            (sin(phase) + second * cos(2 * phase));
    }
    data.channels[channel].valid = true;
}

int main(void)
{
    waveform_data_init(&data);
    waveform_display_init(&display);
    change_source(0, 0);
    CHECK(harmonics_model_update(&model, &data, &source, 0, 0));
    CHECK(model.source_status == SPECTRUM_WAITING);
    CHECK(!harmonics_model_update(&model, &data, &source, 0, 0));

    data.sample_count = 4096;
    data.sample_interval_s = 1.0 / 4096;
    generate(0, 100, 1, .1);
    change_source(0, 1);
    CHECK(harmonics_model_update(&model, &data, &source, 0, 100));
    CHECK(model.status == WAVEFORM_HARMONICS_OK && model.sequence == 1);
    CLOSE(model.result.thd_ratio, .1, 1e-6);
    CLOSE(model.result.fundamental_hz, 100, 1e-4);

    /* Same captured frame never refits, even after the throttle expires. */
    CHECK(!harmonics_model_update(&model, &data, &source, 0, 1000000));
    generate(0, 100, .5, .2);
    change_source(0, 2);
    CHECK(!harmonics_model_update(&model, &data, &source, 0, 200));
    CHECK(model.sequence == 1);
    CHECK(harmonics_model_update(&model, &data, &source, 0, 250100));
    CHECK(model.sequence == 2);
    CLOSE(model.result.thd_ratio, .2, 1e-6);
    puts("PASS: cached and throttled live frames");

    display.channels[0].probe_factor = 10;
    change_source(0, 2);
    CHECK(harmonics_model_update(&model, &data, &source, 0, 250200));
    CHECK(model.last_fit_us == 250100 && model.probe_factor == 10);
    CLOSE(model.result.harmonics[0].rms_v, .5 / sqrt(2), 1e-6);
    CLOSE(model.result.thd_ratio, .2, 1e-6);
    puts("PASS: probe scaling without refit");

    CHECK(harmonics_model_update(&model, &data, &source, 100, 250300));
    CHECK(model.status == WAVEFORM_HARMONICS_OK && !model.result.automatic);
    CHECK(model.last_fit_us == 250300);
    CHECK(harmonics_model_update(&model, &data, &source, -1, 250400));
    CHECK(!model.frequency_valid && model.status == WAVEFORM_HARMONICS_INVALID_INPUT);
    CHECK(!harmonics_model_update(&model, &data, &source, NAN, 250500));
    CHECK(harmonics_model_update(&model, &data, &source, 100, 250600));
    CHECK(model.status == WAVEFORM_HARMONICS_OK && model.frequency_valid);
    puts("PASS: manual frequency, invalid input and recovery");

    change_source(1, 2);
    CHECK(harmonics_model_update(&model, &data, &source, 0, 250700));
    CHECK(model.source_status == SPECTRUM_CHANNEL_DISABLED);
    display.channels[1].visible = true;
    change_source(1, 2);
    CHECK(harmonics_model_update(&model, &data, &source, 0, 250800));
    CHECK(model.source_status == SPECTRUM_NO_CHANNEL_DATA);
    generate(1, 200, .25, .3);
    change_source(1, 3);
    CHECK(harmonics_model_update(&model, &data, &source, 0, 250900));
    CHECK(model.channel == 1 && model.status == WAVEFORM_HARMONICS_OK);
    CLOSE(model.result.fundamental_hz, 200, 1e-4);
    CLOSE(model.result.thd_ratio, .3, 1e-6);
    puts("PASS: channel switch and unavailable source");

    data.sample_interval_s = 1.0/8192;
    generate(1, 400, 1, .1);
    change_source(1, 4);
    CHECK(harmonics_model_update(&model, &data, &source, 0, 251000));
    CHECK(model.sequence == 4);
    CLOSE(model.result.fundamental_hz, 400, 1e-4);
    /* A failed fit must invalidate the display despite cached results. */
    CHECK(harmonics_model_update(&model, &data, &source, 1, 251100));
    CHECK(model.status == WAVEFORM_HARMONICS_INSUFFICIENT_RESOLUTION);
    CHECK(harmonics_model_update(&model, &data, &source, 400, 251200));
    CHECK(model.status == WAVEFORM_HARMONICS_OK);
    puts("PASS: new sampling grid and failed-fit recovery");

    model.initialized = false; /* Reopen panel after collapse. */
    CHECK(harmonics_model_update(&model, &data, &source, 400, 251300));
    CHECK(model.last_fit_us == 251300);
    puts("PASS: reopen refresh");
    puts("All harmonics model tests passed.");
    return 0;
}
