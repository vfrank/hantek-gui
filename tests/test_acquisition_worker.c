#include <glib.h>
#include <math.h>

#include "acquisition_worker.h"
#include "acquisition_config.h"
#include "waveform_mailbox.h"
#include "source_simulator.h"
#include "source_mock.h"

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

typedef struct {

    waveform_mailbox_t mailbox;
    source_mock_t mock;
    acquisition_worker_t *worker;

} calibration_fixture_t;


static void calibration_setup(
    calibration_fixture_t *fixture, gconstpointer user_data)
{
    (void)user_data;

    waveform_mailbox_init(&fixture->mailbox);
    source_mock_init(&fixture->mock);

    acquisition_source_t source =
        source_mock_get_source(&fixture->mock);

    fixture->worker = acquisition_worker_create(
        &fixture->mailbox, &source);

    g_assert_nonnull(fixture->worker);
    g_assert_true(acquisition_worker_start(fixture->worker));
}


static void calibration_teardown(
    calibration_fixture_t *fixture, gconstpointer user_data)
{
    (void)user_data;

    g_atomic_int_set(&fixture->mock.calibration_blocked, 0);
    g_atomic_int_set(&fixture->mock.capture_blocked, 0);
    acquisition_worker_destroy(fixture->worker);
    waveform_mailbox_destroy(&fixture->mailbox);
}


static acquisition_calibration_status_t wait_for_calibration(
    calibration_fixture_t *fixture,
    acquisition_calibration_state_t expected)
{
    gint64 deadline = g_get_monotonic_time() + TEST_TIMEOUT_US;

    for (;;) {

        acquisition_calibration_status_t status;
        g_assert_true(acquisition_worker_get_calibration_status(
            fixture->worker, &status));

        if (status.state == expected)
            return status;

        g_assert_true(status.state == ACQUISITION_CALIBRATION_PENDING ||
                      status.state == ACQUISITION_CALIBRATION_RUNNING);

        g_assert_true(g_get_monotonic_time() < deadline);
        g_usleep(1000);
    }
}


static void wait_for_calls(gint *counter, int count)
{
    gint64 deadline = g_get_monotonic_time() + TEST_TIMEOUT_US;

    while (g_atomic_int_get(counter) < count) {

        g_assert_true(g_get_monotonic_time() < deadline);
        g_usleep(1000);
    }
}


static void check_zero_status(
    acquisition_worker_t *worker, bool available,
    unsigned count, bool unsaved)
{
    acquisition_zero_status_t status;
    g_assert_true(acquisition_worker_get_zero_status(worker, &status));
    g_assert_cmpint(status.available, ==, available);
    g_assert_cmpint(status.unsaved, ==, unsaved);
    g_assert_cmpuint(status.valid_coefficients, ==, count);
    g_assert_cmpuint(status.total_coefficients, ==, available ? 288 : 0);
    g_assert_cmpint(status.timestamp, ==, count ? 123456789 : 0);

    for (unsigned m = 0; m < 3; m++)
        for (unsigned bw = 0; bw < 2; bw++)
            g_assert_cmpuint(status.valid_by_mode_bw[m][bw], ==,
                count == 288 || (count == 48 && m == 2 && bw == 0)
                ? 48 : 0);
}


static void test_zero_status(
    calibration_fixture_t *fixture, gconstpointer user_data)
{
    (void)user_data;
    acquisition_worker_t *worker = fixture->worker;
    source_mock_t *mock = &fixture->mock;

    check_zero_status(worker, false, 0, false);
    g_assert_false(acquisition_worker_get_zero_status(worker, NULL));

    acquisition_worker_set_mode(worker, ACQUISITION_RUNNING);
    wait_for_calls(&mock->capture_calls, 1);
    check_zero_status(worker, true, 0, false);
    acquisition_worker_set_mode(worker, ACQUISITION_STOPPED);

    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_QUICK), ==, ACQUISITION_OK);
    wait_for_calibration(fixture, ACQUISITION_CALIBRATION_SUCCEEDED);
    check_zero_status(worker, true, 48, false);

    g_atomic_int_set(&mock->next_save_error, ACQUISITION_ERR_IO);
    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_FULL), ==, ACQUISITION_OK);
    wait_for_calibration(fixture, ACQUISITION_CALIBRATION_FAILED);
    check_zero_status(worker, true, 288, true);

    /* A measurement failure must preserve the active unsaved table. */
    g_atomic_int_set(&mock->next_calibration_error, ACQUISITION_ERR_TIMEOUT);
    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_FULL), ==, ACQUISITION_OK);
    wait_for_calibration(fixture, ACQUISITION_CALIBRATION_FAILED);
    check_zero_status(worker, true, 288, true);

    /* Closing the connection invalidates coverage. Reopen reloads only
     * the saved quick table, not the unsaved full table. */
    g_atomic_int_set(&mock->next_capture_error, ACQUISITION_ERR_DISCONNECTED);
    int captures = g_atomic_int_get(&mock->capture_calls);
    acquisition_worker_set_mode(worker, ACQUISITION_RUNNING);
    wait_for_calls(&mock->capture_calls, captures + 1);
    gint64 deadline = g_get_monotonic_time() + TEST_TIMEOUT_US;
    while (acquisition_worker_get_status(worker) != ACQUISITION_STATUS_ERROR) {
        g_assert_true(g_get_monotonic_time() < deadline);
        g_usleep(1000);
    }
    check_zero_status(worker, false, 0, false);

    acquisition_worker_set_mode(worker, ACQUISITION_RUNNING);
    wait_for_calls(&mock->capture_calls, captures + 2);
    check_zero_status(worker, true, 48, false);

    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_FULL), ==, ACQUISITION_OK);
    wait_for_calibration(fixture, ACQUISITION_CALIBRATION_SUCCEEDED);
    check_zero_status(worker, true, 288, false);

    acquisition_worker_stop(worker);
    check_zero_status(worker, false, 0, false);
    g_assert_true(acquisition_worker_start(worker));
    captures = g_atomic_int_get(&mock->capture_calls);
    acquisition_worker_set_mode(worker, ACQUISITION_RUNNING);
    wait_for_calls(&mock->capture_calls, captures + 1);
    check_zero_status(worker, true, 288, false);
}


static void test_calibration_success(
    calibration_fixture_t *fixture, gconstpointer user_data)
{
    (void)user_data;
    acquisition_worker_t *worker = fixture->worker;
    source_mock_t *mock = &fixture->mock;

    g_assert_true(acquisition_worker_supports_calibration(worker));

    acquisition_calibration_status_t status;
    g_assert_true(acquisition_worker_get_calibration_status(worker, &status));
    g_assert_cmpint(status.state, ==, ACQUISITION_CALIBRATION_IDLE);

    /* No prior acquisition: opening while STOPPED must work. */
    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_QUICK), ==, ACQUISITION_OK);

    status = wait_for_calibration(fixture, ACQUISITION_CALIBRATION_SUCCEEDED);
    g_assert_true(status.result.committed);
    g_assert_true(status.result.saved);
    g_assert_true(status.restore_attempted);
    g_assert_cmpint(status.restore_error, ==, ACQUISITION_OK);
    g_assert_cmpint(status.kind, ==, ACQUISITION_CALIBRATION_QUICK);
    g_assert_cmpint(g_atomic_int_get(&mock->open_calls), ==, 1);
    g_assert_cmpint(g_atomic_int_get(&mock->configure_calls), ==, 1);
    g_assert_cmpint(g_atomic_int_get(&mock->capture_calls), ==, 0);

    /* Start normal acquisition, then request a full calibration. */
    acquisition_worker_set_mode(worker, ACQUISITION_RUNNING);
    wait_for_calls(&mock->capture_calls, 2);

    g_atomic_int_set(&mock->calibration_blocked, 1);
    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_FULL), ==, ACQUISITION_OK);

    wait_for_calibration(fixture, ACQUISITION_CALIBRATION_RUNNING);
    wait_for_calls(&mock->calibration_calls, 2);

    g_assert_cmpint(g_atomic_int_get(&mock->calibration_kind),
                    ==, ACQUISITION_CALIBRATION_FULL);

    int captures = g_atomic_int_get(&mock->capture_calls);

    /* Pending/running calibration excludes all acquisition commands. */
    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_QUICK),
        ==, ACQUISITION_ERR_INVALID_STATE);

    acquisition_worker_set_mode(worker, ACQUISITION_RUNNING);
    acquisition_worker_set_mode(worker, ACQUISITION_SINGLE);

    acquisition_config_t config;
    g_assert_true(acquisition_worker_get_config(worker, &config));
    g_assert_false(acquisition_worker_set_config(worker, &config));

    g_assert_cmpint(acquisition_worker_get_mode(worker),
                    ==, ACQUISITION_STOPPED);
    g_usleep(QUIET_PERIOD_US);
    g_assert_cmpint(g_atomic_int_get(&mock->capture_calls), ==, captures);

    g_atomic_int_set(&mock->calibration_blocked, 0);

    status = wait_for_calibration(fixture, ACQUISITION_CALIBRATION_SUCCEEDED);
    g_assert_true(status.result.saved);
    g_assert_true(status.restore_attempted);
    g_assert_cmpint(g_atomic_int_get(&mock->open_calls), ==, 1);
    g_assert_cmpint(g_atomic_int_get(&mock->configure_calls), ==, 2);

    g_usleep(QUIET_PERIOD_US);
    g_assert_cmpint(g_atomic_int_get(&mock->capture_calls), ==, captures);

    acquisition_worker_set_mode(worker, ACQUISITION_SINGLE);
    wait_for_calls(&mock->capture_calls, captures + 1);
    g_assert_cmpint(g_atomic_int_get(&mock->configure_calls), ==, 2);
}


static void test_calibration_pending(
    calibration_fixture_t *fixture, gconstpointer user_data)
{
    (void)user_data;
    acquisition_worker_t *worker = fixture->worker;
    source_mock_t *mock = &fixture->mock;

    /* Hold an in-flight capture while requesting calibration. */
    g_atomic_int_set(&mock->capture_blocked, 1);
    acquisition_worker_set_mode(worker, ACQUISITION_RUNNING);
    wait_for_calls(&mock->capture_calls, 1);

    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_FULL), ==, ACQUISITION_OK);

    acquisition_calibration_status_t status;
    g_assert_true(acquisition_worker_get_calibration_status(worker, &status));
    g_assert_cmpint(status.state, ==, ACQUISITION_CALIBRATION_PENDING);
    g_assert_cmpint(g_atomic_int_get(&mock->calibration_calls), ==, 0);

    acquisition_worker_set_mode(worker, ACQUISITION_SINGLE);
    g_assert_cmpint(acquisition_worker_get_mode(worker), ==, ACQUISITION_STOPPED);

    g_atomic_int_set(&mock->capture_blocked, 0);
    status = wait_for_calibration(fixture, ACQUISITION_CALIBRATION_SUCCEEDED);
    g_assert_true(status.result.saved);

    /* The obsolete in-flight frame must never reach the mailbox. */
    waveform_data_t frame;
    waveform_data_init(&frame);
    uint64_t sequence = 0;
    g_assert_false(waveform_mailbox_read_latest(
        &fixture->mailbox, &frame, &sequence));
    g_assert_cmpint(g_atomic_int_get(&mock->capture_calls), ==, 1);
    g_assert_cmpint(g_atomic_int_get(&mock->calibration_calls), ==, 1);
}


static void test_calibration_failure(
    calibration_fixture_t *fixture, gconstpointer user_data)
{
    (void)user_data;
    acquisition_worker_t *worker = fixture->worker;
    source_mock_t *mock = &fixture->mock;

    g_atomic_int_set(&mock->next_calibration_error, ACQUISITION_ERR_TIMEOUT);
    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_FULL), ==, ACQUISITION_OK);

    acquisition_calibration_status_t status =
        wait_for_calibration(fixture, ACQUISITION_CALIBRATION_FAILED);

    g_assert_cmpint(status.error, ==, ACQUISITION_ERR_TIMEOUT);
    g_assert_false(status.result.committed);
    g_assert_false(status.result.saved);
    g_assert_true(status.restore_attempted);
    g_assert_cmpint(status.restore_error, ==, ACQUISITION_OK);
    g_assert_cmpint(g_atomic_int_get(&mock->close_calls), ==, 0);

    /* A save failure is distinct from a measurement failure. */
    g_atomic_int_set(&mock->next_save_error, ACQUISITION_ERR_IO);
    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_QUICK), ==, ACQUISITION_OK);

    status = wait_for_calibration(fixture, ACQUISITION_CALIBRATION_FAILED);
    g_assert_cmpint(status.error, ==, ACQUISITION_ERR_IO);
    g_assert_true(status.result.committed);
    g_assert_false(status.result.saved);
    g_assert_true(status.restore_attempted);
    g_assert_cmpint(status.restore_error, ==, ACQUISITION_OK);
    g_assert_cmpint(g_atomic_int_get(&mock->capture_calls), ==, 0);

    /* A failed job can be retried. */
    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_QUICK), ==, ACQUISITION_OK);
    status = wait_for_calibration(fixture, ACQUISITION_CALIBRATION_SUCCEEDED);
    g_assert_true(status.result.saved);
}


static void test_calibration_recovery(
    calibration_fixture_t *fixture, gconstpointer user_data)
{
    (void)user_data;
    acquisition_worker_t *worker = fixture->worker;
    source_mock_t *mock = &fixture->mock;

    /* Open failure: no calibration operation is called. */
    g_atomic_int_set(&mock->next_open_error, ACQUISITION_ERR_DISCONNECTED);
    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_FULL), ==, ACQUISITION_OK);

    acquisition_calibration_status_t status =
        wait_for_calibration(fixture, ACQUISITION_CALIBRATION_FAILED);
    g_assert_cmpint(status.error, ==, ACQUISITION_ERR_DISCONNECTED);
    g_assert_false(status.restore_attempted);
    g_assert_cmpint(g_atomic_int_get(&mock->calibration_calls), ==, 0);

    /* Calibration transport failure: close, no unsafe reconfigure. */
    g_atomic_int_set(&mock->next_calibration_error, ACQUISITION_ERR_IO);
    g_atomic_int_set(&mock->next_calibration_recovery, 1);

    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_FULL), ==, ACQUISITION_OK);
    status = wait_for_calibration(fixture, ACQUISITION_CALIBRATION_FAILED);
    g_assert_true(status.result.recovery_required);
    g_assert_false(status.restore_attempted);
    g_assert_cmpint(g_atomic_int_get(&mock->close_calls), ==, 1);

    /* Configuration restore failure does not hide a successful save. */
    g_atomic_int_set(&mock->next_configure_error, ACQUISITION_ERR_IO);
    g_assert_cmpint(acquisition_worker_request_calibration(
        worker, ACQUISITION_CALIBRATION_QUICK), ==, ACQUISITION_OK);
    status = wait_for_calibration(fixture, ACQUISITION_CALIBRATION_FAILED);
    g_assert_cmpint(status.error, ==, ACQUISITION_OK);
    g_assert_true(status.result.saved);
    g_assert_true(status.restore_attempted);
    g_assert_cmpint(status.restore_error, ==, ACQUISITION_ERR_IO);
    g_assert_cmpint(g_atomic_int_get(&mock->close_calls), ==, 2);

    /* Next Run reopens and configures the source normally. */
    acquisition_worker_set_mode(worker, ACQUISITION_SINGLE);
    wait_for_calls(&mock->capture_calls, 1);
    g_assert_cmpint(g_atomic_int_get(&mock->open_calls), ==, 4);
}


static void test_calibration_unsupported(
    fixture_t *fixture, gconstpointer user_data)
{
    (void)user_data;
    g_assert_false(acquisition_worker_supports_calibration(fixture->worker));
    g_assert_cmpint(acquisition_worker_request_calibration(
        fixture->worker, ACQUISITION_CALIBRATION_FULL),
        ==, ACQUISITION_ERR_UNSUPPORTED);
    assert_no_new_frames(fixture);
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

    g_test_add(
        "/acquisition/calibration_unsupported",
        fixture_t, NULL,
        fixture_setup,
        test_calibration_unsupported,
        fixture_teardown);

    g_test_add(
        "/acquisition/calibration_success",
        calibration_fixture_t, NULL,
        calibration_setup,
        test_calibration_success,
        calibration_teardown);

    g_test_add(
        "/acquisition/calibration_pending",
        calibration_fixture_t, NULL,
        calibration_setup,
        test_calibration_pending,
        calibration_teardown);

    g_test_add(
        "/acquisition/calibration_failure",
        calibration_fixture_t, NULL,
        calibration_setup,
        test_calibration_failure,
        calibration_teardown);

    g_test_add(
        "/acquisition/calibration_recovery",
        calibration_fixture_t, NULL,
        calibration_setup,
        test_calibration_recovery,
        calibration_teardown);

    g_test_add(
        "/acquisition/zero_status",
        calibration_fixture_t, NULL,
        calibration_setup,
        test_zero_status,
        calibration_teardown);

    return g_test_run();
}


