#ifndef WAVEFORM_MAILBOX_H
#define WAVEFORM_MAILBOX_H

#include <glib.h>
#include <stdbool.h>
#include <stdint.h>

#include "waveform_data.h"

typedef struct {
    GMutex mutex;

    waveform_data_t frame;

    uint64_t sequence;
    bool valid;

} waveform_mailbox_t;


void waveform_mailbox_init(
    waveform_mailbox_t *mailbox);

void waveform_mailbox_destroy(
    waveform_mailbox_t *mailbox);

void waveform_mailbox_publish(
    waveform_mailbox_t *mailbox,
    const waveform_data_t *frame);

bool waveform_mailbox_read_latest(
    waveform_mailbox_t *mailbox,
    waveform_data_t *frame,
    uint64_t *last_sequence);

#endif
