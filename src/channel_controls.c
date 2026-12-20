#include "channel_controls.h"

#include <math.h>

#define VDIV_COUNT 12

typedef struct {
    controller_t *controller;

    unsigned channel;

    GtkWidget *position_scale;
    GtkWidget *expander;

} channel_controls_state_t;

static const double vdiv_values[VDIV_COUNT] = {
    0.002,
    0.005,
    0.010,
    0.020,
    0.050,
    0.100,
    0.200,
    0.500,
    1.0,
    2.0,
    5.0,
    10.0
};


static const char *const vdiv_labels[] = {
    "2 mV/div",
    "5 mV/div",
    "10 mV/div",
    "20 mV/div",
    "50 mV/div",
    "100 mV/div",
    "200 mV/div",
    "500 mV/div",
    "1 V/div",
    "2 V/div",
    "5 V/div",
    "10 V/div",
    NULL
};


static unsigned find_vdiv_index(double value)
{
    unsigned best = 0;

    double error =
        fabs(value - vdiv_values[0]);

    for (unsigned i = 1; i < VDIV_COUNT; i++) {

        double current_error =
            fabs(value - vdiv_values[i]);

        if (current_error < error) {
            error = current_error;
            best = i;
        }
    }

    return best;
}


static void on_enabled_changed(
    GtkCheckButton *button,
    gpointer user_data)
{
    channel_controls_state_t *state =
        user_data;

    bool enabled =
        gtk_check_button_get_active(button);

    controller_set_channel_visible(
        state->controller,
        state->channel,
        enabled);

    gtk_expander_set_expanded(
        GTK_EXPANDER(state->expander),
        enabled);
}

static void on_expanded_changed(
    GObject *object,
    GParamSpec *pspec,
    gpointer user_data)
{
    (void)pspec;

    channel_controls_state_t *state =
        user_data;

    waveform_display_t display;

    if (!controller_get_display(
            state->controller, &display))
        return;

    GtkExpander *expander =
        GTK_EXPANDER(object);

    if (!display.channels[state->channel].visible &&
        gtk_expander_get_expanded(expander)) {

        gtk_expander_set_expanded(
            expander, FALSE);
    }
}

static void on_vdiv_changed(
    GObject *object,
    GParamSpec *pspec,
    gpointer user_data)
{
    (void)pspec;

    channel_controls_state_t *state =
        user_data;

    guint index =
        gtk_drop_down_get_selected(
            GTK_DROP_DOWN(object));

    if (index >= VDIV_COUNT)
        return;

    controller_set_channel_scale(
        state->controller,
        state->channel,
        vdiv_values[index]);
}


static void on_position_changed(
    GtkRange *range,
    gpointer user_data)
{
    channel_controls_state_t *state =
        user_data;

    double position =
        gtk_range_get_value(range);

    controller_set_channel_position(
        state->controller,
        state->channel,
        position);
}


static void on_zero_clicked(
    GtkButton *button,
    gpointer user_data)
{
    (void)button;

    channel_controls_state_t *state =
        user_data;

    gtk_range_set_value(
        GTK_RANGE(state->position_scale),
        0.0);
}


GtkWidget *channel_controls_new(
    controller_t *controller,
    unsigned channel)
{
    if (!controller ||
        channel >= WAVEFORM_MAX_CHANNELS)
        return NULL;

    waveform_display_t display;

    if (!controller_get_display(
            controller, &display))
        return NULL;

    const waveform_channel_display_t *cfg =
        &display.channels[channel];

    channel_controls_state_t *state =
        g_new0(channel_controls_state_t, 1);

    state->controller = controller;
    state->channel = channel;

    /* Outer frame. */

    GtkWidget *frame =
        gtk_frame_new(NULL);

    g_object_set_data_full(
        G_OBJECT(frame),
        "channel-controls-state",
        state,
        g_free);

    /* Main vertical container. */

    GtkWidget *root =
        gtk_box_new(
            GTK_ORIENTATION_VERTICAL, 0);

    gtk_widget_set_margin_start(root, 4);
    gtk_widget_set_margin_end(root, 4);
    gtk_widget_set_margin_top(root, 4);
    gtk_widget_set_margin_bottom(root, 4);

    gtk_frame_set_child(
        GTK_FRAME(frame), root);

    /* Channel title. */

    char title[16];

    g_snprintf(
        title, sizeof(title),
        "CH%u", channel + 1);

    /* Expander header. */

    GtkWidget *header =
        gtk_box_new(
            GTK_ORIENTATION_HORIZONTAL, 4);

    GtkWidget *label =
        gtk_label_new(title);

    gtk_widget_set_hexpand(label, TRUE);

    gtk_label_set_xalign(
        GTK_LABEL(label), 0.0);

    gtk_box_append(
        GTK_BOX(header), label);

    /* Enable checkbox is always visible. */

    GtkWidget *enabled =
       gtk_check_button_new();

    gtk_widget_set_tooltip_text(
          enabled, "Enable channel");

    gtk_check_button_set_active(
        GTK_CHECK_BUTTON(enabled),
        cfg->visible);

    gtk_box_append(
        GTK_BOX(header), enabled);

    gtk_box_append(
        GTK_BOX(root), header);

    /* Foldable settings section. */

    GtkWidget *expander =
        gtk_expander_new("Settings");

    state->expander = expander;

    gtk_expander_set_expanded(
        GTK_EXPANDER(expander),
        cfg->visible);

    gtk_box_append(
        GTK_BOX(root), expander);

    /* Container for foldable controls. */

    GtkWidget *box =
        gtk_box_new(
            GTK_ORIENTATION_VERTICAL, 4);

    gtk_widget_set_margin_top(box, 4);

    gtk_expander_set_child(
        GTK_EXPANDER(expander), box);

    /* Volts per division selector. */

    GtkWidget *vdiv =
        gtk_drop_down_new_from_strings(
            vdiv_labels);

    gtk_drop_down_set_selected(
        GTK_DROP_DOWN(vdiv),
        find_vdiv_index(cfg->volts_per_div));

    gtk_box_append(GTK_BOX(box), vdiv);

    /* Vertical position slider. */

    GtkWidget *position =
        gtk_scale_new_with_range(
            GTK_ORIENTATION_HORIZONTAL,
            -4.0,
            4.0,
            0.1);

    gtk_scale_set_digits(
        GTK_SCALE(position), 1);

    gtk_scale_set_draw_value(
        GTK_SCALE(position), TRUE);

    gtk_scale_set_value_pos(
        GTK_SCALE(position), GTK_POS_RIGHT);

    gtk_range_set_value(
        GTK_RANGE(position),
        cfg->zero_position_div);

    gtk_scale_add_mark(
        GTK_SCALE(position),
        0.0,
        GTK_POS_BOTTOM,
        NULL);

    state->position_scale = position;

    gtk_box_append(GTK_BOX(box), position);

    /* Zero position button. */

    GtkWidget *zero =
        gtk_button_new_with_label(
            "Zero");

    gtk_box_append(GTK_BOX(box), zero);

    /* Connect signals. */

    g_signal_connect(
        enabled,
        "toggled",
        G_CALLBACK(on_enabled_changed),
        state);

    g_signal_connect(
        expander,
        "notify::expanded",
        G_CALLBACK(on_expanded_changed),
        state);

    g_signal_connect(
        vdiv,
        "notify::selected",
        G_CALLBACK(on_vdiv_changed),
        state);

    g_signal_connect(
        position,
        "value-changed",
        G_CALLBACK(on_position_changed),
        state);

    g_signal_connect(
        zero,
        "clicked",
        G_CALLBACK(on_zero_clicked),
        state);

    return frame;
}
