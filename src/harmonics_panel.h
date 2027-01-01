#ifndef HARMONICS_PANEL_H
#define HARMONICS_PANEL_H

#include <gtk/gtk.h>
#include "spectrum_model.h"

GtkWidget *harmonics_panel_new(void);
void harmonics_panel_set_open(GtkWidget *panel, bool open);
void harmonics_panel_update(GtkWidget *panel, const waveform_data_t *data,
    const spectrum_model_t *source);

#endif
