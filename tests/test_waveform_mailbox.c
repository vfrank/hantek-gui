#include <glib.h>

#include "waveform_mailbox.h"

#define TEST_FRAME_COUNT 10000


static void test_basic(void)
{
    waveform_mailbox_t mailbox;

    waveform_data_t tx;
    waveform_data_t rx;

    uint64_t sequence = 0;

    waveform_mailbox_init(&mailbox);
    waveform_data_init(&tx);
    waveform_data_init(&rx);

    /* Empty mailbox. */

    g_assert_false(
        waveform_mailbox_read_latest(
            &mailbox, &rx, &sequence));

    /* Publish first frame. */

    tx.sample_count = 1;
    tx.channels[0].valid = true;
    tx.channels[0].samples[0] = 1.25f;

    waveform_mailbox_publish(
        &mailbox, &tx);

    g_assert_true(
        waveform_mailbox_read_latest(
            &mailbox, &rx, &sequence));

    g_assert_cmpuint(sequence, ==, 1);
    g_assert_cmpuint(rx.sample_count, ==, 1);

    g_assert_cmpfloat(
        rx.channels[0].samples[0],
        ==, 1.25f);

    /* Reading the same frame again. */

    g_assert_false(
        waveform_mailbox_read_latest(
            &mailbox, &rx, &sequence));

    /* Publish two frames without reading. */

    tx.channels[0].samples[0] = 2.0f;

    waveform_mailbox_publish(
        &mailbox, &tx);

    tx.channels[0].samples[0] = 3.0f;

    waveform_mailbox_publish(
        &mailbox, &tx);

    /* Only the latest frame is returned. */

    g_assert_true(
        waveform_mailbox_read_latest(
            &mailbox, &rx, &sequence));

    g_assert_cmpuint(sequence, ==, 3);

    g_assert_cmpfloat(
        rx.channels[0].samples[0],
        ==, 3.0f);

    waveform_mailbox_destroy(&mailbox);
}

static gpointer producer_thread(
    gpointer user_data)
{
    waveform_mailbox_t *mailbox =
        user_data;

    waveform_data_t frame;

    waveform_data_init(&frame);

    frame.sample_count =
        WAVEFORM_MAX_SAMPLES;

    frame.channels[0].valid = true;

    for (unsigned n = 1;
         n <= TEST_FRAME_COUNT;
         n++) {

        for (unsigned i = 0;
             i < WAVEFORM_MAX_SAMPLES;
             i++) {

            frame.channels[0].samples[i] =
                (float)n;
        }

        waveform_mailbox_publish(
            mailbox, &frame);
    }

    return NULL;
}


static void test_concurrent(void)
{
    waveform_mailbox_t mailbox;
    waveform_data_t frame;

    uint64_t sequence = 0;
    unsigned received = 0;

    waveform_mailbox_init(&mailbox);

    GThread *producer =
        g_thread_new(
            "producer",
            producer_thread,
            &mailbox);

    gint64 deadline =
        g_get_monotonic_time() +
        10 * G_TIME_SPAN_SECOND;

    while (sequence < TEST_FRAME_COUNT) {

        g_assert_true(
            g_get_monotonic_time() < deadline);

        if (!waveform_mailbox_read_latest(
                &mailbox,
                &frame,
                &sequence)) {

            g_usleep(100);
            continue;
        }

        received++;

        g_assert_cmpuint(
            frame.sample_count,
            ==,
            WAVEFORM_MAX_SAMPLES);

        g_assert_true(
            frame.channels[0].valid);

        for (unsigned i = 0;
             i < frame.sample_count;
             i++) {

            g_assert_cmpfloat(
                frame.channels[0].samples[i],
                ==,
                (float)sequence);
        }
    }

    g_thread_join(producer);

    g_test_message(
        "Published: %u, received: %u",
        TEST_FRAME_COUNT,
        received);

    g_assert_cmpuint(
        sequence, ==, TEST_FRAME_COUNT);

    waveform_mailbox_destroy(&mailbox);
}


int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func(
        "/mailbox/basic",
        test_basic);

    g_test_add_func(
        "/mailbox/concurrent",
        test_concurrent);

    return g_test_run();
}
