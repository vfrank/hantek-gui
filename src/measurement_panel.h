#ifndef MEASUREMENT_PANEL_H
#define MEASUREMENT_PANEL_H

#include <gtk/gtk.h>

#include "waveform_data.h"
#include "app_settings.h"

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

/* Read or restore all selection slots, using stable measurement IDs. */
bool measurement_panel_set_selections(
    GtkWidget *panel, const app_measurement_t selections[APP_SETTINGS_MEASUREMENT_SLOTS]);

bool measurement_panel_get_selections(
    GtkWidget *panel, app_measurement_t selections[APP_SETTINGS_MEASUREMENT_SLOTS]);

#endif
