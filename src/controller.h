#ifndef CONTROLLER_H
#define CONTROLLER_H

#include <gtk/gtk.h>
#include <stdbool.h>

#include "waveform_data.h"
#include "app_settings.h"
#include "acquisition_config.h"
#include "acquisition_capabilities.h"
#include "acquisition_worker.h"

typedef struct controller controller_t;

/* The caller owns the initialized source context and settings.
 * The worker copies the source interface, but the context must outlive
 * controller_destroy(), which stops and joins the worker.
 * Settings must be validated and non-NULL.
 */
controller_t *controller_create(
    GtkWidget *waveform,
    const acquisition_source_t *source,
    const app_settings_t *settings);

/* Export controller/view fields into an existing preferences snapshot.
 * Window, panel and measurement selection fields are left unchanged.
 */
bool controller_get_settings(
    const controller_t *controller, app_settings_t *settings);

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

/* Display-only. Does not change hardware gain or trigger ADC level. */
bool controller_set_channel_probe_factor(
    controller_t *controller,
    unsigned channel,
    unsigned factor);

void controller_set_channel_position(
    controller_t *controller,
    unsigned channel,
    double position_div);

void controller_set_channel_bandwidth_limit(
    controller_t *controller,
    unsigned channel,
    bool enabled);

bool controller_get_channel_bandwidth_limit(
    const controller_t *controller,
    unsigned channel);

/* Display-only manual cursors. Voltage source is -1 when disabled.
 * At most one visible channel can own the voltage cursor pair.
 */
void controller_set_time_cursors_enabled(
    controller_t *controller, bool enabled);

void controller_set_voltage_cursors_enabled(
    controller_t *controller, unsigned channel, bool enabled);

int controller_get_voltage_cursor_channel(
    const controller_t *controller);

/* Controller holds a weak reference; a NULL button removes the binding. */
void controller_bind_voltage_cursor_button(
    controller_t *controller, unsigned channel, GtkCheckButton *button);

void controller_set_timebase(
    controller_t *controller,
    double seconds_per_div);

void controller_set_horizontal_position(
    controller_t *controller,
    double position_div);

/* Borrowed immutable metadata, valid for the controller lifetime.
 * NULL if the source does not advertise capabilities.
 */
const acquisition_capabilities_t *controller_get_capabilities(
    const controller_t *controller);

bool controller_get_display(
    const controller_t *controller,
    waveform_display_t *display);

void controller_run(
    controller_t *controller);

void controller_stop(
    controller_t *controller);

void controller_single(
    controller_t *controller);

void controller_set_trigger_level(
    controller_t *controller,
    double voltage);

double controller_get_trigger_level(
    const controller_t *controller);

void controller_set_trigger_source(
    controller_t *controller,
    unsigned channel);

void controller_set_trigger_slope(
    controller_t *controller,
    acquisition_trigger_slope_t slope);

void controller_set_trigger_sweep(
    controller_t *controller,
    acquisition_trigger_sweep_t sweep);

bool controller_get_trigger_config(
    const controller_t *controller,
    acquisition_trigger_config_t *config);

void controller_set_measurement_panel(
    controller_t *controller,
    GtkWidget *panel);

void controller_set_spectrum_view(
    controller_t *controller,
    GtkWidget *view);

void controller_set_xy_view(
    controller_t *controller,
    GtkWidget *view);

void controller_set_status_label(
    controller_t *controller,
    GtkLabel *label);

void controller_set_calibration_button(
    controller_t *controller,
    GtkButton *button);

acquisition_mode_t controller_get_acquisition_mode(
    const controller_t *controller);

bool controller_supports_calibration(
    const controller_t *controller);

int controller_request_calibration(
    controller_t *controller,
    acquisition_calibration_kind_t kind);

bool controller_get_calibration_status(
    const controller_t *controller,
    acquisition_calibration_status_t *status);

bool controller_calibration_active(
    const controller_t *controller);

#endif
