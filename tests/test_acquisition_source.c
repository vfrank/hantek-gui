#include <glib.h>

#include "acquisition_worker.h"
#include "source_mock.h"

#define TEST_TIMEOUT_US (3 * G_TIME_SPAN_SECOND)


typedef struct {

    waveform_mailbox_t mailbox;

    source_mock_t mock;

    acquisition_worker_t *worker;

    waveform_data_t frame;

    uint64_t sequence;

} fixture_t;


static void fixture_setup(
    fixture_t *f,
    gconstpointer user_data)
{
    (void)user_data;

    f->sequence = 0;

    waveform_mailbox_init(&f->mailbox);

    waveform_data_init(&f->frame);

    source_mock_init(&f->mock);

    acquisition_source_t source =
        source_mock_get_source(&f->mock);

    f->worker =
        acquisition_worker_create(
            &f->mailbox,
            &source);

    g_assert_nonnull(f->worker);

    g_assert_true(
        acquisition_worker_start(
            f->worker));
}


static void fixture_teardown(
    fixture_t *f,
    gconstpointer user_data)
{
    (void)user_data;

    acquisition_worker_destroy(
        f->worker);

    waveform_mailbox_destroy(
        &f->mailbox);
}


static bool read_latest(fixture_t *f)
{
    return waveform_mailbox_read_latest(
        &f->mailbox,
        &f->frame,
        &f->sequence);
}


static void wait_for_sequence(
    fixture_t *f,
    uint64_t target)
{
    gint64 deadline =
        g_get_monotonic_time() +
        TEST_TIMEOUT_US;

    while (f->sequence < target) {

        read_latest(f);

        if (f->sequence >= target)
            return;

        g_assert_true(
            g_get_monotonic_time() < deadline);

        g_usleep(1000);
    }
}


static void wait_for_stopped(
    fixture_t *f)
{
    gint64 deadline =
        g_get_monotonic_time() +
        TEST_TIMEOUT_US;

    while (acquisition_worker_get_mode(
               f->worker) !=
               ACQUISITION_STOPPED) {

        g_assert_true(
            g_get_monotonic_time() < deadline);

        g_usleep(1000);
    }
}


static void acquire_single(fixture_t *f)
{
    uint64_t target = f->sequence + 1;

    acquisition_worker_set_mode(
        f->worker,
        ACQUISITION_SINGLE);

    wait_for_sequence(f, target);

    wait_for_stopped(f);

    g_assert_cmpuint(
        f->sequence, ==, target);
}

static void test_config_cache(
    fixture_t *f,
    gconstpointer user_data)
{
    (void)user_data;

    for (unsigned i = 0; i < 5; i++)
        acquire_single(f);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.open_calls),
        ==, 1);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.configure_calls),
        ==, 1);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.capture_calls),
        ==, 5);

    acquisition_config_t config;

    g_assert_true(
        acquisition_worker_get_config(
            f->worker,
            &config));

    config.seconds_per_div = 1e-3;

    g_assert_true(
        acquisition_worker_set_config(
            f->worker,
            &config));

    acquire_single(f);
    acquire_single(f);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.open_calls),
        ==, 1);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.configure_calls),
        ==, 2);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.capture_calls),
        ==, 7);
}

static void test_timeout_recovery(
    fixture_t *f,
    gconstpointer user_data)
{
    (void)user_data;

    g_atomic_int_set(
        &f->mock.next_capture_error,
        ACQUISITION_ERR_TIMEOUT);

    acquire_single(f);

    g_assert_cmpuint(
        f->sequence, ==, 1);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.capture_calls),
        ==, 2);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.open_calls),
        ==, 1);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.configure_calls),
        ==, 1);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.close_calls),
        ==, 0);

    g_assert_cmpint(
        acquisition_worker_get_last_error(
            f->worker),
        ==, ACQUISITION_OK);
}

static void test_io_recovery(
    fixture_t *f,
    gconstpointer user_data)
{
    (void)user_data;

    acquire_single(f);

    g_atomic_int_set(
        &f->mock.next_capture_error,
        ACQUISITION_ERR_IO);

    acquisition_worker_set_mode(
        f->worker,
        ACQUISITION_SINGLE);

    wait_for_stopped(f);

    g_assert_cmpint(
        acquisition_worker_get_last_error(
            f->worker),
        ==, ACQUISITION_ERR_IO);

    g_assert_false(read_latest(f));

    g_assert_cmpuint(
        f->sequence, ==, 1);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.close_calls),
        ==, 1);

    /* Reopen and acquire again. */

    acquire_single(f);

    g_assert_cmpuint(
        f->sequence, ==, 2);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.open_calls),
        ==, 2);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.configure_calls),
        ==, 2);

    g_assert_cmpint(
        acquisition_worker_get_last_error(
            f->worker),
        ==, ACQUISITION_OK);
}

static void test_open_failure(
    fixture_t *f,
    gconstpointer user_data)
{
    (void)user_data;

    g_atomic_int_set(
        &f->mock.next_open_error,
        ACQUISITION_ERR_DISCONNECTED);

    acquisition_worker_set_mode(
        f->worker,
        ACQUISITION_SINGLE);

    wait_for_stopped(f);

    g_assert_cmpint(
        acquisition_worker_get_last_error(
            f->worker),
        ==, ACQUISITION_ERR_DISCONNECTED);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.configure_calls),
        ==, 0);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.capture_calls),
        ==, 0);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.close_calls),
        ==, 0);

    g_assert_false(read_latest(f));

    acquire_single(f);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.open_calls),
        ==, 2);
}

static void test_config_failure(
    fixture_t *f,
    gconstpointer user_data)
{
    (void)user_data;

    g_atomic_int_set(
        &f->mock.next_configure_error,
        ACQUISITION_ERR_IO);

    acquisition_worker_set_mode(
        f->worker,
        ACQUISITION_SINGLE);

    wait_for_stopped(f);

    g_assert_cmpint(
        acquisition_worker_get_last_error(
            f->worker),
        ==, ACQUISITION_ERR_IO);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.capture_calls),
        ==, 0);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.close_calls),
        ==, 1);

    g_assert_false(read_latest(f));

    acquire_single(f);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.open_calls),
        ==, 2);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.configure_calls),
        ==, 2);
}


static void test_lifecycle(
    fixture_t *f,
    gconstpointer user_data)
{
    (void)user_data;

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.open_calls),
        ==, 0);

    acquire_single(f);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.close_calls),
        ==, 0);

    acquisition_worker_stop(
        f->worker);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.close_calls),
        ==, 1);

    g_assert_true(
        acquisition_worker_start(
            f->worker));

    acquire_single(f);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.open_calls),
        ==, 2);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.configure_calls),
        ==, 2);

    acquisition_worker_stop(
        f->worker);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.close_calls),
        ==, 2);

    /* Repeated stop must be harmless. */

    acquisition_worker_stop(
        f->worker);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.close_calls),
        ==, 2);
}

static void test_config_timeout(
    fixture_t *f,
    gconstpointer user_data)
{
    (void)user_data;

    g_atomic_int_set(
        &f->mock.next_configure_error,
        ACQUISITION_ERR_TIMEOUT);

    acquisition_worker_set_mode(
        f->worker,
        ACQUISITION_SINGLE);

    wait_for_stopped(f);

    g_assert_cmpint(
        acquisition_worker_get_last_error(
            f->worker),
        ==, ACQUISITION_ERR_TIMEOUT);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.capture_calls),
        ==, 0);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.close_calls),
        ==, 1);

    g_assert_false(read_latest(f));

    /* Verify recovery. */

    acquire_single(f);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.open_calls),
        ==, 2);

    g_assert_cmpint(
        g_atomic_int_get(
            &f->mock.configure_calls),
        ==, 2);

    g_assert_cmpint(
        acquisition_worker_get_last_error(
            f->worker),
        ==, ACQUISITION_OK);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add(
        "/source/config_cache",
        fixture_t, NULL,
        fixture_setup,
        test_config_cache,
        fixture_teardown);

    g_test_add(
        "/source/timeout_recovery",
        fixture_t, NULL,
        fixture_setup,
        test_timeout_recovery,
        fixture_teardown);

    g_test_add(
        "/source/io_recovery",
        fixture_t, NULL,
        fixture_setup,
        test_io_recovery,
        fixture_teardown);

    g_test_add(
        "/source/open_failure",
        fixture_t, NULL,
        fixture_setup,
        test_open_failure,
        fixture_teardown);

    g_test_add(
        "/source/config_failure",
        fixture_t, NULL,
        fixture_setup,
        test_config_failure,
        fixture_teardown);

    g_test_add(
        "/source/lifecycle",
        fixture_t, NULL,
        fixture_setup,
        test_lifecycle,
        fixture_teardown);

    g_test_add(
          "/source/config_timeout",
          fixture_t, NULL,
          fixture_setup,
          test_config_timeout,
          fixture_teardown);

    return g_test_run();
}
