#include "harmonics_panel.h"
#include "harmonics_model.h"
#include "channel_palette.h"
#include "measurement_format.h"

#include <math.h>

typedef struct {
    GtkCheckButton *automatic;
    GtkWidget *frequency_entry;
    GtkLabel *channel;
    GtkLabel *fundamental;
    GtkLabel *thd;
    GtkLabel *status;
    GtkLabel *frequencies[WAVEFORM_HARMONIC_COUNT];
    GtkLabel *amplitudes[WAVEFORM_HARMONIC_COUNT];
    GtkLabel *dbc[WAVEFORM_HARMONIC_COUNT];
    harmonics_model_t model;
} harmonics_panel_state_t;

static GtkWidget *make_label(const char *text, float align)
{
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), align);
    return label;
}

static void set_measurement(GtkLabel *label, double value,
    measurement_unit_t unit)
{
    char text[48];
    format_measurement(text, sizeof text, value, unit);
    gtk_label_set_text(label, text);
}

static void on_auto_toggled(GtkCheckButton *button, gpointer user_data)
{
    harmonics_panel_state_t *state = user_data;
    gtk_widget_set_sensitive(state->frequency_entry,
        !gtk_check_button_get_active(button));
}

static double requested_frequency(harmonics_panel_state_t *state)
{
    if (gtk_check_button_get_active(state->automatic))
        return 0.0;

    const char *text = gtk_editable_get_text(GTK_EDITABLE(state->frequency_entry));
    char *end = NULL;
    double value = g_strtod(text, &end);
    if (end == text || !isfinite(value) || value <= 0.0)
        return -1.0;
    while (g_ascii_isspace(*end))
        ++end;
    return *end ? -1.0 : value;
}

static const char *model_status(const harmonics_model_t *model)
{
    if (!model->frequency_valid)
        return "Enter a positive frequency in Hz";

    switch (model->source_status) {
    case SPECTRUM_WAITING: return "Waiting for acquisition";
    case SPECTRUM_CHANNEL_DISABLED: return "Enable the selected channel";
    case SPECTRUM_NO_CHANNEL_DATA: return "No data for this channel";
    case SPECTRUM_INVALID_DATA: return "Invalid spectrum input";
    case SPECTRUM_READY: break;
    }

    switch (model->status) {
    case WAVEFORM_HARMONICS_OK: return "";
    case WAVEFORM_HARMONICS_NO_FUNDAMENTAL: return "No fundamental found";
    case WAVEFORM_HARMONICS_INSUFFICIENT_RESOLUTION:
        return "Need 4 periods and frequency below Nyquist";
    case WAVEFORM_HARMONICS_FIT_FAILED: return "Harmonic fit failed";
    default: return "Invalid harmonic analysis input";
    }
}

static void render(harmonics_panel_state_t *state)
{
    const harmonics_model_t *model = &state->model;
    if (model->channel < WAVEFORM_MAX_CHANNELS) {
        const double *color = channel_colors[model->channel];
        char markup[80];
        g_snprintf(markup, sizeof markup,
            "<span background=\"#26313b\" foreground=\"#%02X%02X%02X\"><b> CH%u </b></span> ×%u",
            (unsigned)lround(255 * color[0]),
            (unsigned)lround(255 * color[1]),
            (unsigned)lround(255 * color[2]), model->channel + 1,
            model->probe_factor);
        gtk_label_set_markup(state->channel, markup);
    } else {
        gtk_label_set_text(state->channel, "—");
    }

    const bool valid = model->source_status == SPECTRUM_READY &&
        model->frequency_valid && model->status == WAVEFORM_HARMONICS_OK;

    const waveform_harmonics_t *result = &model->result;
    set_measurement(state->fundamental, valid ? result->fundamental_hz : NAN,
        UNIT_HERTZ);

    char text[64];
    if (valid && result->thd_valid)
        g_snprintf(text, sizeof text, "%.4g %% (H2–H%u)",
            result->thd_ratio * 100.0, result->measured_harmonics);
    else
        g_snprintf(text, sizeof text, "—");
    gtk_label_set_text(state->thd, text);

    const char *status = model_status(model);
    if (valid && result->measured_harmonics < WAVEFORM_HARMONIC_COUNT)
        status = result->thd_valid ? "Partial THD: limited by Nyquist" :
            "H2 outside usable band; THD unavailable";
    gtk_label_set_text(state->status, status);
    gtk_widget_set_visible(GTK_WIDGET(state->status), *status != '\0');

    for (unsigned i = 0; i < WAVEFORM_HARMONIC_COUNT; ++i) {
        const waveform_harmonic_t *h = &result->harmonics[i];
        set_measurement(state->frequencies[i], valid ? h->frequency_hz : NAN,
            UNIT_HERTZ);
        set_measurement(state->amplitudes[i],
            valid && h->measured ? h->rms_v * model->probe_factor : NAN,
            UNIT_VOLTS);

        if (!valid || !h->measured || isnan(h->dbc))
            g_snprintf(text, sizeof text, "—");
        else if (h->dbc == -INFINITY)
            g_snprintf(text, sizeof text, "−∞");
        else
            g_snprintf(text, sizeof text, "%.2f", h->dbc);
        gtk_label_set_text(state->dbc[i], text);
    }
}

GtkWidget *harmonics_panel_new(void)
{
    GtkWidget *root = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(root),
        GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(root), 310);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(root), TRUE);

    harmonics_panel_state_t *state = g_new0(harmonics_panel_state_t, 1);
    g_object_set_data_full(G_OBJECT(root), "harmonics-panel-state", state, g_free);

    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(body, 8);
    gtk_widget_set_margin_end(body, 8);
    gtk_widget_set_margin_top(body, 6);
    gtk_widget_set_margin_bottom(body, 6);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(root), body);

    GtkWidget *heading = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *title = make_label("Harmonic analysis", 0.0f);
    gtk_widget_add_css_class(title, "heading");
    gtk_widget_set_hexpand(title, TRUE);
    gtk_box_append(GTK_BOX(heading), title);
    state->channel = GTK_LABEL(make_label("—", 1.0f));
    gtk_box_append(GTK_BOX(heading), GTK_WIDGET(state->channel));
    gtk_box_append(GTK_BOX(body), heading);

    GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    state->automatic = GTK_CHECK_BUTTON(gtk_check_button_new_with_label("Auto"));
    gtk_check_button_set_active(state->automatic, TRUE);
    gtk_widget_set_tooltip_text(GTK_WIDGET(state->automatic),
        "Use strongest non-DC peak as the fundamental; uncheck for manual Hz");
    state->frequency_entry = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(state->frequency_entry), "1000");
    gtk_editable_set_width_chars(GTK_EDITABLE(state->frequency_entry), 10);
    gtk_widget_set_hexpand(state->frequency_entry, TRUE);
    gtk_widget_set_sensitive(state->frequency_entry, FALSE);
    gtk_widget_set_tooltip_text(state->frequency_entry,
        "Manual fundamental frequency in Hz (scientific notation accepted)");
    gtk_box_append(GTK_BOX(controls), GTK_WIDGET(state->automatic));
    gtk_box_append(GTK_BOX(controls), state->frequency_entry);
    gtk_box_append(GTK_BOX(controls), make_label("Hz", 0.0f));
    gtk_box_append(GTK_BOX(body), controls);
    g_signal_connect(state->automatic, "toggled", G_CALLBACK(on_auto_toggled), state);

    state->status = GTK_LABEL(make_label("Waiting for acquisition", 0.0f));
    gtk_label_set_wrap(state->status, TRUE);
    gtk_box_append(GTK_BOX(body), GTK_WIDGET(state->status));
    gtk_label_set_max_width_chars(state->status, 36);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    gtk_box_append(GTK_BOX(body), grid);
    gtk_grid_attach(GTK_GRID(grid), make_label("Fundamental", 0.0f), 0, 0, 2, 1);
    state->fundamental = GTK_LABEL(make_label("—", 1.0f));
    gtk_grid_attach(GTK_GRID(grid), GTK_WIDGET(state->fundamental), 2, 0, 2, 1);
    gtk_grid_attach(GTK_GRID(grid), make_label("THD", 0.0f), 0, 1, 2, 1);
    state->thd = GTK_LABEL(make_label("—", 1.0f));
    gtk_grid_attach(GTK_GRID(grid), GTK_WIDGET(state->thd), 2, 1, 2, 1);
    GtkWidget *separator = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_grid_attach(GTK_GRID(grid), separator, 0, 2, 4, 1);

    static const char *const headers[] = {"H", "Frequency", "RMS", "dBc"};
    for (unsigned i = 0; i < G_N_ELEMENTS(headers); ++i) {
        GtkWidget *label = make_label(headers[i], i == 0 ? 0.0f : 1.0f);
        gtk_widget_add_css_class(label, "heading");
        gtk_grid_attach(GTK_GRID(grid), label, i, 3, 1, 1);
    }

    for (unsigned i = 0; i < WAVEFORM_HARMONIC_COUNT; ++i) {
        char name[12];
        g_snprintf(name, sizeof name, "H%u", i + 1);
        gtk_grid_attach(GTK_GRID(grid), make_label(name, 0.0f), 0, i + 4, 1, 1);
        state->frequencies[i] = GTK_LABEL(make_label("—", 1.0f));
        state->amplitudes[i] = GTK_LABEL(make_label("—", 1.0f));
        state->dbc[i] = GTK_LABEL(make_label("—", 1.0f));
        gtk_label_set_width_chars(state->frequencies[i], 10);
        gtk_label_set_width_chars(state->amplitudes[i], 9);
        gtk_label_set_width_chars(state->dbc[i], 7);
        gtk_grid_attach(GTK_GRID(grid), GTK_WIDGET(state->frequencies[i]), 1, i + 4, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), GTK_WIDGET(state->amplitudes[i]), 2, i + 4, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), GTK_WIDGET(state->dbc[i]), 3, i + 4, 1, 1);
    }


    gtk_widget_set_visible(root, FALSE);
    return root;
}

void harmonics_panel_set_open(GtkWidget *panel, bool open)
{
    if (!panel)
        return;
    harmonics_panel_state_t *state = g_object_get_data(
        G_OBJECT(panel), "harmonics-panel-state");
    if (!state)
        return;

    state->model.initialized = false;
    gtk_widget_set_visible(panel, open);
}

void harmonics_panel_update(GtkWidget *panel, const waveform_data_t *data,
    const spectrum_model_t *source)
{
    if (!panel || !gtk_widget_get_visible(panel))
        return;
    harmonics_panel_state_t *state = g_object_get_data(
        G_OBJECT(panel), "harmonics-panel-state");
    if (!state)
        return;

    const double requested = requested_frequency(state);
    if (harmonics_model_update(&state->model, data, source, requested,
            (uint64_t)g_get_monotonic_time()))
        render(state);
}
