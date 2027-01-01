#ifndef WAVEFORM_VIEW_H
#define WAVEFORM_VIEW_H

#include <gtk/gtk.h>

#include "waveform_data.h"
#include "waveform_cursors.h"
#include "waveform_math.h"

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

/* Hide the vertical marker for sources without an adjustable trigger level. */
void waveform_view_set_trigger_level_enabled(GtkWidget *widget, bool enabled);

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
/* Display-only manual measurement cursors. */
void waveform_view_set_cursor_modes(
    GtkWidget *widget, bool time_enabled, bool voltage_enabled);

bool waveform_view_set_cursor_channel(
    GtkWidget *widget, unsigned channel);

bool waveform_view_get_cursor_measurements(
    GtkWidget *widget, waveform_cursor_measurements_t *result);

/* Complete cursor state for restoring/saving preferences. */
bool waveform_view_set_cursors(
    GtkWidget *widget, const waveform_cursors_t *cursors);

bool waveform_view_get_cursors(
    GtkWidget *widget, waveform_cursors_t *cursors);

/* The virtual math channel is independent of acquisition settings. */
bool waveform_view_set_math(GtkWidget *widget,
    const waveform_math_config_t *config);

/* Software navigation is enabled only for stopped acquisition. */
void waveform_view_set_zoom_allowed(GtkWidget *widget, bool allowed);

#endif
