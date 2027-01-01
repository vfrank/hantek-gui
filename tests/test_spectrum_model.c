#include "spectrum_model.h"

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

static spectrum_model_t model;
static waveform_data_t data;
static waveform_display_t display;

static void reset(void)
{
    model = (spectrum_model_t){0};
    waveform_display_init(&display);
    waveform_data_init(&data);
}

static void fill(unsigned ch, unsigned bin, double peak, double offset)
{
    data.sample_count = 4096;
    data.sample_interval_s = 1.0 / 4096;
    data.channels[ch].valid = true;

    for (uint32_t i = 0; i < data.sample_count; ++i)
        data.channels[ch].samples[i] = (float)(offset + peak *
            sin(TWO_PI * bin * i / data.sample_count));
}

static bool update(uint64_t sequence, unsigned ch,
    waveform_window_t window, bool remove_dc)
{
    return spectrum_model_update(&model, &data, &display,
        sequence, ch, window, remove_dc);
}

static void test_availability(void)
{
    reset();
    CHECK(update(0, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.status == SPECTRUM_WAITING);
    CHECK(!update(0, 0, WAVEFORM_WINDOW_HANN, true));

    CHECK(update(0, 1, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.status == SPECTRUM_CHANNEL_DISABLED);

    display.channels[1].visible = true;
    fill(0, 100, 0.5, 0.0);
    CHECK(update(1, 1, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.status == SPECTRUM_NO_CHANNEL_DATA);

    fill(1, 120, 0.7, 0.0);
    CHECK(update(2, 1, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.status == SPECTRUM_READY);
    CLOSE(model.spectrum.amplitude_v[120], 0.7, 1e-7);

    display.channels[1].visible = false;
    CHECK(update(2, 1, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.status == SPECTRUM_CHANNEL_DISABLED);
    display.channels[1].visible = true;
    CHECK(update(2, 1, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.status == SPECTRUM_READY);

    puts("test_availability: PASS");
}

static void test_frame_cache(void)
{
    reset();
    fill(0, 100, 0.5, 0.0);
    CHECK(update(1, 0, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.spectrum.amplitude_v[100], 0.5, 1e-7);

    /* Deliberately change the input without advancing the sequence:
     * a real mailbox cannot do this. Verifies cache hits.
     */
    fill(0, 100, 0.8, 0.0);
    CHECK(!update(1, 0, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.spectrum.amplitude_v[100], 0.5, 1e-7);

    CHECK(update(2, 0, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.spectrum.amplitude_v[100], 0.8, 1e-7);
    CHECK(!update(2, 0, WAVEFORM_WINDOW_HANN, true));

    puts("test_frame_cache: PASS");
}

static void test_controls_while_stopped(void)
{
    reset();
    fill(0, 100, 0.3, 0.2);
    fill(1, 200, 0.6, 0.1);
    display.channels[1].visible = true;
    CHECK(update(9, 0, WAVEFORM_WINDOW_RECTANGULAR, false));
    CLOSE(model.spectrum.amplitude_v[0], 0.2, 1e-7);
    CLOSE(model.spectrum.amplitude_v[100], 0.3, 1e-7);
    CLOSE(model.spectrum.amplitude_v[101], 0.0, 1e-7);

    CHECK(update(9, 0, WAVEFORM_WINDOW_HANN, false));
    CLOSE(model.spectrum.amplitude_v[101], 0.15, 1e-7);

    CHECK(update(9, 0, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.spectrum.amplitude_v[0], 0.0, 1e-12);

    CHECK(update(9, 1, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.spectrum.amplitude_v[200], 0.6, 1e-7);
    CLOSE(model.spectrum.amplitude_v[100], 0.0, 1e-7);

    puts("test_controls_while_stopped: PASS");
}

static void test_probe_and_scale(void)
{
    reset();
    fill(0, 100, 0.3, 0);
    CHECK(update(1, 0, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.peak_connector_v, 0.3, 1e-7);
    CLOSE(spectrum_model_voltage_max(&model), 0.5, 1e-12);

    fill(0, 100, 0.7, 0); /* Keep sequence: FFT must not rerun. */
    display.channels[0].probe_factor = 10;
    CHECK(update(1, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.probe_factor == 10);
    CLOSE(model.peak_connector_v, 0.3, 1e-7);
    CLOSE(spectrum_model_voltage_max(&model), 5.0, 1e-12);
    CHECK(!update(1, 0, WAVEFORM_WINDOW_HANN, true));

    display.channels[0].volts_per_div = 2.0;
    display.channels[0].zero_position_div = 1.0;
    CHECK(!update(1, 0, WAVEFORM_WINDOW_HANN, true));

    fill(0, 100, 0.0, 0.0);
    CHECK(update(2, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(spectrum_model_voltage_max(&model) > 0.0);

    puts("test_probe_and_scale: PASS");
}

static void test_invalid_and_recovery(void)
{
    reset();
    fill(0, 100, 0.5, 0.0);
    CHECK(update(1, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(update(1, 4, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.status == SPECTRUM_INVALID_DATA);
    CHECK(update(1, 0, WAVEFORM_WINDOW_COUNT, true));
    CHECK(model.status == SPECTRUM_INVALID_DATA);
    CHECK(update(1, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.status == SPECTRUM_READY);

    data.channels[0].samples[0] = NAN;
    CHECK(update(2, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.status == SPECTRUM_INVALID_DATA);
    fill(0, 100, 0.5, 0.0);
    CHECK(update(3, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.status == SPECTRUM_READY);
    CLOSE(model.spectrum.amplitude_v[100], 0.5, 1e-7);

    puts("test_invalid_and_recovery: PASS");
}

static void test_averaging(void)
{
    reset();
    CHECK(spectrum_model_set_average(&model, 4));
    fill(0, 100, 1, 0);
    CHECK(update(1, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.average.count == 1);
    fill(0, 100, 3, 0);
    CHECK(update(2, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.average.count == 2);
    CLOSE(model.spectrum.amplitude_v[100], sqrt(5), 3e-7);
    CHECK(!update(2, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.average.count == 2);
    display.channels[0].probe_factor = 10;
    CHECK(update(2, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.average.count == 2);
    CLOSE(model.spectrum.amplitude_v[100], sqrt(5), 3e-7);

    CHECK(update(2, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 1);
    CLOSE(model.spectrum.amplitude_v[100], 3, 3e-7);
    CHECK(update(3, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 2);
    data.sample_interval_s = 1.0/8192;
    CHECK(update(4, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 1);

    CHECK(update(5, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 2);
    display.channels[0].volts_per_div *= 2;
    CHECK(update(6, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 1);
    CHECK(update(7, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 2);
    data.channels[1].valid = true;
    CHECK(update(8, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 1);

    CHECK(update(9, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 2);
    spectrum_model_reset_average(&model);
    CHECK(update(9, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 1);
    CHECK(spectrum_model_set_average(&model, 16));
    CHECK(update(9, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 1 && model.average.length == 16);

    data.channels[0].samples[0] = NAN;
    CHECK(update(10, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.status == SPECTRUM_INVALID_DATA && model.average.count == 0);
    fill(0, 100, 2, 0);
    CHECK(update(11, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 1);
    CHECK(spectrum_model_set_average(&model, 0));
    CHECK(update(11, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CHECK(model.average.count == 0);
    CLOSE(model.spectrum.amplitude_v[100], 2, 3e-7);

    puts("test_averaging: PASS");
}

static void test_max_hold(void)
{
    reset();
    CHECK(spectrum_model_set_average(&model, 4));
    fill(0, 100, 1, 0);
    CHECK(update(1, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(!model.hold.valid);
    spectrum_model_set_max_hold(&model, true);
    CHECK(model.hold.valid && model.average.count == 1);
    fill(0, 100, 3, 0);
    CHECK(update(2, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.average.count == 2);
    CLOSE(model.spectrum.amplitude_v[100], sqrt(5), 3e-7);
    CLOSE(model.hold.spectrum.amplitude_v[100], 3, 3e-7);
    fill(0, 200, 2, 0);
    CHECK(update(3, 0, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.hold.spectrum.amplitude_v[100], 3, 3e-7);
    CLOSE(model.hold.spectrum.amplitude_v[200], 2, 3e-7);
    CHECK(model.average.count == 3);

    /* Resetting average reuses raw FFT without clearing hold. */
    spectrum_model_reset_average(&model);
    CHECK(update(3, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.average.count == 1);
    CLOSE(model.spectrum.amplitude_v[200], 2, 3e-7);
    CLOSE(model.hold.spectrum.amplitude_v[100], 3, 3e-7);
    CHECK(spectrum_model_set_average(&model, 16));
    CHECK(update(3, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.average.count == 1);
    CLOSE(model.hold.spectrum.amplitude_v[100], 3, 3e-7);
    fill(0, 200, .5, 0);
    CHECK(update(4, 0, WAVEFORM_WINDOW_HANN, true));
    CHECK(model.average.count == 2);
    double average_before = model.spectrum.amplitude_v[200];
    spectrum_model_reset_hold(&model);
    CHECK(model.average.count == 2);
    CLOSE(model.spectrum.amplitude_v[200], average_before, 1e-12);
    CLOSE(model.hold.spectrum.amplitude_v[100], 0, 3e-7);
    CLOSE(model.hold.spectrum.amplitude_v[200], .5, 3e-7);
    CHECK(!update(4, 0, WAVEFORM_WINDOW_HANN, true));
    display.channels[0].probe_factor = 10;
    CHECK(update(4, 0, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.hold.spectrum.amplitude_v[200], .5, 3e-7);
    CHECK(model.average.count == 2);

    /* A stale frame with unchanged sequence cannot modify either cache. */
    fill(0, 200, 9, 0);
    CHECK(!update(4, 0, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.hold.spectrum.amplitude_v[200], .5, 3e-7);
    spectrum_model_reset_average(&model);
    CHECK(update(4, 0, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.spectrum.amplitude_v[200], .5, 3e-7);
    CLOSE(model.hold.spectrum.amplitude_v[200], .5, 3e-7);

    CHECK(update(5, 0, WAVEFORM_WINDOW_HANN, true));
    CLOSE(model.hold.spectrum.amplitude_v[200], 9, 3e-7);
    fill(0, 200, 1, 0);
    CHECK(update(6, 0, WAVEFORM_WINDOW_BLACKMAN, true));
    CLOSE(model.hold.spectrum.amplitude_v[200], 1, 3e-7);
    CHECK(update(7, 0, WAVEFORM_WINDOW_BLACKMAN, false));
    CHECK(model.average.count == 1);
    data.sample_interval_s = 1.0/8192;
    CHECK(update(8, 0, WAVEFORM_WINDOW_BLACKMAN, false));
    CHECK(model.hold.spectrum.bin_width_hz == 2);

    fill(0, 200, .25, 0);
    display.channels[0].volts_per_div *= 2;
    CHECK(update(9, 0, WAVEFORM_WINDOW_BLACKMAN, false));
    CLOSE(model.hold.spectrum.amplitude_v[200], .25, 3e-7);
    data.channels[1].valid = true;
    CHECK(update(10, 0, WAVEFORM_WINDOW_BLACKMAN, false));
    CHECK(model.average.count == 1);
    display.channels[1].visible = true;
    fill(1, 300, .75, 0);
    CHECK(update(11, 1, WAVEFORM_WINDOW_BLACKMAN, false));
    CLOSE(model.hold.spectrum.amplitude_v[200], 0, 3e-7);
    CLOSE(model.hold.spectrum.amplitude_v[300], .75, 3e-7);
    data.channels[1].samples[0] = NAN;
    CHECK(update(12, 1, WAVEFORM_WINDOW_BLACKMAN, false));
    CHECK(!model.hold.valid && model.max_hold_enabled);
    fill(1, 300, .5, 0);
    CHECK(update(13, 1, WAVEFORM_WINDOW_BLACKMAN, false));
    CLOSE(model.hold.spectrum.amplitude_v[300], .5, 3e-7);
    spectrum_model_set_max_hold(&model, false);
    CHECK(!model.hold.valid && model.average.count == 1);
    puts("test_max_hold: PASS (raw peaks, independent resets, cache and config)");
}

int main(void)
{
    test_availability();
    test_frame_cache();
    test_controls_while_stopped();
    test_probe_and_scale();
    test_invalid_and_recovery();
    test_averaging();
    test_max_hold();
    puts("\nAll spectrum model tests passed.");
    return EXIT_SUCCESS;
}
