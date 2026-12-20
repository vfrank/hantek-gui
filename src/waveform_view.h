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

#endif
