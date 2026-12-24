#include "waveform_mailbox.h"


void waveform_mailbox_init(
    waveform_mailbox_t *mailbox)
{
    g_mutex_init(&mailbox->mutex);

    waveform_data_init(&mailbox->frame);

    mailbox->sequence = 0;
    mailbox->valid = false;
}


void waveform_mailbox_destroy(
    waveform_mailbox_t *mailbox)
{
    g_mutex_clear(&mailbox->mutex);
}


void waveform_mailbox_publish(
    waveform_mailbox_t *mailbox,
    const waveform_data_t *frame)
{
    g_mutex_lock(&mailbox->mutex);

    mailbox->frame = *frame;

    mailbox->sequence++;

    mailbox->valid = true;

    g_mutex_unlock(&mailbox->mutex);
}


bool waveform_mailbox_read_latest(
    waveform_mailbox_t *mailbox,
    waveform_data_t *frame,
    uint64_t *last_sequence)
{
    bool updated = false;

    g_mutex_lock(&mailbox->mutex);

    if (mailbox->valid &&
        mailbox->sequence != *last_sequence) {

        *frame = mailbox->frame;

        *last_sequence = mailbox->sequence;

        updated = true;
    }

    g_mutex_unlock(&mailbox->mutex);

    return updated;
}
