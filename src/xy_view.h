#ifndef XY_VIEW_H
#define XY_VIEW_H

#include <gtk/gtk.h>
#include "waveform_data.h"

GtkWidget *xy_view_new(void);

/* GTK thread only; skip all work while the page is hidden. */
void xy_view_update(GtkWidget *widget, const waveform_data_t *data,
    const waveform_display_t *display, uint64_t sequence);

#endif
