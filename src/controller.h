#ifndef CONTROLLER_H
#define CONTROLLER_H

#include <gtk/gtk.h>
#include <stdbool.h>

#include "waveform_data.h"

typedef struct controller controller_t;

controller_t *controller_create(
    GtkWidget *waveform,
    bool use_hantek);

void controller_destroy(
    controller_t *controller);

void controller_set_channel_visible(
    controller_t *controller,
    unsigned channel,
    bool visible);

void controller_set_channel_scale(
    controller_t *controller,
    unsigned channel,
    double volts_per_div);

void controller_set_channel_position(
    controller_t *controller,
    unsigned channel,
    double position_div);

void controller_set_timebase(
    controller_t *controller,
    double seconds_per_div);

void controller_set_horizontal_position(
    controller_t *controller,
    double position_div);

bool controller_get_display(
    const controller_t *controller,
    waveform_display_t *display);

void controller_run(
    controller_t *controller);

void controller_stop(
    controller_t *controller);

void controller_single(
    controller_t *controller);
#endif
