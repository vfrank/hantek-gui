#ifndef WAVEFORM_VIEW_H
#define WAVEFORM_VIEW_H

#include <gtk/gtk.h>

#include "waveform_data.h"

GtkWidget *waveform_view_new(void);

void waveform_view_set_data(
    GtkWidget *widget,
    const waveform_data_t *data);

void waveform_view_set_display(
    GtkWidget *widget,
    const waveform_display_t *display);

typedef void (*waveform_position_callback_t)(
    double position_div,
    void *user_data);

void waveform_view_set_position_callback(
    GtkWidget *widget,
    waveform_position_callback_t callback,
    void *user_data);

typedef void (*waveform_vertical_callback_t)(
    unsigned channel,
    double position_div,
    void *user_data);

void waveform_view_set_vertical_callback(
    GtkWidget *widget,
    waveform_vertical_callback_t callback,
    void *user_data);

void waveform_view_set_trigger_level(
    GtkWidget *widget,
    unsigned channel,
    double voltage);

typedef void (*waveform_trigger_level_callback_t)(
    double voltage,
    void *user_data);

void waveform_view_set_trigger_level_callback(
    GtkWidget *widget,
    waveform_trigger_level_callback_t callback,
    void *user_data);
#endif
