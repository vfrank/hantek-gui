#include "math_controls.h"
#include "waveform_view.h"

#include <math.h>

typedef struct {
    GtkWidget *waveform;
    GtkCheckButton *enabled;
    GtkCheckButton *automatic;
    GtkDropDown *a;
    GtkDropDown *b;
    GtkDropDown *operation;
    GtkWidget *scale;
    GtkLabel *unit;
    GtkLabel *error;
} math_controls_state_t;

static void free_state(gpointer data)
{
    math_controls_state_t *state = data;
    g_object_unref(state->waveform);
    g_free(state);
}

static void apply(math_controls_state_t *state)
{
    waveform_math_config_t config;
    waveform_math_config_init(&config);
    config.enabled = gtk_check_button_get_active(state->enabled);
    config.auto_scale = gtk_check_button_get_active(state->automatic);
    config.source_a = gtk_drop_down_get_selected(state->a);
    config.source_b = gtk_drop_down_get_selected(state->b);
    config.operation = (waveform_math_operation_t)
        gtk_drop_down_get_selected(state->operation);

    gtk_label_set_text(state->unit,
        config.operation == WAVEFORM_MATH_MULTIPLY ? "V²/div" : "V/div");
    gtk_widget_set_sensitive(state->scale, !config.auto_scale);

    if (!config.auto_scale) {
        const char *text = gtk_editable_get_text(GTK_EDITABLE(state->scale));
        char *end = NULL;
        const double value = g_strtod(text, &end);
        const bool parsed = end != text;
        while (g_ascii_isspace(*end))
            ++end;

        if (!parsed || *end || !isfinite(value) || value <= 0.0) {
            gtk_label_set_text(state->error, "Enter a positive scale");
            gtk_widget_set_visible(GTK_WIDGET(state->error), TRUE);
            /* Hide the math trace instead of showing stale settings. */
            config.enabled = false;
            waveform_view_set_math(state->waveform, &config);
            return;
        }
        config.units_per_div = value;
    }

    gtk_widget_set_visible(GTK_WIDGET(state->error), FALSE);
    waveform_view_set_math(state->waveform, &config);
}

static void on_toggle(GtkCheckButton *button, gpointer user_data)
{
    (void)button;
    apply(user_data);
}

static void on_selection(GObject *object, GParamSpec *pspec, gpointer user_data)
{
    (void)object;
    (void)pspec;
    apply(user_data);
}

static void on_scale_changed(GtkEditable *entry, gpointer user_data)
{
    (void)entry;
    apply(user_data);
}

GtkWidget *math_controls_new(GtkWidget *waveform)
{
    if (!waveform)
        return NULL;

    static const char *const channels[] = {"CH1", "CH2", "CH3", "CH4", NULL};
    static const char *const operations[] = {"A−B", "A+B", "A×B", NULL};
    _Static_assert(G_N_ELEMENTS(operations) == WAVEFORM_MATH_OPERATION_COUNT + 1,
        "Math operation labels disagree with enum");

    GtkWidget *root = gtk_expander_new("Math");
    math_controls_state_t *state = g_new0(math_controls_state_t, 1);
    state->waveform = g_object_ref(waveform);
    g_object_set_data_full(G_OBJECT(root), "math-controls-state", state, free_state);

    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_expander_set_child(GTK_EXPANDER(root), body);
    gtk_widget_set_margin_start(body, 4);
    gtk_widget_set_margin_end(body, 4);
    gtk_widget_set_margin_bottom(body, 4);

    state->enabled = GTK_CHECK_BUTTON(gtk_check_button_new_with_label("Enable"));
    state->automatic = GTK_CHECK_BUTTON(gtk_check_button_new_with_label("Auto"));
    gtk_check_button_set_active(state->automatic, TRUE);
    gtk_widget_set_tooltip_text(GTK_WIDGET(state->automatic), "Automatic math scale");
    GtkWidget *toggles = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_append(GTK_BOX(toggles), GTK_WIDGET(state->enabled));
    gtk_box_append(GTK_BOX(toggles), GTK_WIDGET(state->automatic));
    gtk_box_append(GTK_BOX(body), toggles);

    state->a = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(channels));
    state->b = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(channels));
    state->operation = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(operations));
    gtk_drop_down_set_selected(state->a, 0);
    gtk_drop_down_set_selected(state->b, 1);
    gtk_drop_down_set_selected(state->operation, WAVEFORM_MATH_SUBTRACT);

    /* Sources fit in the narrow sidebar; operator gets its own row. */
    GtkWidget *expression = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_box_append(GTK_BOX(expression), GTK_WIDGET(state->a));
    gtk_box_append(GTK_BOX(expression), GTK_WIDGET(state->b));
    gtk_widget_set_hexpand(GTK_WIDGET(state->a), TRUE);
    gtk_widget_set_hexpand(GTK_WIDGET(state->b), TRUE);
    gtk_widget_set_tooltip_text(GTK_WIDGET(state->a), "Source A (left operand)");
    gtk_widget_set_tooltip_text(GTK_WIDGET(state->b), "Source B (right operand)");
    gtk_box_append(GTK_BOX(body), expression);
    gtk_widget_set_tooltip_text(GTK_WIDGET(state->operation), "Math operation");
    gtk_box_append(GTK_BOX(body), GTK_WIDGET(state->operation));

    GtkWidget *scale_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    state->scale = gtk_entry_new();
    gtk_editable_set_width_chars(GTK_EDITABLE(state->scale), 7);
    gtk_editable_set_max_width_chars(GTK_EDITABLE(state->scale), 7);
    gtk_editable_set_text(GTK_EDITABLE(state->scale), "1");
    gtk_widget_set_tooltip_text(state->scale,
        "Manual math units per division, e.g. 0.05 or 5e-3");
    gtk_widget_set_hexpand(state->scale, TRUE);
    gtk_widget_set_sensitive(state->scale, FALSE);
    state->unit = GTK_LABEL(gtk_label_new("V/div"));
    gtk_box_append(GTK_BOX(scale_row), state->scale);
    gtk_box_append(GTK_BOX(scale_row), GTK_WIDGET(state->unit));
    gtk_box_append(GTK_BOX(body), scale_row);

    state->error = GTK_LABEL(gtk_label_new(""));
    gtk_label_set_wrap(state->error, TRUE);
    gtk_box_append(GTK_BOX(body), GTK_WIDGET(state->error));
    gtk_widget_set_visible(GTK_WIDGET(state->error), FALSE);

    g_signal_connect(state->enabled, "toggled", G_CALLBACK(on_toggle), state);
    g_signal_connect(state->automatic, "toggled", G_CALLBACK(on_toggle), state);
    g_signal_connect(state->a, "notify::selected", G_CALLBACK(on_selection), state);
    g_signal_connect(state->b, "notify::selected", G_CALLBACK(on_selection), state);
    g_signal_connect(state->operation, "notify::selected", G_CALLBACK(on_selection), state);
    g_signal_connect(state->scale, "changed", G_CALLBACK(on_scale_changed), state);

    gtk_expander_set_expanded(GTK_EXPANDER(root), FALSE);
    return root;
}
