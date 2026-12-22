#include "timebase_controls.h"

#include <math.h>

#define TIMEBASE_COUNT 36

typedef struct {
    controller_t *controller;
    GtkWidget *value_label;

} timebase_controls_state_t;


static const double timebase_values[TIMEBASE_COUNT] = {

    2e-9,   5e-9,   10e-9,
    20e-9,  50e-9,  100e-9,
    200e-9, 500e-9, 1e-6,

    2e-6,   5e-6,   10e-6,
    20e-6,  50e-6,  100e-6,
    200e-6, 500e-6, 1e-3,

    2e-3,   5e-3,   10e-3,
    20e-3,  50e-3,  100e-3,
    200e-3, 500e-3, 1.0,

    2.0,    5.0,    10.0,
    20.0,   50.0,   100.0,
    200.0,  500.0,  1000.0
};


static const char *const timebase_labels[] = {

    "2 ns/div",
    "5 ns/div",
    "10 ns/div",
    "20 ns/div",
    "50 ns/div",
    "100 ns/div",
    "200 ns/div",
    "500 ns/div",

    "1 us/div",
    "2 us/div",
    "5 us/div",
    "10 us/div",
    "20 us/div",
    "50 us/div",
    "100 us/div",
    "200 us/div",
    "500 us/div",

    "1 ms/div",
    "2 ms/div",
    "5 ms/div",
    "10 ms/div",
    "20 ms/div",
    "50 ms/div",
    "100 ms/div",
    "200 ms/div",
    "500 ms/div",

    "1 s/div",
    "2 s/div",
    "5 s/div",
    "10 s/div",
    "20 s/div",
    "50 s/div",
    "100 s/div",
    "200 s/div",
    "500 s/div",
    "1000 s/div",

    NULL
};


static unsigned find_timebase_index(double value)
{
    if (!isfinite(value) || value <= 0.0)
        return 15;

    unsigned best = 0;

    double error =
        fabs(log(value / timebase_values[0]));

    for (unsigned i = 1;
         i < TIMEBASE_COUNT;
         i++) {

        double current_error =
            fabs(log(value / timebase_values[i]));

        if (current_error < error) {

            error = current_error;
            best = i;
        }
    }

    return best;
}


static void on_timebase_changed(
    GtkRange *range,
    gpointer user_data)
{
    timebase_controls_state_t *state =
        user_data;

    unsigned index =
        (unsigned)gtk_range_get_value(range);

    if (index >= TIMEBASE_COUNT)
        return;

    gtk_label_set_text(
        GTK_LABEL(state->value_label),
        timebase_labels[index]);

    controller_set_timebase(
        state->controller,
        timebase_values[index]);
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

    timebase_controls_state_t *state =
        g_new0(timebase_controls_state_t, 1);

    state->controller = controller;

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

    /* Initial timebase index. */

    unsigned index =
       find_timebase_index(
             display.seconds_per_div);

    /* Fixed value label. */

    GtkWidget *label =
       gtk_label_new(timebase_labels[index]);

    gtk_widget_set_halign(
          label, GTK_ALIGN_CENTER);

    gtk_widget_add_css_class(
          label, "range-value");

    state->value_label = label;

    gtk_box_append(GTK_BOX(box), label);

    /* Timebase slider. */

    GtkWidget *timebase =
       gtk_scale_new_with_range(
             GTK_ORIENTATION_HORIZONTAL,
             0,
             TIMEBASE_COUNT - 1,
             1);

    gtk_scale_set_digits(
          GTK_SCALE(timebase), 0);

    gtk_scale_set_draw_value(
          GTK_SCALE(timebase), FALSE);

    gtk_range_set_value(
          GTK_RANGE(timebase), index);

    gtk_widget_set_hexpand(timebase, TRUE);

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
