#include <glib.h>
#include <math.h>

#include "acquisition_worker.h"
#include "acquisition_config.h"
#include "waveform_mailbox.h"
#include "source_simulator.h"

#define TEST_TIMEOUT_US (3 * G_TIME_SPAN_SECOND)
#define QUIET_PERIOD_US 100000


typedef struct {

    waveform_mailbox_t mailbox;

    source_simulator_t simulator;

    acquisition_worker_t *worker;

    waveform_data_t frame;

    uint64_t sequence;

} fixture_t;


static void fixture_setup(
    fixture_t *fixture,
    gconstpointer user_data)
{
    (void)user_data;

    fixture->sequence = 0;

    waveform_mailbox_init(
        &fixture->mailbox);

    waveform_data_init(
        &fixture->frame);

    source_simulator_init(
        &fixture->simulator);

    acquisition_source_t source =
        source_simulator_get_source(
            &fixture->simulator);

    fixture->worker =
        acquisition_worker_create(
            &fixture->mailbox,
            &source);

    g_assert_nonnull(fixture->worker);

    g_assert_true(
        acquisition_worker_start(
            fixture->worker));
}


static void fixture_teardown(
    fixture_t *fixture,
    gconstpointer user_data)
{
    (void)user_data;

    acquisition_worker_destroy(
        fixture->worker);

    waveform_mailbox_destroy(
        &fixture->mailbox);
}


static bool read_latest(
    fixture_t *fixture)
{
    return waveform_mailbox_read_latest(
        &fixture->mailbox,
        &fixture->frame,
        &fixture->sequence);
}


static void wait_for_sequence(
    fixture_t *fixture,
    uint64_t target)
{
    gint64 deadline =
        g_get_monotonic_time() +
        TEST_TIMEOUT_US;

    while (fixture->sequence < target) {

        read_latest(fixture);

        if (fixture->sequence >= target)
            return;

        g_assert_true(
            g_get_monotonic_time() < deadline);

        g_usleep(1000);
    }
}


static void wait_for_mode(
    fixture_t *fixture,
    acquisition_mode_t mode)
{
    gint64 deadline =
        g_get_monotonic_time() +
        TEST_TIMEOUT_US;

    while (acquisition_worker_get_mode(
               fixture->worker) != mode) {

        g_assert_true(
            g_get_monotonic_time() < deadline);

        g_usleep(1000);
    }
}


static void assert_no_new_frames(
    fixture_t *fixture)
{
    uint64_t sequence =
        fixture->sequence;

    gint64 deadline =
        g_get_monotonic_time() +
        QUIET_PERIOD_US;

    do {
        g_assert_false(
            read_latest(fixture));

        g_assert_cmpuint(
            fixture->sequence,
            ==, sequence);

        g_usleep(1000);

    } while (
        g_get_monotonic_time() < deadline);
}

static void test_initial_state(
    fixture_t *fixture,
    gconstpointer user_data)
{
    (void)user_data;

    g_assert_cmpint(
        acquisition_worker_get_mode(
            fixture->worker),
        ==,
        ACQUISITION_STOPPED);

    assert_no_new_frames(fixture);
}

static void test_run_stop(
    fixture_t *fixture,
    gconstpointer user_data)
{
    (void)user_data;

    acquisition_worker_set_mode(
        fixture->worker,
        ACQUISITION_RUNNING);

    wait_for_sequence(fixture, 5);

    g_assert_cmpint(
        acquisition_worker_get_mode(
            fixture->worker),
        ==,
        ACQUISITION_RUNNING);

    acquisition_worker_set_mode(
        fixture->worker,
        ACQUISITION_STOPPED);

    /*
     * Consume any frame published before
     * the STOP command was processed.
     */

    read_latest(fixture);

    assert_no_new_frames(fixture);

    /* Resume acquisition. */

    uint64_t target =
        fixture->sequence + 5;

    acquisition_worker_set_mode(
        fixture->worker,
        ACQUISITION_RUNNING);

    wait_for_sequence(fixture, target);
}

static void test_single(
    fixture_t *fixture,
    gconstpointer user_data)
{
    (void)user_data;

    for (unsigned i = 0; i < 5; i++) {

        uint64_t target =
            fixture->sequence + 1;

        acquisition_worker_set_mode(
            fixture->worker,
            ACQUISITION_SINGLE);

        wait_for_sequence(
            fixture, target);

        wait_for_mode(
            fixture,
            ACQUISITION_STOPPED);

        g_assert_cmpuint(
            fixture->sequence,
            ==, target);

        assert_no_new_frames(fixture);
    }
}

static void test_configuration(
    fixture_t *fixture,
    gconstpointer user_data)
{
    (void)user_data;

    acquisition_config_t config;

    acquisition_config_init(&config);

    config.seconds_per_div = 1e-3;

    config.channels[0].enabled = false;
    config.channels[1].enabled = true;
    config.channels[2].enabled = true;
    config.channels[3].enabled = false;

    config.trigger.source = 1;

    g_assert_true(
        acquisition_worker_set_config(
            fixture->worker,
            &config));

    acquisition_config_t received;

    g_assert_true(
        acquisition_worker_get_config(
            fixture->worker,
            &received));

    g_assert_cmpfloat(
        received.seconds_per_div,
        ==,
        config.seconds_per_div);

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        g_assert_cmpint(
            received.channels[ch].enabled,
            ==,
            config.channels[ch].enabled);
    }

    /*
     * Changing configuration while stopped
     * must not initiate acquisition.
     */

    assert_no_new_frames(fixture);

    acquisition_worker_set_mode(
        fixture->worker,
        ACQUISITION_SINGLE);

    wait_for_sequence(fixture, 1);

    wait_for_mode(
        fixture,
        ACQUISITION_STOPPED);

    g_assert_cmpuint(
        fixture->frame.sample_count,
        ==,
        WAVEFORM_MAX_SAMPLES);

    g_assert_cmpfloat_with_epsilon(
        fixture->frame.sample_interval_s,
        4e-6,
        1e-12);

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        g_assert_cmpint(
            fixture->frame.channels[ch].valid,
            ==,
            config.channels[ch].enabled);
    }
}

static void test_invalid_configuration(
    fixture_t *fixture,
    gconstpointer user_data)
{
    (void)user_data;

    acquisition_config_t config;
    acquisition_config_t original;
    acquisition_config_t received;

    g_assert_true(
        acquisition_worker_get_config(
            fixture->worker,
            &original));

    config = original;
    config.seconds_per_div = 0.0;

    g_assert_false(
        acquisition_worker_set_config(
            fixture->worker,
            &config));

    config = original;
    config.seconds_per_div = NAN;

    g_assert_false(
        acquisition_worker_set_config(
            fixture->worker,
            &config));

    config = original;
    config.channels[0].volts_per_div = -1.0;

    g_assert_false(
        acquisition_worker_set_config(
            fixture->worker,
            &config));

    config = original;
    config.channels[0].position_div = 5.0;

    g_assert_false(
        acquisition_worker_set_config(
            fixture->worker,
            &config));

    config = original;
    config.trigger.source =
        WAVEFORM_MAX_CHANNELS;

    g_assert_false(
        acquisition_worker_set_config(
            fixture->worker,
            &config));

    /*
     * Rejected configurations must not
     * modify the pending configuration.
     */

    g_assert_true(
        acquisition_worker_get_config(
            fixture->worker,
            &received));

    g_assert_cmpfloat(
        received.seconds_per_div,
        ==,
        original.seconds_per_div);

    g_assert_cmpfloat(
        received.channels[0].volts_per_div,
        ==,
        original.channels[0].volts_per_div);

    g_assert_cmpfloat(
        received.channels[0].position_div,
        ==,
        original.channels[0].position_div);

    g_assert_cmpuint(
        received.trigger.source,
        ==,
        original.trigger.source);

    assert_no_new_frames(fixture);
}

static void test_config_while_running(
    fixture_t *fixture,
    gconstpointer user_data)
{
    (void)user_data;

    acquisition_config_t config;

    acquisition_config_init(&config);

    acquisition_worker_set_mode(
        fixture->worker,
        ACQUISITION_RUNNING);

    wait_for_sequence(fixture, 3);

    /*
     * Simulate rapid changes of
     * acquisition settings.
     */

    for (unsigned i = 1; i <= 100; i++) {

        config.seconds_per_div =
            (double)i * 1e-6;

        g_assert_true(
            acquisition_worker_set_config(
                fixture->worker,
                &config));
    }

    /* Final requested configuration. */

    config.seconds_per_div = 2e-3;

    config.channels[0].enabled = false;
    config.channels[1].enabled = true;

    config.trigger.source = 1;

    g_assert_true(
        acquisition_worker_set_config(
            fixture->worker,
            &config));

    /*
     * Drain the mailbox, then wait
     * for a newly published frame.
     */

    read_latest(fixture);

    wait_for_sequence(
        fixture,
        fixture->sequence + 1);

    g_assert_cmpfloat_with_epsilon(
        fixture->frame.sample_interval_s,
        8e-6,
        1e-12);

    g_assert_false(
        fixture->frame.channels[0].valid);

    g_assert_true(
        fixture->frame.channels[1].valid);
}

static void test_restart(
    fixture_t *fixture,
    gconstpointer user_data)
{
    (void)user_data;

    acquisition_worker_set_mode(
        fixture->worker,
        ACQUISITION_RUNNING);

    wait_for_sequence(fixture, 3);

    acquisition_worker_stop(
        fixture->worker);

    read_latest(fixture);

    assert_no_new_frames(fixture);

    g_assert_true(
        acquisition_worker_start(
            fixture->worker));

    g_assert_cmpint(
        acquisition_worker_get_mode(
            fixture->worker),
        ==,
        ACQUISITION_STOPPED);

    assert_no_new_frames(fixture);

    uint64_t target =
        fixture->sequence + 1;

    acquisition_worker_set_mode(
        fixture->worker,
        ACQUISITION_SINGLE);

    wait_for_sequence(fixture, target);

    wait_for_mode(
        fixture,
        ACQUISITION_STOPPED);

    g_assert_cmpuint(
        fixture->sequence,
        ==, target);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add(
        "/acquisition/initial_state",
        fixture_t, NULL,
        fixture_setup,
        test_initial_state,
        fixture_teardown);

    g_test_add(
        "/acquisition/run_stop",
        fixture_t, NULL,
        fixture_setup,
        test_run_stop,
        fixture_teardown);

    g_test_add(
        "/acquisition/single",
        fixture_t, NULL,
        fixture_setup,
        test_single,
        fixture_teardown);

    g_test_add(
        "/acquisition/configuration",
        fixture_t, NULL,
        fixture_setup,
        test_configuration,
        fixture_teardown);

    g_test_add(
        "/acquisition/invalid_configuration",
        fixture_t, NULL,
        fixture_setup,
        test_invalid_configuration,
        fixture_teardown);

    g_test_add(
        "/acquisition/config_while_running",
        fixture_t, NULL,
        fixture_setup,
        test_config_while_running,
        fixture_teardown);

    g_test_add(
        "/acquisition/restart",
        fixture_t, NULL,
        fixture_setup,
        test_restart,
        fixture_teardown);

    return g_test_run();
}


