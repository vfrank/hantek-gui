#ifndef SPECTRUM_VIEW_H
#define SPECTRUM_VIEW_H

#include <gtk/gtk.h>
#include "waveform_data.h"

/* Spectrum page containing selectors and a Cairo drawing area. */
GtkWidget *spectrum_view_new(void);

/* GTK thread only. Work is skipped while the page is not mapped. */
void spectrum_view_update(
    GtkWidget *widget,
    const waveform_data_t *data,
    const waveform_display_t *display,
    uint64_t sequence);

#endif
