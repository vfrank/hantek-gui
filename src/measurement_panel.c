#include "measurement_panel.h"
#include "measurement_format.h"
#include "waveform_measurements.h"
#include "channel_palette.h"

#include <math.h>

#define MEASUREMENT_SLOTS APP_SETTINGS_MEASUREMENT_SLOTS
#define TIMING_NOISE_FLOOR_DIV 0.1

static const char * const measurement_names[] = {
    "Min", "Max", "Vpp", "Mean", "RMS", "AC RMS",
    "Frequency", "Period", "+ Width", "− Width",
    "Duty", "Rise", "Fall", NULL
};

_Static_assert(G_N_ELEMENTS(measurement_names) == APP_MEAS_COUNT + 1,
               "Incorrect measurement names");

typedef struct {
    GdkDisplay *display;
    GtkCssProvider *provider;

    GtkDropDown *selectors[MEASUREMENT_SLOTS];
    GtkWidget *channels[WAVEFORM_MAX_CHANNELS];
    GtkLabel *values[WAVEFORM_MAX_CHANNELS][MEASUREMENT_SLOTS];

    bool initialized;
    uint64_t sequence;
    guint selected[MEASUREMENT_SLOTS];
    bool visible[WAVEFORM_MAX_CHANNELS];
    double scales[WAVEFORM_MAX_CHANNELS];
    unsigned probe_factors[WAVEFORM_MAX_CHANNELS];
} measurement_panel_t;


static bool measurement_value(
    guint kind,
    bool voltage_valid,
    const waveform_voltage_measurements_t *v,
    bool timing_valid,
    const waveform_timing_measurements_t *t,
    double *value,
    measurement_unit_t *unit)
{
    *unit = UNIT_VOLTS;

    if (kind < APP_MEAS_FREQUENCY) {

        if (!voltage_valid)
            return false;

        switch (kind) {
        case APP_MEAS_MINIMUM: *value = v->minimum; break;
        case APP_MEAS_MAXIMUM: *value = v->maximum; break;
        case APP_MEAS_VPP: *value = v->peak_to_peak; break;
        case APP_MEAS_MEAN: *value = v->mean; break;
        case APP_MEAS_RMS: *value = v->rms; break;
        case APP_MEAS_AC_RMS: *value = v->ac_rms; break;
        default: return false;
        }

        return true;
    }

    if (!timing_valid)
        return false;

    *unit = UNIT_SECONDS;

    switch (kind) {
    case APP_MEAS_FREQUENCY:
        *unit = UNIT_HERTZ;
        *value = t->frequency_hz;
        return t->cycle_count != 0;
    case APP_MEAS_PERIOD:
        *value = t->period_s;
        return t->cycle_count != 0;
    case APP_MEAS_POSITIVE_WIDTH:
        *value = t->positive_width_s;
        return t->positive_pulse_count != 0;
    case APP_MEAS_NEGATIVE_WIDTH:
        *value = t->negative_width_s;
        return t->negative_pulse_count != 0;
    case APP_MEAS_DUTY:
        *unit = UNIT_PERCENT;
        *value = t->duty_cycle_percent;
        return t->cycle_count != 0;
    case APP_MEAS_RISE:
        *value = t->rise_time_s;
        return t->rise_count != 0;
    case APP_MEAS_FALL:
        *value = t->fall_time_s;
        return t->fall_count != 0;
    default:
        return false;
    }
}


static void install_channel_css(measurement_panel_t *panel)
{
    GdkDisplay *display = gdk_display_get_default();

    if (!display)
        return;

    GString *css = g_string_new(
        ".measurement-channel {"
        " background-color: #101820;"
        " border-radius: 3px;"
        " padding: 2px 4px;"
        "}");

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ch++) {

        unsigned r = (unsigned)lround(channel_colors[ch][0] * 255.0);
        unsigned g = (unsigned)lround(channel_colors[ch][1] * 255.0);
        unsigned b = (unsigned)lround(channel_colors[ch][2] * 255.0);

        g_string_append_printf(css,
            ".measurement-ch%u { color: #%02x%02x%02x; }",
            ch + 1, r, g, b);
    }

    panel->provider = gtk_css_provider_new();

#if GTK_CHECK_VERSION(4, 12, 0)
    gtk_css_provider_load_from_string(panel->provider, css->str);
#else
    gtk_css_provider_load_from_data(panel->provider, css->str, -1);
#endif

    panel->display = g_object_ref(display);

    gtk_style_context_add_provider_for_display(panel->display,
        GTK_STYLE_PROVIDER(panel->provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    g_string_free(css, TRUE);
}


static void measurement_panel_free(gpointer data)
{
    measurement_panel_t *panel = data;

    if (panel->provider && panel->display)
        gtk_style_context_remove_provider_for_display(panel->display,
            GTK_STYLE_PROVIDER(panel->provider));

    g_clear_object(&panel->provider);
    g_clear_object(&panel->display);
    g_free(panel);
}


static void apply_channel_color(GtkWidget *widget, unsigned channel)
{
    char css_class[32];

    g_snprintf(css_class, sizeof(css_class),
        "measurement-ch%u", channel + 1);

    gtk_widget_add_css_class(widget, "measurement-channel");
    gtk_widget_add_css_class(widget, css_class);
}


GtkWidget *measurement_panel_new(void)
{
    static const guint defaults[MEASUREMENT_SLOTS] = {
        APP_MEAS_MEAN, APP_MEAS_VPP, APP_MEAS_RMS, APP_MEAS_FREQUENCY
    };

    GtkWidget *revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(
        GTK_REVEALER(revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_UP);
    gtk_revealer_set_transition_duration(GTK_REVEALER(revealer), 150);
    gtk_revealer_set_reveal_child(GTK_REVEALER(revealer), FALSE);

    measurement_panel_t *panel = g_new0(measurement_panel_t, 1);

    install_channel_css(panel);

    g_object_set_data_full(G_OBJECT(revealer),
        "measurement-panel", panel, measurement_panel_free);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
        GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_height(
        GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_revealer_set_child(GTK_REVEALER(revealer), scroll);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 2);
    gtk_widget_set_margin_start(grid, 6);
    gtk_widget_set_margin_end(grid, 6);
    gtk_widget_set_margin_top(grid, 4);
    gtk_widget_set_margin_bottom(grid, 4);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), grid);

    GtkWidget *heading = gtk_label_new("CH");
    gtk_grid_attach(GTK_GRID(grid), heading, 0, 0, 1, 1);

    for (unsigned slot = 0; slot < MEASUREMENT_SLOTS; slot++) {

        GtkWidget *selector =
            gtk_drop_down_new_from_strings(measurement_names);

        panel->selectors[slot] = GTK_DROP_DOWN(selector);
        gtk_drop_down_set_selected(panel->selectors[slot], defaults[slot]);
        gtk_widget_set_hexpand(selector, TRUE);
        gtk_grid_attach(GTK_GRID(grid), selector, slot + 1, 0, 1, 1);

        gtk_widget_set_tooltip_text(selector,
            "Select measurement for this column");
    }

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ch++) {

        char name[16];
        g_snprintf(name, sizeof(name), "CH%u", ch + 1);

        panel->channels[ch] = gtk_label_new(name);
        gtk_widget_add_css_class(panel->channels[ch], "heading");
        apply_channel_color(panel->channels[ch], ch);
        gtk_grid_attach(GTK_GRID(grid), panel->channels[ch], 0, ch + 1, 1, 1);

        for (unsigned slot = 0; slot < MEASUREMENT_SLOTS; slot++) {

            GtkWidget *label = gtk_label_new("—");
            gtk_label_set_xalign(GTK_LABEL(label), 0.5f);
            gtk_widget_add_css_class(label, "monospace");
            apply_channel_color(label, ch);

            panel->values[ch][slot] = GTK_LABEL(label);
            gtk_grid_attach(GTK_GRID(grid), label, slot + 1, ch + 1, 1, 1);
        }
    }

    gtk_widget_set_tooltip_text(grid,
        "Measurements use the complete captured frame.\n"
        "Voltages include the selected probe multiplier.\n"
        "Timing is unavailable below 0.1 division peak-to-peak "
        "at the selected vertical scale.");

    return revealer;
}


void measurement_panel_update(
    GtkWidget *widget,
    const waveform_data_t *data,
    const waveform_display_t *display,
    uint64_t sequence)
{
    if (!widget || !data || !display ||
        !gtk_revealer_get_reveal_child(GTK_REVEALER(widget)))
        return;

    measurement_panel_t *panel =
        g_object_get_data(G_OBJECT(widget), "measurement-panel");

    if (!panel)
        return;

    bool changed = !panel->initialized || panel->sequence != sequence;
    bool need_voltage = false;
    bool need_timing = false;

    for (unsigned slot = 0; slot < MEASUREMENT_SLOTS; slot++) {

        guint selected = gtk_drop_down_get_selected(panel->selectors[slot]);

        if (panel->selected[slot] != selected)
            changed = true;

        panel->selected[slot] = selected;

        if (selected < APP_MEAS_FREQUENCY)
            need_voltage = true;
        else if (selected < APP_MEAS_COUNT)
            need_timing = true;
    }

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ch++) {

        bool visible = display->channels[ch].visible;
        double scale = display->channels[ch].volts_per_div;

        unsigned probe_factor =
            waveform_channel_probe_factor(&display->channels[ch]);

        if (panel->visible[ch] != visible ||
            panel->scales[ch] != scale ||
            panel->probe_factors[ch] != probe_factor)
            changed = true;

        panel->visible[ch] = visible;
        panel->scales[ch] = scale;
        panel->probe_factors[ch] = probe_factor;
    }

    if (!changed)
        return;

    panel->sequence = sequence;
    panel->initialized = true;

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ch++) {

        bool visible = panel->visible[ch];

        gtk_widget_set_visible(panel->channels[ch], visible);

        for (unsigned slot = 0; slot < MEASUREMENT_SLOTS; slot++)
            gtk_widget_set_visible(GTK_WIDGET(panel->values[ch][slot]), visible);

        if (!visible)
            continue;

        waveform_voltage_measurements_t voltage = {0};
        waveform_timing_measurements_t timing = {0};

        bool voltage_valid = need_voltage &&
            waveform_measure_voltage(data, ch, &voltage);

        bool timing_valid = need_timing &&
            waveform_measure_timing(data, ch,
                panel->scales[ch] * TIMING_NOISE_FLOOR_DIV, &timing);

        for (unsigned slot = 0; slot < MEASUREMENT_SLOTS; slot++) {

            double value;
            measurement_unit_t unit;
            char text[48] = "—";

            if (measurement_value(panel->selected[slot],
                    voltage_valid, &voltage, timing_valid, &timing,
                    &value, &unit)) {

                if (unit == UNIT_VOLTS)
                    value = waveform_probe_voltage(&display->channels[ch], value);

                format_measurement(text, sizeof(text), value, unit);
            }

            gtk_label_set_text(panel->values[ch][slot], text);
        }
    }
}


bool measurement_panel_set_selections(
    GtkWidget *widget, const app_measurement_t selections[APP_SETTINGS_MEASUREMENT_SLOTS])
{
    if (!widget || !selections)
        return false;

    measurement_panel_t *panel = g_object_get_data(G_OBJECT(widget),
        "measurement-panel");
    if (!panel)
        return false;

    for (unsigned i = 0; i < MEASUREMENT_SLOTS; ++i)
        if ((unsigned)selections[i] >= APP_MEAS_COUNT)
            return false;

    for (unsigned i = 0; i < MEASUREMENT_SLOTS; ++i)
        gtk_drop_down_set_selected(panel->selectors[i], (guint)selections[i]);

    panel->initialized = false;
    return true;
}

bool measurement_panel_get_selections(
    GtkWidget *widget, app_measurement_t selections[APP_SETTINGS_MEASUREMENT_SLOTS])
{
    if (!widget || !selections)
        return false;

    measurement_panel_t *panel = g_object_get_data(G_OBJECT(widget),
        "measurement-panel");
    if (!panel)
        return false;

    app_measurement_t candidate[MEASUREMENT_SLOTS];
    for (unsigned i = 0; i < MEASUREMENT_SLOTS; ++i) {
        guint value = gtk_drop_down_get_selected(panel->selectors[i]);
        if (value >= APP_MEAS_COUNT)
            return false;
        candidate[i] = (app_measurement_t)value;
    }

    for (unsigned i = 0; i < MEASUREMENT_SLOTS; ++i)
        selections[i] = candidate[i];

    return true;
}
