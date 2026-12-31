#ifndef MEASUREMENT_PANEL_H
#define MEASUREMENT_PANEL_H

#include <gtk/gtk.h>

#include "waveform_data.h"

/* A collapsed GtkRevealer containing the measurement controls. */
GtkWidget *measurement_panel_new(void);

/* GTK thread only. No calculations while collapsed or unless inputs
 * (frame sequence, display settings or selected metrics) change.
 */
void measurement_panel_update(
    GtkWidget *panel,
    const waveform_data_t *data,
    const waveform_display_t *display,
    uint64_t sequence);

#endif
