
#include "trigger_controls.h"


static void on_source_changed(
    GtkToggleButton *button,
    gpointer user_data)
{
    if (!gtk_toggle_button_get_active(button))
        return;

    unsigned channel = GPOINTER_TO_UINT(
        g_object_get_data(
            G_OBJECT(button), "selector-value"));

    controller_set_trigger_source(
        user_data, channel);
}


static void on_slope_changed(
    GtkToggleButton *button,
    gpointer user_data)
{
    if (!gtk_toggle_button_get_active(button))
        return;

    acquisition_trigger_slope_t slope =
        GPOINTER_TO_UINT(
            g_object_get_data(
                G_OBJECT(button), "selector-value"));

    controller_set_trigger_slope(
        user_data, slope);
}


static void on_sweep_changed(
    GtkToggleButton *button,
    gpointer user_data)
{
    if (!gtk_toggle_button_get_active(button))
        return;

    acquisition_trigger_sweep_t sweep =
        GPOINTER_TO_UINT(
            g_object_get_data(
                G_OBJECT(button), "selector-value"));

    controller_set_trigger_sweep(
        user_data, sweep);
}


static GtkWidget *create_selector(
    const char *const labels[],
    unsigned count,
    unsigned mask,
    unsigned selected,
    GCallback callback,
    gpointer user_data)
{
    GtkWidget *box = gtk_box_new(
        GTK_ORIENTATION_HORIZONTAL, 0);

    gtk_box_set_homogeneous(
        GTK_BOX(box), TRUE);

    gtk_widget_add_css_class(box, "linked");

    GtkToggleButton *first = NULL;

    for (unsigned i = 0; i < count; i++) {
        if (!(mask & (1u << i)))
            continue;

        GtkWidget *button =
            gtk_toggle_button_new_with_label(
                labels[i]);

        GtkToggleButton *toggle =
            GTK_TOGGLE_BUTTON(button);

        if (first) {

            gtk_toggle_button_set_group(
                toggle, first);

        } else {

            first = toggle;
        }

        g_object_set_data(
            G_OBJECT(button),
            "selector-value",
            GUINT_TO_POINTER(i));

        gtk_toggle_button_set_active(
            toggle, i == selected);
        gtk_widget_set_sensitive(button, (mask & (mask - 1u)) != 0);

        g_signal_connect(
            button,
            "toggled",
            callback,
            user_data);

        gtk_box_append(
            GTK_BOX(box), button);
    }

    return box;
}


static void append_label(
    GtkWidget *box,
    const char *text)
{
    GtkWidget *label =
        gtk_label_new(text);

    gtk_label_set_xalign(
        GTK_LABEL(label), 0.0);

    gtk_box_append(
        GTK_BOX(box), label);
}


GtkWidget *trigger_controls_new(
    controller_t *controller)
{
    if (!controller)
        return NULL;

    acquisition_trigger_config_t config;

    if (!controller_get_trigger_config(
            controller, &config))
        return NULL;

    const acquisition_capabilities_t *caps =
        controller_get_capabilities(controller);
    if (!caps || (!caps->trigger_source_selectable &&
                  !caps->trigger_sweep_mask && !caps->trigger_slope_mask))
        return NULL;

    static const char *const source_labels[] = {
        "CH1", "CH2", "CH3", "CH4"
    };

    static const char *const sweep_labels[] = {
        "AUTO", "NORM"
    };

    static const char *const slope_labels[] = {
        "Rising", "Falling"
    };

    /* Outer frame. */

    GtkWidget *frame =
        gtk_frame_new(NULL);

    GtkWidget *expander =
        gtk_expander_new("Trigger");

    gtk_expander_set_expanded(
        GTK_EXPANDER(expander), TRUE);

    gtk_widget_set_margin_start(expander, 4);
    gtk_widget_set_margin_end(expander, 4);
    gtk_widget_set_margin_top(expander, 4);
    gtk_widget_set_margin_bottom(expander, 4);

    gtk_frame_set_child(
        GTK_FRAME(frame), expander);

    GtkWidget *box =
        gtk_box_new(
            GTK_ORIENTATION_VERTICAL, 4);

    gtk_widget_set_margin_top(box, 4);

    gtk_expander_set_child(
        GTK_EXPANDER(expander), box);

    if (caps->trigger_source_selectable) {
        append_label(box, "Source");
        unsigned count = caps->channel_count;
        GtkWidget *source = create_selector(
            source_labels, count, (1u << count) - 1u, config.source,
            G_CALLBACK(on_source_changed), controller);
        gtk_box_append(GTK_BOX(box), source);
    }

    if (caps->trigger_sweep_mask) {
        append_label(box, "Sweep");
        GtkWidget *sweep = create_selector(
            sweep_labels, G_N_ELEMENTS(sweep_labels),
            caps->trigger_sweep_mask, config.sweep,
            G_CALLBACK(on_sweep_changed), controller);
        gtk_box_append(GTK_BOX(box), sweep);
    }

    if (caps->trigger_slope_mask) {
        append_label(box, "Slope");
        GtkWidget *slope = create_selector(
            slope_labels, G_N_ELEMENTS(slope_labels),
            caps->trigger_slope_mask, config.slope,
            G_CALLBACK(on_slope_changed), controller);
        gtk_box_append(GTK_BOX(box), slope);
    }

    return frame;
}
