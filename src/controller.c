#include "controller.h"
#include "waveform_view.h"
#include "waveform_data.h"
#include "measurement_panel.h"
#include "spectrum_view.h"
#include "xy_view.h"
#include "waveform_mailbox.h"
#include "acquisition_worker.h"
#include "acquisition_config.h"

#include <math.h>
#include <stdint.h>

struct controller {

    GtkWidget *waveform;
    GtkWidget *measurement_panel;
    GtkWidget *spectrum_view;
    GtkWidget *xy_view;

    GtkLabel *status_label;
    GtkButton *calibration_button;
    acquisition_zero_status_t displayed_zero_status;
    bool zero_status_displayed;

    acquisition_status_t displayed_status;

    waveform_display_t display;

    bool time_cursors_enabled;
    int voltage_cursor_channel;
    GWeakRef voltage_cursor_buttons[WAVEFORM_MAX_CHANNELS];
    bool syncing_cursor_buttons;

    waveform_mailbox_t mailbox;

    acquisition_worker_t *worker;
    const acquisition_capabilities_t *capabilities;

    waveform_data_t receive_frame;

    acquisition_config_t acquisition_config;

    uint64_t last_sequence;

    guint refresh_timer_id;
};

static bool channel_available(const controller_t *controller, unsigned channel)
{
    return controller && channel < WAVEFORM_MAX_CHANNELS &&
        (!controller->capabilities ||
         channel < controller->capabilities->channel_count);
}

static void update_acquisition_status(
    controller_t *controller)
{
    if (!controller->status_label)
        return;

    acquisition_status_t status =
        acquisition_worker_get_status(
            controller->worker);

    if (status == controller->displayed_status)
        return;

    controller->displayed_status = status;

    const char *text;
    const char *color;

    switch (status) {

    case ACQUISITION_STATUS_STOPPED:

        text = "STOPPED";
        color = "#e05050";
        break;

    case ACQUISITION_STATUS_WAITING:

        text = "WAITING";
        color = "#e0b040";
        break;

    case ACQUISITION_STATUS_TRIGGERED:

        text = "TRIGGERED";
        color = "#40c070";
        break;

    case ACQUISITION_STATUS_AUTO:

        text = "AUTO";
        color = "#5090e0";
        break;

    case ACQUISITION_STATUS_ERROR:

    default:

        text = "ERROR";
        color = "#ff4040";
        break;
    }

    char markup[128];

    g_snprintf(
        markup,
        sizeof(markup),
        "<span foreground=\"%s\" "
        "weight=\"bold\">%s</span>",
        color,
        text);

    gtk_label_set_markup(
        controller->status_label,
        markup);
}

static bool zero_status_equal(
    const acquisition_zero_status_t *a,
    const acquisition_zero_status_t *b)
{
    if (a->available != b->available ||
        a->unsaved != b->unsaved ||
        a->valid_coefficients != b->valid_coefficients ||
        a->total_coefficients != b->total_coefficients ||
        a->timestamp != b->timestamp)
        return false;

    for (unsigned m = 0; m < 3; m++)
        for (unsigned bw = 0; bw < 2; bw++)
            if (a->valid_by_mode_bw[m][bw] != b->valid_by_mode_bw[m][bw])
                return false;

    return true;
}


static void update_zero_status(controller_t *controller)
{
    if (!controller->calibration_button)
        return;

    acquisition_zero_status_t status;

    if (!acquisition_worker_get_zero_status(controller->worker, &status))
        return;

    if (controller->zero_status_displayed &&
        zero_status_equal(&status, &controller->displayed_zero_status))
        return;

    controller->displayed_zero_status = status;
    controller->zero_status_displayed = true;

    GtkWidget *button = GTK_WIDGET(controller->calibration_button);

    gtk_widget_remove_css_class(button, "success");
    gtk_widget_remove_css_class(button, "warning");

    if (!status.available) {

        gtk_button_set_label(controller->calibration_button, "Cal: —");
        gtk_widget_set_tooltip_text(button,
            "Calibration status unavailable until the device opens.\n"
            "Click to open zero calibration.");
        return;
    }

    gtk_widget_add_css_class(button,
        !status.unsaved &&
        status.valid_coefficients == status.total_coefficients
        ? "success" : "warning");

    gchar *label = g_strdup_printf("Cal: %u/%u%s",
        status.valid_coefficients, status.total_coefficients,
        status.unsaved ? "*" : "");

    gtk_button_set_label(controller->calibration_button, label);
    g_free(label);

    const char *coverage =
        status.valid_coefficients == 0 ? "No runtime zero calibration" :
        status.valid_coefficients == status.total_coefficients
            ? "Full runtime zero calibration"
            : "Partial runtime zero calibration";

    GString *tip = g_string_new(coverage);

    g_string_append_printf(tip,
        "\nADC mode 1: BW OFF %u, ON %u"
        "\nADC mode 2: BW OFF %u, ON %u"
        "\nADC mode 4: BW OFF %u, ON %u",
        status.valid_by_mode_bw[0][0], status.valid_by_mode_bw[0][1],
        status.valid_by_mode_bw[1][0], status.valid_by_mode_bw[1][1],
        status.valid_by_mode_bw[2][0], status.valid_by_mode_bw[2][1]);

    if (status.timestamp > 0) {

        GDateTime *date = g_date_time_new_from_unix_local(status.timestamp);

        if (date) {
            gchar *formatted = g_date_time_format(date, "%Y-%m-%d %H:%M:%S");
            if (formatted)
                g_string_append_printf(tip, "\nStored table timestamp: %s",
                                       formatted);
            g_free(formatted);
            g_date_time_unref(date);
        }
    }

    if (status.unsaved)
        g_string_append(tip, "\n* Active corrections have not been saved.");

    g_string_append(tip, "\nClick to open zero calibration.");

    gtk_widget_set_tooltip_text(button, tip->str);
    g_string_free(tip, TRUE);
}


static void update_display(
    controller_t *controller)
{
    waveform_view_set_display(
        controller->waveform,
        &controller->display);
}

static void update_cursor_view(controller_t *controller)
{
    const int channel = controller->voltage_cursor_channel;

    if (channel >= 0)
        waveform_view_set_cursor_channel(
            controller->waveform, (unsigned)channel);

    waveform_view_set_cursor_modes(controller->waveform,
        controller->time_cursors_enabled, channel >= 0);
}

/* Programmatic GTK changes emit "toggled" synchronously. Suppress
 * reentrant selection requests while mirroring controller state.
 */
static void sync_cursor_buttons(controller_t *controller)
{
    if (controller->syncing_cursor_buttons)
        return;

    controller->syncing_cursor_buttons = true;

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch) {
        GtkCheckButton *button =
            g_weak_ref_get(&controller->voltage_cursor_buttons[ch]);

        if (!button)
            continue;

        gtk_widget_set_sensitive(GTK_WIDGET(button),
            controller->display.channels[ch].visible);

        const bool selected = controller->voltage_cursor_channel == (int)ch;

        if (gtk_check_button_get_active(button) != selected)
            gtk_check_button_set_active(button, selected);

        g_object_unref(button);
    }

    controller->syncing_cursor_buttons = false;
}

void controller_set_time_cursors_enabled(
    controller_t *controller, bool enabled)
{
    if (!controller || controller->time_cursors_enabled == enabled)
        return;

    controller->time_cursors_enabled = enabled;
    update_cursor_view(controller);
}

void controller_set_voltage_cursors_enabled(
    controller_t *controller, unsigned channel, bool enabled)
{
    if (!channel_available(controller, channel) ||
        controller->syncing_cursor_buttons)
        return;

    int selected = controller->voltage_cursor_channel;

    if (enabled && controller->display.channels[channel].visible)
        selected = (int)channel;
    else if (selected == (int)channel)
        selected = -1;

    if (selected != controller->voltage_cursor_channel) {
        controller->voltage_cursor_channel = selected;
        update_cursor_view(controller);
    }

    /* Also restore the UI after a rejected selection of a hidden channel. */
    sync_cursor_buttons(controller);
}

int controller_get_voltage_cursor_channel(const controller_t *controller)
{
    return controller ? controller->voltage_cursor_channel : -1;
}

void controller_bind_voltage_cursor_button(
    controller_t *controller, unsigned channel, GtkCheckButton *button)
{
    if (!channel_available(controller, channel))
        return;

    g_weak_ref_set(&controller->voltage_cursor_buttons[channel], button);
    sync_cursor_buttons(controller);
}

static void clear_cursor_buttons(controller_t *controller)
{
    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch)
        g_weak_ref_clear(&controller->voltage_cursor_buttons[ch]);
}

static void update_trigger_display(
    controller_t *controller)
{
    const acquisition_trigger_config_t *trigger =
        &controller->acquisition_config.trigger;

    waveform_view_set_trigger_level_enabled(
        controller->waveform,
        !controller->capabilities || controller->capabilities->trigger_level_adjustable);

    waveform_view_set_trigger_level(
        controller->waveform,
        trigger->source,
        trigger->level_volts);
}

static void on_waveform_position_changed(
    double position_div,
    void *user_data)
{
    controller_t *controller =
        user_data;

    controller_set_horizontal_position(
        controller,
        position_div);
}

static void on_waveform_vertical_changed(
    unsigned channel,
    double position_div,
    void *user_data)
{
    controller_t *controller =
        user_data;

    controller_set_channel_position(
        controller,
        channel,
        position_div);
}

static void on_waveform_trigger_level_changed(
    double voltage,
    void *user_data)
{
    controller_t *controller =
        user_data;

    controller_set_trigger_level(
        controller,
        voltage);
}


static gboolean on_refresh_timer(
    gpointer user_data)
{
    controller_t *controller =
        user_data;

    if (waveform_mailbox_read_latest(
            &controller->mailbox,
            &controller->receive_frame,
            &controller->last_sequence)) {

        waveform_view_set_data(
            controller->waveform,
            &controller->receive_frame);
    }

    /* SINGLE becomes STOPPED when its frame is complete. Also keep
     * navigation disabled while zero calibration owns the hardware.
     */
    waveform_view_set_zoom_allowed(controller->waveform,
        acquisition_worker_get_mode(controller->worker) == ACQUISITION_STOPPED &&
        !controller_calibration_active(controller));

    update_acquisition_status(controller);
    update_zero_status(controller);

    if (controller->spectrum_view &&
        gtk_widget_get_mapped(controller->spectrum_view)) {
        spectrum_view_update(controller->spectrum_view,
            &controller->receive_frame, &controller->display,
            controller->last_sequence);
    } else if (controller->xy_view &&
        gtk_widget_get_mapped(controller->xy_view)) {
        xy_view_update(controller->xy_view,
            &controller->receive_frame, &controller->display,
            controller->last_sequence);
    } else {
        measurement_panel_update(controller->measurement_panel,
            &controller->receive_frame, &controller->display,
            controller->last_sequence);
    }

    return G_SOURCE_CONTINUE;
}

static void update_acquisition_config(
    controller_t *controller)
{
    acquisition_config_t *config =
        &controller->acquisition_config;

    const waveform_display_t *display =
        &controller->display;

    config->seconds_per_div =
        display->seconds_per_div;

    config->trigger.horizontal_position_div =
        display->horizontal_position_div;

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        config->channels[ch].enabled =
            display->channels[ch].visible;

        config->channels[ch].volts_per_div =
            display->channels[ch].volts_per_div;

        config->channels[ch].position_div =
            display->channels[ch].zero_position_div;
    }

    if (controller->capabilities &&
        !acquisition_capabilities_constrain_config(controller->capabilities, config))
        return;

    if (!acquisition_worker_set_config(
            controller->worker,
            config)) {

        g_warning(
            "Invalid acquisition configuration");
    }
}

/* Hardware-facing scales must agree with the selected backend table.
 * Low-level sources without metadata can retain arbitrary valid scales.
 */
static double select_range(
    const acquisition_range_list_t *ranges, double requested)
{
    size_t index;
    if (acquisition_range_nearest(ranges, requested, &index))
        return ranges->values[index];
    return requested;
}

static void apply_initial_settings(
    controller_t *controller, const app_settings_t *settings)
{
    controller->display = settings->display;

    const acquisition_capabilities_t *caps = controller->capabilities;
    if (caps) {
        controller->display.seconds_per_div =
            select_range(&caps->seconds_per_div,
                         controller->display.seconds_per_div);
        for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch) {
            waveform_channel_display_t *channel =
                &controller->display.channels[ch];
            channel->volts_per_div =
                select_range(&caps->volts_per_div, channel->volts_per_div);
            if (ch >= caps->channel_count)
                channel->visible = false;
        }
    }

    controller->time_cursors_enabled = settings->cursors.time_enabled;
    controller->voltage_cursor_channel = settings->cursors.voltage_enabled
        ? (int)settings->cursors.voltage_channel : -1;
    if (caps && controller->voltage_cursor_channel >= (int)caps->channel_count)
        controller->voltage_cursor_channel = -1;

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch)
        controller->acquisition_config.channels[ch].bandwidth_limit =
            settings->bandwidth_limit[ch];

    controller->acquisition_config.trigger.source = settings->trigger_source;
    controller->acquisition_config.trigger.level_volts = settings->trigger_level_volts;
    controller->acquisition_config.trigger.slope = settings->trigger_falling
        ? ACQUISITION_TRIGGER_FALLING : ACQUISITION_TRIGGER_RISING;
    controller->acquisition_config.trigger.sweep = settings->trigger_normal
        ? ACQUISITION_TRIGGER_NORMAL : ACQUISITION_TRIGGER_AUTO;

    if (caps)
        acquisition_capabilities_constrain_config(caps, &controller->acquisition_config);
}

controller_t *controller_create(
    GtkWidget *waveform,
    const acquisition_source_t *source,
    const app_settings_t *settings)
{
    if (!waveform || !acquisition_source_validate(source) ||
        !app_settings_validate(settings))
        return NULL;

    const acquisition_capabilities_t *capabilities =
        acquisition_source_get_capabilities(source);
    if (capabilities && !acquisition_capabilities_validate(capabilities))
        return NULL;

    controller_t *controller =
        g_try_new0(controller_t, 1);

    if (!controller)
        return NULL;

    controller->waveform =
        g_object_ref(waveform);
    controller->capabilities = capabilities;

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch)
        g_weak_ref_init(&controller->voltage_cursor_buttons[ch], NULL);

    acquisition_config_init(&controller->acquisition_config);
    apply_initial_settings(controller, settings);

    waveform_mailbox_init(
        &controller->mailbox);

    controller->worker =
        acquisition_worker_create(
            &controller->mailbox,
            source);

    if (!controller->worker)
        goto failed;

    update_acquisition_config(controller);

    if (!acquisition_worker_start(
            controller->worker))
        goto failed;

    waveform_view_set_position_callback(
        waveform,
        on_waveform_position_changed,
        controller);

    waveform_view_set_vertical_callback(
        waveform,
        on_waveform_vertical_changed,
        controller);

    waveform_view_set_trigger_level_callback(
          waveform,
          on_waveform_trigger_level_changed,
          controller);

    update_display(controller);
    update_trigger_display(controller);
    waveform_view_set_cursors(waveform, &settings->cursors);
    update_cursor_view(controller);

    controller->refresh_timer_id =
        g_timeout_add(
            33,
            on_refresh_timer,
            controller);

    controller_run(controller);

    return controller;

failed:

    acquisition_worker_destroy(
        controller->worker);

    waveform_mailbox_destroy(
        &controller->mailbox);

    clear_cursor_buttons(controller);
    g_object_unref(controller->waveform);

    g_free(controller);

    return NULL;
}

const acquisition_capabilities_t *controller_get_capabilities(
    const controller_t *controller)
{
    return controller ? controller->capabilities : NULL;
}

bool controller_get_display(
    const controller_t *controller,
    waveform_display_t *display)
{
    if (!controller || !display)
        return false;

    *display = controller->display;

    return true;
}

bool controller_get_settings(
    const controller_t *controller, app_settings_t *settings)
{
    if (!controller || !settings)
        return false;

    waveform_cursors_t cursors;
    if (!waveform_view_get_cursors(controller->waveform, &cursors))
        return false;

    settings->display = controller->display;
    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch)
        settings->bandwidth_limit[ch] =
            controller->acquisition_config.channels[ch].bandwidth_limit;

    const acquisition_trigger_config_t *trigger = &controller->acquisition_config.trigger;
    settings->trigger_source = trigger->source;
    settings->trigger_level_volts = trigger->level_volts;
    settings->trigger_falling = trigger->slope == ACQUISITION_TRIGGER_FALLING;
    settings->trigger_normal = trigger->sweep == ACQUISITION_TRIGGER_NORMAL;

    settings->cursors = cursors;
    settings->cursors.time_enabled = controller->time_cursors_enabled;
    settings->cursors.voltage_enabled = controller->voltage_cursor_channel >= 0;
    if (settings->cursors.voltage_enabled)
        settings->cursors.voltage_channel = (unsigned)controller->voltage_cursor_channel;

    return true;
}

void controller_destroy(
    controller_t *controller)
{
    if (!controller)
        return;

    /* Stop GUI refresh callbacks. */

    if (controller->refresh_timer_id) {

        g_source_remove(
            controller->refresh_timer_id);

        controller->refresh_timer_id = 0;
    }
    g_clear_object(
          &controller->status_label);
    g_clear_object(
          &controller->calibration_button);
    g_clear_object(&controller->measurement_panel);
    g_clear_object(&controller->spectrum_view);
    g_clear_object(&controller->xy_view);

    /* Disconnect waveform callbacks. */

    waveform_view_set_position_callback(
        controller->waveform,
        NULL,
        NULL);

    waveform_view_set_vertical_callback(
        controller->waveform,
        NULL,
        NULL);

    waveform_view_set_trigger_level_callback(
          controller->waveform,
          NULL,
          NULL);

    /* Stop and join acquisition thread. */

    acquisition_worker_destroy(
        controller->worker);

    /* No thread can access mailbox now. */

    waveform_mailbox_destroy(
        &controller->mailbox);

    clear_cursor_buttons(controller);
    g_object_unref(controller->waveform);

    g_free(controller);
}

void controller_set_channel_visible(
    controller_t *controller,
    unsigned channel,
    bool visible)
{
    if (!channel_available(controller, channel))
        return;

    controller->display.channels[channel].visible =
        visible;

    /* Disabling the selected source hides voltage cursors, but does
     * not affect time cursors. Re-enabling does not restore selection.
     */
    if (!visible && controller->voltage_cursor_channel == (int)channel)
        controller_set_voltage_cursors_enabled(controller, channel, false);
    else
        sync_cursor_buttons(controller);

    update_display(controller);
    update_acquisition_config(controller);
}


void controller_set_channel_scale(
    controller_t *controller,
    unsigned channel,
    double volts_per_div)
{
    if (!channel_available(controller, channel) ||
        !isfinite(volts_per_div) ||
        volts_per_div <= 0.0)
        return;

    if (controller->capabilities)
        volts_per_div = select_range(
            &controller->capabilities->volts_per_div, volts_per_div);

    controller->display.channels[channel].volts_per_div =
        volts_per_div;

    update_display(controller);
    update_acquisition_config(controller);
}


bool controller_set_channel_probe_factor(
    controller_t *controller,
    unsigned channel,
    unsigned factor)
{
    if (!channel_available(controller, channel) ||
        !waveform_probe_factor_valid(factor))
        return false;

    controller->display.channels[channel].probe_factor = factor;

    /* Connector voltages, hardware configuration and frame samples
     * do not change. Redraw the readouts only.
     */
    update_display(controller);

    return true;
}


void controller_set_channel_position(
    controller_t *controller,
    unsigned channel,
    double position_div)
{
    if (!channel_available(controller, channel) ||
        !isfinite(position_div))
        return;

    controller->display.channels[channel].zero_position_div =
        position_div;

    update_display(controller);
    update_acquisition_config(controller);
}

void controller_set_channel_bandwidth_limit(
    controller_t *controller,
    unsigned channel,
    bool enabled)
{
    if (!channel_available(controller, channel))
        return;

    if (controller->capabilities && !controller->capabilities->bandwidth_limit)
        return;

    acquisition_channel_config_t *cfg =
        &controller->acquisition_config.channels[channel];

    if (cfg->bandwidth_limit == enabled)
        return;

    cfg->bandwidth_limit = enabled;

    update_acquisition_config(controller);
}


bool controller_get_channel_bandwidth_limit(
    const controller_t *controller,
    unsigned channel)
{
    if (!channel_available(controller, channel))
        return false;

    if (controller->capabilities && !controller->capabilities->bandwidth_limit)
        return false;

    return controller->acquisition_config
        .channels[channel].bandwidth_limit;
}


void controller_set_timebase(
    controller_t *controller,
    double seconds_per_div)
{
    if (!controller ||
        !isfinite(seconds_per_div) ||
        seconds_per_div <= 0.0)
        return;

    if (controller->capabilities)
        seconds_per_div = select_range(
            &controller->capabilities->seconds_per_div, seconds_per_div);

    controller->display.seconds_per_div =
        seconds_per_div;

    update_display(controller);

    update_acquisition_config(controller);
}


void controller_set_horizontal_position(
    controller_t *controller,
    double position_div)
{
    if (!controller ||
        !isfinite(position_div) ||
        position_div < 0.0 ||
        position_div > 10.0)
        return;

    controller->display.horizontal_position_div =
        position_div;

    update_display(controller);
    update_acquisition_config(controller);
}

void controller_run(
    controller_t *controller)
{
    if (!controller)
        return;

    waveform_view_set_zoom_allowed(controller->waveform, false);

    acquisition_worker_set_mode(
        controller->worker,
        ACQUISITION_RUNNING);
}


void controller_stop(
    controller_t *controller)
{
    if (!controller)
        return;

    acquisition_worker_set_mode(
        controller->worker,
        ACQUISITION_STOPPED);
}


void controller_single(
    controller_t *controller)
{
    if (!controller)
        return;

    waveform_view_set_zoom_allowed(controller->waveform, false);

    acquisition_worker_set_mode(
        controller->worker,
        ACQUISITION_SINGLE);
}

void controller_set_trigger_level(
    controller_t *controller,
    double voltage)
{
    if (!controller || !isfinite(voltage) ||
        (controller->capabilities && !controller->capabilities->trigger_level_adjustable))
        return;

    if (controller->acquisition_config.trigger.level_volts
        == voltage)
        return;

    controller->acquisition_config.trigger.level_volts =
       voltage;

    update_trigger_display(controller);
    update_acquisition_config(controller);
}


double controller_get_trigger_level(
    const controller_t *controller)
{
    if (!controller)
        return 0.0;

    return controller->acquisition_config.trigger.level_volts;
}

void controller_set_trigger_source(
    controller_t *controller,
    unsigned channel)
{
    if (!channel_available(controller, channel))
        return;

    if (controller->capabilities && !controller->capabilities->trigger_source_selectable)
        return;

    if (controller->acquisition_config.trigger.source
        == channel)
        return;

    controller->acquisition_config.trigger.source =
       channel;

    update_trigger_display(controller);
    update_acquisition_config(controller);
}


void controller_set_trigger_slope(
    controller_t *controller,
    acquisition_trigger_slope_t slope)
{
    if (!controller)
        return;

    if (slope != ACQUISITION_TRIGGER_RISING &&
        slope != ACQUISITION_TRIGGER_FALLING)
        return;

    if (controller->capabilities &&
        !(controller->capabilities->trigger_slope_mask & (1u << slope)))
        return;

    if (controller->acquisition_config.trigger.slope
        == slope)
        return;

    controller->acquisition_config.trigger.slope =
        slope;

    update_acquisition_config(controller);
}


void controller_set_trigger_sweep(
    controller_t *controller,
    acquisition_trigger_sweep_t sweep)
{
    if (!controller)
        return;

    if (sweep != ACQUISITION_TRIGGER_AUTO &&
        sweep != ACQUISITION_TRIGGER_NORMAL)
        return;

    if (controller->capabilities &&
        !(controller->capabilities->trigger_sweep_mask & (1u << sweep)))
        return;

    if (controller->acquisition_config.trigger.sweep
        == sweep)
        return;

    controller->acquisition_config.trigger.sweep =
        sweep;

    update_acquisition_config(controller);
}


bool controller_get_trigger_config(
    const controller_t *controller,
    acquisition_trigger_config_t *config)
{
    if (!controller || !config)
        return false;

    *config = controller->acquisition_config.trigger;

    return true;
}

void controller_set_status_label(
    controller_t *controller,
    GtkLabel *label)
{
    if (!controller)
        return;

    g_set_object(
        &controller->status_label,
        label);

    if (!label)
        return;

    /* Force initial status update. */

    controller->displayed_status =
        (acquisition_status_t)-1;

    update_acquisition_status(controller);
}


void controller_set_calibration_button(
    controller_t *controller, GtkButton *button)
{
    if (!controller)
        return;

    g_set_object(&controller->calibration_button, button);
    controller->zero_status_displayed = false;

    update_zero_status(controller);
}


acquisition_mode_t controller_get_acquisition_mode(
    const controller_t *controller)
{
    if (!controller)
        return ACQUISITION_STOPPED;

    return acquisition_worker_get_mode(controller->worker);
}


bool controller_supports_calibration(
    const controller_t *controller)
{
    return controller &&
        acquisition_worker_supports_calibration(controller->worker);
}


int controller_request_calibration(
    controller_t *controller,
    acquisition_calibration_kind_t kind)
{
    if (!controller)
        return ACQUISITION_ERR_INVALID_PARAMETER;

    return acquisition_worker_request_calibration(
        controller->worker, kind);
}


bool controller_get_calibration_status(
    const controller_t *controller,
    acquisition_calibration_status_t *status)
{
    return controller &&
        acquisition_worker_get_calibration_status(
            controller->worker, status);
}


bool controller_calibration_active(
    const controller_t *controller)
{
    acquisition_calibration_status_t status;

    if (!controller_get_calibration_status(controller, &status))
        return false;

    return status.state == ACQUISITION_CALIBRATION_PENDING ||
           status.state == ACQUISITION_CALIBRATION_RUNNING;
}


void controller_set_measurement_panel(
    controller_t *controller, GtkWidget *panel)
{
    if (!controller)
        return;

    g_set_object(&controller->measurement_panel, panel);
}


void controller_set_spectrum_view(
    controller_t *controller, GtkWidget *view)
{
    if (!controller)
        return;

    g_set_object(&controller->spectrum_view, view);
}


void controller_set_xy_view(controller_t *controller, GtkWidget *view)
{
    if (controller)
        g_set_object(&controller->xy_view, view);
}
