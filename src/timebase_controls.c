#include "timebase_controls.h"

#include <math.h>

typedef struct {
    controller_t *controller;
    GtkWidget *value_label;
    acquisition_range_list_t ranges;

} timebase_controls_state_t;


static void update_timebase_label(timebase_controls_state_t *state,
                                  double seconds)
{
    const char *unit = "s";
    double value = seconds;
    if (seconds < 1e-9) {
        unit = "ps";
        value *= 1e12;
    } else if (seconds < 1e-6) {
        unit = "ns";
        value *= 1e9;
    } else if (seconds < 1e-3) {
        unit = "us";
        value *= 1e6;
    } else if (seconds < 1.0) {
        unit = "ms";
        value *= 1e3;
    }

    char text[48];
    g_snprintf(text, sizeof(text), "%.6g %s/div", value, unit);
    gtk_label_set_text(GTK_LABEL(state->value_label), text);
}

static void on_timebase_changed(
    GtkRange *range,
    gpointer user_data)
{
    timebase_controls_state_t *state =
        user_data;

    double selected = round(gtk_range_get_value(range));
    if (!isfinite(selected) || selected < 0.0 ||
        selected >= (double)state->ranges.count)
        return;

    size_t index = (size_t)selected;
    double seconds = state->ranges.values[index];
    controller_set_timebase(state->controller, seconds);
    update_timebase_label(state, seconds);
}

static void on_center_clicked(
    GtkButton *button,
    gpointer user_data)
{
    (void)button;

    timebase_controls_state_t *state =
        user_data;

    controller_set_horizontal_position(
        state->controller,
        5.0);
}


GtkWidget *timebase_controls_new(
    controller_t *controller)
{
    if (!controller)
        return NULL;

    waveform_display_t display;

    if (!controller_get_display(
            controller, &display))
        return NULL;

    const acquisition_capabilities_t *caps =
        controller_get_capabilities(controller);
    size_t index;
    if (!caps || !acquisition_range_nearest(
            &caps->seconds_per_div, display.seconds_per_div, &index))
        return NULL;

    timebase_controls_state_t *state =
        g_new0(timebase_controls_state_t, 1);

    state->controller = controller;
    state->ranges = caps->seconds_per_div;

    /* Outer frame. */

    GtkWidget *frame =
        gtk_frame_new(NULL);

    g_object_set_data_full(
        G_OBJECT(frame),
        "timebase-controls-state",
        state,
        g_free);

    /* Foldable horizontal controls. */

    GtkWidget *expander =
        gtk_expander_new("Horizontal");

    gtk_expander_set_expanded(
        GTK_EXPANDER(expander),
        TRUE);

    gtk_widget_set_margin_start(expander, 4);
    gtk_widget_set_margin_end(expander, 4);
    gtk_widget_set_margin_top(expander, 4);
    gtk_widget_set_margin_bottom(expander, 4);

    gtk_frame_set_child(
        GTK_FRAME(frame),
        expander);

    /* Controls container. */

    GtkWidget *box =
        gtk_box_new(
            GTK_ORIENTATION_VERTICAL, 4);

    gtk_widget_set_margin_top(box, 4);

    gtk_expander_set_child(
        GTK_EXPANDER(expander),
        box);

    /* Fixed value label. */

    GtkWidget *label =
       gtk_label_new(NULL);

    gtk_widget_set_halign(
          label, GTK_ALIGN_CENTER);

    gtk_widget_add_css_class(
          label, "range-value");

    state->value_label = label;
    update_timebase_label(state, state->ranges.values[index]);

    gtk_box_append(GTK_BOX(box), label);

    /* Timebase slider. */

    GtkWidget *timebase =
       gtk_scale_new_with_range(
             GTK_ORIENTATION_HORIZONTAL,
             0,
             state->ranges.count > 1 ? (double)(state->ranges.count - 1) : 1.0,
             1);

    gtk_scale_set_digits(
          GTK_SCALE(timebase), 0);

    gtk_scale_set_draw_value(
          GTK_SCALE(timebase), FALSE);

    gtk_range_set_value(
          GTK_RANGE(timebase), index);

    gtk_widget_set_hexpand(timebase, TRUE);
    gtk_widget_set_sensitive(timebase, state->ranges.count > 1);

    gtk_widget_set_tooltip_text(
          timebase, "Timebase");

    gtk_box_append(GTK_BOX(box), timebase);

    /* Center position button. */

    GtkWidget *center =
        gtk_button_new_with_label("Center");

    gtk_box_append(
        GTK_BOX(box),
        center);

    /* Connect signals after initialization. */

    g_signal_connect(
          timebase,
          "value-changed",
          G_CALLBACK(on_timebase_changed),
          state);

    g_signal_connect(
        center,
        "clicked",
        G_CALLBACK(on_center_clicked),
        state);

    return frame;
}
